#pragma once

#include "qsp_approximation_search.hpp"

#include <boost/math/policies/error_handling.hpp>
#include <boost/math/policies/policy.hpp>
#include <boost/math/special_functions/bessel.hpp>
#include <type_traits>

namespace qsp_tools::approximation {

/** The even cosine or odd sine component of exp(-i time H). */
enum class HamiltonianComponent : std::uint8_t { cosine, sine };

/** A component evaluated in physical energy; time retains its sign. */
template <critical_point::interval_real Real, HamiltonianComponent Component>
struct HamiltonianTarget final {
	Real physical_time{};

	/** Preserve wider sample points when an explicit strategy changes precision.
	 */
	template <critical_point::interval_real Scalar>
	[[nodiscard]] auto operator()(Scalar energy) const
			-> std::common_type_t<Real, Scalar> {
		using Common = std::common_type_t<Real, Scalar>;
		auto const argument =
				static_cast<Common>(physical_time) * static_cast<Common>(energy);
		if constexpr (Component == HamiltonianComponent::cosine)
			return std::cos(argument);
		else
			return std::sin(argument);
	}
};

/** Cosine of signed physical time times physical energy. */
template <critical_point::interval_real Real>
using HamiltonianCosine = HamiltonianTarget<Real, HamiltonianComponent::cosine>;
/** Sine of signed physical time times physical energy. */
template <critical_point::interval_real Real>
using HamiltonianSine = HamiltonianTarget<Real, HamiltonianComponent::sine>;

/** Independent producer limits; immutable result ownership is additional. */
struct JacobiAngerOptions final {
	/** Prepaid special-function iteration tariff, not measured FLOPs. */
	std::size_t max_work{std::size_t{1} << 50U};
	/** Coefficient payload and fixed producer state, excluding opaque backend
	 * scratch, allocator bookkeeping and executor runtime storage. */
	std::size_t max_workspace_bytes{std::size_t{1} << 30U};
};

/** @cond INTERNAL */
namespace detail {
// Independent integer-order calls use Boost's stable recurrence selection.
// Disable hidden native-precision promotion and all implicit precision retries.
using JacobiAngerBesselPolicy = boost::math::policies::policy<
		boost::math::policies::promote_float<false>,
		boost::math::policies::promote_double<false>,
		boost::math::policies::max_series_iterations<100000>,
		boost::math::policies::evaluation_error<
				boost::math::policies::throw_on_error>,
		boost::math::policies::overflow_error<
				boost::math::policies::throw_on_error>,
		boost::math::policies::domain_error<boost::math::policies::throw_on_error>,
		boost::math::policies::underflow_error<
				boost::math::policies::throw_on_error>,
		boost::math::policies::denorm_error<boost::math::policies::throw_on_error>>;
}  // namespace detail
/** @endcond */

/**
 * Fixed-degree Jacobi-Anger construction on the physical interval
 * [-alpha,alpha]. The stored Chebyshev variable is energy/alpha, so effective
 * time is alpha*time. The supplied target must be HamiltonianCosine or
 * HamiltonianSine. Coefficients retain degree+1 entries and structural parity
 * zeros; no tail accuracy is promised. Construction is numerical and never
 * supplies a uniform certificate. Nonconvergence reports unresolved
 * time/coefficient precision, including |alpha*time| > 2^20, product underflow,
 * or zero/subnormal Bessel coefficients. Computation uses nearest rounding and
 * restores the executing thread's mode.
 */
template <critical_point::interval_real Real>
struct JacobiAnger final {
	using real_type = Real;
	static constexpr std::string_view name = "jacobi_anger_fixed";
	JacobiAngerOptions options;

	[[nodiscard]] auto supports(FixedDegreeRequest<Real> const& request) const
			-> bool {
		auto const& map = request.domain_map();
		auto const& domain = map.domain();
		auto const fitting = request.fitting_set();
		return map.center() == Real{} && domain.lower_unchecked() == -map.scale() &&
		       domain.upper_unchecked() == map.scale() && fitting.size() == 1 &&
		       fitting[0].lower_unchecked() == domain.lower_unchecked() &&
		       fitting[0].upper_unchecked() == domain.upper_unchecked();
	}

	[[nodiscard]] auto resource_plan(FixedDegreeRequest<Real> const& request,
	                                 int degree) const
			-> std::expected<ConstructionResources, Failure> {
		if (!supports(request) || degree < 0 ||
		    degree == std::numeric_limits<int>::max())
			return std::unexpected(Failure{.code = FailureCode::unsupported_request});
		using Size = remez::detail::ResourceSize;
		auto const count = static_cast<std::size_t>(degree) + 1U;
		// Reserve the larger parity, even for an exact zero-time construction.
		auto const calls = (count + 1U) / 2U;
		auto const work =
				Size{calls} * (Size{200000} + Size{2} * count) + Size{8} * count;
		auto const bytes = Size{count} * sizeof(Real) + sizeof(JacobiAnger) +
		                   sizeof(NumericalConstruction<Real>) +
		                   Size{16} * sizeof(Real);
		if (!work.value || !bytes.value)
			return std::unexpected(Failure{.code = FailureCode::resource_overflow});
		if (*work.value > options.max_work)
			return std::unexpected(detail::search_resource_failure(
					Resource::logical_work, *work.value, options.max_work));
		if (*bytes.value > options.max_workspace_bytes)
			return std::unexpected(detail::search_resource_failure(
					Resource::modeled_bytes, *bytes.value, options.max_workspace_bytes));
		return ConstructionResources{*work.value, *bytes.value};
	}

	template <typename Executor,
	          critical_point::interval_real TargetReal,
	          HamiltonianComponent Component>
	[[nodiscard]] auto construct_candidate(
			Executor const& executor,
			detail::ScaledTarget<HamiltonianTarget<TargetReal, Component>,
			                     Real> const& target,
			FixedDegreeRequest<Real> const& request) const
			-> std::expected<NumericalConstruction<Real>, Failure> {
		auto plan = resource_plan(request, request.degree());
		if (!plan)
			return std::unexpected(plan.error());
		constexpr bool cosine = Component == HamiltonianComponent::cosine;
		auto const parity = request.options().parity;
		if ((Component != HamiltonianComponent::cosine &&
		     Component != HamiltonianComponent::sine) ||
		    (parity != ParityRequirement::unrestricted &&
		     parity != (cosine ? ParityRequirement::even : ParityRequirement::odd)))
			return std::unexpected(Failure{.code = FailureCode::unsupported_request});
		return hpx::dataflow(
							 executor,
							 [&]() -> std::expected<NumericalConstruction<Real>, Failure> {
								 auto rounding = remez::detail::NearestRoundingGuard::create();
								 if (!rounding)
									 return std::unexpected(
											 Failure{.code = FailureCode::construction_failure,
											         .remez_cause = rounding.error()});
								 auto const original_time = target.function.physical_time;
								 if (!std::isfinite(original_time))
									 return std::unexpected(
											 Failure{.code = FailureCode::invalid_request});
								 // Check range before conversion, then preserve the original
								 // physical time exactly. This does not change coefficient
								 // precision.
								 using Common = std::common_type_t<Real, TargetReal>;
								 auto const common_time = static_cast<Common>(original_time);
								 if (std::abs(common_time) >
								     static_cast<Common>(std::numeric_limits<Real>::max()))
									 return std::unexpected(
											 Failure{.code = FailureCode::unsupported_request});
								 auto const time = static_cast<Real>(original_time);
								 if (static_cast<Common>(time) != common_time)
									 return std::unexpected(
											 Failure{.code = FailureCode::unsupported_request});
								 auto const tau = time * request.domain_map().scale();
								 if (!std::isfinite(tau) || std::abs(tau) > Real{1048576} ||
								     (time != Real{} && tau == Real{}))
									 return std::unexpected(
											 Failure{.code = FailureCode::nonconvergence});
								 auto result = NumericalConstruction<Real>{
										 .coefficients = Eigen::VectorX<Real>::Zero(
												 static_cast<Eigen::Index>(request.degree()) + 1)};
								 if (tau == Real{}) {
									 if constexpr (cosine)
										 result.coefficients[0] = request.output_scale();
								 } else {
									 try {
										 for (std::size_t n = cosine ? 0U : 1U;
										      n <
										      static_cast<std::size_t>(result.coefficients.size());
										      n += 2U) {
											 auto const bessel = boost::math::cyl_bessel_j(
													 static_cast<int>(n), std::abs(tau),
													 detail::JacobiAngerBesselPolicy{});
											 auto const sign =
													 ((n / 2) % 2 == 0 ? Real{1} : Real{-1}) *
													 (!cosine && tau < Real{} ? Real{-1} : Real{1});
											 // Form the bounded Bessel coefficient first: doubling
											 // the output scale may overflow before it is reduced.
											 auto const coefficient =
													 (n == 0 ? Real{1} : Real{2}) * sign * bessel;
											 auto const value = request.output_scale() * coefficient;
											 if (!std::isfinite(value) || bessel == Real{} ||
											     value == Real{} ||
											     std::fpclassify(value) == FP_SUBNORMAL)
												 return std::unexpected(
														 Failure{.code = FailureCode::nonconvergence});
											 result.coefficients[static_cast<Eigen::Index>(n)] =
													 value;
										 }
									 } catch (std::bad_alloc const&) {
										 return std::unexpected(
												 Failure{.code = FailureCode::allocation_failure});
									 } catch (std::underflow_error const&) {
										 return std::unexpected(
												 Failure{.code = FailureCode::nonconvergence});
									 } catch (std::overflow_error const&) {
										 return std::unexpected(
												 Failure{.code = FailureCode::nonconvergence});
									 } catch (boost::math::evaluation_error const&) {
										 return std::unexpected(
												 Failure{.code = FailureCode::nonconvergence});
									 } catch (std::exception const&) {
										 return std::unexpected(
												 Failure{.code = FailureCode::construction_failure});
									 }
								 }
								 if (auto restored = rounding->restore(); !restored)
									 return std::unexpected(
											 Failure{.code = FailureCode::construction_failure,
											         .remez_cause = restored.error()});
								 return result;
							 })
		    .get();
	}

	template <typename Executor,
	          critical_point::interval_real TargetReal,
	          HamiltonianComponent Component>
	[[nodiscard]] auto operator()(
			Executor const& executor,
			detail::ScaledTarget<HamiltonianTarget<TargetReal, Component>,
			                     Real> const& target,
			FixedDegreeRequest<Real> const& request) const
			-> std::expected<NumericalConstruction<Real>, Failure> {
		return construct_candidate(executor, target, request);
	}
};

/** Exact-arithmetic tail theorem to evaluate numerically, without
 * certification. */
enum class JacobiAngerTail : std::uint8_t { factorial, kapteyn };

/** Limits for explicit unscaled truncation-tail degree selection. */
template <critical_point::interval_real Real>
struct JacobiAngerTailOptions final {
	Real tolerance{Real{1e-6}};
	int max_degree{256};
	std::size_t max_iterations{1024};
	/** Prepaid scalar-operation tariff of 128 units per examined order. */
	std::size_t max_work{std::size_t{1} << 50U};
};

/** A fixed request and a separately scoped numerical truncation observation. */
template <critical_point::interval_real Real>
struct JacobiAngerDegreeSelection final {
	FixedDegreeRequest<Real> request;
	JacobiAngerTail bound{};
	Real effective_time{};
	std::size_t first_omitted_order{};
	/** Log of the unscaled theorem estimate, not an outward-rounded bound.
	 * Negative infinity denotes the exact zero-time branch. */
	Real log_tail_estimate{};
	std::size_t charged_work{};
};

/**
 * Numerically evaluate a truncation majorant in the log domain.
 * first_omitted_order=d means retained degree d-1, with 1<=d<=INT_MAX.
 * For u=abs(effective_time)>0 the factorial domain is d>=u and the Kapteyn
 * domain is d>u. Zero effective time returns exact log(0)=-infinity.
 * Negative/nonfinite magnitudes or an invalid domain return invalid_request;
 * unresolved native precision returns nonconvergence. Nearest rounding is
 * restored on return. Neither this estimate nor its finite evaluation is a
 * certified error bound for rounded coefficients, physical time or synthesis.
 * See Pocrnic--Motlagh, arXiv:2608.02734v1, Lemma 3, and Low--Chuang,
 * arXiv:1610.06546v3, Sec. 6, for the underlying exact-arithmetic estimates.
 */
template <JacobiAngerTail Bound, critical_point::interval_real Real>
	requires(Bound == JacobiAngerTail::factorial ||
	         Bound == JacobiAngerTail::kapteyn)
[[nodiscard]] auto jacobi_anger_log_tail(Real effective_time_magnitude,
                                         std::size_t first_omitted_order)
		-> std::expected<Real, Failure> {
	auto const u = effective_time_magnitude;
	if (!std::isfinite(u) || u < Real{} || first_omitted_order == 0 ||
	    first_omitted_order >
	        static_cast<std::size_t>(std::numeric_limits<int>::max()))
		return std::unexpected(Failure{.code = FailureCode::invalid_request});
	auto rounding = remez::detail::NearestRoundingGuard::create();
	if (!rounding)
		return std::unexpected(Failure{.code = FailureCode::construction_failure,
		                               .remez_cause = rounding.error()});
	auto const order = static_cast<Real>(first_omitted_order);
	if (static_cast<std::size_t>(order) != first_omitted_order)
		return std::unexpected(Failure{.code = FailureCode::nonconvergence});
	if (Bound == JacobiAngerTail::kapteyn ? order <= u : order < u)
		return std::unexpected(Failure{.code = FailureCode::invalid_request});
	auto logarithm = -std::numeric_limits<Real>::infinity();
	if (u != Real{}) {
		if constexpr (Bound == JacobiAngerTail::factorial) {
			// 2 sum_{k>=d} |J_k(u)| <= 4 (u/2)^d/d! for d>=max(1,u).
			logarithm = std::log(Real{4}) +
			            order * (std::log(u) - std::log(Real{2})) -
			            std::lgamma(order + Real{1});
		} else {
			auto const ratio = u / order;
			auto const v =
					std::sqrt((order - u) / order) * std::sqrt(Real{1} + ratio);
			auto difference = Real{};
			if (v < Real{0.25}) {
				// atanh(v)-v has positive terms. The omitted exact remainder
				// after these 32 terms is below 2^-139 for v<1/4.
				auto power = v * v * v;
				for (unsigned k = 1; k <= 32; ++k) {
					difference += power / static_cast<Real>(2U * k + 1U);
					power *= v * v;
				}
			} else {
				difference = std::log(order) - std::log(u) + std::log1p(v) - v;
			}
			auto const denominator_log =
					std::log(Real{2} * v) - std::log1p(v + ratio);
			logarithm = std::log(Real{2}) - order * difference - denominator_log;
		}
		if (!std::isfinite(logarithm))
			return std::unexpected(Failure{.code = FailureCode::nonconvergence});
	}
	if (auto restored = rounding->restore(); !restored)
		return std::unexpected(Failure{.code = FailureCode::construction_failure,
		                               .remez_cause = restored.error()});
	return logarithm;
}

/**
 * Select a degree, preserving all prototype requirements except its degree.
 * Search begins at first omitted order floor(abs(alpha*time))+1 and advances
 * consecutively under explicit work/iteration/degree caps. The tolerance is
 * unscaled truncation accuracy: it is not the stored-polynomial fitting error.
 * Nonzero-time requests below 64*epsilon*(degree+1) return nonconvergence as an
 * explicit numerical resolution boundary, not a proved forward-error bound.
 * Both signs of zero select exact degree zero without search work. No implicit
 * precision, method or resource retry occurs; use the returned request with
 * JacobiAnger and the normal synthesis/admission entry points.
 */
template <JacobiAngerTail Bound,
          critical_point::interval_real Real,
          HamiltonianComponent Component>
	requires(Bound == JacobiAngerTail::factorial ||
	         Bound == JacobiAngerTail::kapteyn)
[[nodiscard]] auto select_jacobi_anger_degree(
		HamiltonianTarget<Real, Component> const& target,
		FixedDegreeRequest<Real> const& prototype,
		JacobiAngerTailOptions<Real> options = {})
		-> std::expected<JacobiAngerDegreeSelection<Real>, Failure> {
	if (!std::isfinite(target.physical_time) ||
	    !std::isfinite(options.tolerance) || !(options.tolerance > Real{}) ||
	    options.max_degree < 0 ||
	    options.max_degree == std::numeric_limits<int>::max())
		return std::unexpected(Failure{.code = FailureCode::invalid_request});
	auto const parity = prototype.options().parity;
	constexpr bool cosine = Component == HamiltonianComponent::cosine;
	if (!JacobiAnger<Real>{}.supports(prototype) ||
	    (Component != HamiltonianComponent::cosine &&
	     Component != HamiltonianComponent::sine) ||
	    (parity != ParityRequirement::unrestricted &&
	     parity != (cosine ? ParityRequirement::even : ParityRequirement::odd)))
		return std::unexpected(Failure{.code = FailureCode::unsupported_request});
	auto rounding = remez::detail::NearestRoundingGuard::create();
	if (!rounding)
		return std::unexpected(Failure{.code = FailureCode::construction_failure,
		                               .remez_cause = rounding.error()});
	auto const tau = target.physical_time * prototype.domain_map().scale();
	auto const u = std::abs(tau);
	if (!std::isfinite(tau) || u > Real{1048576} ||
	    (target.physical_time != Real{} && tau == Real{}))
		return std::unexpected(Failure{.code = FailureCode::nonconvergence});
	auto order = std::size_t{1};
	auto work = std::size_t{};
	auto logarithm = -std::numeric_limits<Real>::infinity();
	if (u != Real{}) {
		if (options.tolerance < Real{64} * std::numeric_limits<Real>::epsilon())
			return std::unexpected(Failure{.code = FailureCode::nonconvergence});
		// u is bounded before conversion; d is a first omitted Bessel order.
		order = static_cast<std::size_t>(std::floor(u)) + 1U;
		auto const cap = static_cast<std::size_t>(options.max_degree) + 1U;
		auto accepted = false;
		auto const threshold = std::log(options.tolerance);
		for (std::size_t attempt = 0; attempt < options.max_iterations; ++attempt) {
			if (order > cap)
				return std::unexpected(detail::search_resource_failure(
						Resource::degree, order - 1U, cap - 1U));
			auto const next_work = remez::detail::checked_size_sum(work, 128U);
			if (!next_work)
				return std::unexpected(Failure{.code = FailureCode::resource_overflow});
			if (*next_work > options.max_work)
				return std::unexpected(detail::search_resource_failure(
						Resource::logical_work, *next_work, options.max_work));
			work = *next_work;
			auto estimate = jacobi_anger_log_tail<Bound>(u, order);
			if (!estimate)
				return std::unexpected(estimate.error());
			logarithm = *estimate;
			if (logarithm <= threshold) {
				accepted = true;
				break;
			}
			++order;
		}
		if (!accepted)
			return std::unexpected(Failure{.code = FailureCode::nonconvergence});
		if (options.tolerance < Real{64} * std::numeric_limits<Real>::epsilon() *
		                            static_cast<Real>(order))
			return std::unexpected(Failure{.code = FailureCode::nonconvergence});
	}
	try {
		auto fixed = prototype.options();
		fixed.degree = static_cast<int>(order - 1U);
		auto request = FixedDegreeRequest<Real>::create(std::move(fixed));
		if (!request)
			return std::unexpected(request.error());
		if (auto restored = rounding->restore(); !restored)
			return std::unexpected(Failure{.code = FailureCode::construction_failure,
			                               .remez_cause = restored.error()});
		return JacobiAngerDegreeSelection<Real>{
				std::move(*request), Bound, tau, order, logarithm, work};
	} catch (std::bad_alloc const&) {
		return std::unexpected(Failure{.code = FailureCode::allocation_failure});
	} catch (std::length_error const&) {
		return std::unexpected(Failure{.code = FailureCode::allocation_failure});
	}
}

}  // namespace qsp_tools::approximation
