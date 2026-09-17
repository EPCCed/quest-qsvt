#pragma once

#include <algorithm>
#include <bit>
#include <cmath>
#include <complex>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <fmt/format.h>

namespace test::nlft_bench {

inline constexpr std::string_view k_schema_version = "0.4.0";
using scalar_type = std::complex<double>;

enum class Scope : std::uint8_t {
	InverseOnly,
	ForwardOnly,
	CompletionInverse,
	ValidatedRoundtrip,
	FullPipeline,
};

enum class SolverRoute : std::uint8_t { Phases, Controls };

struct CorpusCase {
	std::string case_id;
	std::string family;
	std::string source_basis;
	std::vector<double> source_parameters;
	int source_minimum_order = 0;
	std::vector<double> source_coefficients_real;
	std::vector<double> source_coefficients_imag;
	std::vector<double> canonical_coefficients_real;
	std::vector<double> canonical_coefficients_imag;
	int canonical_minimum_order = 0;
	int degree = 0;
	double eta_target = 0.5;
	double sup_norm_estimate = 0.0;
	std::vector<std::string> tags;
};

struct Corpus {
	std::string schema_version;
	std::string campaign_profile;
	std::uint64_t seed = 0;
	std::string generation_timestamp_utc;
	std::vector<CorpusCase> cases;
};

// Authority changes how a finite comparison may be interpreted, not whether
// the measured comparison is retained.
enum class ForwardReferenceRole : std::uint8_t {
	MathematicalOracle,
	RegressionReference,
};

[[nodiscard]] inline constexpr auto forward_reference_role_name(
		ForwardReferenceRole role) noexcept -> std::string_view {
	switch (role) {
		case ForwardReferenceRole::MathematicalOracle:
			return "mathematical_oracle";
		case ForwardReferenceRole::RegressionReference:
			return "regression_reference";
	}
	return {};
}

template <std::ranges::input_range Range>
	requires requires(std::ranges::range_reference_t<Range> coefficient) {
		{ coefficient.real() } -> std::convertible_to<double>;
		{ coefficient.imag() } -> std::convertible_to<double>;
	}
[[nodiscard]] inline auto finite_complex_coefficients(
		Range&& coefficients) noexcept -> bool {
	return std::ranges::all_of(
			std::forward<Range>(coefficients), [](auto const& coefficient) {
				return std::isfinite(static_cast<double>(coefficient.real())) &&
				       std::isfinite(static_cast<double>(coefficient.imag()));
			});
}

struct BenchMetrics {
	std::optional<double> completion_error_l2;
	std::optional<double> inlft_error_l2;
	std::optional<double> inlft_error_linf;
	std::optional<double> forward_error_linf;
	std::optional<ForwardReferenceRole> forward_reference_role;
	std::size_t gamma_count = 0;
	std::optional<double> solver_response_linf;
};

inline constexpr auto common_weiss_max_iterations = std::size_t{10};
inline constexpr auto common_weiss_max_grid_size = std::size_t{1} << 20U;
inline constexpr auto common_weiss_max_workspace_bytes = std::size_t{1} << 30U;
inline constexpr auto common_weiss_max_work = std::size_t{1} << 33U;

[[nodiscard]] inline constexpr auto recommended_tolerance(int degree) noexcept
		-> double {
	return degree <= 10000 ? 1e-12 : 1e-10;
}

inline auto common_weiss_policy_id(double tolerance) -> std::string {
	return fmt::format(
			"weiss-v1-independent-stage-caps-tolerance-binary64-{:016x}-"
			"max-iterations-10-grid-"
			"1048576-workspace-1073741824-work-8589934592",
			std::bit_cast<std::uint64_t>(tolerance));
}

struct CompletionResourceEvidence {
	std::string policy_id;
	std::optional<bool> admitted;
	// Successful Weiss factorization-report work only; norm admission receives
	// the same independent cap.
	std::optional<std::uint64_t> logical_work;
	std::uint64_t work_limit = common_weiss_max_work;
	std::uint64_t workspace_limit_bytes = common_weiss_max_workspace_bytes;
	friend auto operator==(CompletionResourceEvidence const&,
	                       CompletionResourceEvidence const&) -> bool = default;
};

struct StageError {
	std::string stage;
	std::string code;
	bool is_admission = false;
	std::optional<CompletionResourceEvidence> resource_policy;
	friend auto operator==(StageError const&, StageError const&)
			-> bool = default;
};

inline auto stage_error(
		std::string stage,
		std::string code,
		bool is_admission = false,
		std::optional<CompletionResourceEvidence> resource_policy = std::nullopt)
		-> StageError {
	return StageError{.stage = std::move(stage),
	                  .code = std::move(code),
	                  .is_admission = is_admission,
	                  .resource_policy = std::move(resource_policy)};
}

struct SampleStatistics {
	std::uint64_t median_ns = 0;
	std::uint64_t mad_ns = 0;
};

struct WorkItem {
	std::size_t case_index = 0;
	Scope scope = Scope::InverseOnly;
};

struct BuildCutoffs {
	std::uint32_t nlft_coefficients = 0;
	std::uint32_t weiss_pointwise = 0;
	std::uint32_t weiss_residual_pairs = 0;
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
	std::optional<std::string> hpx_version;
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
	std::optional<ForwardReferenceRole> forward_reference_role;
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

}  // namespace test::nlft_bench
