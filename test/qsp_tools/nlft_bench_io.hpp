#pragma once

#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <expected>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "config/config.hpp"

#include <fmt/format.h>
#include <glaze/glaze.hpp>

#include "nlft_bench_models.hpp"

namespace test::nlft_bench {

inline constexpr std::string_view k_schema_version = "0.2.0";

struct Corpus {
	std::string schema_version;
	std::string campaign_profile;
	std::uint64_t seed = 0;
	std::string generation_timestamp_utc;
	std::vector<CorpusCase> cases;
};

struct Implementation {
	std::string label;
	std::string git_commit;
	bool git_dirty = false;
};

struct CorpusEvidence {
	std::string path;
	std::string sha256;
	std::uint64_t bytes = 0;
	std::string schema_version;
	std::string profile;
	std::uint64_t seed = 0;
};

struct ExecutionRoute {
	bool openmp_available = false;
	std::optional<std::uint32_t> requested_threads;
	std::uint32_t effective_max_threads = 1;
	std::optional<std::uint32_t> task_cutoff_coefficients;
	std::optional<std::uint32_t> weiss_pointwise_cutoff;
	std::optional<std::uint32_t> weiss_residual_pair_cutoff;
	std::vector<std::string> phases;
};

struct ResultRow {
	std::string schema_version = std::string{k_schema_version};
	std::string run_id;
	Implementation implementation;
	CorpusEvidence corpus;
	std::string case_id;
	std::string family;
	std::string source_basis;
	int degree = 0;
	std::string scope;
	std::string mode = "canonical";
	std::string status = "ok";
	std::optional<std::string> error_stage;
	std::optional<std::uint64_t> duration_ns;
	std::optional<std::uint64_t> median_ns;
	std::optional<std::uint64_t> mad_ns;
	std::uint32_t warmup_count = 1;
	std::uint32_t sample_count = 5;
	std::vector<std::uint64_t> duration_samples_ns;
	ExecutionRoute execution_route;
	std::optional<BenchMetrics> metrics;
	std::string provenance_sha256;
	std::string build_stamp_sha256;
	std::string timestamp_utc;
};

inline auto now_utc() -> std::string {
	auto const now = std::chrono::system_clock::now();
	auto const t = std::chrono::system_clock::to_time_t(now);
	std::tm tm{};
#ifdef _WIN32
	gmtime_s(&tm, &t);
#else
	gmtime_r(&t, &tm);
#endif
	char out[32]{};
	std::strftime(out, sizeof(out), "%Y-%m-%dT%H:%M:%SZ", &tm);
	return out;
}

inline auto compiler_string() -> std::string {
#if defined(__clang__)
	return fmt::format("clang-{}.{}.{}", __clang_major__, __clang_minor__,
	                   __clang_patchlevel__);
#elif defined(__GNUC__)
	return fmt::format("gcc-{}.{}.{}", __GNUC__, __GNUC_MINOR__,
	                   __GNUC_PATCHLEVEL__);
#elif defined(_MSC_VER)
	return fmt::format("msvc-{}", _MSC_VER);
#else
	return "unknown";
#endif
}

inline auto tool_versions() -> std::map<std::string, std::string> {
	return {
			{"compiler", compiler_string()},
			{"cpp_standard", std::to_string(__cplusplus)},
			{"quest_qsvt", std::string{quest_qsvt::cmake::project_version}},
			{"eigen", fmt::format("{}.{}.{}", EIGEN_WORLD_VERSION,
	                          EIGEN_MAJOR_VERSION, EIGEN_MINOR_VERSION)},
	};
}

inline auto load_corpus(std::filesystem::path const& path)
		-> std::expected<Corpus, std::string> {
	if (!std::filesystem::exists(path)) {
		return std::unexpected(
				fmt::format("corpus file not found: {}", path.string()));
	}
	Corpus corpus;
	auto err = glz::read_file_json(corpus, path.string(), std::string{});
	if (err) {
		return std::unexpected(glz::format_error(err));
	}
	return corpus;
}

inline auto find_case(Corpus const& corpus, std::string_view case_id)
		-> std::expected<CorpusCase const*, std::string> {
	for (auto const& item : corpus.cases) {
		if (item.case_id == case_id) {
			return &item;
		}
	}
	return std::unexpected(fmt::format("case_id not found: {}", case_id));
}

inline auto encode_result_row(ResultRow const& row)
		-> std::expected<std::string, std::string> {
	auto encoded = glz::write<glz::opts{.skip_null_members = false}>(row);
	if (!encoded) {
		return std::unexpected("failed to serialize result row");
	}
	return std::move(*encoded);
}

inline auto append_jsonl(std::filesystem::path const& path,
                         ResultRow const& row)
		-> std::expected<void, std::string> {
	auto encoded = encode_result_row(row);
	if (!encoded) {
		return std::unexpected("failed to serialize result row");
	}

	std::error_code ec;
	auto const parent = path.parent_path();
	if (!parent.empty()) {
		std::filesystem::create_directories(parent, ec);
		if (ec) {
			return std::unexpected(
					fmt::format("failed to create output directories '{}': {}",
			                parent.string(), ec.message()));
		}
	}

	std::ofstream out(path, std::ios::out | std::ios::app);
	if (!out.is_open()) {
		return std::unexpected(fmt::format("failed to open output '{}': {}",
		                                   path.string(), std::strerror(errno)));
	}
	out << *encoded << '\n';
	if (!out.good()) {
		return std::unexpected(
				fmt::format("failed to write output '{}': write error", path.string()));
	}
	return {};
}

}  // namespace test::nlft_bench

namespace glz {

template <>
struct meta<test::nlft_bench::CorpusCase> {
	using T = test::nlft_bench::CorpusCase;
	static constexpr auto value = object("case_id",
	                                     &T::case_id,
	                                     "family",
	                                     &T::family,
	                                     "source_basis",
	                                     &T::source_basis,
	                                     "source_parameters",
	                                     &T::source_parameters,
	                                     "source_minimum_order",
	                                     &T::source_minimum_order,
	                                     "source_coefficients_real",
	                                     &T::source_coefficients_real,
	                                     "source_coefficients_imag",
	                                     &T::source_coefficients_imag,
	                                     "canonical_coefficients_real",
	                                     &T::canonical_coefficients_real,
	                                     "canonical_coefficients_imag",
	                                     &T::canonical_coefficients_imag,
	                                     "canonical_minimum_order",
	                                     &T::canonical_minimum_order,
	                                     "degree",
	                                     &T::degree,
	                                     "eta_target",
	                                     &T::eta_target,
	                                     "sup_norm_estimate",
	                                     &T::sup_norm_estimate,
	                                     "tags",
	                                     &T::tags);
};

template <>
struct meta<test::nlft_bench::Corpus> {
	using T = test::nlft_bench::Corpus;
	static constexpr auto value = object("schema_version",
	                                     &T::schema_version,
	                                     "campaign_profile",
	                                     &T::campaign_profile,
	                                     "seed",
	                                     &T::seed,
	                                     "generation_timestamp_utc",
	                                     &T::generation_timestamp_utc,
	                                     "cases",
	                                     &T::cases);
};

template <>
struct meta<test::nlft_bench::Implementation> {
	using T = test::nlft_bench::Implementation;
	static constexpr auto value = object("label",
	                                     &T::label,
	                                     "git_commit",
	                                     &T::git_commit,
	                                     "git_dirty",
	                                     &T::git_dirty);
};

template <>
struct meta<test::nlft_bench::CorpusEvidence> {
	using T = test::nlft_bench::CorpusEvidence;
	static constexpr auto value = object("path",
	                                     &T::path,
	                                     "sha256",
	                                     &T::sha256,
	                                     "bytes",
	                                     &T::bytes,
	                                     "schema_version",
	                                     &T::schema_version,
	                                     "profile",
	                                     &T::profile,
	                                     "seed",
	                                     &T::seed);
};

template <>
struct meta<test::nlft_bench::ExecutionRoute> {
	using T = test::nlft_bench::ExecutionRoute;
	static constexpr auto value = object("openmp_available",
	                                     &T::openmp_available,
	                                     "requested_threads",
	                                     &T::requested_threads,
	                                     "effective_max_threads",
	                                     &T::effective_max_threads,
	                                     "task_cutoff_coefficients",
	                                     &T::task_cutoff_coefficients,
	                                     "weiss_pointwise_cutoff",
	                                     &T::weiss_pointwise_cutoff,
	                                     "weiss_residual_pair_cutoff",
	                                     &T::weiss_residual_pair_cutoff,
	                                     "phases",
	                                     &T::phases);
};

template <>
struct meta<test::nlft_bench::BenchMetrics> {
	using T = test::nlft_bench::BenchMetrics;
	static constexpr auto value = object("completion_error_l2",
	                                     &T::completion_error_l2,
	                                     "inlft_error_l2",
	                                     &T::inlft_error_l2,
	                                     "inlft_error_linf",
	                                     &T::inlft_error_linf,
	                                     "gamma_count",
	                                     &T::gamma_count,
	                                     "solver_response_linf",
	                                     &T::solver_response_linf);
};

template <>
struct meta<test::nlft_bench::ResultRow> {
	using T = test::nlft_bench::ResultRow;
	static constexpr auto value = object("schema_version",
	                                     &T::schema_version,
	                                     "run_id",
	                                     &T::run_id,
	                                     "implementation",
	                                     &T::implementation,
	                                     "corpus",
	                                     &T::corpus,
	                                     "case_id",
	                                     &T::case_id,
	                                     "family",
	                                     &T::family,
	                                     "source_basis",
	                                     &T::source_basis,
	                                     "degree",
	                                     &T::degree,
	                                     "scope",
	                                     &T::scope,
	                                     "mode",
	                                     &T::mode,
	                                     "status",
	                                     &T::status,
	                                     "error_stage",
	                                     &T::error_stage,
	                                     "duration_ns",
	                                     &T::duration_ns,
	                                     "median_ns",
	                                     &T::median_ns,
	                                     "mad_ns",
	                                     &T::mad_ns,
	                                     "warmup_count",
	                                     &T::warmup_count,
	                                     "sample_count",
	                                     &T::sample_count,
	                                     "duration_samples_ns",
	                                     &T::duration_samples_ns,
	                                     "execution_route",
	                                     &T::execution_route,
	                                     "metrics",
	                                     &T::metrics,
	                                     "provenance_sha256",
	                                     &T::provenance_sha256,
	                                     "build_stamp_sha256",
	                                     &T::build_stamp_sha256,
	                                     "timestamp_utc",
	                                     &T::timestamp_utc);
};

}  // namespace glz
