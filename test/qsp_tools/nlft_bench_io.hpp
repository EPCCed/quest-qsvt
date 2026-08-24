#pragma once

#include <algorithm>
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

inline constexpr std::string_view k_schema_version = "0.4.0";

struct Corpus {
	std::string schema_version;
	std::string campaign_profile;
	std::uint64_t seed = 0;
	std::string generation_timestamp_utc;
	std::vector<CorpusCase> cases;
};

struct CorpusEvidence {
	std::string path;
	std::string sha256;
	std::uint64_t bytes = 0;
	std::string schema_version;
	std::string profile;
	std::uint64_t seed = 0;
};

struct ExecutorEvidence {
	std::string kind = "sequenced";
	std::optional<std::uint32_t> requested_workers;
	std::uint32_t effective_workers = 1;
	std::optional<std::string> scheduler;
	std::optional<std::string> pool;
};

struct TaskPolicyEvidence {
	std::optional<std::uint64_t> coefficient_cutoff;
	std::optional<std::uint64_t> weiss_pointwise_cutoff;
	std::optional<std::uint64_t> weiss_residual_pair_cutoff;
	std::optional<std::uint64_t> workspace_limit_bytes;
	std::optional<std::uint64_t> submitted_tasks;
};

struct ResourcePolicyEvidence {
	std::optional<std::string> policy_id;
	std::optional<bool> admitted;
	std::optional<std::uint64_t> logical_work;
	std::optional<std::uint64_t> work_limit;
	std::optional<std::uint64_t> workspace_limit_bytes;
};

struct CorrectnessEvidence {
	std::optional<double> completion_error_l2;
	std::optional<double> inlft_error_l2;
	std::optional<double> inlft_error_linf;
	std::optional<double> forward_error_linf;
	std::optional<std::uint64_t> gamma_count;
	std::optional<double> solver_response_linf;
};

struct ResultRow {
	std::string schema_version = std::string{k_schema_version};
	std::string record_kind = "timing";
	std::string implementation_id;
	std::string build_id;
	std::string run_id;
	CorpusEvidence corpus;
	std::string case_id;
	std::string family;
	std::string source_basis;
	int degree = 0;
	std::string scope;
	std::string scope_contract_id;
	std::optional<std::string> timed_input_sha256;
	std::string mode = "canonical";
	std::string status = "ok";
	std::optional<std::string> error_stage;
	std::optional<std::string> error_code;
	std::optional<std::uint64_t> duration_ns;
	std::optional<std::uint64_t> median_ns;
	std::optional<std::uint64_t> mad_ns;
	std::uint32_t warmup_count = 1;
	std::uint32_t sample_count = 5;
	std::vector<std::uint64_t> duration_samples_ns;
	ExecutorEvidence executor;
	TaskPolicyEvidence task_policy;
	ResourcePolicyEvidence resource_policy;
	CorrectnessEvidence correctness;
	std::vector<std::string> unavailable_evidence;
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
	auto const found =
			std::ranges::find(corpus.cases, case_id, &CorpusCase::case_id);
	if (found == corpus.cases.end()) {
		return std::unexpected(fmt::format("case_id not found: {}", case_id));
	}
	return &*found;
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
struct meta<test::nlft_bench::ExecutorEvidence> {
	using T = test::nlft_bench::ExecutorEvidence;
	static constexpr auto value = object("kind",
	                                     &T::kind,
	                                     "requested_workers",
	                                     &T::requested_workers,
	                                     "effective_workers",
	                                     &T::effective_workers,
	                                     "scheduler",
	                                     &T::scheduler,
	                                     "pool",
	                                     &T::pool);
};

template <>
struct meta<test::nlft_bench::TaskPolicyEvidence> {
	using T = test::nlft_bench::TaskPolicyEvidence;
	static constexpr auto value = object("coefficient_cutoff",
	                                     &T::coefficient_cutoff,
	                                     "weiss_pointwise_cutoff",
	                                     &T::weiss_pointwise_cutoff,
	                                     "weiss_residual_pair_cutoff",
	                                     &T::weiss_residual_pair_cutoff,
	                                     "workspace_limit_bytes",
	                                     &T::workspace_limit_bytes,
	                                     "submitted_tasks",
	                                     &T::submitted_tasks);
};

template <>
struct meta<test::nlft_bench::ResourcePolicyEvidence> {
	using T = test::nlft_bench::ResourcePolicyEvidence;
	static constexpr auto value = object("policy_id",
	                                     &T::policy_id,
	                                     "admitted",
	                                     &T::admitted,
	                                     "logical_work",
	                                     &T::logical_work,
	                                     "work_limit",
	                                     &T::work_limit,
	                                     "workspace_limit_bytes",
	                                     &T::workspace_limit_bytes);
};

template <>
struct meta<test::nlft_bench::CorrectnessEvidence> {
	using T = test::nlft_bench::CorrectnessEvidence;
	static constexpr auto value = object("completion_error_l2",
	                                     &T::completion_error_l2,
	                                     "inlft_error_l2",
	                                     &T::inlft_error_l2,
	                                     "inlft_error_linf",
	                                     &T::inlft_error_linf,
	                                     "forward_error_linf",
	                                     &T::forward_error_linf,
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
	                                     "record_kind",
	                                     &T::record_kind,
	                                     "implementation_id",
	                                     &T::implementation_id,
	                                     "build_id",
	                                     &T::build_id,
	                                     "run_id",
	                                     &T::run_id,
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
	                                     "scope_contract_id",
	                                     &T::scope_contract_id,
	                                     "timed_input_sha256",
	                                     &T::timed_input_sha256,
	                                     "mode",
	                                     &T::mode,
	                                     "status",
	                                     &T::status,
	                                     "error_stage",
	                                     &T::error_stage,
	                                     "error_code",
	                                     &T::error_code,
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
	                                     "executor",
	                                     &T::executor,
	                                     "task_policy",
	                                     &T::task_policy,
	                                     "resource_policy",
	                                     &T::resource_policy,
	                                     "correctness",
	                                     &T::correctness,
	                                     "unavailable_evidence",
	                                     &T::unavailable_evidence,
	                                     "provenance_sha256",
	                                     &T::provenance_sha256,
	                                     "build_stamp_sha256",
	                                     &T::build_stamp_sha256,
	                                     "timestamp_utc",
	                                     &T::timestamp_utc);
};

}  // namespace glz
