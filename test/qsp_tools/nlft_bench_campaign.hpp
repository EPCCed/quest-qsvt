#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <fmt/format.h>

#include "config/config.hpp"

#include "nlft.hpp"
#include "nlft_bench_hash.hpp"
#include "nlft_bench_io.hpp"
#include "nlft_bench_models.hpp"
#include "weiss.hpp"

namespace test::nlft_bench {

struct RowContext {
	std::string run_id;
	std::string implementation_id;
	std::string build_id;
	CorpusEvidence corpus;
	std::string provenance_sha256;
	std::string build_stamp_sha256;
	ExecutorEvidence executor;
	std::optional<BuildCutoffs> cutoffs;
	ResourcePolicyEvidence resource_policy;
	std::uint32_t warmup_count = 1;
	std::uint32_t sample_count = 5;
};

#ifndef QUEST_QSVT_BENCH_BUILD_IDENTITY_SHA256
#define QUEST_QSVT_BENCH_BUILD_IDENTITY_SHA256 \
	"0000000000000000000000000000000000000000000000000000000000000000"
#endif

#ifndef QUEST_QSVT_BENCH_INSTRUMENTATION_KIND
#define QUEST_QSVT_BENCH_INSTRUMENTATION_KIND "none"
#endif

#ifndef QUEST_QSVT_BENCH_INSTRUMENTATION_IDENTITY_SHA256
#define QUEST_QSVT_BENCH_INSTRUMENTATION_IDENTITY_SHA256 \
	"e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"
#endif

#ifndef QUEST_QSVT_BENCH_FFT_BACKEND
#define QUEST_QSVT_BENCH_FFT_BACKEND "unknown"
#endif

#ifndef QUEST_QSVT_BENCH_HPX_VERSION
#define QUEST_QSVT_BENCH_HPX_VERSION ""
#endif

#ifndef QUEST_QSVT_BENCH_ALLOCATOR_IDENTITY_SHA256
#define QUEST_QSVT_BENCH_ALLOCATOR_IDENTITY_SHA256 \
	"86b451d5c2a3d791713792da3960e528a565007597d61e2fedc964bebcd7dd75"
#endif

struct BuildDescription {
	std::string schema_version;
	std::string build_identity_sha256;
	std::string api_generation;
	std::string project_version;
	std::string fft_backend;
	std::string instrumentation_kind;
	std::string instrumentation_identity_sha256;
	std::string allocator_identity_sha256;
	std::optional<std::string> hpx_version;
	std::optional<BuildCutoffs> cutoffs;
	std::uint64_t cplusplus = 0;
};

[[nodiscard]] inline auto current_build_description() -> BuildDescription {
#if defined(QUEST_QSVT_BENCH_API_0_3)
	constexpr auto api_generation = "0.3";
#else
	constexpr auto api_generation = "0.4";
#endif
	return BuildDescription{
			.schema_version = std::string{k_schema_version},
			.build_identity_sha256 = QUEST_QSVT_BENCH_BUILD_IDENTITY_SHA256,
			.api_generation = api_generation,
			.project_version = std::string{quest_qsvt::cmake::project_version},
			.fft_backend = QUEST_QSVT_BENCH_FFT_BACKEND,
			.instrumentation_kind = QUEST_QSVT_BENCH_INSTRUMENTATION_KIND,
			.instrumentation_identity_sha256 =
					QUEST_QSVT_BENCH_INSTRUMENTATION_IDENTITY_SHA256,
			.allocator_identity_sha256 = QUEST_QSVT_BENCH_ALLOCATOR_IDENTITY_SHA256,
			.hpx_version =
#if defined(QUEST_QSVT_BENCH_API_0_3)
					std::nullopt,
#else
					std::string{QUEST_QSVT_BENCH_HPX_VERSION},
#endif
			.cutoffs =
#if defined(QUEST_QSVT_BENCH_API_0_3)
					std::nullopt,
#else
					BuildCutoffs{
							// nlft-work-v1 binds its logical-work thresholds to the
							// 2,048-coefficient reference problem.
							.nlft_coefficients = std::uint32_t{2'048},
							.weiss_pointwise = static_cast<std::uint32_t>(
									qsp_tools::weiss::details::pointwise_task_cutoff),
							.weiss_residual_pairs = static_cast<std::uint32_t>(
									qsp_tools::weiss::details::residual_pair_task_cutoff)},
#endif
			.cplusplus = __cplusplus,
	};
}

[[nodiscard]] constexpr auto all_scopes() noexcept -> std::array<Scope, 5> {
	return {Scope::InverseOnly, Scope::ForwardOnly, Scope::CompletionInverse,
	        Scope::ValidatedRoundtrip, Scope::FullPipeline};
}

[[nodiscard]] constexpr auto scope_name(Scope scope) noexcept
		-> std::string_view {
	switch (scope) {
		case Scope::InverseOnly:
			return "inverse_only";
		case Scope::ForwardOnly:
			return "forward_only";
		case Scope::CompletionInverse:
			return "completion_inverse";
		case Scope::ValidatedRoundtrip:
			return "validated_roundtrip";
		case Scope::FullPipeline:
			return "full_pipeline_numerical";
	}
	return {};
}

[[nodiscard]] constexpr auto parse_scope(std::string_view name) noexcept
		-> std::optional<Scope> {
	for (auto const scope : all_scopes()) {
		if (scope_name(scope) == name) {
			return scope;
		}
	}
	return std::nullopt;
}

template <typename Range>
[[nodiscard]] auto sample_statistics(Range const& samples) -> SampleStatistics {
	auto sorted = std::vector<std::uint64_t>{samples.begin(), samples.end()};
	if (sorted.empty()) {
		return {};
	}
	std::ranges::sort(sorted);
	auto const median = sorted[sorted.size() / 2];
	auto deviations = std::vector<std::uint64_t>{};
	deviations.reserve(sorted.size());
	std::ranges::transform(
			sorted, std::back_inserter(deviations), [median](std::uint64_t value) {
				return value >= median ? value - median : median - value;
			});
	std::ranges::sort(deviations);
	return {.median_ns = median, .mad_ns = deviations[deviations.size() / 2]};
}

[[nodiscard]] inline auto solver_route(CorpusCase const& item) noexcept
		-> SolverRoute {
	if (item.canonical_coefficients_real.size() !=
	    item.canonical_coefficients_imag.size()) {
		return SolverRoute::Controls;
	}

	auto parity = std::optional<int>{};
	for (auto index = std::size_t{0};
	     index < item.canonical_coefficients_real.size(); ++index) {
		if (item.canonical_coefficients_imag[index] != 0.0) {
			return SolverRoute::Controls;
		}
		if (item.canonical_coefficients_real[index] == 0.0) {
			continue;
		}
		auto const exponent =
				static_cast<std::int64_t>(item.canonical_minimum_order) +
				static_cast<std::int64_t>(index);
		auto const coefficient_parity = static_cast<int>((exponent % 2 + 2) % 2);
		if (parity.has_value() && *parity != coefficient_parity) {
			return SolverRoute::Controls;
		}
		parity = coefficient_parity;
	}
	return parity.has_value() ? SolverRoute::Phases : SolverRoute::Controls;
}

[[nodiscard]] inline auto build_solver_polynomial(CorpusCase const& item,
                                                  SolverRoute route)
		-> std::expected<poly_variant, std::string> {
	auto canonical = build_case_polynomial(item, "canonical");
	if (!canonical || route == SolverRoute::Phases) {
		return canonical;
	}
	auto analytic = to_laurent(*canonical);
	if (!analytic) {
		return std::unexpected(analytic.error());
	}
	return poly_variant{std::move(*analytic)};
}

[[nodiscard]] inline auto setup_stages(Scope scope)
		-> std::vector<std::string> {
	switch (scope) {
		case Scope::InverseOnly:
			return {"parse_canonicalize", "prepare_common_scattering_pair"};
		case Scope::ForwardOnly:
			return {"prepare_common_dyadic_gamma"};
		case Scope::CompletionInverse:
		case Scope::ValidatedRoundtrip:
			return {"parse_canonicalize"};
		case Scope::FullPipeline:
			return {"parse_target"};
	}
	return {};
}

[[nodiscard]] inline auto timed_stages(Scope scope)
		-> std::vector<std::string> {
	switch (scope) {
		case Scope::InverseOnly:
			return {"inverse_nlft"};
		case Scope::ForwardOnly:
			return {"forward_nlft"};
		case Scope::CompletionInverse:
			return {"weiss_completion", "inverse_nlft"};
		case Scope::ValidatedRoundtrip:
			return {"weiss_completion", "inverse_nlft", "forward_nlft"};
		case Scope::FullPipeline:
			return {"numerical_qsp_graph"};
	}
	return {};
}

[[nodiscard]] inline auto post_validation_stages(Scope scope)
		-> std::vector<std::string> {
	switch (scope) {
		case Scope::InverseOnly:
			return {"forward_nlft", "check_residual"};
		case Scope::ForwardOnly:
			return {"compare_scattering_data"};
		case Scope::CompletionInverse:
			return {"validate_completion_certificate", "forward_nlft",
			        "check_residual"};
		case Scope::ValidatedRoundtrip:
			return {"validate_completion_certificate", "check_residual"};
		case Scope::FullPipeline:
			return {"sampled_phase_or_control_action"};
	}
	return {};
}

inline auto refresh_unavailable_evidence(ResultRow& row) -> void {
	auto missing = std::vector<std::string>{};
	if (!row.timed_input_sha256) {
		missing.emplace_back("timed_input_sha256");
	}
	if (!row.executor.requested_workers) {
		missing.emplace_back("executor.requested_workers");
	}
	if (!row.executor.hpx_version) {
		missing.emplace_back("executor.hpx_version");
	}
	if (!row.executor.scheduler) {
		missing.emplace_back("executor.scheduler");
	}
	if (!row.executor.pool) {
		missing.emplace_back("executor.pool");
	}
	auto add_missing = [&missing](std::string_view group, auto const& fields) {
		for (auto const& [name, value] : fields) {
			if (!value) {
				missing.push_back(fmt::format("{}.{}", group, name));
			}
		}
	};
	add_missing(
			"task_policy",
			std::array{
					std::pair{"coefficient_cutoff", row.task_policy.coefficient_cutoff},
					std::pair{"weiss_pointwise_cutoff",
					          row.task_policy.weiss_pointwise_cutoff},
					std::pair{"weiss_residual_pair_cutoff",
					          row.task_policy.weiss_residual_pair_cutoff},
					std::pair{"workspace_limit_bytes",
					          row.task_policy.workspace_limit_bytes},
					std::pair{"submitted_tasks", row.task_policy.submitted_tasks}});
	if (!row.resource_policy.policy_id) {
		missing.emplace_back("resource_policy.policy_id");
	}
	if (!row.resource_policy.admitted) {
		missing.emplace_back("resource_policy.admitted");
	}
	add_missing(
			"resource_policy",
			std::array{std::pair{"logical_work", row.resource_policy.logical_work},
			           std::pair{"work_limit", row.resource_policy.work_limit},
			           std::pair{"workspace_limit_bytes",
			                     row.resource_policy.workspace_limit_bytes}});
	add_missing(
			"correctness",
			std::array{
					std::pair{"completion_error_l2", row.correctness.completion_error_l2},
					std::pair{"inlft_error_l2", row.correctness.inlft_error_l2},
					std::pair{"inlft_error_linf", row.correctness.inlft_error_linf},
					std::pair{"forward_error_linf", row.correctness.forward_error_linf},
					std::pair{"solver_response_linf",
					          row.correctness.solver_response_linf}});
	if (!row.correctness.forward_reference_role) {
		missing.emplace_back("correctness.forward_reference_role");
	}
	if (!row.correctness.gamma_count) {
		missing.emplace_back("correctness.gamma_count");
	}
	std::ranges::sort(missing);
	row.unavailable_evidence = std::move(missing);
}

[[nodiscard]] inline auto make_result_row(
		RowContext const& context,
		CorpusCase const& item,
		Scope scope,
		std::optional<std::string> timed_input_sha256,
		std::string timestamp) -> ResultRow {
	auto row = ResultRow{
			.schema_version = std::string{k_schema_version},
			.record_kind = "timing",
			.implementation_id = context.implementation_id,
			.build_id = context.build_id,
			.run_id = context.run_id,
			.corpus = context.corpus,
			.case_id = item.case_id,
			.family = item.family,
			.source_basis = item.source_basis,
			.degree = item.degree,
			.scope = std::string{scope_name(scope)},
			.scope_contract_id = std::string{scope_name(scope)},
			.timed_input_sha256 = std::move(timed_input_sha256),
			.mode = "canonical",
			.status = "ok",
			.error_stage = std::nullopt,
			.error_code = std::nullopt,
			.duration_ns = std::nullopt,
			.median_ns = std::nullopt,
			.mad_ns = std::nullopt,
			.warmup_count = context.warmup_count,
			.sample_count = context.sample_count,
			.duration_samples_ns = {},
			.executor = context.executor,
			.task_policy =
					{.coefficient_cutoff = context.cutoffs.transform(
							 [](auto const& value) { return value.nlft_coefficients; }),
					 .weiss_pointwise_cutoff = context.cutoffs.transform(
							 [](auto const& value) { return value.weiss_pointwise; }),
					 .weiss_residual_pair_cutoff = context.cutoffs.transform(
							 [](auto const& value) { return value.weiss_residual_pairs; }),
					 .workspace_limit_bytes = std::nullopt,
					 .submitted_tasks = std::nullopt},
			.resource_policy = context.resource_policy,
			.correctness = {},
			.unavailable_evidence = {},
			.provenance_sha256 = context.provenance_sha256,
			.build_stamp_sha256 = context.build_stamp_sha256,
			.timestamp_utc = std::move(timestamp),
	};
	refresh_unavailable_evidence(row);
	return row;
}

inline auto finish_success(ResultRow& row,
                           std::vector<std::uint64_t> samples,
                           BenchMetrics metrics) -> void {
	auto const stats = sample_statistics(samples);
	row.status = "ok";
	row.error_stage = std::nullopt;
	row.error_code = std::nullopt;
	row.duration_ns = stats.median_ns;
	row.median_ns = stats.median_ns;
	row.mad_ns = stats.mad_ns;
	row.duration_samples_ns = std::move(samples);
	row.correctness = {
			.completion_error_l2 = metrics.completion_error_l2,
			.inlft_error_l2 = metrics.inlft_error_l2,
			.inlft_error_linf = metrics.inlft_error_linf,
			.forward_error_linf = metrics.forward_error_linf,
			.forward_reference_role = metrics.forward_reference_role,
			.gamma_count = static_cast<std::uint64_t>(metrics.gamma_count),
			.solver_response_linf = metrics.solver_response_linf,
	};
	refresh_unavailable_evidence(row);
}

inline auto finish_error(ResultRow& row, std::string stage, std::string code)
		-> void {
	row.status = "error";
	row.error_stage = std::move(stage);
	row.error_code = std::move(code);
	row.duration_ns = std::nullopt;
	row.median_ns = std::nullopt;
	row.mad_ns = std::nullopt;
	row.duration_samples_ns.clear();
	row.correctness = {};
	refresh_unavailable_evidence(row);
}

inline auto finish_error(ResultRow& row, StageError const& error) -> void {
	finish_error(row, error.stage, error.code);
}

[[nodiscard]] inline auto finish_expected_invalid(ResultRow& row,
                                                  StageError const& error)
		-> bool {
	finish_error(row, error);
	return !error.is_admission;
}

inline auto finish_unsupported(ResultRow& row) -> void {
	finish_error(row, "environment", "UnsupportedEnvironment");
	row.status = "unsupported";
}

[[nodiscard]] inline auto work_plan_line(std::string_view case_id,
                                         Scope scope,
                                         SolverRoute route) -> std::string {
	return fmt::format("{}\t{}\t{}", case_id, scope_name(scope),
	                   route == SolverRoute::Phases ? "phases" : "controls");
}

[[nodiscard]] inline auto environment_error(
		bool openmp_available,
		std::optional<std::uint32_t> requested_threads,
		std::uint32_t effective_max_threads,
		bool dynamic_threads_enabled) -> std::optional<std::string> {
	if (!openmp_available && requested_threads.has_value()) {
		return "serial configurations must not request OpenMP threads";
	}
	if (!openmp_available) {
		return std::nullopt;
	}
	if (!requested_threads.has_value()) {
		return "OpenMP configurations require --requested-threads";
	}
	if (dynamic_threads_enabled) {
		return "OMP_DYNAMIC must be FALSE";
	}
	if (effective_max_threads < *requested_threads) {
		return "effective OpenMP thread capacity is below the request";
	}
	if (effective_max_threads != *requested_threads) {
		return "effective OpenMP thread capacity differs from the request";
	}
	return std::nullopt;
}

[[nodiscard]] inline auto has_analytic_noncontractivity_evidence(
		CorpusCase const& item) noexcept -> bool {
	return item.sup_norm_estimate > 1.0;
}

[[nodiscard]] inline auto expects_admission_error(CorpusCase const& item,
                                                  Scope scope,
                                                  SolverRoute route) noexcept
		-> bool {
	return has_analytic_noncontractivity_evidence(item) &&
	       (scope == Scope::InverseOnly || scope == Scope::CompletionInverse ||
	        scope == Scope::ValidatedRoundtrip ||
	        (scope == Scope::FullPipeline && route == SolverRoute::Controls));
}

[[nodiscard]] inline auto select_work(Corpus const& corpus,
                                      std::optional<std::string_view> case_id,
                                      std::optional<Scope> selected_scope)
		-> std::expected<std::vector<WorkItem>, std::string> {
	auto selected_case = std::optional<std::size_t>{};
	if (case_id.has_value()) {
		for (auto index = std::size_t{0}; index < corpus.cases.size(); ++index) {
			if (corpus.cases[index].case_id == *case_id) {
				selected_case = index;
				break;
			}
		}
		if (!selected_case.has_value()) {
			return std::unexpected(fmt::format("case_id not found: {}", *case_id));
		}
	}

	auto work = std::vector<WorkItem>{};
	for (auto case_index = std::size_t{0}; case_index < corpus.cases.size();
	     ++case_index) {
		if (selected_case.has_value() && case_index != *selected_case) {
			continue;
		}
		for (auto const scope : all_scopes()) {
			if (!selected_scope.has_value() || scope == *selected_scope) {
				work.push_back({.case_index = case_index, .scope = scope});
			}
		}
	}
	return work;
}

[[nodiscard]] inline auto sha256_file(std::filesystem::path const& path)
		-> std::expected<std::string, std::string> {
	auto input = std::ifstream{path, std::ios::binary};
	if (!input.is_open()) {
		return std::unexpected(fmt::format("failed to open '{}'", path.string()));
	}
	auto state = hash::Sha256{};
	auto buffer = std::array<char, 64 * 1024>{};
	while (input) {
		input.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
		auto const count = input.gcount();
		if (count > 0) {
			state.update(std::as_bytes(
					std::span{buffer.data(), static_cast<std::size_t>(count)}));
		}
	}
	if (!input.eof()) {
		return std::unexpected(fmt::format("failed to read '{}'", path.string()));
	}
	return hash::hex(state.finish());
}

[[nodiscard]] inline auto sha256_text(std::string_view text) -> std::string {
	return hash::hex(
			hash::sha256(std::as_bytes(std::span{text.data(), text.size()})));
}

inline auto append_scalar_identity(std::string& encoded, scalar_type value)
		-> void {
	encoded +=
			fmt::format("{:016x}{:016x}", std::bit_cast<std::uint64_t>(value.real()),
			            std::bit_cast<std::uint64_t>(value.imag()));
}

template <typename Polynomial>
inline auto append_polynomial_identity(std::string& encoded,
                                       std::string_view label,
                                       Polynomial const& polynomial) -> void {
	encoded +=
			fmt::format("{}:{}:{}:", label, polynomial.offset(), polynomial.size());
	for (auto const value : polynomial.coeffs_dense()) {
		append_scalar_identity(encoded, value);
	}
}

[[nodiscard]] inline auto timed_input_identity(CanonicalTarget const& target)
		-> std::string {
	auto encoded = std::string{"canonical-target:"};
	append_polynomial_identity(encoded, "b", target.target);
	return sha256_text(encoded);
}

[[nodiscard]] inline auto timed_input_identity(
		CompletionState const& completion) -> std::string {
	auto encoded = std::string{"scattering-pair:"};
	append_polynomial_identity(encoded, "a", completion.factor);
	append_polynomial_identity(encoded, "b", completion.target);
	return sha256_text(encoded);
}

[[nodiscard]] inline auto timed_input_identity(
		std::span<scalar_type const> gamma) -> std::string {
	auto encoded = fmt::format("dyadic-gamma:{}:", gamma.size());
	for (auto const value : gamma) {
		append_scalar_identity(encoded, value);
	}
	return sha256_text(encoded);
}

[[nodiscard]] inline auto timed_input_identity(poly_variant const& poly)
		-> std::string {
	auto encoded = std::string{"production-target:"};
	std::visit(
			[&encoded](auto const& value) {
				append_polynomial_identity(encoded, "target", value);
			},
			poly);
	return sha256_text(encoded);
}

}  // namespace test::nlft_bench
