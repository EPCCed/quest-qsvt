#pragma once

#include "qsp_approximation_search.hpp"
#include "qsp_utils_export.hpp"

#include <algorithm>
#include <cfenv>
#include <cmath>
#include <numbers>
#include <ranges>
#include <type_traits>
#include <vector>

namespace qsp_tools::approximation {

/** Physical sign target with a transition band of the given full width. */
template <critical_point::interval_real Real>
struct SignTarget final {
	Real center{};
	Real transition_width{};
	[[nodiscard]] auto operator()(Real x) const noexcept -> Real {
		return x < center ? Real{-1} : Real{1};
	}
};

/** Physical central-pass window; transition_width is the full edge-band width.
 */
template <critical_point::interval_real Real>
struct WindowTarget final {
	Real center{};
	Real half_width{};
	Real transition_width{};
	[[nodiscard]] auto operator()(Real x) const noexcept -> Real {
		return std::abs(x - center) < half_width ? Real{1} : Real{};
	}
};

/** Isolated unit target at center, with unwanted spectrum at distance >= gap.
 */
template <critical_point::interval_real Real>
struct IsolatedTarget final {
	Real center{};
	Real gap{};
	[[nodiscard]] auto operator()(Real x) const noexcept -> Real {
		return x == center ? Real{1} : Real{};
	}
};

/** Independent producer limits; the modelled workspace excludes result
 * ownership. */
struct AnalyticFilterLimits final {
	/** The supported numerical construction also has a fixed ceiling of 512. */
	int max_degree{512};
	std::size_t max_work{std::size_t{1} << 30U};
	std::size_t max_workspace_bytes{std::size_t{1} << 30U};
};

/** @cond INTERNAL */
namespace detail {
enum class FilterFormula : std::uint8_t {
	erf_sign,
	erf_window,
	gaussian_sign,
	gaussian_window,
	lin_tong
};
template <FilterFormula Formula>
inline constexpr auto filter_window = Formula == FilterFormula::erf_window ||
                                      Formula == FilterFormula::gaussian_window;
template <FilterFormula Formula>
inline constexpr auto filter_erf =
		Formula == FilterFormula::erf_sign || Formula == FilterFormula::erf_window;
template <FilterFormula Formula>
inline constexpr auto filter_even =
		filter_window<Formula> || Formula == FilterFormula::lin_tong;

template <FilterFormula Formula, typename Real>
using FilterTarget =
		std::conditional_t<Formula == FilterFormula::lin_tong,
		                   IsolatedTarget<Real>,
		                   std::conditional_t<filter_window<Formula>,
		                                      WindowTarget<Real>,
		                                      SignTarget<Real>>>;

template <FilterFormula Formula>
[[nodiscard]] consteval auto filter_name() -> std::string_view {
	if constexpr (Formula == FilterFormula::erf_sign)
		return "erf_sign";
	if constexpr (Formula == FilterFormula::erf_window)
		return "erf_window";
	if constexpr (Formula == FilterFormula::gaussian_sign)
		return "rule_gaussian_sign";
	if constexpr (Formula == FilterFormula::gaussian_window)
		return "rule_gaussian_window";
	return "lin_tong_isolated";
}

template <typename Real>
[[nodiscard]] QSP_UTILS_EXPORT auto filter_affine(std::vector<Real> const& input,
                                                  Real slope,
                                                  Real offset)
		-> std::vector<Real>;

template <typename Real>
[[nodiscard]] QSP_UTILS_EXPORT auto filter_erf_coefficients(int degree,
                                                            Real smoothing)
		-> std::vector<Real>;

template <typename Real>
[[nodiscard]] QSP_UTILS_EXPORT auto filter_isolated_coefficients(int degree,
                                                                 Real gap)
		-> std::vector<Real>;

template <typename Real>
struct FilterMapping final {
	Real slope, offset, half_width, gap;
};

template <FilterFormula Formula, critical_point::interval_real Real>
[[nodiscard]] auto filter_mapping(FilterTarget<Formula, Real> const& target,
                                  FixedDegreeRequest<Real> const& request,
                                  Real smoothing)
		-> std::expected<FilterMapping<Real>, Failure> {
	auto invalid = [] {
		return std::unexpected(Failure{.code = FailureCode::invalid_request});
	};
	auto unsupported = [] {
		return std::unexpected(Failure{.code = FailureCode::unsupported_request});
	};
	auto const& map = request.domain_map();
	if (!std::isfinite(target.center) || !map.domain().contains(target.center) ||
	    !(request.options().strict_slack > Real{}))
		return invalid();
	if (target.center != map.center() &&
	    request.options().parity != ParityRequirement::unrestricted)
		return unsupported();
	auto const offset_distance = map.center() - target.center;
	auto const radius = map.scale() + std::abs(offset_distance);
	if (!std::isfinite(radius) || !(radius > Real{}))
		return unsupported();
	auto result = FilterMapping<Real>{map.scale() / radius,
	                                  offset_distance / radius, Real{}, Real{}};
	using Interval = critical_point::interval_t<Real>;
	auto const center = Interval::point(target.center);
	auto const fitting = request.fitting_set();
	if constexpr (Formula == FilterFormula::lin_tong) {
		if (!std::isfinite(target.gap) || !(target.gap > Real{}) ||
		    !(target.gap < radius))
			return invalid();
		{
			// No executor submission or suspension while the thread is upward.
			auto upward = critical_point::qi::scoped_rounding::create();
			if (!upward)
				return std::unexpected(Failure{
						.code = FailureCode::construction_failure,
						.remez_cause = remez::RemezFailure::DirectedRoundingFailure});
			auto const gap = Interval::point(target.gap);
			if (fitting.size() != 3 ||
			    fitting[0].upper_unchecked() > (center - gap).lower_unchecked() ||
			    fitting[1].lower_unchecked() != target.center ||
			    fitting[1].upper_unchecked() != target.center ||
			    fitting[2].lower_unchecked() < (center + gap).upper_unchecked())
				return invalid();
		}
		if (std::fegetround() != FE_TONEAREST)
			return std::unexpected(
					Failure{.code = FailureCode::construction_failure,
					        .remez_cause = remez::RemezFailure::RoundingModeFailure});
		result.gap = target.gap / radius;
		if (!(result.gap > Real{}) || !(result.gap < Real{1}))
			return unsupported();
	} else {
		if (!std::isfinite(target.transition_width) ||
		    !(target.transition_width > Real{}) ||
		    !(target.transition_width < radius) || !std::isfinite(smoothing) ||
		    !(smoothing > Real{}))
			return invalid();
		if (smoothing > Real{64})
			return unsupported();
		{
			// Restore nearest before forming normalized widths or coefficients.
			auto upward = critical_point::qi::scoped_rounding::create();
			if (!upward)
				return std::unexpected(Failure{
						.code = FailureCode::construction_failure,
						.remez_cause = remez::RemezFailure::DirectedRoundingFailure});
			auto const half_transition =
					Interval::point(target.transition_width) / Interval::point(Real{2});
			if constexpr (filter_window<Formula>) {
				if (!std::isfinite(target.half_width) ||
				    !(target.half_width > half_transition.upper_unchecked()) ||
				    !(target.half_width <
				      (Interval::point(radius) - half_transition).lower_unchecked()))
					return invalid();
				auto const width = Interval::point(target.half_width);
				if (fitting.size() != 3 ||
				    fitting[0].upper_unchecked() >
				        (center - width - half_transition).lower_unchecked() ||
				    fitting[1].lower_unchecked() <
				        (center - width + half_transition).upper_unchecked() ||
				    fitting[1].upper_unchecked() >
				        (center + width - half_transition).lower_unchecked() ||
				    fitting[2].lower_unchecked() <
				        (center + width + half_transition).upper_unchecked())
					return invalid();
			} else {
				if (fitting.size() != 2 ||
				    fitting[0].upper_unchecked() >
				        (center - half_transition).lower_unchecked() ||
				    fitting[1].lower_unchecked() <
				        (center + half_transition).upper_unchecked())
					return invalid();
			}
		}
		if (std::fegetround() != FE_TONEAREST)
			return std::unexpected(
					Failure{.code = FailureCode::construction_failure,
					        .remez_cause = remez::RemezFailure::RoundingModeFailure});
		if constexpr (filter_window<Formula>) {
			result.half_width = target.half_width / radius;
			if (!(result.half_width > Real{}) || !(result.half_width < Real{1}))
				return unsupported();
		}
		if constexpr (filter_erf<Formula>) {
			auto const effective = smoothing * (Real{1} + result.half_width);
			// beta<=512 preserves the binary64 prototype range; the additional
			// native exponent cap keeps the unscaled Bessel factor finite in float.
			auto const beta_limit = std::min(
					Real{512}, std::log(std::numeric_limits<Real>::max()) - Real{4});
			if (effective > Real{32} ||
			    Real{0.5} * effective * effective > beta_limit)
				return unsupported();
		}
	}
	return result;
}

template <FilterFormula Formula, critical_point::interval_real Real>
[[nodiscard]] auto filter_coefficients(int degree,
                                       Real smoothing,
                                       FilterMapping<Real> const& map,
                                       Real scale) -> Eigen::VectorX<Real> {
	auto raw = std::vector<Real>{};
	if constexpr (Formula == FilterFormula::lin_tong) {
		raw = filter_isolated_coefficients(degree, map.gap);
	} else if constexpr (filter_erf<Formula>) {
		raw = filter_erf_coefficients(degree + (filter_window<Formula> ? 1 : 0),
		                              smoothing * (Real{1} + map.half_width));
		if constexpr (filter_window<Formula>) {
			raw = filter_affine(raw, Real{1} / (Real{1} + map.half_width),
			                    map.half_width / (Real{1} + map.half_width));
			// The half difference of the two odd translates is exactly the
			// even part of this translate, not a projection of arbitrary input.
			raw.resize(static_cast<std::size_t>(degree) + 1);
			for (std::size_t j = 1; j < raw.size(); j += 2)
				raw[j] = Real{};
		}
	} else {
		raw.assign(static_cast<std::size_t>(degree) + 1, Real{});
		if constexpr (filter_window<Formula>)
			raw[0] = Real{2} * std::asin(map.half_width) / std::numbers::pi_v<Real>;
		for (int j = filter_window<Formula> ? 2 : 1; j <= degree; j += 2) {
			auto const frequency = static_cast<Real>(j) / smoothing;
			auto const sign = [&] {
				if constexpr (filter_window<Formula>)
					return -std::sin(static_cast<Real>(j) * std::acos(map.half_width));
				else
					return j % 4 == 1 ? Real{1} : Real{-1};
			}();
			raw[static_cast<std::size_t>(j)] =
					Real{4} / std::numbers::pi_v<Real> * sign *
					std::exp(-Real{0.25} * frequency * frequency) / static_cast<Real>(j);
		}
	}
	if (map.slope != Real{1} || map.offset != Real{})
		raw = filter_affine(raw, map.slope, map.offset);
	auto coefficients =
			Eigen::VectorX<Real>(static_cast<Eigen::Index>(raw.size()));
	std::ranges::transform(raw, coefficients.data(),
	                       [scale](Real value) { return scale * value; });
	return coefficients;
}

template <typename Derived,
          critical_point::interval_real Real,
          FilterFormula Formula>
struct FilterOperations {
	using real_type = Real;
	static constexpr std::string_view name = filter_name<Formula>();
	[[nodiscard]] static auto supports(
			FixedDegreeRequest<Real> const& request) noexcept -> bool {
		return degree_supported(request.degree()) &&
		       (request.options().parity == ParityRequirement::unrestricted ||
		        request.options().parity ==
		            (filter_even<Formula> ? ParityRequirement::even
		                                  : ParityRequirement::odd));
	}
	[[nodiscard]] auto resource_plan(FixedDegreeRequest<Real> const&,
	                                 int degree) const
			-> std::expected<ConstructionResources, Failure> {
		auto const& limits = static_cast<Derived const&>(*this).limits;
		if (limits.max_degree < 0)
			return std::unexpected(Failure{.code = FailureCode::invalid_request});
		if (!degree_supported(degree))
			return std::unexpected(Failure{.code = FailureCode::unsupported_request});
		auto const ceiling = std::min(limits.max_degree, 512);
		if (degree > ceiling)
			return std::unexpected(search_resource_failure(
					Resource::degree, static_cast<std::size_t>(degree),
					static_cast<std::size_t>(ceiling)));
		// The fixed degree ceiling makes each integer expression range-safe even
		// for 32-bit size_t. Eight live scalar arrays cover both affine recurrences
		// and the extra odd coefficient for an erf window, excluding the common
		// result owner. Include vector descriptors and mapped parameters even when
		// their small payloads do not dominate. Bessel work includes its bounded
		// per-order iteration cap.
		auto const count = static_cast<std::size_t>(degree) + 2;
		auto const plan = ConstructionResources{
				.work_units =
						8 * count * count + (filter_erf<Formula> ? 100000 * count : 0),
				.peak_bytes = 8 * count * sizeof(Real) + 8 * sizeof(std::vector<Real>) +
				              sizeof(FilterMapping<Real>) +
				              sizeof(NumericalConstruction<Real>)};
		if (plan.work_units > limits.max_work)
			return std::unexpected(search_resource_failure(
					Resource::logical_work, plan.work_units, limits.max_work));
		if (plan.peak_bytes > limits.max_workspace_bytes)
			return std::unexpected(
					search_resource_failure(Resource::modeled_bytes, plan.peak_bytes,
					                        limits.max_workspace_bytes));
		return plan;
	}
	template <typename Executor>
		requires hpx::traits::is_two_way_executor_v<Executor>
	[[nodiscard]] auto construct_candidate(
			Executor const& executor,
			ScaledTarget<FilterTarget<Formula, Real>, Real> const& function,
			FixedDegreeRequest<Real> const& request) const
			-> std::expected<NumericalConstruction<Real>, Failure> {
		if (!supports(request))
			return std::unexpected(Failure{.code = FailureCode::unsupported_request});
		auto plan = resource_plan(request, request.degree());
		if (!plan)
			return std::unexpected(plan.error());
		try {
			return hpx::dataflow(
								 executor,
								 [&]() -> std::expected<NumericalConstruction<Real>, Failure> {
									 auto rounding =
											 remez::detail::NearestRoundingGuard::create();
									 if (!rounding)
										 return std::unexpected(
												 Failure{.code = FailureCode::construction_failure,
												         .remez_cause = rounding.error()});
									 auto const smoothing = [&] {
										 if constexpr (Formula == FilterFormula::lin_tong)
											 return Real{};
										 else
											 return static_cast<Derived const&>(*this).smoothing;
									 }();
									 auto mapping = filter_mapping<Formula>(function.function,
									                                        request, smoothing);
									 auto result = [&]()
											 -> std::expected<NumericalConstruction<Real>, Failure> {
										 if (!mapping)
											 return std::unexpected(mapping.error());
										 return NumericalConstruction<Real>{
												 .coefficients = filter_coefficients<Formula>(
														 request.degree(), smoothing, *mapping,
														 request.output_scale())};
									 }();
									 if (auto restored = rounding->restore(); !restored)
										 return std::unexpected(
												 Failure{.code = FailureCode::construction_failure,
												         .remez_cause = restored.error()});
									 return result;
								 })
			    .get();
		} catch (std::bad_alloc const&) {
			return std::unexpected(Failure{.code = FailureCode::allocation_failure});
		} catch (std::length_error const&) {
			return std::unexpected(Failure{.code = FailureCode::allocation_failure});
		} catch (...) {
			return std::unexpected(
					Failure{.code = FailureCode::construction_failure});
		}
	}
	template <typename Executor>
		requires hpx::traits::is_two_way_executor_v<Executor>
	[[nodiscard]] auto operator()(
			Executor const& executor,
			ScaledTarget<FilterTarget<Formula, Real>, Real> const& function,
			FixedDegreeRequest<Real> const& request) const
			-> std::expected<NumericalConstruction<Real>, Failure> {
		return construct_candidate(executor, function, request);
	}

 private:
	[[nodiscard]] static auto degree_supported(int degree) noexcept -> bool {
		return degree >= (filter_even<Formula> ? 2 : 1) &&
		       degree % 2 == (filter_even<Formula> ? 0 : 1);
	}
};
}  // namespace detail
/** @endcond */

/** Integrated Gaussian sign series (Low--Chuang Eq. 70), accepting SignTarget.
 */
template <critical_point::interval_real Real>
struct ErfSign final
    : detail::FilterOperations<ErfSign<Real>,
                               Real,
                               detail::FilterFormula::erf_sign> {
	/** Smoothing in the normalized filter-family variable; effective value <=32.
	 */
	Real smoothing{Real{2}};
	AnalyticFilterLimits limits{};
};

/** Half difference of shifted integrated-Gaussian series, accepting
 * WindowTarget. */
template <critical_point::interval_real Real>
struct ErfWindow final
    : detail::FilterOperations<ErfWindow<Real>,
                               Real,
                               detail::FilterFormula::erf_window> {
	/** Smoothing; smoothing*(1+normalized half_width) must be <=32. */
	Real smoothing{Real{2}};
	AnalyticFilterLimits limits{};
};

/** Gaussian-damped odd Chebyshev series (Rule Eq. 22), accepting SignTarget. */
template <critical_point::interval_real Real>
struct GaussianSign final
    : detail::FilterOperations<GaussianSign<Real>,
                               Real,
                               detail::FilterFormula::gaussian_sign> {
	/** Smoothing in the normalized family variable, in (0,64]. */
	Real smoothing{Real{2}};
	AnalyticFilterLimits limits{};
};

/** Central-pass complement of Rule Eq. 23, accepting WindowTarget. */
template <critical_point::interval_real Real>
struct GaussianWindow final
    : detail::FilterOperations<GaussianWindow<Real>,
                               Real,
                               detail::FilterFormula::gaussian_window> {
	/** Smoothing in the normalized family variable, in (0,64]. */
	Real smoothing{Real{2}};
	AnalyticFilterLimits limits{};
};

/** Lin--Tong Lemma 2 isolated filter. The ideal raw polynomial has unit peak;
 * stored rounded/scaled coefficients carry no exact-peak or minimax proof. */
template <critical_point::interval_real Real>
struct LinTongIsolated final
    : detail::FilterOperations<LinTongIsolated<Real>,
                               Real,
                               detail::FilterFormula::lin_tong> {
	AnalyticFilterLimits limits{};
};

}  // namespace qsp_tools::approximation
