#pragma once

#include "qsp_pipeline.hpp"

#include <detail/remez_resources.hpp>
#include <detail/shared_owner_allocator.hpp>

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <iterator>
#include <limits>
#include <memory>
#include <new>
#include <numeric>
#include <optional>
#include <ranges>
#include <span>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

/** @cond INTERNAL */
namespace qsp_tools::solvers::detail {

template <PipelineReal Real>
struct PipelineStageFailure final {
	PipelineFailureCode code{PipelineFailureCode::unknown_failure};
	PipelineFailureCause<Real> cause{
			PipelineRequestFailure::invalid_stage_policy};
	std::shared_ptr<PipelinePartialEvidence<Real> const> evidence;
};

[[nodiscard]] constexpr auto checked_add(std::size_t left,
                                         std::size_t right) noexcept
		-> std::optional<std::size_t> {
	if (right > std::numeric_limits<std::size_t>::max() - left) {
		return std::nullopt;
	}
	return left + right;
}

[[nodiscard]] constexpr auto checked_multiply(std::size_t left,
                                              std::size_t right) noexcept
		-> std::optional<std::size_t> {
	if (left != 0U && right > std::numeric_limits<std::size_t>::max() / left) {
		return std::nullopt;
	}
	return left * right;
}

[[nodiscard]] constexpr auto chebyshev_to_laurent_indices(int degree,
                                                          int index) noexcept
		-> std::optional<std::pair<int, int>> {
	if (degree < 0 || index < 0 || index > degree) {
		return std::nullopt;
	}
	auto const degree_wide = static_cast<std::int64_t>(degree);
	auto const index_wide = static_cast<std::int64_t>(index);
	auto const upper_wide = (degree_wide + index_wide) / 2;
	auto const lower_wide = (degree_wide - index_wide) / 2;
	if (!std::in_range<int>(upper_wide) || !std::in_range<int>(lower_wide)) {
		return std::nullopt;
	}
	return std::pair{static_cast<int>(upper_wide), static_cast<int>(lower_wide)};
}

template <PipelineReal Real>
[[nodiscard]] auto stage_failure(
		PipelineFailureCode code,
		PipelineFailureCause<Real> cause,
		std::shared_ptr<PipelinePartialEvidence<Real> const> evidence = {})
		-> PipelineStageFailure<Real> {
	return {
			.code = code, .cause = std::move(cause), .evidence = std::move(evidence)};
}

template <PipelineReal Real>
[[nodiscard]] auto resource_failure(
		PipelineInfrastructureFailureKind cause,
		std::size_t requested = 0,
		std::size_t available = 0,
		std::shared_ptr<PipelinePartialEvidence<Real> const> evidence = {})
		-> PipelineStageFailure<Real> {
	return stage_failure<Real>(
			PipelineFailureCode::resource_limit,
			PipelineInfrastructureFailure{
					.kind = cause, .requested = requested, .available = available},
			std::move(evidence));
}

template <PipelineReal Real>
[[nodiscard]] auto map_polynomial_failure(polynomial::PolynomialError cause)
		-> PipelineStageFailure<Real> {
	switch (cause) {
		case polynomial::PolynomialError::ExponentRangeOverflow:
		case polynomial::PolynomialError::ResourceOverflow:
		case polynomial::PolynomialError::AllocationFailure:
			return stage_failure<Real>(PipelineFailureCode::resource_limit, cause);
		case polynomial::PolynomialError::UnsupportedBasisConversion:
		case polynomial::PolynomialError::NotLaurent:
		case polynomial::PolynomialError::IncompatibleBasisParameters:
			return stage_failure<Real>(PipelineFailureCode::basis_conversion_failure,
			                           cause);
		default:
			return stage_failure<Real>(PipelineFailureCode::invalid_polynomial,
			                           cause);
	}
}

struct PipelineAnalysisSelection final {
	bool phase{};
	bool reflection{};
	bool total{};
	bool diagnostic{};

	PipelineAnalysisSelection() = default;
	explicit PipelineAnalysisSelection(
			PipelineAnalysisOptions const& options) noexcept
			: phase{options.phase_certificate || options.phase_total_certificate},
				reflection{options.reflection_certificate},
				total{options.phase_total_certificate},
				diagnostic{options.fast_diagnostic} {}
};

template <PipelineReal Real>
struct PipelineEvidenceState final {
	// Producers update this sequentially. The public seal reads only after
	// graph drainage, when no producer can still mutate a retained envelope.
	std::shared_ptr<PipelinePartialEvidence<Real>> latest;
	// Request facts survive every later planner and producer, independently of
	// retained-history selection and any particular evidence envelope.
	PipelineAnalysisSelection selection;
	std::optional<weiss::CompletionProgress<Real>> completion_progress;
};

template <PipelineReal Real>
struct PipelineRetentionState final {
	PipelineRetentionOptions policy;
	std::shared_ptr<PipelinePartialEvidence<Real>> evidence;
	std::size_t admitted_bytes{};
	std::size_t output_bytes{};
	std::shared_ptr<PipelineEvidenceState<Real>> publication;
};

using PipelineRetentionAllocator = qsp_tools::detail::SharedOwnerAllocator;

template <typename Artifact, PipelineReal Real>
struct PipelineArtifactReservation final {
	PipelineRetentionState<Real> state;
	std::shared_ptr<std::optional<Artifact>> owner;

	[[nodiscard]] auto commit(Artifact artifact) const noexcept
			-> std::shared_ptr<Artifact const> {
		static_assert(std::is_nothrow_move_constructible_v<Artifact>);
		owner->emplace(std::move(artifact));
		return {owner, &**owner};
	}
};

// The allocator is a private, statically dispatched ownership-failure seam.
// Neither commit nor subsequent failure publication invokes it.
template <typename Artifact,
          PipelineReal Real,
          typename Allocator = PipelineRetentionAllocator>
[[nodiscard]] auto reserve_pipeline_artifact(
		PipelineRetentionState<Real> previous,
		bool retain,
		std::optional<std::size_t> payload_bytes,
		Allocator const& allocate = {},
		std::optional<std::size_t> output_capacity = std::nullopt)
		-> std::expected<PipelineArtifactReservation<Artifact, Real>,
		                 PipelineStageFailure<Real>> {
	auto admitted = std::optional<std::size_t>{previous.admitted_bytes};
	auto const owned = retain || output_capacity.has_value();
	auto const capacity = output_capacity.value_or(previous.policy.max_bytes);
	if (owned) {
		auto const objects =
				sizeof(std::optional<Artifact>) + sizeof(PipelinePartialEvidence<Real>);
		auto const charge =
				payload_bytes ? checked_add(*payload_bytes, objects) : std::nullopt;
		admitted = charge ? checked_add(output_capacity ? previous.output_bytes
		                                                : previous.admitted_bytes,
		                                *charge)
		                  : std::nullopt;
		if (!admitted || *admitted > capacity) {
			return std::unexpected(resource_failure<Real>(
					output_capacity ? PipelineInfrastructureFailureKind::workspace_limit
					                : PipelineInfrastructureFailureKind::retention_limit,
					admitted.value_or(std::numeric_limits<std::size_t>::max()), capacity,
					previous.evidence));
		}
	}
	try {
		auto owner = allocate.template operator()<std::optional<Artifact>>();
		auto next = previous;
		if (owned) {
			next.evidence =
					previous.evidence
			        ? allocate.template operator()<PipelinePartialEvidence<Real>>(
										*previous.evidence)
			        : allocate.template operator()<PipelinePartialEvidence<Real>>();
			if (output_capacity)
				next.output_bytes = *admitted;
			else
				next.admitted_bytes = *admitted;
		}
		if (next.publication) {
			next.publication->latest = next.evidence;
		}
		return PipelineArtifactReservation<Artifact, Real>{
				.state = std::move(next), .owner = std::move(owner)};
	} catch (std::bad_alloc const&) {
		return std::unexpected(resource_failure<Real>(
				retain ? PipelineInfrastructureFailureKind::retention_allocation_failure
				       : PipelineInfrastructureFailureKind::allocation_failure,
				*admitted, capacity, previous.evidence));
	} catch (std::length_error const&) {
		return std::unexpected(resource_failure<Real>(
				retain ? PipelineInfrastructureFailureKind::retention_allocation_failure
				       : PipelineInfrastructureFailureKind::length_error,
				*admitted, capacity, previous.evidence));
	}
}

template <PipelineReal Real>
struct PreparedPipelineTarget final {
	std::shared_ptr<PipelineSourceEvidence<Real> const> source;
	polynomial::Laurent<std::complex<Real>> target;
	Real projection_upper_bound{};
	bool outward_total_available{};
	int original_support_shift{};
	PipelineOptions<Real> options;
	PipelineRetentionState<Real> retention;
	std::shared_ptr<std::optional<polynomial::Laurent<std::complex<Real>>>>
			target_owner;
	std::optional<AdmittedSynthesisTarget<Real>> admitted;
	std::shared_ptr<std::optional<polynomial::SupNormEnclosure<Real>>> norm_owner;
	std::shared_ptr<std::optional<AdmittedSynthesisTarget<Real>>> admitted_owner;
	std::optional<weiss::CompletionProgress<Real>> completion_progress;
};

// Committing the latest completed report shares immutable state into ownership
// already admitted before production; it does not copy target coefficients.
template <PipelineReal Real>
auto retain_completed_norm_bound(
		PreparedPipelineTarget<Real> const& prepared,
		polynomial::SupNormEnclosure<Real> const& enclosure) noexcept -> void {
	if (prepared.norm_owner) {
		prepared.norm_owner->emplace(enclosure);
		prepared.retention.evidence->norm_bound = {prepared.norm_owner,
		                                           &**prepared.norm_owner};
	}
}

// The admitted value shares source, exact target and bound storage already
// charged by their prerequisite reservations. Sealing does not allocate.
template <PipelineReal Real>
auto retain_admitted_target(
		PreparedPipelineTarget<Real> const& prepared) noexcept -> void {
	if (prepared.admitted_owner) {
		prepared.admitted_owner->emplace(*prepared.admitted);
		prepared.retention.evidence->admitted_target = {prepared.admitted_owner,
		                                                &**prepared.admitted_owner};
	}
	if (prepared.retention.evidence)
		prepared.retention.evidence->admitted_gap_lower_bound =
				prepared.admitted->gap_lower_bound();
}

template <PipelineReal Real>
[[nodiscard]] auto pipeline_source_payload_bytes(
		PipelineSourceEvidence<Real> const& source) -> std::optional<std::size_t> {
	return std::visit(
			[](auto const& alternative) -> std::optional<std::size_t> {
				if constexpr (requires { alternative.coefficients; }) {
					return checked_multiply(
							static_cast<std::size_t>(alternative.coefficients.size()),
							sizeof(std::complex<Real>));
				} else {
					// Sharing retains the full report, including its root histories.
					// Reuse the original bounded payload model, not allocation cost.
					auto const& report = alternative.approximation;
					auto const count = report.polynomial().coefficients().size();
					if (count <= 0 || !std::in_range<int>(count - 1)) {
						return std::nullopt;
					}
					auto plan = remez::detail::plan_remez_report_resources<Real>(
							static_cast<int>(count - 1), report.config());
					return plan ? std::optional{plan->report_payload_bytes}
					            : std::nullopt;
				}
			},
			source);
}

struct PipelineAdmittedTargetFactory final {
	template <PipelineReal Real>
	[[nodiscard]] static auto target_handle(
			AdmittedSynthesisTarget<Real> const& target)
			-> std::shared_ptr<polynomial::Laurent<std::complex<Real>> const> {
		return target.target_;
	}

	template <PipelineReal Real>
	[[nodiscard]] static auto admission_work(
			AdmittedSynthesisTarget<Real> const& target) noexcept -> std::size_t {
		return target.admission_work_;
	}

	template <PipelineReal Real>
	[[nodiscard]] static auto prepare(
			AdmittedSynthesisTarget<Real> const& target,
			PipelineOptions<Real> options,
			std::shared_ptr<PipelineEvidenceState<Real>> publication)
			-> std::expected<PreparedPipelineTarget<Real>,
			                 PipelineStageFailure<Real>> {
		using Source = PipelineSourceEvidence<Real>;
		using Polynomial = polynomial::Laurent<std::complex<Real>>;
		if (publication)
			publication->selection = PipelineAnalysisSelection{options.analysis};
		auto retention = PipelineRetentionState<Real>{
				.policy = options.retention, .publication = std::move(publication)};
		if (options.retention.source || options.retention.admitted_target) {
			auto bytes = pipeline_source_payload_bytes<Real>(*target.source_);
			bytes = bytes ? checked_add(*bytes, sizeof(std::optional<Source>))
			              : std::nullopt;
			auto reserved = reserve_pipeline_artifact<std::shared_ptr<Source const>>(
					retention, true, bytes);
			if (!reserved)
				return std::unexpected(std::move(reserved.error()));
			auto owner = reserved->commit(target.source_);
			retention = std::move(reserved->state);
			retention.evidence->source = {owner, owner->get()};
			retention.evidence->admitted_gap_lower_bound = target.gap_;
		}
		if (options.retention.normalized_target || options.retention.norm_bound ||
		    options.retention.admitted_target) {
			auto bytes =
					checked_multiply(static_cast<std::size_t>(target.polynomial().size()),
					                 sizeof(std::complex<Real>));
			bytes = bytes ? checked_add(*bytes, sizeof(std::optional<Polynomial>))
			              : std::nullopt;
			auto reserved =
					reserve_pipeline_artifact<std::shared_ptr<Polynomial const>>(
							retention, true, bytes);
			if (!reserved)
				return std::unexpected(std::move(reserved.error()));
			auto owner = reserved->commit(target.target_);
			retention = std::move(reserved->state);
			retention.evidence->normalized_target = {owner, owner->get()};
			retention.evidence->original_support_shift =
					target.original_support_shift_;
			retention.evidence->projection_upper_bound =
					target.projection_upper_bound_;
			retention.evidence->admitted_gap_lower_bound = target.gap_;
		}
		// Reuse performs only this dense execution copy: N stored coefficients,
		// their complex payload bytes and N copy operations. Optional retained
		// owners were admitted separately above; the ordinary conversion envelope
		// does not apply because neither conversion nor normalization is repeated.
		auto const count = static_cast<std::size_t>(target.polynomial().size());
		auto const& limits = options.preparation;
		if (count > limits.max_coefficients) {
			return std::unexpected(resource_failure<Real>(
					PipelineInfrastructureFailureKind::coefficient_limit, count,
					limits.max_coefficients, retention.evidence));
		}
		auto const bytes = checked_multiply(count, sizeof(std::complex<Real>));
		if (!bytes) {
			return std::unexpected(resource_failure<Real>(
					PipelineInfrastructureFailureKind::index_overflow, 0, 0,
					retention.evidence));
		}
		if (*bytes > limits.max_workspace_bytes) {
			return std::unexpected(resource_failure<Real>(
					PipelineInfrastructureFailureKind::workspace_limit, *bytes,
					limits.max_workspace_bytes, retention.evidence));
		}
		if (count > limits.max_work) {
			return std::unexpected(
					resource_failure<Real>(PipelineInfrastructureFailureKind::work_limit,
					                       count, limits.max_work, retention.evidence));
		}
		return PreparedPipelineTarget<Real>{
				.source = target.source_,
				.target = *target.target_,
				.projection_upper_bound = target.projection_upper_bound_,
				.outward_total_available = target.outward_total_available_,
				.original_support_shift = target.original_support_shift_,
				.options = std::move(options),
				.retention = std::move(retention),
				.admitted = target};
	}

	template <PipelineReal Real>
	[[nodiscard]] static auto create(
			PipelineRoute route,
			PreparedPipelineTarget<Real> const& prepared,
			std::shared_ptr<polynomial::Laurent<std::complex<Real>> const> target,
			polynomial::SupNormEnclosure<Real> enclosure,
			Real gap,
			std::size_t admission_work) -> AdmittedSynthesisTarget<Real> {
		return {route,
		        prepared.source,
		        std::move(target),
		        std::move(enclosure),
		        gap,
		        admission_work,
		        prepared.projection_upper_bound,
		        prepared.original_support_shift,
		        prepared.outward_total_available};
	}
};

template <PipelineReal Real, typename Polynomial>
[[nodiscard]] auto admit_preparation(Polynomial const& input,
                                     PipelinePreparationOptions const& options,
                                     std::size_t materialized_count = 0U)
		-> std::expected<void, PipelineStageFailure<Real>> {
	using Complex = std::complex<Real>;
	if (input.size() <= 0 || !input.coeffs_dense().allFinite()) {
		return std::unexpected(
				stage_failure<Real>(PipelineFailureCode::invalid_polynomial,
				                    polynomial::PolynomialError::InvalidArgument));
	}
	auto const count =
			std::max(static_cast<std::size_t>(input.size()), materialized_count);
	if (count > options.max_coefficients) {
		return std::unexpected(resource_failure<Real>(
				PipelineInfrastructureFailureKind::coefficient_limit, count,
				options.max_coefficients));
	}

	auto const linear_entries = checked_multiply(count, std::size_t{7});
	auto workspace = linear_entries
	                     ? checked_multiply(*linear_entries, sizeof(Complex))
	                     : std::nullopt;
	auto work = checked_multiply(count, std::size_t{8});
	if constexpr (Polynomial::basis_v != polynomial::Basis::Chebyshev &&
	              Polynomial::basis_v != polynomial::Basis::Laurent) {
		auto const square = checked_multiply(count, count);
		auto const entries = square && linear_entries
		                         ? checked_add(*square, *linear_entries)
		                         : std::nullopt;
		auto const coefficients =
				entries ? checked_multiply(*entries, sizeof(Complex)) : std::nullopt;
		auto const descriptors =
				checked_multiply(count, sizeof(Eigen::VectorX<Complex>));
		workspace = coefficients && descriptors
		                ? checked_add(*coefficients, *descriptors)
		                : std::nullopt;

		if (count <= 20U) {
			auto const cube =
					square ? checked_multiply(*square, count) : std::nullopt;
			auto const cubic =
					cube ? checked_multiply(*cube, std::size_t{8}) : std::nullopt;
			auto const quadratic =
					square ? checked_multiply(*square, std::size_t{16}) : std::nullopt;
			work =
					cubic && quadratic ? checked_add(*cubic, *quadratic) : std::nullopt;
		} else if constexpr (Polynomial::basis_v == polynomial::Basis::Monomial) {
			work = square ? checked_multiply(*square, std::size_t{8}) : std::nullopt;
		} else {
			work = square ? checked_multiply(*square, std::size_t{32}) : std::nullopt;
		}
	}
	if (!workspace || !work) {
		return std::unexpected(resource_failure<Real>(
				PipelineInfrastructureFailureKind::index_overflow));
	}
	if (*workspace > options.max_workspace_bytes) {
		return std::unexpected(resource_failure<Real>(
				PipelineInfrastructureFailureKind::workspace_limit, *workspace,
				options.max_workspace_bytes));
	}
	if (*work > options.max_work) {
		return std::unexpected(
				resource_failure<Real>(PipelineInfrastructureFailureKind::work_limit,
				                       *work, options.max_work));
	}
	return {};
}

struct PipelinePreparationSize final {
	Eigen::Index target_count{};
	int source_begin{};
	int source_count{};
	int target_begin{};
};

template <PipelineRoute Route, PipelineReal Real, typename Polynomial>
[[nodiscard]] auto admit_target_preparation(
		Polynomial const& input,
		PipelinePreparationOptions const& options)
		-> std::expected<PipelinePreparationSize, PipelineStageFailure<Real>> {
	auto size = PipelinePreparationSize{.target_count = input.size(),
	                                    .source_count = input.size()};
	if constexpr (Route == PipelineRoute::controls &&
	              Polynomial::basis_v == polynomial::Basis::Laurent) {
		// Inspect exact support without first copying or trimming the input.
		auto const coefficients =
				std::span{input.coeffs_dense().data(),
				          static_cast<std::size_t>(input.coeffs_dense().size())};
		auto const nonzero = [](auto const& value) {
			return std::abs(value) > real_t<typename Polynomial::scalar_type>{};
		};
		auto const first = std::ranges::find_if(coefficients, nonzero);
		if (first == coefficients.end()) {
			size = {.target_count = 1};
		} else {
			auto const last =
					std::ranges::find_if(coefficients | std::views::reverse, nonzero);
			auto const begin =
					static_cast<int>(std::distance(coefficients.begin(), first));
			auto const end = input.size() - static_cast<int>(std::distance(
																					coefficients.rbegin(), last));
			auto const first_exponent =
					static_cast<std::int64_t>(input.offset()) + begin;
			if (first_exponent < 0) {
				return std::unexpected(
						stage_failure<Real>(PipelineFailureCode::invalid_polynomial,
						                    polynomial::PolynomialError::InvalidArgument));
			}
			auto const count = static_cast<std::int64_t>(input.offset()) + end;
			// Dense polynomial storage uses an int count as well as an Eigen index.
			if (!std::in_range<int>(count) || !std::in_range<Eigen::Index>(count)) {
				return std::unexpected(resource_failure<Real>(
						PipelineInfrastructureFailureKind::index_overflow));
			}
			size = {.target_count = static_cast<Eigen::Index>(count),
			        .source_begin = begin,
			        .source_count = end - begin,
			        .target_begin = static_cast<int>(first_exponent)};
		}
	}
	if (auto admitted = admit_preparation<Real>(
					input, options, static_cast<std::size_t>(size.target_count));
	    !admitted) {
		return std::unexpected(std::move(admitted.error()));
	}
	return size;
}

// The allocator is a private, statically dispatched target-allocation seam.
template <PipelineReal Real>
struct PipelineTargetAllocator final {
	[[nodiscard]] auto operator()(Eigen::Index count) const
			-> Eigen::VectorX<std::complex<Real>> {
		return Eigen::VectorX<std::complex<Real>>::Zero(count);
	}
};

template <PipelineReal Real>
[[nodiscard]] auto projection_bound(
		Eigen::VectorX<std::complex<Real>> const& original,
		int parity) -> std::expected<Real, PipelineStageFailure<Real>> {
	using Interval = quest_qsvt::intervals::interval<Real>;
	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	if (!rounding) {
		return std::unexpected(stage_failure<Real>(
				PipelineFailureCode::numerical_failure,
				PipelineInfrastructureFailure{.kind =
				                                  PipelineInfrastructureFailureKind::
				                                      floating_environment_install}));
	}
	auto total = Interval::point(Real{});
	for (auto index = Eigen::Index{}; index < original.size(); ++index) {
		auto const coefficient = original(index);
		auto const retained = (static_cast<int>(index) & 1) == parity;
		auto const discarded_real = retained ? Real{} : coefficient.real();
		auto const magnitude = quest_qsvt::intervals::sqrt(
				quest_qsvt::intervals::square(Interval::point(discarded_real)) +
				quest_qsvt::intervals::square(Interval::point(coefficient.imag())));
		if (magnitude.is_empty() || !std::isfinite(magnitude.upper_unchecked())) {
			return std::unexpected(stage_failure<Real>(
					PipelineFailureCode::numerical_failure,
					PipelineInfrastructureFailure{
							.kind =
									PipelineInfrastructureFailureKind::unexpected_exception}));
		}
		total += magnitude;
	}
	if (total.is_empty() || !std::isfinite(total.upper_unchecked())) {
		return std::unexpected(stage_failure<Real>(
				PipelineFailureCode::numerical_failure,
				PipelineInfrastructureFailure{
						.kind = PipelineInfrastructureFailureKind::unexpected_exception}));
	}
	return total.upper_unchecked();
}

template <PipelineReal Real, typename Polynomial>
[[nodiscard]] auto prepare_phase_target(
		Polynomial const& input,
		std::shared_ptr<PipelineSourceEvidence<Real> const> source,
		PipelineOptions<Real> options,
		bool outward_total_available)
		-> std::expected<PreparedPipelineTarget<Real>, PipelineStageFailure<Real>> {
	using Complex = std::complex<Real>;
	auto converted = input.template convert_to<polynomial::Basis::Chebyshev>();
	if (!converted) {
		return std::unexpected(map_polynomial_failure<Real>(converted.error()));
	}
	auto chebyshev = std::move(*converted).trimmed(Real{});
	if (!chebyshev.coeffs_dense().allFinite()) {
		return std::unexpected(
				stage_failure<Real>(PipelineFailureCode::invalid_polynomial,
				                    polynomial::PolynomialError::InvalidArgument));
	}
	auto chebyshev_coefficients = Eigen::VectorX<Complex>{};
	if (chebyshev.size() == 0) {
		chebyshev_coefficients = Eigen::VectorX<Complex>::Zero(1);
	} else {
		chebyshev_coefficients =
				chebyshev.coeffs_dense().template cast<Complex>().eval();
	}

	int parity = 0;
	auto dominant = Real{};
	for (auto index = Eigen::Index{}; index < chebyshev_coefficients.size();
	     ++index) {
		auto const magnitude = std::abs(chebyshev_coefficients(index).real());
		if (magnitude > dominant) {
			dominant = magnitude;
			parity = static_cast<int>(index) & 1;
		}
	}
	auto projection = projection_bound<Real>(chebyshev_coefficients, parity);
	if (!projection) {
		return std::unexpected(std::move(projection.error()));
	}
	if (*projection > options.projection_tolerance) {
		return std::unexpected(
				stage_failure<Real>(PipelineFailureCode::invalid_polynomial,
				                    PipelineToleranceFailure<Real>{
																.kind = PipelineToleranceKind::projection,
																.upper_bound = *projection,
																.tolerance = options.projection_tolerance,
																.direct_report = std::nullopt}));
	}

	Eigen::VectorX<Complex> projected =
			Eigen::VectorX<Complex>::Zero(chebyshev_coefficients.size());
	auto degree = -1;
	auto const coefficient_count =
			static_cast<int>(chebyshev_coefficients.size());
	for (auto index = 0; index < coefficient_count; ++index) {
		if ((index & 1) == parity) {
			projected(index) = Complex{chebyshev_coefficients(index).real(), Real{}};
			if (projected(index) != Complex{}) {
				degree = index;
			}
		}
	}
	if (degree < 0) {
		return PreparedPipelineTarget<Real>{
				.source = std::move(source),
				.target =
						polynomial::Laurent<Complex>{Eigen::VectorX<Complex>::Zero(1), 0},
				.projection_upper_bound = *projection,
				.outward_total_available = outward_total_available,
				.options = std::move(options)};
	}

	Eigen::VectorX<Complex> coefficients =
			Eigen::VectorX<Complex>::Zero(degree + 1);
	for (auto index = 0; index <= degree; ++index) {
		auto const half = projected(index) / Complex{2};
		auto const indices = chebyshev_to_laurent_indices(degree, index);
		if (!indices) {
			return std::unexpected(resource_failure<Real>(
					PipelineInfrastructureFailureKind::index_overflow));
		}
		auto const [upper, lower] = *indices;
		coefficients(upper) += half;
		coefficients(lower) += half;
	}
	auto target = polynomial::Laurent<Complex>{std::move(coefficients), 0};
	target = target.trimmed(Real{});
	return PreparedPipelineTarget<Real>{
			.source = std::move(source),
			.target = std::move(target),
			.projection_upper_bound = *projection,
			.outward_total_available = outward_total_available,
			.options = std::move(options)};
}

template <PipelineReal Real, typename Polynomial, typename Allocator>
[[nodiscard]] auto prepare_control_target(
		Polynomial const& input,
		std::shared_ptr<PipelineSourceEvidence<Real> const> source,
		PipelineOptions<Real> options,
		PipelinePreparationSize const& admitted,
		Allocator const& allocate)
		-> std::expected<PreparedPipelineTarget<Real>, PipelineStageFailure<Real>> {
	using Complex = std::complex<Real>;

	auto target = std::optional<polynomial::Laurent<Complex>>{};
	if constexpr (Polynomial::basis_v == polynomial::Basis::Laurent) {
		auto coefficients = allocate(admitted.target_count);
		if (admitted.source_count > 0) {
			coefficients.segment(admitted.target_begin, admitted.source_count) =
					input.coeffs_dense()
							.segment(admitted.source_begin, admitted.source_count)
							.template cast<Complex>();
		}
		target.emplace(std::move(coefficients), 0);
	} else {
		auto converted = input.template convert_to<polynomial::Basis::Chebyshev>();
		if (!converted) {
			return std::unexpected(map_polynomial_failure<Real>(converted.error()));
		}
		auto chebyshev = std::move(*converted).trimmed(Real{});
		if (chebyshev.size() == 0) {
			target.emplace(Eigen::VectorX<Complex>::Zero(1), 0);
		} else {
			auto analytic = polynomial::Monomial<Complex>{
					chebyshev.coeffs_dense().template cast<Complex>().eval(), 0};
			auto laurent = analytic.template convert_to<polynomial::Basis::Laurent>();
			if (!laurent) {
				return std::unexpected(map_polynomial_failure<Real>(laurent.error()));
			}
			target.emplace(std::move(*laurent));
		}
	}
	if (!target || target->size() <= 0 || !target->coeffs_dense().allFinite()) {
		return std::unexpected(
				stage_failure<Real>(PipelineFailureCode::invalid_polynomial,
				                    polynomial::PolynomialError::InvalidArgument));
	}
	return PreparedPipelineTarget<Real>{.source = std::move(source),
	                                    .target = std::move(*target),
	                                    .projection_upper_bound = Real{},
	                                    .outward_total_available = false,
	                                    .options = std::move(options)};
}

template <PipelineRoute Route,
          PipelineReal Real,
          typename Polynomial,
          typename Allocator = PipelineTargetAllocator<Real>>
[[nodiscard]] auto prepare_retained_target(
		Polynomial const& input,
		std::shared_ptr<PipelineSourceEvidence<Real> const> source,
		PipelineOptions<Real> options,
		PipelineRetentionState<Real> retention,
		bool outward_total_available = false,
		Allocator const& allocate = {})
		-> std::expected<PreparedPipelineTarget<Real>, PipelineStageFailure<Real>> {
	using Target = polynomial::Laurent<std::complex<Real>>;
	if (retention.publication)
		retention.publication->selection =
				PipelineAnalysisSelection{options.analysis};
	auto size = admit_target_preparation<Route, Real>(input, options.preparation);
	if (!size) {
		size.error().evidence = retention.evidence;
		return std::unexpected(std::move(size.error()));
	}
	auto reservation =
			PipelineArtifactReservation<Target, Real>{.state = std::move(retention)};
	if (reservation.state.policy.normalized_target ||
	    reservation.state.policy.norm_bound ||
	    reservation.state.policy.admitted_target) {
		auto const bytes =
				checked_multiply(static_cast<std::size_t>(size->target_count),
				                 sizeof(std::complex<Real>));
		auto admitted =
				reserve_pipeline_artifact<Target>(reservation.state, true, bytes);
		if (!admitted) {
			return std::unexpected(std::move(admitted.error()));
		}
		reservation = std::move(*admitted);
	}
	try {
		auto prepared = [&]() {
			if constexpr (Route == PipelineRoute::phases) {
				return prepare_phase_target<Real>(input, std::move(source),
				                                  std::move(options),
				                                  outward_total_available);
			} else {
				return prepare_control_target<Real>(
						input, std::move(source), std::move(options), *size, allocate);
			}
		}();
		if (!prepared) {
			prepared.error().evidence = reservation.state.evidence;
			return prepared;
		}
		prepared->retention = std::move(reservation.state);
		prepared->target_owner = std::move(reservation.owner);
		return prepared;
	} catch (std::bad_alloc const&) {
		return std::unexpected(resource_failure<Real>(
				PipelineInfrastructureFailureKind::allocation_failure, 0, 0,
				reservation.state.evidence));
	} catch (std::length_error const&) {
		return std::unexpected(
				resource_failure<Real>(PipelineInfrastructureFailureKind::length_error,
				                       0, 0, reservation.state.evidence));
	}
}

template <PipelineReal Real>
[[nodiscard]] auto normalize_target(PreparedPipelineTarget<Real> prepared)
		-> std::expected<PreparedPipelineTarget<Real>, PipelineStageFailure<Real>> {
	using Complex = std::complex<Real>;
	if (prepared.admitted) {
		return prepared;
	}
	if (prepared.target.size() <= 0 ||
	    !prepared.target.coeffs_dense().allFinite()) {
		return std::unexpected(
				stage_failure<Real>(PipelineFailureCode::invalid_polynomial,
				                    polynomial::PolynomialError::InvalidArgument));
	}
	auto const shift = prepared.target.offset();
	prepared.original_support_shift = shift;
	if (shift == std::numeric_limits<int>::min() ||
	    (shift != 0 && !prepared.target.try_shift(-shift))) {
		return std::unexpected(stage_failure<Real>(
				PipelineFailureCode::invalid_polynomial,
				polynomial::PolynomialError::ExponentRangeOverflow));
	}
	auto active = prepared.target.size();
	while (active > 0 &&
	       prepared.target.coeffs_dense()(active - 1) == Complex{}) {
		--active;
	}
	if (active == 0) {
		prepared.target =
				polynomial::Laurent<Complex>{Eigen::VectorX<Complex>::Zero(1), 0};
	} else if (active != prepared.target.size()) {
		prepared.target = polynomial::Laurent<Complex>{
				prepared.target.coeffs_dense().head(active).eval(), 0,
				prepared.target.params()};
	}
	if (prepared.target_owner) {
		prepared.target_owner->emplace(std::move(prepared.target));
		auto& evidence = *prepared.retention.evidence;
		evidence.normalized_target = {prepared.target_owner,
		                              &**prepared.target_owner};
		evidence.original_support_shift = prepared.original_support_shift;
		evidence.projection_upper_bound = prepared.projection_upper_bound;
		// Retention takes the produced allocation. The execution copy is made
		// before completion; a failed copy still leaves the retained target sealed.
		prepared.target = *evidence.normalized_target;
	}
	return prepared;
}

template <PipelineReal Real>
[[nodiscard]] auto add_outward(Real left, Real right)
		-> std::expected<Real, PipelineStageFailure<Real>> {
	using Interval = quest_qsvt::intervals::interval<Real>;
	if (!std::isfinite(left) || !std::isfinite(right) || left < Real{} ||
	    right < Real{}) {
		return std::unexpected(stage_failure<Real>(
				PipelineFailureCode::numerical_failure,
				PipelineInfrastructureFailure{
						.kind = PipelineInfrastructureFailureKind::unexpected_exception}));
	}
	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	if (!rounding) {
		return std::unexpected(stage_failure<Real>(
				PipelineFailureCode::numerical_failure,
				PipelineInfrastructureFailure{.kind =
				                                  PipelineInfrastructureFailureKind::
				                                      floating_environment_install}));
	}
	auto const sum = Interval::point(left) + Interval::point(right);
	if (sum.is_empty() || !std::isfinite(sum.upper_unchecked())) {
		return std::unexpected(stage_failure<Real>(
				PipelineFailureCode::numerical_failure,
				PipelineInfrastructureFailure{
						.kind = PipelineInfrastructureFailureKind::unexpected_exception}));
	}
	return sum.upper_unchecked();
}

template <PipelineReal Real>
[[nodiscard]] auto accumulate_fast_residual(
		quest_qsvt::intervals::interval<Real>& total,
		polynomial::Laurent<std::complex<Real>> const& expected,
		polynomial::Laurent<std::complex<Real>> const& reconstructed) -> bool {
	using Interval = quest_qsvt::intervals::interval<Real>;
	if (expected.size() <= 0 || reconstructed.size() <= 0) {
		return false;
	}
	auto const expected_last = static_cast<std::int64_t>(expected.offset()) +
	                           static_cast<std::int64_t>(expected.size()) - 1;
	auto const reconstructed_last =
			static_cast<std::int64_t>(reconstructed.offset()) +
			static_cast<std::int64_t>(reconstructed.size()) - 1;
	auto const first =
			std::min<std::int64_t>(expected.offset(), reconstructed.offset());
	auto const last = std::max(expected_last, reconstructed_last);
	if (first < std::numeric_limits<int>::min() ||
	    last > std::numeric_limits<int>::max()) {
		return false;
	}
	for (auto exponent = first; exponent <= last; ++exponent) {
		auto const left = expected.at(static_cast<int>(exponent));
		auto const right = reconstructed.at(static_cast<int>(exponent));
		if (!std::isfinite(left.real()) || !std::isfinite(left.imag()) ||
		    !std::isfinite(right.real()) || !std::isfinite(right.imag())) {
			return false;
		}
		auto const real =
				Interval::point(left.real()) - Interval::point(right.real());
		auto const imaginary =
				Interval::point(left.imag()) - Interval::point(right.imag());
		auto const magnitude =
				quest_qsvt::intervals::sqrt(quest_qsvt::intervals::square(real) +
				                            quest_qsvt::intervals::square(imaginary));
		if (magnitude.is_empty() || !std::isfinite(magnitude.upper_unchecked())) {
			return false;
		}
		total += magnitude;
		if (total.is_empty() || !std::isfinite(total.upper_unchecked())) {
			return false;
		}
	}
	return true;
}

template <PipelineReal Real>
[[nodiscard]] auto fast_reconstruction_bounds(
		polynomial::Laurent<std::complex<Real>> const& expected_a,
		polynomial::Laurent<std::complex<Real>> const& expected_b,
		nlft::ScatteringPair<std::complex<Real>> const& reconstructed)
		-> std::expected<FastReconstructionBounds<Real>, FastDiagnosticFailure> {
	using Interval = quest_qsvt::intervals::interval<Real>;
	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	if (!rounding) {
		return std::unexpected(FastDiagnosticFailure::outward_residual_arithmetic);
	}
	auto a = Interval::point(Real{});
	auto b = Interval::point(Real{});
	if (!accumulate_fast_residual(a, expected_a, reconstructed.a) ||
	    !accumulate_fast_residual(b, expected_b, reconstructed.b)) {
		return std::unexpected(FastDiagnosticFailure::outward_residual_arithmetic);
	}
	auto const pair = a + b;
	if (pair.is_empty() || b.is_empty() ||
	    !std::isfinite(pair.upper_unchecked()) ||
	    !std::isfinite(b.upper_unchecked())) {
		return std::unexpected(FastDiagnosticFailure::outward_residual_arithmetic);
	}
	return FastReconstructionBounds<Real>{
			.pair_l1_upper_bound = pair.upper_unchecked(),
			.response_l1_upper_bound = b.upper_unchecked()};
}

template <PipelineReal Real>
struct LoweredPhases final {
	WxSymmetricPhases<Real> phases;
};

template <PipelineReal Real>
[[nodiscard]] auto lower_phases(
		std::span<std::complex<Real> const> reflection_coefficients,
		PipelineLoweringOptions const& options)
		-> std::expected<LoweredPhases<Real>, PipelineStageFailure<Real>> {
	auto const count = reflection_coefficients.size();
	auto const work = checked_multiply(count, std::size_t{3});
	auto const slots = checked_multiply(count, std::size_t{2});
	auto const workspace =
			slots ? checked_multiply(*slots, sizeof(Real)) : std::nullopt;
	if (!work || !workspace) {
		return std::unexpected(resource_failure<Real>(
				PipelineInfrastructureFailureKind::index_overflow));
	}
	if (*work > options.max_work) {
		return std::unexpected(
				resource_failure<Real>(PipelineInfrastructureFailureKind::work_limit,
				                       *work, options.max_work));
	}
	if (*workspace > options.max_workspace_bytes) {
		return std::unexpected(resource_failure<Real>(
				PipelineInfrastructureFailureKind::workspace_limit, *workspace,
				options.max_workspace_bytes));
	}
	try {
		auto angles = std::vector<Real>{};
		angles.reserve(count);
		std::ranges::transform(
				reflection_coefficients, std::back_inserter(angles),
				[](auto const gamma) { return std::atan(gamma.real()); });
		if (!std::ranges::all_of(angles,
		                         [](Real value) { return std::isfinite(value); })) {
			return std::unexpected(stage_failure<Real>(
					PipelineFailureCode::numerical_failure, QSPPhaseError::NonFinite));
		}
		for (auto index = std::size_t{}; index < angles.size() / 2U; ++index) {
			auto const mirror = angles.size() - index - 1U;
			auto const symmetric = std::midpoint(angles[index], angles[mirror]);
			angles[index] = symmetric;
			angles[mirror] = symmetric;
		}
		auto phases = make_pyqsp_wx_symmetric_phases<Real>(angles);
		if (!phases) {
			return std::unexpected(stage_failure<Real>(
					PipelineFailureCode::numerical_failure, phases.error()));
		}
		return LoweredPhases<Real>{std::move(*phases)};
	} catch (std::bad_alloc const&) {
		return std::unexpected(resource_failure<Real>(
				PipelineInfrastructureFailureKind::allocation_failure));
	} catch (std::length_error const&) {
		return std::unexpected(resource_failure<Real>(
				PipelineInfrastructureFailureKind::length_error));
	}
}

template <PipelineReal Real>
[[nodiscard]] auto lower_controls(
		std::span<std::complex<Real> const> reflection_coefficients,
		PipelineLoweringOptions const& options)
		-> std::expected<GQSPControlSequence<Real>, PipelineStageFailure<Real>> {
	using Gate = typename GQSPControlSequence<Real>::gate_type;
	auto const count = reflection_coefficients.size();
	auto const work = checked_multiply(count, std::size_t{5});
	auto const angle_slots = checked_multiply(count, std::size_t{2});
	auto const angle_bytes =
			angle_slots ? checked_multiply(*angle_slots, sizeof(Real)) : std::nullopt;
	auto const gate_bytes = checked_multiply(count, sizeof(Gate));
	auto const workspace = angle_bytes && gate_bytes
	                           ? checked_add(*angle_bytes, *gate_bytes)
	                           : std::nullopt;
	if (!work || !workspace) {
		return std::unexpected(resource_failure<Real>(
				PipelineInfrastructureFailureKind::index_overflow));
	}
	if (*work > options.max_work) {
		return std::unexpected(
				resource_failure<Real>(PipelineInfrastructureFailureKind::work_limit,
				                       *work, options.max_work));
	}
	if (*workspace > options.max_workspace_bytes) {
		return std::unexpected(resource_failure<Real>(
				PipelineInfrastructureFailureKind::workspace_limit, *workspace,
				options.max_workspace_bytes));
	}
	try {
		auto psi = std::vector<Real>{};
		auto phi = std::vector<Real>{};
		psi.reserve(count);
		phi.reserve(count);
		std::ranges::transform(
				reflection_coefficients, std::back_inserter(psi),
				[](auto const gamma) { return std::atan(std::abs(gamma)); });
		std::ranges::transform(reflection_coefficients, std::back_inserter(phi),
		                       [](auto const gamma) { return std::arg(gamma); });
		if (!std::ranges::all_of(psi,
		                         [](Real value) { return std::isfinite(value); }) ||
		    !std::ranges::all_of(phi,
		                         [](Real value) { return std::isfinite(value); })) {
			return std::unexpected(stage_failure<Real>(
					PipelineFailureCode::numerical_failure,
					PipelineInfrastructureFailure{
							.kind =
									PipelineInfrastructureFailureKind::unexpected_exception}));
		}
		auto controls = make_gqsp_control_sequence<Real>(psi, phi);
		if (!controls) {
			return std::unexpected(resource_failure<Real>(
					PipelineInfrastructureFailureKind::allocation_failure));
		}
		return std::move(*controls);
	} catch (std::bad_alloc const&) {
		return std::unexpected(resource_failure<Real>(
				PipelineInfrastructureFailureKind::allocation_failure));
	} catch (std::length_error const&) {
		return std::unexpected(resource_failure<Real>(
				PipelineInfrastructureFailureKind::length_error));
	}
}

}  // namespace qsp_tools::solvers::detail
/** @endcond */
