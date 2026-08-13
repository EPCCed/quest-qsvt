#include <algorithm>
#include <chrono>
#include <cstdint>
#include <exception>
#include <expected>
#include <filesystem>
#include <iostream>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#if defined(_OPENMP)
#include <omp.h>
#endif

#include <fmt/format.h>
#include <CLI/CLI.hpp>
#include <glaze/glaze.hpp>

#include "nlft_bench_campaign.hpp"

namespace {

using test::nlft_bench::BenchMetrics;
using test::nlft_bench::CanonicalTarget;
using test::nlft_bench::CorpusCase;
using test::nlft_bench::InverseState;
using test::nlft_bench::poly_variant;
using test::nlft_bench::RowContext;
using test::nlft_bench::Scope;
using test::nlft_bench::SolverRoute;

constexpr auto warmup_count = 1;
constexpr auto sample_count = 5;

struct CliArgs {
	std::filesystem::path corpus;
	std::string corpus_record_path;
	std::optional<std::string> case_id;
	std::optional<std::string> scope;
	std::filesystem::path output{"results.jsonl"};
	std::string run_id;
	std::string implementation;
	std::string git_commit;
	std::string provenance_sha256;
	std::string expected_corpus_sha256;
	std::optional<std::uint32_t> requested_threads;
	bool git_dirty = false;
	bool dry_run = false;
};

void configure_cli(CLI::App& app, CliArgs& args) {
	app.description("Reproducible NLFT OpenMP campaign harness.");
	app.add_option("--corpus", args.corpus, "Path to the canonical corpus JSON")
			->required()
			->check(CLI::ExistingFile);
	app.add_option("--corpus-record-path", args.corpus_record_path,
	               "Exact manifest corpus.path value")
			->required();
	app.add_option("--case-id", args.case_id,
	               "Optional single case; otherwise run the complete corpus");
	app.add_option("--scope", args.scope,
	               "Optional scope; otherwise run all four scopes")
			->check(CLI::IsMember({"inverse_only", "completion_inverse",
	                           "validated_roundtrip", "solver"}));
	app.add_option("--output", args.output, "Single result JSONL path")
			->capture_default_str();
	app.add_option("--run-id", args.run_id, "Manifest configuration run id")
			->required();
	app.add_option("--implementation", args.implementation,
	               "Manifest implementation label")
			->required();
	app.add_option("--git-commit", args.git_commit,
	               "Exact clean implementation commit")
			->required();
	app.add_flag("--git-dirty", args.git_dirty,
	             "Refuse execution when the source tree is dirty");
	app.add_option("--provenance-sha256", args.provenance_sha256,
	               "Canonical manifest provenance SHA-256")
			->required();
	app.add_option("--corpus-sha256", args.expected_corpus_sha256,
	               "Expected corpus SHA-256")
			->required();
	app.add_option("--requested-threads", args.requested_threads,
	               "Requested OpenMP threads for this configuration")
			->check(CLI::IsMember({1U, 2U, 4U, 8U, 11U}));
	app.add_flag("--dry-run", args.dry_run,
	             "Print selected work without writing campaign rows");
}

[[nodiscard]] auto valid_hash(std::string_view value) noexcept -> bool {
	return value.size() == 64 && std::ranges::all_of(value, [](char ch) {
					 return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f');
				 });
}

[[nodiscard]] auto valid_commit(std::string_view value) noexcept -> bool {
	return value.size() >= 40 && value.size() <= 64 &&
	       std::ranges::all_of(value, [](char ch) {
					 return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f');
				 });
}

[[nodiscard]] auto effective_max_threads() noexcept -> std::uint32_t {
#if defined(QUEST_QSVT_BENCH_API_0_3)
	return 1;
#elif defined(_OPENMP)
	auto const count = omp_get_max_threads();
	return static_cast<std::uint32_t>(std::max(count, 1));
#else
	return 1;
#endif
}

[[nodiscard]] auto openmp_available() noexcept -> bool {
#if defined(QUEST_QSVT_BENCH_API_0_3)
	return false;
#else
	return qsp_tools::detail::task_runtime::uses_openmp();
#endif
}

[[nodiscard]] auto dynamic_threads_enabled() noexcept -> bool {
#if defined(QUEST_QSVT_BENCH_API_0_3)
	return false;
#elif defined(_OPENMP)
	return omp_get_dynamic() != 0;
#else
	return false;
#endif
}

template <typename Operation>
[[nodiscard]] auto elapsed_ns(Operation&& operation)
		-> std::expected<std::uint64_t, std::string> {
	using clock = std::chrono::steady_clock;
	auto const start = clock::now();
	auto result = std::forward<Operation>(operation)();
	auto const stop = clock::now();
	if (!result) {
		return std::unexpected(result.error());
	}
	auto const elapsed =
			std::chrono::duration_cast<std::chrono::nanoseconds>(stop - start)
					.count();
	return static_cast<std::uint64_t>(std::max<std::int64_t>(elapsed, 1));
}

struct Measurement {
	std::uint64_t duration_ns = 0;
	std::optional<InverseState> inverse;
	std::optional<BenchMetrics> metrics;
	std::size_t synthesis_size = 0;
};

[[nodiscard]] auto execute_once(
		Scope scope,
		SolverRoute route,
		poly_variant const& poly,
		CorpusCase const& item,
		std::optional<CanonicalTarget> const& target,
		std::optional<test::nlft_bench::CompletionState> const& inverse_setup)
		-> std::expected<Measurement, std::string> {
	auto measurement = Measurement{};
	switch (scope) {
		case Scope::InverseOnly: {
			if (!inverse_setup.has_value()) {
				return std::unexpected("inverse_only setup missing");
			}
			auto inverse = test::nlft_bench::inverse_from_completion(*inverse_setup);
			if (!inverse) {
				return std::unexpected(inverse.error());
			}
			measurement.inverse = std::move(*inverse);
			return measurement;
		}
		case Scope::CompletionInverse:
		case Scope::ValidatedRoundtrip: {
			if (!target.has_value()) {
				return std::unexpected("canonical target missing");
			}
			auto inverse = test::nlft_bench::complete_and_inverse(*target);
			if (!inverse) {
				return std::unexpected(inverse.error());
			}
			if (scope == Scope::ValidatedRoundtrip) {
				auto metrics = test::nlft_bench::validate_roundtrip(*inverse);
				if (!metrics) {
					return std::unexpected(metrics.error());
				}
				measurement.metrics = std::move(*metrics);
			}
			measurement.inverse = std::move(*inverse);
			return measurement;
		}
		case Scope::Solver: {
			auto synthesized =
					route == SolverRoute::Phases
							? test::nlft_bench::run_phase_solver_once(poly, item.degree)
							: test::nlft_bench::run_solver_once(poly, item.degree);
			if (!synthesized) {
				return std::unexpected(synthesized.error());
			}
			measurement.synthesis_size = *synthesized;
			return measurement;
		}
	}
	return std::unexpected("unknown timing scope");
}

[[nodiscard]] auto measure_once(
		Scope scope,
		SolverRoute route,
		poly_variant const& poly,
		CorpusCase const& item,
		std::optional<CanonicalTarget> const& target,
		std::optional<test::nlft_bench::CompletionState> const& inverse_setup)
		-> std::expected<Measurement, std::string> {
	auto measurement = Measurement{};
	auto duration = elapsed_ns([&]() -> std::expected<void, std::string> {
		auto result = execute_once(scope, route, poly, item, target, inverse_setup);
		if (!result) {
			return std::unexpected(result.error());
		}
		measurement = std::move(*result);
		return {};
	});
	if (!duration) {
		return std::unexpected(duration.error());
	}
	measurement.duration_ns = *duration;
	return measurement;
}

[[nodiscard]] auto metrics_after_measurement(Scope scope,
                                             Measurement const& measurement,
                                             poly_variant const& poly,
                                             CorpusCase const& item)
		-> std::expected<BenchMetrics, std::string> {
	if (scope == Scope::ValidatedRoundtrip && measurement.metrics.has_value()) {
		return *measurement.metrics;
	}
	if (measurement.inverse.has_value()) {
		return test::nlft_bench::validate_roundtrip(*measurement.inverse);
	}
	return test::nlft_bench::compute_kernel_metrics(poly, item.degree);
}

[[nodiscard]] auto run_measurements(Scope scope,
                                    SolverRoute route,
                                    poly_variant const& poly,
                                    CorpusCase const& item)
		-> std::expected<std::pair<std::vector<std::uint64_t>, BenchMetrics>,
                     std::string> {
	auto target = std::optional<CanonicalTarget>{};
	auto setup = std::optional<test::nlft_bench::CompletionState>{};
	if (scope != Scope::Solver) {
		auto prepared = test::nlft_bench::prepare_target(poly, item.degree);
		if (!prepared) {
			return std::unexpected(prepared.error());
		}
		target = std::move(*prepared);
	}
	if (scope == Scope::InverseOnly) {
		auto completed = test::nlft_bench::complete_target(*target);
		if (!completed) {
			return std::unexpected(completed.error());
		}
		setup = std::move(*completed);
	}

	for ([[maybe_unused]] auto index = 0; index < warmup_count; ++index) {
		auto warmup = measure_once(scope, route, poly, item, target, setup);
		if (!warmup) {
			return std::unexpected(warmup.error());
		}
	}

	auto samples = std::vector<std::uint64_t>{};
	samples.reserve(sample_count);
	auto last = Measurement{};
	for ([[maybe_unused]] auto index = 0; index < sample_count; ++index) {
		auto measured = measure_once(scope, route, poly, item, target, setup);
		if (!measured) {
			return std::unexpected(measured.error());
		}
		samples.push_back(measured->duration_ns);
		last = std::move(*measured);
	}
	auto metrics = metrics_after_measurement(scope, last, poly, item);
	if (!metrics) {
		return std::unexpected(metrics.error());
	}
	return std::pair{std::move(samples), std::move(*metrics)};
}

[[nodiscard]] auto expected_invalid_stage(Scope scope,
                                          SolverRoute route,
                                          poly_variant const& poly,
                                          CorpusCase const& item)
		-> std::optional<std::string> {
	if (scope == Scope::Solver) {
		auto actual =
				execute_once(scope, route, poly, item, std::nullopt, std::nullopt);
		return actual ? std::nullopt : std::optional<std::string>{"admission"};
	}
	auto target = test::nlft_bench::prepare_target(poly, item.degree);
	if (!target) {
		return "input";
	}
	auto completion = test::nlft_bench::complete_target(*target);
	if (!completion) {
		return "admission";
	}
	auto inverse = test::nlft_bench::inverse_from_completion(*completion);
	if (!inverse) {
		return "inverse";
	}
	if (scope == Scope::ValidatedRoundtrip) {
		auto metrics = test::nlft_bench::validate_roundtrip(*inverse);
		if (!metrics) {
			return "validation";
		}
	}
	return std::nullopt;
}

}  // namespace

int main(int argc, char* argv[]) {
	using namespace test::nlft_bench;

	auto cli = CliArgs{};
	auto app = CLI::App{};
	configure_cli(app, cli);
	try {
		app.parse(argc, argv);
	} catch (CLI::ParseError const& error) {
		return app.exit(error);
	}
	if (cli.git_dirty) {
		fmt::print(stderr, "refusing dirty implementation source\n");
		return 2;
	}
	if (!valid_commit(cli.git_commit) || !valid_hash(cli.provenance_sha256) ||
	    !valid_hash(cli.expected_corpus_sha256)) {
		fmt::print(stderr, "invalid commit or SHA-256 provenance input\n");
		return 2;
	}

	auto corpus_hash = sha256_file(cli.corpus);
	if (!corpus_hash) {
		fmt::print(stderr, "{}\n", corpus_hash.error());
		return 2;
	}
	if (*corpus_hash != cli.expected_corpus_sha256) {
		fmt::print(stderr, "corpus SHA-256 mismatch\n");
		return 2;
	}
	auto corpus = load_corpus(cli.corpus);
	if (!corpus) {
		fmt::print(stderr, "{}\n", corpus.error());
		return 2;
	}
	auto selected_scope = std::optional<Scope>{};
	if (cli.scope.has_value()) {
		selected_scope = parse_scope(*cli.scope);
	}
	auto work = select_work(*corpus,
	                        cli.case_id.has_value()
	                            ? std::optional<std::string_view>{*cli.case_id}
	                            : std::nullopt,
	                        selected_scope);
	if (!work) {
		fmt::print(stderr, "{}\n", work.error());
		return 2;
	}
	if (cli.dry_run) {
		fmt::print("case_id\tscope\tsolver_route\n");
		for (auto const& selection : *work) {
			auto const& item = corpus->cases[selection.case_index];
			fmt::print("{}\n", work_plan_line(item.case_id, selection.scope,
			                                  solver_route(item)));
		}
		return 0;
	}

	std::error_code file_size_error;
	auto const bytes = std::filesystem::file_size(cli.corpus, file_size_error);
	if (file_size_error) {
		fmt::print(stderr, "failed to inspect corpus: {}\n",
		           file_size_error.message());
		return 2;
	}
	auto const has_openmp = openmp_available();
	auto const effective_threads = effective_max_threads();
	auto const environment =
			environment_error(has_openmp, cli.requested_threads, effective_threads,
	                      dynamic_threads_enabled());
	auto const is_capacity_limit =
			environment == "effective OpenMP thread capacity is below the request";
	if (environment.has_value() && !is_capacity_limit) {
		fmt::print(stderr, "{}\n", *environment);
		return 2;
	}
	auto const context = RowContext{
			.run_id = cli.run_id,
			.implementation = {.label = cli.implementation,
	                       .git_commit = cli.git_commit,
	                       .git_dirty = false},
			.corpus = {.path = cli.corpus_record_path,
	               .sha256 = *corpus_hash,
	               .bytes = bytes,
	               .schema_version = corpus->schema_version,
	               .profile = corpus->campaign_profile,
	               .seed = corpus->seed},
			.provenance_sha256 = cli.provenance_sha256,
			.openmp_available = has_openmp,
			.requested_threads = cli.requested_threads,
			.effective_max_threads = effective_threads,
	};

	auto has_error = false;
	for (auto const& selection : *work) {
		auto const& item = corpus->cases[selection.case_index];
		auto const route = solver_route(item);
		auto row =
				make_result_row(context, item, selection.scope, route, now_utc());
		if (is_capacity_limit) {
			finish_unsupported(row);
		} else {
			auto poly = build_case_polynomial(item, "canonical");
			if (!poly) {
				finish_error(row, "input");
				has_error = true;
			} else if (is_expected_invalid(item)) {
				auto const stage =
						expected_invalid_stage(selection.scope, route, *poly, item);
				if (!stage.has_value()) {
					fmt::print(stderr,
					           "{}: expected-invalid endpoint unexpectedly succeeded\n",
					           item.case_id);
					return 1;
				}
				finish_error(row, *stage);
				has_error = has_error || *stage != "admission";
			} else {
				auto measured = run_measurements(selection.scope, route, *poly, item);
				if (!measured) {
					finish_error(row, "execution");
					has_error = true;
				} else {
					finish_success(row, std::move(measured->first),
					               std::move(measured->second));
				}
			}
		}
		auto written = append_jsonl(cli.output, row);
		if (!written) {
			fmt::print(stderr, "{}\n", written.error());
			return 2;
		}
		if (auto encoded = glz::write_json(row); encoded) {
			fmt::print("{}\n", *encoded);
		}
	}
	return has_error ? 1 : 0;
}
