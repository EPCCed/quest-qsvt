#pragma once

#include "qsp_approximation_filters.hpp"
#include "qsp_utils_export.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <ranges>
#include <vector>

namespace qsp_tools::approximation {

/** Physical inverse 1/x, promised only outside the central gap (-gap,gap). */
template <critical_point::interval_real Real>
struct ReciprocalTarget final {
	Real gap{};
	[[nodiscard]] auto operator()(Real x) const noexcept -> Real {
		return Real{1} / x;
	}
};

/** Independent producer limits; result ownership is accounted separately. */
struct ReciprocalLimits final {
	/** The supported stable-basis construction has a fixed ceiling of 511. */
	int max_degree{511};
	std::size_t max_work{std::size_t{1} << 30U};
	std::size_t max_workspace_bytes{std::size_t{1} << 30U};
};

/** @cond INTERNAL */
namespace detail {
template <typename Real>
struct ReciprocalMapping final {
	Real gap;
	Real radius;
};

template <critical_point::interval_real Real>
[[nodiscard]] auto reciprocal_mapping(ReciprocalTarget<Real> const& target,
                                      FixedDegreeRequest<Real> const& request)
		-> std::expected<ReciprocalMapping<Real>, Failure> {
	auto const radius = request.domain_map().scale();
	if (!std::isfinite(target.gap) || !(target.gap > Real{}) ||
	    !(target.gap < radius) || !(request.options().strict_slack > Real{}))
		return std::unexpected(Failure{.code = FailureCode::invalid_request});
	if (request.domain_map().center() != Real{})
		return std::unexpected(Failure{.code = FailureCode::unsupported_request});
	auto const fitting = request.fitting_set();
	if (fitting.size() != 2 || fitting[0].upper_unchecked() > -target.gap ||
	    fitting[1].lower_unchecked() < target.gap)
		return std::unexpected(Failure{.code = FailureCode::invalid_request});
	auto const gap = target.gap / radius;
	if (!(gap > Real{}) || !(gap < Real{1}))
		return std::unexpected(Failure{.code = FailureCode::unsupported_request});
	return ReciprocalMapping<Real>{gap, radius};
}

template <typename Real>
[[nodiscard]] QSP_UTILS_EXPORT auto reciprocal_scaled_coefficient(
		Real coefficient, Real scale, Real radius, Real gap = Real{1}) -> Real;

// Sunderhauf et al., Theorem 1: F_j=(-r)^j T_j(t), where
// t=(T_2-gap^2)/(1-gap^2). The bounded multiplier -2rt avoids forming the
// exponentially large T_j(t(0)). This computes rounded coefficients, not a
// minimax certificate for the stored polynomial.
template <typename Real>
[[nodiscard]] QSP_UTILS_EXPORT auto reciprocal_explicit_coefficients(
		int degree, Real gap, Real radius, Real scale) -> Eigen::VectorX<Real>;

template <typename Real>
struct ReciprocalWindowCoefficients final {
	Eigen::VectorX<Real> coefficients;
	Real stored_window_l1_upper;
};

// Full Martyn inverse g_b(y)=(1-(1-y^2)^b)/y times the finite erf high-pass
// window. The retained L1 bound covers the stored window only, including its
// transition bands; it is not a bound on the rounded product or its disc lift.
template <typename Real>
[[nodiscard]] QSP_UTILS_EXPORT auto reciprocal_windowed_coefficients(
		int degree,
		Real gap,
		Real radius,
		Real scale,
		int window_degree,
		Real smoothing)
		-> std::expected<ReciprocalWindowCoefficients<Real>, Failure>;

template <typename Derived, critical_point::interval_real Real, bool Windowed>
struct ReciprocalOperations {
	using real_type = Real;
	static constexpr std::string_view name =
			Windowed ? "windowed_inverse" : "sunderhauf_reciprocal";
	[[nodiscard]] static auto supports(
			FixedDegreeRequest<Real> const& request) noexcept -> bool {
		return request.degree() >= 1 && request.degree() % 2 == 1 &&
		       (request.options().parity == ParityRequirement::odd ||
		        request.options().parity == ParityRequirement::unrestricted) &&
		       request.domain_map().center() == Real{};
	}
	[[nodiscard]] auto resource_plan(FixedDegreeRequest<Real> const&,
	                                 int degree) const
			-> std::expected<ConstructionResources, Failure> {
		auto const& strategy = static_cast<Derived const&>(*this);
		auto const& limits = strategy.limits;
		if (limits.max_degree < 0)
			return std::unexpected(Failure{.code = FailureCode::invalid_request});
		if (degree < 1 || degree % 2 != 1)
			return std::unexpected(Failure{.code = FailureCode::unsupported_request});
		if constexpr (Windowed) {
			if (strategy.window_degree < 2 || strategy.window_degree % 2 != 0 ||
			    strategy.window_degree >= degree ||
			    !std::isfinite(strategy.smoothing) || !(strategy.smoothing > Real{}))
				return std::unexpected(Failure{.code = FailureCode::invalid_request});
		}
		auto const ceiling = std::min(limits.max_degree, 511);
		if (degree > ceiling)
			return std::unexpected(search_resource_failure(
					Resource::degree, static_cast<std::size_t>(degree),
					static_cast<std::size_t>(ceiling)));
		// The fixed ceiling makes these expressions range-safe for 32-bit size_t.
		// Sixteen scalar arrays cover inverse tails, the shared affine workspace
		// and product storage. Bessel work includes its bounded per-order cap.
		auto const count = static_cast<std::size_t>(degree) + 2;
		auto const plan = ConstructionResources{
				.work_units = 16 * count * count + (Windowed ? 100000 * count : 0),
				.peak_bytes = 16 * count * sizeof(Real) +
				              16 * sizeof(std::vector<Real>) +
				              sizeof(ReciprocalMapping<Real>) +
				              sizeof(NumericalConstruction<Real>) +
				              sizeof(ReciprocalWindowCoefficients<Real>)};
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
			ScaledTarget<ReciprocalTarget<Real>, Real> const& function,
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
									 auto result = [&]()
											 -> std::expected<NumericalConstruction<Real>, Failure> {
										 auto mapping =
												 reciprocal_mapping(function.function, request);
										 if (!mapping)
											 return std::unexpected(mapping.error());
										 if constexpr (Windowed) {
											 auto const& strategy =
													 static_cast<Derived const&>(*this);
											 auto const effective =
													 strategy.smoothing *
													 (Real{1} + Real{0.75} * mapping->gap);
											 auto const beta_limit =
													 std::min(Real{512},
													          std::log(std::numeric_limits<Real>::max()) -
													              Real{4});
											 if (!std::isfinite(effective) || effective > Real{32} ||
											     Real{0.5} * effective * effective > beta_limit)
												 return std::unexpected(
														 Failure{.code = FailureCode::unsupported_request});
											 auto product = reciprocal_windowed_coefficients(
													 request.degree(), mapping->gap, mapping->radius,
													 request.output_scale(), strategy.window_degree,
													 strategy.smoothing);
											 if (!product)
												 return std::unexpected(product.error());
											 return NumericalConstruction<Real>{
													 .coefficients = std::move(product->coefficients)};
										 } else {
											 return NumericalConstruction<Real>{
													 .coefficients = reciprocal_explicit_coefficients(
															 request.degree(), mapping->gap, mapping->radius,
															 request.output_scale())};
										 }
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
			ScaledTarget<ReciprocalTarget<Real>, Real> const& function,
			FixedDegreeRequest<Real> const& request) const
			-> std::expected<NumericalConstruction<Real>, Failure> {
		return construct_candidate(executor, function, request);
	}
};
}  // namespace detail
/** @endcond */

/** Explicit odd reciprocal from Sunderhauf et al., Theorem 1.
 * Accepts ReciprocalTarget on two gapped fitting intervals in a centered map.
 * The exact formula's minimax theorem does not certify stored coefficients. */
template <critical_point::interval_real Real>
struct SunderhaufReciprocal final
    : detail::ReciprocalOperations<SunderhaufReciprocal<Real>, Real, false> {
	ReciprocalLimits limits{};
};

/** Full finite Martyn inverse times a finite integrated-Gaussian high-pass
 * window. The stored window's coefficient L1 guard does not replace admission
 * of the actual product. Accepts ReciprocalTarget in a centered physical map.
 */
template <critical_point::interval_real Real>
struct WindowedInverse final
    : detail::ReciprocalOperations<WindowedInverse<Real>, Real, true> {
	/** Even degree >=2 and less than the requested odd total degree. */
	int window_degree{4};
	/** Smoothing in the standard coordinate; the mapped erf value is capped. */
	Real smoothing{Real{2}};
	ReciprocalLimits limits{};
};

}  // namespace qsp_tools::approximation
