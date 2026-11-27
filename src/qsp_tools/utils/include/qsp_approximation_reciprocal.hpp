#pragma once

#include "qsp_approximation_filters.hpp"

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

// Combine physical and output scaling before restoring the binary exponent.
// Finite coefficients must not overflow or underflow merely because the raw
// inverse or a separately formed scale/radius lies outside the native range.
template <typename Real>
[[nodiscard]] auto reciprocal_scaled_coefficient(Real coefficient,
                                                 Real scale,
                                                 Real radius,
                                                 Real gap = Real{1}) -> Real {
	auto coefficient_exponent = 0, scale_exponent = 0;
	auto radius_exponent = 0, gap_exponent = 0;
	auto const coefficient_fraction =
			std::frexp(coefficient, &coefficient_exponent);
	auto const scale_fraction = std::frexp(scale, &scale_exponent);
	auto const radius_fraction = std::frexp(radius, &radius_exponent);
	auto const gap_fraction = std::frexp(gap, &gap_exponent);
	return std::ldexp(
			coefficient_fraction * scale_fraction / (radius_fraction * gap_fraction),
			coefficient_exponent + scale_exponent - radius_exponent - gap_exponent);
}

// Sunderhauf et al., Theorem 1: F_j=(-r)^j T_j(t), where
// t=(T_2-gap^2)/(1-gap^2). The bounded multiplier -2rt avoids forming the
// exponentially large T_j(t(0)). This computes rounded coefficients, not a
// minimax certificate for the stored polynomial.
template <typename Real>
[[nodiscard]] auto reciprocal_explicit_coefficients(int degree,
                                                    Real gap,
                                                    Real radius,
                                                    Real scale)
		-> Eigen::VectorX<Real> {
	auto const n = (degree + 1) / 2;
	auto const count = static_cast<std::size_t>(degree) + 2;
	auto previous = std::vector<Real>(count, Real{});
	auto current = previous, next = previous;
	previous[0] = Real{1};
	auto const square = gap * gap;
	auto const denominator = (Real{1} + gap) * (Real{1} + gap);
	auto const r = (Real{1} - gap) / (Real{1} + gap);
	current[0] = square / denominator;
	current[2] = -Real{1} / denominator;
	for (int j = 2; j <= n; ++j) {
		std::ranges::fill(next, Real{});
		for (std::size_t k = 0; k <= static_cast<std::size_t>(2 * (j - 1));
		     k += 2) {
			next[k] +=
					Real{2} * square / denominator * current[k] - r * r * previous[k];
			next[k + 2] -= current[k] / denominator;
			next[k > 2 ? k - 2 : 2 - k] -= current[k] / denominator;
		}
		previous.swap(current);
		current.swap(next);
	}
	auto coefficients = Eigen::VectorX<Real>::Zero(degree + 1).eval();
	auto following = Real{};
	// The nonconstant even coefficients uniquely determine the odd quotient
	// [1-C(F_n-r^2 F_(n-1))]/y. Never divide cancelling point values near y=0.
	// Recur gap times that quotient, keeping the large inverse-gap factor out
	// until it can be combined with the physical radius and output scale.
	for (int k = degree + 1; k >= 2; k -= 2) {
		auto const index = static_cast<std::size_t>(k);
		following =
				-denominator * (current[index] - r * r * previous[index]) - following;
		coefficients[k - 1] =
				reciprocal_scaled_coefficient(following, scale, radius, gap);
	}
	return coefficients;
}

template <typename Real>
struct ReciprocalWindowCoefficients final {
	Eigen::VectorX<Real> coefficients;
	Real stored_window_l1_upper;
};

// Full Martyn inverse g_b(y)=(1-(1-y^2)^b)/y times the finite erf high-pass
// window. The retained L1 bound covers the stored window only, including its
// transition bands; it is not a bound on the rounded product or its disc lift.
template <typename Real>
[[nodiscard]] auto reciprocal_windowed_coefficients(int degree,
                                                    Real gap,
                                                    Real radius,
                                                    Real scale,
                                                    int window_degree,
                                                    Real smoothing)
		-> std::expected<ReciprocalWindowCoefficients<Real>, Failure> {
	auto const inverse_degree = degree - window_degree;
	auto const b = (inverse_degree + 1) / 2;
	auto probabilities =
			std::vector<Real>(static_cast<std::size_t>(b) + 1, Real{});
	probabilities[0] = Real{1};
	// Stable binomial probabilities and their complete tails, without factorials.
	for (int j = 1; j <= b; ++j)
		probabilities[0] *= static_cast<Real>(2 * j - 1) / static_cast<Real>(2 * j);
	for (int j = 1; j <= b; ++j)
		probabilities[static_cast<std::size_t>(j)] =
				probabilities[static_cast<std::size_t>(j - 1)] *
				static_cast<Real>(b - j + 1) / static_cast<Real>(b + j);
	auto inverse =
			std::vector<Real>(static_cast<std::size_t>(inverse_degree) + 1, Real{});
	auto tail = Real{};
	for (int j = b - 1; j >= 0; --j) {
		tail += probabilities[static_cast<std::size_t>(j + 1)];
		inverse[static_cast<std::size_t>(2 * j + 1)] =
				(j % 2 == 0 ? Real{4} : Real{-4}) * tail;
	}
	auto const half_width = Real{0.75} * gap;
	auto window = filter_erf_coefficients(window_degree + 1,
	                                      smoothing * (Real{1} + half_width));
	window = filter_affine(window, Real{1} / (Real{1} + half_width),
	                       half_width / (Real{1} + half_width));
	window.resize(static_cast<std::size_t>(window_degree) + 1);
	window[0] = Real{1} - window[0];
	for (std::size_t j = 1; j < window.size(); ++j)
		window[j] = j % 2 == 0 ? -window[j] : Real{};
	// RN addition followed by one representable step upward encloses each exact
	// nonnegative sum. W/L is bounded, with compensating amplitude L in g_b L;
	// the product g_b W and the requested normalization remain unchanged.
	auto l1 = Real{};
	for (auto value : window)
		l1 = std::nextafter(l1 + std::abs(value),
		                    std::numeric_limits<Real>::infinity());
	if (!std::isfinite(l1) || !(l1 > Real{}))
		return std::unexpected(Failure{.code = FailureCode::construction_failure});
	auto coefficients = Eigen::VectorX<Real>::Zero(degree + 1).eval();
	for (std::size_t j = 1; j < inverse.size(); j += 2)
		for (std::size_t k = 0; k < window.size(); k += 2) {
			auto const value = Real{0.5} * inverse[j] * window[k];
			coefficients[static_cast<Eigen::Index>(j + k)] += value;
			coefficients[static_cast<Eigen::Index>(j > k ? j - k : k - j)] += value;
		}
	for (Eigen::Index j = 1; j < coefficients.size(); j += 2)
		coefficients[j] =
				reciprocal_scaled_coefficient(coefficients[j], scale, radius);
	return ReciprocalWindowCoefficients<Real>{std::move(coefficients), l1};
}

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
