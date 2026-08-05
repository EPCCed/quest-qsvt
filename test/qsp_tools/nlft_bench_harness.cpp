#include <algorithm>
#include <chrono>
#include <cstdint>
#include <exception>
#include <expected>
#include <filesystem>
#include <iostream>
#include <limits>
#include <numeric>
#include <optional>
#include <ranges>
#include <string>
#include <vector>

#include <fmt/format.h>
#include <CLI/CLI.hpp>
#include <glaze/glaze.hpp>

#include "nlft_bench_io.hpp"
#include "nlft_bench_models.hpp"

namespace {

using test::nlft_bench::ResultRow;

struct CliArgs {
	std::filesystem::path corpus;
	std::string case_id;
	std::string pipeline;
	int repeat = 3;
	std::filesystem::path output{"cpp_results.jsonl"};
	std::string mode{"canonical"};
};

void configure_cli(CLI::App& app, CliArgs& args) {
	app.description(
			"Benchmark harness for NLFT parity comparisons (C++ implementation).");
	app.add_option("--corpus", args.corpus, "Path to corpus json")
			->required()
			->check(CLI::ExistingFile);
	app.add_option("--case-id", args.case_id, "Case identifier from corpus")
			->required();
	app.add_option("--pipeline", args.pipeline, "Pipeline: solver or kernel")
			->required()
			->check(CLI::IsMember({"solver", "kernel"}));
	app.add_option("--repeat", args.repeat, "Number of timing repeats")
			->capture_default_str()
			->check(CLI::Range(1, std::numeric_limits<int>::max()));
	app.add_option("--output", args.output, "Result JSONL output path")
			->capture_default_str();
	app.add_option("--mode", args.mode, "Input mode: canonical or native-basis")
			->capture_default_str()
			->check(CLI::IsMember({"canonical", "native-basis"}));
}

auto mean_duration(std::vector<std::uint64_t> const& durations)
		-> std::uint64_t {
	if (durations.empty()) {
		return 0;
	}
	long double const total = std::accumulate(durations.begin(), durations.end(),
	                                          static_cast<long double>(0));
	return static_cast<std::uint64_t>(total /
	                                  static_cast<long double>(durations.size()));
}

}  // namespace

int main(int argc, char* argv[]) {
	using clock = std::chrono::steady_clock;
	using namespace test::nlft_bench;

	ResultRow result{};
	result.language = "cpp";
	result.timestamp_utc = now_utc();
	result.tool_versions = tool_versions();

	CliArgs cli;
	CLI::App app;
	configure_cli(app, cli);
	try {
		app.parse(argc, argv);
	} catch (CLI::ParseError const& e) {
		return app.exit(e);
	}

	result.case_id = cli.case_id;
	result.pipeline = cli.pipeline;
	auto const repeat_count = std::max(1, cli.repeat);
	result.repeat = static_cast<std::uint32_t>(repeat_count);
	result.duration_samples_ns.clear();
	result.duration_samples_ns.reserve(static_cast<std::size_t>(repeat_count));

	try {
		auto corpus = load_corpus(cli.corpus);
		if (!corpus) {
			throw std::runtime_error(corpus.error());
		}

		auto case_ptr = find_case(*corpus, cli.case_id);
		if (!case_ptr) {
			throw std::runtime_error(case_ptr.error());
		}
		auto const& case_item = **case_ptr;

		auto poly = build_case_polynomial(case_item, cli.mode);
		if (!poly) {
			throw std::runtime_error(poly.error());
		}

		std::optional<std::size_t> solver_gamma_count;
		for ([[maybe_unused]] auto i : std::views::iota(0, repeat_count)) {
			auto const start = clock::now();
			if (cli.pipeline == "solver") {
				auto solver_res = run_solver_once(*poly, case_item.degree);
				if (!solver_res) {
					throw std::runtime_error(solver_res.error());
				}
				solver_gamma_count = *solver_res;
			} else {
				auto kernel_res = compute_kernel_metrics(*poly, case_item.degree);
				if (!kernel_res) {
					throw std::runtime_error(kernel_res.error());
				}
				result.completion_error_l2 = kernel_res->completion_error_l2;
				result.inlft_error_l2 = kernel_res->inlft_error_l2;
				result.inlft_error_linf = kernel_res->inlft_error_linf;
				result.gamma_count =
						static_cast<std::uint64_t>(kernel_res->gamma_count);
			}
			auto const stop = clock::now();
			auto const duration =
					std::chrono::duration_cast<std::chrono::nanoseconds>(stop - start)
							.count();
			result.duration_samples_ns.push_back(
					static_cast<std::uint64_t>(std::max<std::int64_t>(duration, 0)));
		}

		if (cli.pipeline == "solver") {
			auto kernel_res = compute_kernel_metrics(*poly, case_item.degree);
			if (!kernel_res) {
				throw std::runtime_error(kernel_res.error());
			}
			result.completion_error_l2 = kernel_res->completion_error_l2;
			result.inlft_error_l2 = kernel_res->inlft_error_l2;
			result.inlft_error_linf = kernel_res->inlft_error_linf;
			result.gamma_count = solver_gamma_count.value_or(kernel_res->gamma_count);
		}

		result.duration_ns = mean_duration(result.duration_samples_ns);
		result.status = "ok";
	} catch (std::bad_alloc const& ex) {
		result.status = "oom";
		result.message = ex.what();
	} catch (std::exception const& ex) {
		result.status = "error";
		result.message = ex.what();
	} catch (...) {
		result.status = "error";
		result.message = "unknown error";
	}

	auto write_res = append_jsonl(cli.output, result);
	if (!write_res) {
		fmt::print(stderr, "failed to append jsonl output: {}\n",
		           write_res.error());
		return 1;
	}

	auto encoded = glz::write_json(result);
	if (encoded) {
		fmt::print("{}\n", *encoded);
	}
	return result.status == "ok" || result.status == "skipped" ? 0 : 1;
}
