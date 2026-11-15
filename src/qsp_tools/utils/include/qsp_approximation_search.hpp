#pragma once

#include "detail/remez_resources.hpp"
#include "qsp_approximation.hpp"

#include <type_traits>
#include <variant>
#include <vector>

namespace qsp_tools::approximation {

/** Accuracy of the stored polynomial against output_scale * target. */
enum class FittingNorm : std::uint8_t { scaled_absolute_maximum };

/** Evidence required to accept a tolerance-driven approximation. */
enum class AcceptanceEvidence : std::uint8_t {
	uniform_bound,
	/** Closed equispaced grid on each physical fitting interval. */
	equispaced_samples
};

/** Fitting set and normalization are those of the construction request. */
template <critical_point::interval_real Real>
struct AcceptanceCriterion final {
	Real tolerance{Real{1e-10}};
	AcceptanceEvidence evidence{AcceptanceEvidence::uniform_bound};
	FittingNorm norm{FittingNorm::scaled_absolute_maximum};
	/** Used only by equispaced_samples; includes both interval endpoints. */
	std::size_t samples_per_interval{129};
};

/** The criterion observation keeps sampled and established evidence distinct.
 */
template <critical_point::interval_real Real>
using CriterionObservation =
		std::variant<SampledMaximum<Real>, UniformUpperBound<Real>>;

/** Independent degree, prepaid logical-work and modeled live-payload caps. */
struct SearchLimits final {
	int max_degree{128};
	std::size_t max_work{std::size_t{1} << 50U};
	std::size_t max_resident_bytes{std::size_t{1} << 30U};
};

/** Retain completed immutable candidates within the shared search byte cap. */
enum class CandidateRetention : std::uint8_t {
	none,
	last_complete,
	last_and_best
};

/** Classification of a completed criterion observation, not optimizer status.
 */
enum class AttemptStatus : std::uint8_t { criterion_not_met, accepted };

/** Compact completed observation; owns no polynomial or constructor report. */
template <critical_point::interval_real Real>
struct AttemptRecord final {
	int degree{};
	std::string_view method;
	int precision_digits{};
	std::optional<remez::RemezTermination> optimizer_termination;
	std::optional<CriterionObservation<Real>> error;
	AttemptStatus status{AttemptStatus::criterion_not_met};
};

/** Deterministic progression from construction.degree in degree_step steps. */
template <critical_point::interval_real Real>
struct ToleranceOptions final {
	FixedDegreeOptions<Real> construction;
	AcceptanceCriterion<Real> criterion;
	SearchLimits limits;
	int degree_step{1};
	CandidateRetention retention{CandidateRetention::none};
	/** Reserve compact observations for the finite degree schedule. */
	bool retain_history{};
};

/** Validated fitting problem and an independent accuracy stopping criterion. */
template <critical_point::interval_real Real>
class ToleranceRequest final {
 public:
	[[nodiscard]] static auto create(ToleranceOptions<Real> options)
			-> std::expected<ToleranceRequest, Failure> {
		if (!std::isfinite(options.criterion.tolerance) ||
		    options.criterion.tolerance < Real{} || options.degree_step <= 0 ||
		    options.limits.max_degree < 0 ||
		    options.limits.max_degree == std::numeric_limits<int>::max() ||
		    (options.criterion.evidence != AcceptanceEvidence::uniform_bound &&
		     options.criterion.evidence !=
		         AcceptanceEvidence::equispaced_samples) ||
		    (options.criterion.evidence == AcceptanceEvidence::equispaced_samples &&
		     options.criterion.samples_per_interval < 2) ||
		    options.criterion.norm != FittingNorm::scaled_absolute_maximum ||
		    (options.retention != CandidateRetention::none &&
		     options.retention != CandidateRetention::last_complete &&
		     options.retention != CandidateRetention::last_and_best)) {
			return std::unexpected(Failure{.code = FailureCode::invalid_request});
		}
		auto fixed =
				FixedDegreeRequest<Real>::create(std::move(options.construction));
		if (!fixed) {
			return std::unexpected(fixed.error());
		}
		return ToleranceRequest{std::move(*fixed), options.criterion,
		                        options.limits,    options.degree_step,
		                        options.retention, options.retain_history};
	}
	[[nodiscard]] auto construction() const noexcept
			-> FixedDegreeRequest<Real> const& {
		return construction_;
	}
	[[nodiscard]] auto criterion() const noexcept
			-> AcceptanceCriterion<Real> const& {
		return criterion_;
	}
	[[nodiscard]] auto limits() const noexcept -> SearchLimits const& {
		return limits_;
	}
	[[nodiscard]] auto degree_step() const noexcept -> int {
		return degree_step_;
	}
	[[nodiscard]] auto retention() const noexcept -> CandidateRetention {
		return retention_;
	}
	[[nodiscard]] auto retain_history() const noexcept -> bool {
		return retain_history_;
	}

 private:
	ToleranceRequest(FixedDegreeRequest<Real> construction,
	                 AcceptanceCriterion<Real> criterion,
	                 SearchLimits limits,
	                 int degree_step,
	                 CandidateRetention retention,
	                 bool retain_history)
			: construction_{std::move(construction)},
				criterion_{criterion},
				limits_{limits},
				degree_step_{degree_step},
				retention_{retention},
				retain_history_{retain_history} {}
	FixedDegreeRequest<Real> construction_;
	AcceptanceCriterion<Real> criterion_;
	SearchLimits limits_;
	int degree_step_{};
	CandidateRetention retention_{};
	bool retain_history_{};
};

/** A search succeeds only when result is present and failure is absent. */
template <critical_point::interval_real Real>
struct ToleranceResult final {
	std::optional<ChebyshevApproximation<Real>> result;
	/** Classified observation for result, under the recorded criterion. */
	std::optional<CriterionObservation<Real>> accepted_error;
	/** Present only when requested and a complete candidate was committed. */
	std::optional<ChebyshevApproximation<Real>> last;
	/** Observation for last; absent if its criterion evaluation did not finish.
	 */
	std::optional<CriterionObservation<Real>> last_error;
	/** Lowest comparable criterion observation; ties keep the earlier owner. */
	std::optional<ChebyshevApproximation<Real>> best;
	/** Observation belonging to best, under the same recorded criterion. */
	std::optional<CriterionObservation<Real>> best_error;
	/** Optional completed observations in degree order under criterion. A failed
	 * producer or incomplete observation adds no record; failure retains the
	 * preceding records. The default has no allocated history capacity. */
	std::vector<AttemptRecord<Real>> history;
	std::optional<Failure> failure;
	AcceptanceCriterion<Real> criterion;
	std::size_t attempts{};
	/** Prepaid conservative work; not the incomplete RemezWork measurement. */
	std::size_t charged_work{};
	/** Maximum admitted live payload estimate, not measured bytes or RSS. */
	std::size_t planned_peak_bytes{};
};

/** @cond INTERNAL */
namespace detail {
[[nodiscard]] inline auto search_resource_failure(Resource resource,
                                                  std::size_t requested,
                                                  std::size_t available)
		-> Failure {
	auto failure =
			Failure{.code = FailureCode::resource_limit,
			        .exhausted = ResourceExhaustion{resource, requested, available}};
	if (resource == Resource::modeled_bytes) {
		failure.requested_bytes = requested;
		failure.available_bytes = available;
	}
	return failure;
}

template <critical_point::interval_real Real, typename Function>
[[nodiscard]] auto observe_criterion(
		ChebyshevApproximation<Real> const& candidate,
		Function const& function,
		AcceptanceCriterion<Real> const& criterion)
		-> std::expected<CriterionObservation<Real>, Failure> {
	if (criterion.evidence == AcceptanceEvidence::uniform_bound) {
		auto const& bound = candidate.error().uniform_upper_bound;
		if (!bound) {
			return std::unexpected(Failure{.code = FailureCode::nonconvergence});
		}
		return CriterionObservation<Real>{*bound};
	}
	// The sample count/work were checked before the candidate producer. Stream
	// the grid without allocating points or changing the immutable candidate.
	auto observation = remez::detail::with_nearest_rounding(
			[&]() -> std::expected<SampledMaximum<Real>, remez::RemezFailure> {
				auto target =
						ScaledTarget<Function, Real>{function, candidate.output_scale()};
				auto maximum = Real{};
				auto samples = std::size_t{};
				auto const count = criterion.samples_per_interval;
				for (auto const& interval : candidate.fitting_set()) {
					for (std::size_t index = 0; index < count; ++index) {
						auto const fraction =
								static_cast<Real>(index) / static_cast<Real>(count - 1U);
						auto const point =
								index == 0 ? interval.lower_unchecked()
								: index + 1U == count
						        ? interval.upper_unchecked()
						        : std::lerp(interval.lower_unchecked(),
						                    interval.upper_unchecked(), fraction);
						auto value = remez::detail::point_value<Real>(target, point);
						if (!value) {
							return std::unexpected(value.error());
						}
						auto const polynomial_value = candidate.evaluate(point);
						auto const error = std::abs(polynomial_value - *value);
						if (!std::isfinite(polynomial_value) || !std::isfinite(error)) {
							return std::unexpected(remez::RemezFailure::NonFiniteIterate);
						}
						maximum = std::max(maximum, error);
						++samples;
					}
				}
				return SampledMaximum<Real>{maximum, samples};
			});
	if (!observation) {
		return std::unexpected(Failure{.code = FailureCode::construction_failure,
		                               .remez_cause = observation.error()});
	}
	return CriterionObservation<Real>{*observation};
}

// Shared-owner allocation is statically selected before candidate production.
// Failure publication only transfers the previously committed owners.
template <typename Executor,
          critical_point::interval_real Real,
          typename Function,
          typename Allocator>
	requires hpx::traits::is_two_way_executor_v<Executor> &&
	         remez::CertifyingRemezFunction<std::remove_cvref_t<Function>, Real>
[[nodiscard]] auto approximate_tolerance(Executor executor,
                                         CertifiedRemez<Real> const& method,
                                         Function&& function,
                                         ToleranceRequest<Real> const& request,
                                         Allocator const& allocate)
		-> ToleranceResult<Real> {
	auto outcome = ToleranceResult<Real>{.criterion = request.criterion()};
	auto fail = [&](Failure failure) {
		outcome.failure = std::move(failure);
		return std::move(outcome);
	};
	auto const& original = request.construction();
	auto const retain_last = request.retention() != CandidateRetention::none;
	auto const retain_best =
			request.retention() == CandidateRetention::last_and_best;
	auto const maximum = static_cast<std::size_t>(request.limits().max_degree);
	auto const step = static_cast<std::size_t>(request.degree_step());
	auto degree = static_cast<std::size_t>(original.degree());
	if (method.config.verbose() || !method.supports(original)) {
		return fail(Failure{.code = FailureCode::unsupported_request});
	}
	using Size = remez::detail::ResourceSize;
	// The validated step is positive. Guard subtraction for an empty schedule,
	// then check its count and byte products before reserving any storage.
	auto const history_capacity = request.retain_history() && degree <= maximum
	                                  ? Size{(maximum - degree) / step} + 1U
	                                  : Size{0};
	auto const history_bytes =
			request.retain_history()
	        ? history_capacity * sizeof(AttemptRecord<Real>) +
	              sizeof(outcome.history)
	        : Size{0};
	for (;;) {
		if (degree > maximum) {
			return fail(
					detail::search_resource_failure(Resource::degree, degree, maximum));
		}
		// Preserve the constructor's exact pre-solve cap and byte quantities.
		// This shared sizing pass allocates nothing and does not invoke a target.
		auto alternation =
				remez::detail::size_alternation_system<Real>(static_cast<int>(degree));
		if (!alternation) {
			return fail(Failure{.code = FailureCode::resource_overflow,
			                    .remez_cause = alternation.error()});
		}
		if (alternation->workspace_bytes > method.config.max_workspace_bytes()) {
			auto failure = detail::search_resource_failure(
					Resource::modeled_bytes, alternation->workspace_bytes,
					method.config.max_workspace_bytes());
			failure.remez_cause = remez::RemezFailure::ResourceLimit;
			return fail(std::move(failure));
		}
		auto plan = remez::detail::plan_remez_resources<Real>(
				static_cast<int>(degree), method.config);
		if (!plan) {
			return fail(
					Failure{.code = plan.error() == remez::RemezFailure::ResourceOverflow
					                    ? FailureCode::resource_overflow
					                    : FailureCode::construction_failure,
					        .remez_cause = plan.error()});
		}
		auto const sampled =
				request.criterion().evidence == AcceptanceEvidence::equispaced_samples;
		auto const sample_count = sampled
		                              ? Size{original.fitting_set().size()} *
		                                    request.criterion().samples_per_interval
		                              : Size{0};
		// Each point pays one dispatch, degree+1 Clenshaw advances, and one
		// fixed-arity visit (mapping, scaling, error, comparison and count).
		auto const sample_work = sample_count * (Size{degree} + 3U);
		// Scalar state, target view, three loop counters, point/result envelopes
		// and the classified observation. No grid-sized storage is allocated.
		auto const sample_bytes =
				sampled ? Size{5} * sizeof(Real) + Size{3} * sizeof(std::size_t) +
											sizeof(detail::ScaledTarget<std::remove_cvref_t<Function>,
											                            Real>) +
											sizeof(std::expected<Real, remez::RemezFailure>) +
											sizeof(std::expected<SampledMaximum<Real>,
											                     remez::RemezFailure>) +
											sizeof(CriterionObservation<Real>)
				        : Size{0};
		auto const fitting = Size{original.fitting_set().size()} *
		                     sizeof(critical_point::interval_t<Real>);
		auto const result_bytes = Size{sizeof(detail::Storage<Real>)} + fitting +
		                          (Size{degree} + 1U) * sizeof(Real);
		// Old last/best stay alive until the new candidate is committed. Sharing
		// is determined by immutable owner identity, never coefficient equality.
		// The temporary degree-specific request and stored request also coexist.
		auto retained =
				Size{outcome.last ? outcome.last->modeled_storage_bytes() : 0U};
		if (outcome.best &&
		    (!outcome.last || std::addressof(outcome.best->polynomial()) !=
		                          std::addressof(outcome.last->polynomial()))) {
			retained = retained + outcome.best->modeled_storage_bytes();
		}
		auto const peak =
				retained + plan->producer_peak_payload_bytes + result_bytes + fitting +
				sizeof(FixedDegreeRequest<Real>) + sample_bytes + history_bytes;
		// Validation, best selection and fixed-arity history recording are prepaid.
		auto const work = Size{outcome.charged_work} + plan->planned_work_units +
		                  Size{2} * (Size{degree} + 1U) + 1U + sample_work +
		                  (retain_best ? 1U : 0U) +
		                  (request.retain_history() ? 1U : 0U);
		if (!result_bytes.value || !peak.value || !work.value) {
			return fail(Failure{.code = FailureCode::resource_overflow});
		}
		if (*result_bytes.value > original.options().max_result_bytes) {
			return fail(detail::search_resource_failure(
					Resource::modeled_bytes, *result_bytes.value,
					original.options().max_result_bytes));
		}
		if (*work.value > request.limits().max_work) {
			return fail(detail::search_resource_failure(
					Resource::logical_work, *work.value, request.limits().max_work));
		}
		if (*peak.value > request.limits().max_resident_bytes) {
			return fail(
					detail::search_resource_failure(Resource::modeled_bytes, *peak.value,
					                                request.limits().max_resident_bytes));
		}
		outcome.charged_work = *work.value;
		outcome.planned_peak_bytes =
				std::max(outcome.planned_peak_bytes, *peak.value);
		try {
			if (request.retain_history() && outcome.attempts == 0) {
				outcome.history.reserve(*history_capacity.value);
			}
			auto options = original.options();
			options.degree = static_cast<int>(degree);
			auto fixed = FixedDegreeRequest<Real>::create(std::move(options));
			if (!fixed) {
				return fail(fixed.error());
			}
			++outcome.attempts;
			auto candidate = detail::construct_approximation<false>(
					executor, method, function, *fixed, allocate);
			if (!candidate) {
				return fail(std::move(candidate.error()));
			}
			if (retain_last) {
				outcome.last = *candidate;
				outcome.last_error.reset();
			}
			auto observation =
					detail::observe_criterion(*candidate, function, request.criterion());
			if (!observation) {
				return fail(std::move(observation.error()));
			}
			if (retain_last) {
				outcome.last_error = *observation;
			}
			auto const error = std::visit(
					[](auto const& value) { return value.value; }, *observation);
			if (retain_best &&
			    (!outcome.best_error ||
			     error < std::visit([](auto const& value) { return value.value; },
			                        *outcome.best_error))) {
				outcome.best = *candidate;
				outcome.best_error = *observation;
			}
			auto const accepted = error <= request.criterion().tolerance;
			if (request.retain_history()) {
				// Capacity for every possible degree was admitted and reserved before
				// production. Record directly into that buffer without another owner.
				static_assert(
						std::is_nothrow_default_constructible_v<AttemptRecord<Real>>);
				static_assert(
						std::is_nothrow_copy_assignable_v<CriterionObservation<Real>>);
				auto& record = outcome.history.emplace_back();
				record.degree = static_cast<int>(degree);
				record.method = candidate->method();
				record.precision_digits = candidate->precision_digits();
				record.optimizer_termination = candidate->optimizer_termination();
				record.error = *observation;
				record.status = accepted ? AttemptStatus::accepted
				                         : AttemptStatus::criterion_not_met;
			}
			if (accepted) {
				outcome.result = std::move(*candidate);
				outcome.accepted_error = std::move(*observation);
				return outcome;
			}
		} catch (std::bad_alloc const&) {
			return fail(Failure{.code = FailureCode::allocation_failure});
		} catch (std::length_error const&) {
			return fail(Failure{.code = FailureCode::allocation_failure});
		}
		auto next = remez::detail::checked_size_sum(degree, step);
		if (!next) {
			return fail(Failure{.code = FailureCode::resource_overflow});
		}
		degree = *next;
	}
}
}  // namespace detail
/** @endcond */

/**
 * Return the first visited degree meeting the declared evidence criterion,
 * without promising a smallest possible degree. Numerical sampling uses
 * lerp(lower, upper, i/(N-1)) in round-to-nearest, including exact endpoints;
 * sampled acceptance never establishes a uniform bound. Each attempt is
 * admitted before allocating its request/output or invoking Remez. Requested
 * last/best retention includes overlap with the next producer/output, counting
 * an identical owner once. Later failures share these owners without copying
 * their polynomials; an unobserved candidate cannot replace the best candidate.
 * Optional history reserves the entire finite degree schedule before its first
 * producer. Its record buffer/descriptor and fixed-arity recording work share
 * the same payload and work caps; publishing failure moves the existing buffer.
 *
 * Work is a prepaid logical tariff: target dispatches, coefficient recurrences
 * and collection visits, with dimension-cubed QR, dimension-squared backsolve
 * and size-squared ordering tariffs. Payload includes explicit numerical and
 * record storage, owner descriptors and old/new element overlap during growth.
 * Unused capacity, allocator/control-block bytes, runtime/callback internals
 * and additional opaque backend scratch are excluded. Neither limit bounds RSS
 * or elapsed time. The concrete audited adapter is required; arbitrary one-shot
 * FixedDegreeConstructor implementations have no such resource contract.
 */
template <typename Executor,
          critical_point::interval_real Real,
          typename Function>
	requires hpx::traits::is_two_way_executor_v<Executor> &&
	         remez::CertifyingRemezFunction<std::remove_cvref_t<Function>, Real>
[[nodiscard]] auto approximate_tolerance(Executor executor,
                                         CertifiedRemez<Real> const& method,
                                         Function&& function,
                                         ToleranceRequest<Real> const& request)
		-> ToleranceResult<Real> {
	return detail::approximate_tolerance(
			std::move(executor), method, std::forward<Function>(function), request,
			qsp_tools::detail::SharedOwnerAllocator{});
}

}  // namespace qsp_tools::approximation
