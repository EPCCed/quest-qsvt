#pragma once

#include "detail/remez_resources.hpp"
#include "qsp_approximation.hpp"

#include <boost/mp11/algorithm.hpp>
#include <boost/mp11/list.hpp>

#include <array>
#include <iterator>
#include <tuple>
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
	Real tolerance{static_cast<Real>(1e-10)};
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

/** Independent degree, prepaid logical-work and modelled live-payload caps. */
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

/** Explicit degree progression; doubling advances degree zero to one. */
enum class DegreeSchedule : std::uint8_t { additive, doubling };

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

/** Deterministic additive or explicitly selected doubling degree progression. */
template <critical_point::interval_real Real>
struct ToleranceOptions final {
	FixedDegreeOptions<Real> construction;
	AcceptanceCriterion<Real> criterion;
	SearchLimits limits;
	/** Positive additive step; still validated when doubling is selected. */
	int degree_step{1};
	CandidateRetention retention{CandidateRetention::none};
	/** Reserve compact observations for the finite degree schedule. */
	bool retain_history{};
	DegreeSchedule degree_schedule{DegreeSchedule::additive};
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
		    (options.degree_schedule != DegreeSchedule::additive &&
		     options.degree_schedule != DegreeSchedule::doubling) ||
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
		                        options.retention, options.retain_history,
		                        options.degree_schedule};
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
	[[nodiscard]] auto degree_schedule() const noexcept -> DegreeSchedule {
		return degree_schedule_;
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
	                 bool retain_history,
	                 DegreeSchedule degree_schedule)
			: construction_{std::move(construction)},
				criterion_{criterion},
				limits_{limits},
				degree_step_{degree_step},
				retention_{retention},
				retain_history_{retain_history}, degree_schedule_{degree_schedule} {}
	FixedDegreeRequest<Real> construction_;
	AcceptanceCriterion<Real> criterion_;
	SearchLimits limits_;
	int degree_step_{};
	CandidateRetention retention_{};
	bool retain_history_{};
	DegreeSchedule degree_schedule_{DegreeSchedule::additive};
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

/** Conservative producer tariff and simultaneously live producer payload.
 * Result ownership, validation, retained candidates and history are additional.
 */
struct ConstructionResources final {
	std::size_t work_units{};
	std::size_t peak_bytes{};
};

/** One entered strategy stage, including rejection before construction. */
struct StrategyAttemptRecord final {
	std::string_view method;
	int precision_digits{};
	ScalarPrecision precision;
	/** Admitted construction attempts, including owner-allocation failure before
	 * the producer callback. Preflight rejection contributes no attempt. */
	std::size_t producer_attempts{};
	std::optional<Failure> failure;
	bool accepted{};
};

/** Native candidate ownership and one cumulative budget for a static strategy.
 * Success requires result to be present and failure to be absent.
 * Only the first stage_count compact records were entered. History remains
 * optional and contains completed criterion observations only.
 */
template <critical_point::interval_real Real,
          critical_point::interval_real... Native>
	requires(sizeof...(Native) > 0)
struct StrategyResult final {
	using candidate_type = boost::mp11::mp_rename<
			boost::mp11::mp_unique<
					boost::mp11::mp_list<ChebyshevApproximation<Native>...>>,
			std::variant>;
	using observation_type = boost::mp11::mp_rename<
			boost::mp11::mp_unique<boost::mp11::mp_append<
					boost::mp11::mp_list<SampledMaximum<Native>,
					                     UniformUpperBound<Native>>...>>,
			std::variant>;
	using history_record_type = boost::mp11::mp_rename<
			boost::mp11::mp_unique<boost::mp11::mp_list<AttemptRecord<Native>...>>,
			std::variant>;
	/** First native candidate meeting the original criterion. */
	std::optional<candidate_type> result;
	/** Classified native observation associated with result. */
	std::optional<observation_type> accepted_error;
	/** Requested last complete owner, including an unobserved candidate. */
	std::optional<candidate_type> last;
	/** Absent when last's criterion evaluation did not complete. */
	std::optional<observation_type> last_error;
	/** Requested best owner under comparable observations; ties keep the earlier. */
	std::optional<candidate_type> best;
	/** Native observation belonging to best. */
	std::optional<observation_type> best_error;
	/** Optional completed observations in strategy and degree order. */
	std::vector<history_record_type> history;
	std::optional<Failure> failure;
	AcceptanceCriterion<Real> criterion;
	std::size_t attempts{};
	/** Cumulative prepaid work, including request promotion. */
	std::size_t charged_work{};
	/** Greatest admitted live-payload estimate, including retained-owner overlap. */
	std::size_t planned_peak_bytes{};
	std::array<StrategyAttemptRecord, sizeof...(Native)> outcomes{};
	std::size_t stage_count{};
};

/** @cond INTERNAL */
namespace detail {
[[nodiscard]] inline auto next_degree(std::size_t degree, std::size_t step,
                                      DegreeSchedule schedule)
		-> std::optional<std::size_t> {
	if (schedule == DegreeSchedule::additive)
		return remez::detail::checked_size_sum(degree, step);
	return degree == 0 ? std::optional<std::size_t>{1U}
	                   : remez::detail::checked_size_product(degree, 2U);
}

[[nodiscard]] inline auto degree_schedule_count(std::size_t first,
                                                std::size_t maximum,
                                                std::size_t step,
                                                DegreeSchedule schedule)
		-> remez::detail::ResourceSize {
	using Size = remez::detail::ResourceSize;
	if (first > maximum) return Size{0};
	if (schedule == DegreeSchedule::additive)
		return Size{(maximum - first) / step} + 1U;
	auto count = Size{0};
	for (auto degree = first; degree <= maximum;) {
		count = count + 1U;
		auto next = next_degree(degree, step, schedule);
		if (!next) return Size{std::nullopt};
		degree = *next;
	}
	return count;
}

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

template <typename Method, critical_point::interval_real Real>
	requires requires(Method const& method,
	                  FixedDegreeRequest<Real> const& request,
	                  int degree) {
		typename decltype(method.resource_plan(request, degree))::value_type;
		requires std::same_as<
				typename decltype(method.resource_plan(request, degree))::error_type,
				Failure>;
		{ method.resource_plan(request, degree)->work_units }
				-> std::same_as<std::size_t&>;
		{ method.resource_plan(request, degree)->peak_bytes }
				-> std::same_as<std::size_t&>;
	}
[[nodiscard]] auto constructor_resources(
		Method const& method, FixedDegreeRequest<Real> const& request, int degree)
		-> std::expected<ConstructionResources, Failure> {
	auto plan = method.resource_plan(request, degree);
	if (!plan) {
		return std::unexpected(plan.error());
	}
	return ConstructionResources{plan->work_units, plan->peak_bytes};
}

template <critical_point::interval_real Real>
[[nodiscard]] auto constructor_resources(
		CertifiedRemez<Real> const& method,
		FixedDegreeRequest<Real> const&,
		int degree) -> std::expected<ConstructionResources, Failure> {
	if (method.config.verbose()) {
		return std::unexpected(Failure{.code = FailureCode::unsupported_request});
	}
	// Preserve Remez's constructor-local workspace cap and original quantities.
	auto alternation = remez::detail::size_alternation_system<Real>(degree);
	if (!alternation) {
		return std::unexpected(Failure{.code = FailureCode::resource_overflow,
		                               .remez_cause = alternation.error()});
	}
	if (alternation->workspace_bytes > method.config.max_workspace_bytes()) {
		auto failure = search_resource_failure(
				Resource::modeled_bytes, alternation->workspace_bytes,
				method.config.max_workspace_bytes());
		failure.remez_cause = remez::RemezFailure::ResourceLimit;
		return std::unexpected(std::move(failure));
	}
	auto plan = remez::detail::plan_remez_resources<Real>(degree, method.config);
	if (!plan) {
		return std::unexpected(Failure{
				.code = plan.error() == remez::RemezFailure::ResourceOverflow
				            ? FailureCode::resource_overflow
				            : FailureCode::construction_failure,
				.remez_cause = plan.error()});
	}
	return ConstructionResources{plan->planned_work_units,
	                               plan->producer_peak_payload_bytes};
}

template <typename Method, typename Executor, typename Function, typename Real>
concept ResourcePlannedConstructor =
		FixedDegreeConstructor<Method, Executor, Function, Real> &&
		requires(Method const& method, Executor const& executor,
		         ScaledTarget<Function, Real> const& target,
		         FixedDegreeRequest<Real> const& request) {
			{ method.supports(request) } -> std::convertible_to<bool>;
			{ constructor_resources(method, request, 0) } ->
					std::same_as<std::expected<ConstructionResources, Failure>>;
			{ method.construct_candidate(executor, target, request) } ->
					std::same_as<decltype(method(executor, target, request))>;
		};

template <critical_point::interval_real Real>
[[nodiscard]] auto candidate_bytes(ChebyshevApproximation<Real> const& value)
		-> std::size_t {
	return value.modeled_storage_bytes();
}
template <typename... Candidates>
[[nodiscard]] auto candidate_bytes(std::variant<Candidates...> const& value)
		-> std::size_t {
	return std::visit(
			[](auto const& candidate) { return candidate_bytes(candidate); }, value);
}
template <critical_point::interval_real Real>
[[nodiscard]] auto candidate_identity(ChebyshevApproximation<Real> const& value)
		-> void const* {
	return std::addressof(value.polynomial());
}
template <typename... Candidates>
[[nodiscard]] auto candidate_identity(std::variant<Candidates...> const& value)
		-> void const* {
	return std::visit(
			[](auto const& candidate) { return candidate_identity(candidate); }, value);
}

template <typename Outcome>
[[nodiscard]] auto retained_payload(Outcome const& outcome)
		-> remez::detail::ResourceSize {
	auto bytes = remez::detail::ResourceSize{
			outcome.last ? candidate_bytes(*outcome.last) : 0U};
	if (outcome.best &&
	    (!outcome.last || candidate_identity(*outcome.best) !=
	                          candidate_identity(*outcome.last))) {
		bytes = bytes + candidate_bytes(*outcome.best);
	}
	return bytes;
}

template <typename Destination, critical_point::interval_real Real>
auto assign_observation(std::optional<Destination>& destination,
                        CriterionObservation<Real> const& observation) -> void {
	std::visit([&](auto const& value) { destination = value; }, observation);
}

template <typename... Values>
[[nodiscard]] auto observation_value(std::variant<Values...> const& observation)
		-> long double {
	return std::visit(
			[](auto const& value) { return static_cast<long double>(value.value); },
			observation);
}

template <critical_point::interval_real Real>
[[nodiscard]] auto select_history_record(AttemptRecord<Real>& record)
		-> AttemptRecord<Real>& {
	return record;
}
template <critical_point::interval_real Real, typename... Records>
[[nodiscard]] auto select_history_record(std::variant<Records...>& record)
		-> AttemptRecord<Real>& {
	return record.template emplace<AttemptRecord<Real>>();
}

[[nodiscard]] constexpr auto covers_precision(ScalarPrecision destination,
                                               ScalarPrecision source) noexcept
		-> bool {
	auto const minimum = [](ScalarPrecision precision) {
		return precision.min_exponent -
		       (precision.has_subnormals ? precision.digits : 1);
	};
	return destination.radix == source.radix &&
	       destination.digits >= source.digits &&
	       destination.min_exponent <= source.min_exponent &&
	       destination.max_exponent >= source.max_exponent &&
	       minimum(destination) <= minimum(source);
}

// Called only after exact widening and all conversion payload/work have been
// admitted. Factories retain their invariants. Rebuilding derived values may
// differ from widening their canonical stored values, which is unsupported.
template <critical_point::interval_real Destination,
          critical_point::interval_real Source>
[[nodiscard]] auto promote_request(ToleranceRequest<Source> const& source)
		-> std::expected<ToleranceRequest<Destination>, Failure> {
	auto const& original = source.construction();
	auto const& options = original.options();
	auto promoted = ToleranceOptions<Destination>{
			.construction = {
					.degree = options.degree,
					.physical_domain = {
							static_cast<Destination>(options.physical_domain.lower_unchecked()),
							static_cast<Destination>(options.physical_domain.upper_unchecked())},
					.normalization = static_cast<Destination>(options.normalization),
					.strict_slack = static_cast<Destination>(options.strict_slack),
					.required_contractivity_margin =
							static_cast<Destination>(options.required_contractivity_margin),
					.parity = options.parity,
					.max_result_bytes = options.max_result_bytes},
			.criterion = {
					.tolerance = static_cast<Destination>(source.criterion().tolerance),
					.evidence = source.criterion().evidence,
					.norm = source.criterion().norm,
					.samples_per_interval = source.criterion().samples_per_interval},
			.limits = source.limits(),
			.degree_step = source.degree_step(),
			.retention = source.retention(),
			.retain_history = source.retain_history(),
			.degree_schedule = source.degree_schedule()};
	promoted.construction.fitting_set.reserve(original.fitting_set().size());
	std::ranges::transform(
			original.fitting_set(),
			std::back_inserter(promoted.construction.fitting_set),
			[](auto const& interval) {
				return critical_point::interval_t<Destination>{
						static_cast<Destination>(interval.lower_unchecked()),
						static_cast<Destination>(interval.upper_unchecked())};
			});
	auto result = ToleranceRequest<Destination>::create(std::move(promoted));
	if (!result) {
		return std::unexpected(result.error());
	}
	auto const& mapped = result->construction();
	if (mapped.output_scale() !=
	        static_cast<Destination>(original.output_scale()) ||
	    mapped.domain_map().center() !=
	        static_cast<Destination>(original.domain_map().center()) ||
	    mapped.domain_map().scale() !=
	        static_cast<Destination>(original.domain_map().scale())) {
		return std::unexpected(Failure{.code = FailureCode::unsupported_request});
	}
	return result;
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
          typename Method,
          critical_point::interval_real Real,
          typename Function,
          typename Allocator,
          typename Outcome>
	requires hpx::traits::is_two_way_executor_v<Executor> &&
	         ResourcePlannedConstructor<Method, Executor,
	                                   std::remove_cvref_t<Function>, Real>
auto run_tolerance_search(
		Executor executor,
		Method const& method,
		Function&& function,
		ToleranceRequest<Real> const& request,
		Allocator const& allocate,
		Outcome& outcome,
		std::size_t additional_bytes = 0,
		std::optional<std::size_t> total_history_capacity = std::nullopt) -> void {
	outcome.failure.reset();
	auto fail = [&](Failure failure) { outcome.failure = std::move(failure); };
	auto const& original = request.construction();
	auto const retain_last = request.retention() != CandidateRetention::none;
	auto const retain_best =
			request.retention() == CandidateRetention::last_and_best;
	auto const maximum = static_cast<std::size_t>(request.limits().max_degree);
	auto const step = static_cast<std::size_t>(request.degree_step());
	auto degree = static_cast<std::size_t>(original.degree());
	if (!method.supports(original)) {
		return fail(Failure{.code = FailureCode::unsupported_request});
	}
	if constexpr (std::same_as<Method, CertifiedRemez<Real>>) {
		if (method.config.verbose()) {
			return fail(Failure{.code = FailureCode::unsupported_request});
		}
	}
	using Size = remez::detail::ResourceSize;
	// The validated step is positive. Guard subtraction for an empty schedule,
	// then check its count and byte products before reserving any storage.
	auto const history_capacity =
			total_history_capacity ? Size{*total_history_capacity}
			: request.retain_history()
			    ? degree_schedule_count(degree, maximum, step, request.degree_schedule())
			    : Size{0};
	auto const history_bytes =
			request.retain_history()
	        ? history_capacity *
	                  sizeof(typename std::remove_cvref_t<
	                         decltype(outcome.history)>::value_type) +
	              sizeof(outcome.history)
	        : Size{0};
	for (;;) {
		if (degree > maximum) {
			return fail(
					detail::search_resource_failure(Resource::degree, degree, maximum));
		}
		auto plan =
				constructor_resources(method, original, static_cast<int>(degree));
		if (!plan) {
			return fail(std::move(plan.error()));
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
		auto const retained = retained_payload(outcome);
		auto const peak = retained + plan->peak_bytes + result_bytes + fitting +
		                  sizeof(FixedDegreeRequest<Real>) + sample_bytes +
		                  history_bytes + additional_bytes;
		// Validation, best selection and fixed-arity history recording are prepaid.
		auto const work = Size{outcome.charged_work} + plan->work_units +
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
			// A complete numerical polynomial may survive an unmet producer
			// contract. Publish its owner before stopping, without evaluating a
			// fitting criterion or replacing a previously observed best owner.
			// Remez optimizer termination remains independent of this metadata.
			if (candidate->completion_failure())
				return fail(*candidate->completion_failure());
			auto observation =
					detail::observe_criterion(*candidate, function, request.criterion());
			if (!observation) {
				return fail(std::move(observation.error()));
			}
			if (retain_last) {
				assign_observation(outcome.last_error, *observation);
			}
			auto const error = observation_value(*observation);
			if (retain_best &&
			    (!outcome.best_error ||
			     error < observation_value(*outcome.best_error))) {
				outcome.best = *candidate;
				assign_observation(outcome.best_error, *observation);
			}
			auto const accepted = error <= request.criterion().tolerance;
			if (request.retain_history()) {
				// Capacity for every possible degree was admitted and reserved before
				// production. Record directly into that buffer without another owner.
				static_assert(
						std::is_nothrow_default_constructible_v<AttemptRecord<Real>>);
				static_assert(
						std::is_nothrow_copy_assignable_v<CriterionObservation<Real>>);
				auto& record =
						select_history_record<Real>(outcome.history.emplace_back());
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
				assign_observation(outcome.accepted_error, *observation);
				return;
			}
		} catch (std::bad_alloc const&) {
			return fail(Failure{.code = FailureCode::allocation_failure});
		} catch (std::length_error const&) {
			return fail(Failure{.code = FailureCode::allocation_failure});
		}
		auto next = next_degree(degree, step, request.degree_schedule());
		if (!next) {
			return fail(Failure{.code = FailureCode::resource_overflow});
		}
		degree = *next;
	}
}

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
	run_tolerance_search(std::move(executor), method,
	                     std::forward<Function>(function), request, allocate,
	                     outcome);
	return outcome;
}

[[nodiscard]] inline auto permits_retry(Failure const& failure) noexcept -> bool {
	return failure.code == FailureCode::nonconvergence ||
	       (failure.code == FailureCode::resource_limit && failure.exhausted &&
	        failure.exhausted->resource == Resource::degree);
}

template <typename Executor,
          typename Method,
          typename Function,
          critical_point::interval_real Real,
          typename Allocator,
          typename Outcome>
auto run_native_search(Executor executor,
                       Method const& method,
                       Function const& function,
                       ToleranceRequest<Real> const& request,
                       Allocator const& allocate,
                       Outcome& outcome,
                       std::size_t history_capacity) -> void {
	using Native = typename Method::real_type;
	auto const records = sizeof(outcome.outcomes);
	if constexpr (std::same_as<Native, Real>) {
		run_tolerance_search(executor, method, function, request, allocate, outcome,
		                     records, history_capacity);
	} else {
		using Size = remez::detail::ResourceSize;
		using Promoted = std::expected<ToleranceRequest<Native>, Failure>;
		using Fixed = std::expected<FixedDegreeRequest<Native>, Failure>;
		auto const intervals = Size{request.construction().fitting_set().size()};
		auto const fitting = intervals * sizeof(critical_point::interval_t<Native>);
		auto const history =
				request.retain_history()
				    ? Size{history_capacity} *
				              sizeof(typename Outcome::history_record_type) +
				          sizeof(outcome.history)
				    : Size{0};
		// Factories move one fitting buffer through their option/request values.
		// Conservatively count their coexisting descriptors and return envelopes.
		auto const conversion =
				fitting + Size{4} * sizeof(ToleranceOptions<Native>) +
				Size{3} * sizeof(Promoted) + Size{2} * sizeof(Fixed);
		auto const peak = retained_payload(outcome) + records + history + conversion;
		auto const live_request = fitting + sizeof(Promoted) + records;
		// Fixed scalar-field, map, criterion and factory visits plus interval
		// endpoint conversion and validation. No candidate coefficients convert.
		auto const work = Size{outcome.charged_work} + 32U + Size{8} * intervals;
		if (!peak.value || !live_request.value || !work.value) {
			outcome.failure = Failure{.code = FailureCode::resource_overflow};
			return;
		}
		if (*work.value > request.limits().max_work) {
			outcome.failure = search_resource_failure(
					Resource::logical_work, *work.value, request.limits().max_work);
			return;
		}
		if (*peak.value > request.limits().max_resident_bytes) {
			outcome.failure = search_resource_failure(
					Resource::modeled_bytes, *peak.value,
					request.limits().max_resident_bytes);
			return;
		}
		outcome.charged_work = *work.value;
		outcome.planned_peak_bytes =
				std::max(outcome.planned_peak_bytes, *peak.value);
		auto promoted = promote_request<Native>(request);
		if (!promoted) {
			outcome.failure = std::move(promoted.error());
			return;
		}
		run_tolerance_search(executor, method, function, *promoted, allocate, outcome,
		                     *live_request.value, history_capacity);
	}
}

template <typename Executor,
          typename... Methods,
          critical_point::interval_real Real,
          typename Function,
          typename Allocator>
	requires hpx::traits::is_two_way_executor_v<Executor> &&
	         (sizeof...(Methods) > 0) &&
	         (detail::ResourcePlannedConstructor<
							Methods, Executor, std::remove_cvref_t<Function>,
							typename Methods::real_type> && ...)
[[nodiscard]] auto approximate_tolerance(
		Executor executor,
		std::tuple<Methods...> const& strategy,
		Function&& function,
		ToleranceRequest<Real> const& request,
		Allocator const& allocate)
		-> StrategyResult<Real, typename Methods::real_type...> {
	auto outcome = StrategyResult<Real, typename Methods::real_type...>{};
	outcome.criterion = request.criterion();
	using Size = remez::detail::ResourceSize;
	auto const first = static_cast<std::size_t>(request.construction().degree());
	auto const maximum = static_cast<std::size_t>(request.limits().max_degree);
	auto const count = request.retain_history()
	                       ? degree_schedule_count(first, maximum,
	                             static_cast<std::size_t>(request.degree_step()),
	                             request.degree_schedule()) * sizeof...(Methods)
	                       : Size{0};
	if (!count.value) {
		outcome.failure = Failure{.code = FailureCode::resource_overflow};
		return outcome;
	}
	auto previous_precision = ScalarPrecision::of<Real>();
	auto invoke = [&](auto const& method) {
		if (outcome.result ||
		    (outcome.failure && !detail::permits_retry(*outcome.failure))) {
			return;
		}
		using Method = std::remove_cvref_t<decltype(method)>;
		auto& record = outcome.outcomes[outcome.stage_count++];
		record.method = Method::name;
		using Native = typename Method::real_type;
		record.precision = ScalarPrecision::of<Native>();
		record.precision_digits = record.precision.digits;
		auto const preceding_attempts = outcome.attempts;
		try {
			if (!detail::covers_precision(record.precision, previous_precision)) {
				outcome.failure = Failure{.code = FailureCode::unsupported_request};
			} else {
				previous_precision = record.precision;
				if constexpr (requires { method.make_session(); }) {
					// Nonallocating per-stage state is included in each plan.
					// Destroy it before a retry or another top-level invocation.
					auto session = method.make_session();
					using Session = decltype(session);
					static_assert(std::same_as<typename Session::real_type, Native>);
					static_assert(Session::name == Method::name);
					static_assert(
							ResourcePlannedConstructor<
									Session, Executor, std::remove_cvref_t<Function>, Native>);
					detail::run_native_search(executor, session, function, request,
					                          allocate, outcome, *count.value);
				} else {
					detail::run_native_search(executor, method, function, request,
					                          allocate, outcome, *count.value);
				}
			}
		} catch (std::bad_alloc const&) {
			outcome.failure = Failure{.code = FailureCode::allocation_failure};
		} catch (std::length_error const&) {
			outcome.failure = Failure{.code = FailureCode::allocation_failure};
		} catch (...) {
			outcome.failure = Failure{.code = FailureCode::construction_failure};
		}
		record.producer_attempts = outcome.attempts - preceding_attempts;
		record.failure = outcome.failure;
		record.accepted = outcome.result.has_value();
	};
	std::apply([&](auto const&... methods) { (invoke(methods), ...); }, strategy);
	return outcome;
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

/**
 * Explicitly try concrete methods in tuple order. Each method names real_type,
 * implements the fixed-degree constructor and complete-candidate interfaces,
 * and supplies supports(request) and resource_plan(original_request, degree).
 * A plan is an expected value with size_t work_units and peak_bytes, or Failure;
 * it must cover all producer work and simultaneously live producer payload.
 * CertifiedRemez uses the built-in audited resource plan.
 * An optional nonallocating make_session() returns a constructor with the same
 * real_type and name for this stage only. Its plan includes its retained state;
 * that state is destroyed before another method or top-level invocation starts.
 *
 * Only numerical nonconvergence or exhaustion of a method's degree schedule
 * permits the next method. All other typed failures stop the strategy. Every
 * method receives the original interpretation and shared resource limits.
 * Compact outcomes and optional history are admitted before production; later
 * failure preserves previously committed candidate ownership without copies.
 *
 * Native precision may stay the same or increase in significand and range.
 * Promotion is prepaid and preserves the original criterion, fitting set,
 * normalization/slack and required margin. A changed stored affine map or
 * output scale is unsupported and stops before the target is called. Results,
 * retained candidates, observations and history keep their native precision;
 * no coefficient narrowing or transfer of evidence to rounded coefficients
 * occurs. The callable must represent the same mathematical target at every
 * selected precision.
 */
template <typename Executor,
          typename... Methods,
          critical_point::interval_real Real,
          typename Function>
	requires hpx::traits::is_two_way_executor_v<Executor> &&
	         (sizeof...(Methods) > 0) &&
	         (detail::ResourcePlannedConstructor<
							Methods, Executor, std::remove_cvref_t<Function>,
							typename Methods::real_type> && ...)
[[nodiscard]] auto approximate_tolerance(
		Executor executor,
		std::tuple<Methods...> const& strategy,
		Function&& function,
		ToleranceRequest<Real> const& request)
		-> StrategyResult<Real, typename Methods::real_type...> {
	return detail::approximate_tolerance(
			std::move(executor), strategy, std::forward<Function>(function), request,
			qsp_tools::detail::SharedOwnerAllocator{});
}

}  // namespace qsp_tools::approximation
