#pragma once

#include "qsp_approximation_search.hpp"

#include <boost/math/policies/policy.hpp>
#include <boost/math/special_functions/bessel.hpp>

namespace qsp_tools::approximation {

/** The even cosine or odd sine component of exp(-i time H). */
enum class HamiltonianComponent : std::uint8_t { cosine, sine };

/** A component evaluated in physical energy; time retains its sign. */
template <critical_point::interval_real Real, HamiltonianComponent Component>
struct HamiltonianTarget final {
	Real physical_time{};

	[[nodiscard]] auto operator()(Real energy) const -> Real {
		if constexpr (Component == HamiltonianComponent::cosine)
			return std::cos(physical_time * energy);
		else
			return std::sin(physical_time * energy);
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

	template <typename Executor, HamiltonianComponent Component>
	[[nodiscard]] auto construct_candidate(
			Executor const& executor,
			detail::ScaledTarget<HamiltonianTarget<Real, Component>, Real> const&
					target,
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
								 auto const time = target.function.physical_time;
								 if (!std::isfinite(time))
									 return std::unexpected(
											 Failure{.code = FailureCode::invalid_request});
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
											 auto const value = request.output_scale() *
											                    (n == 0 ? Real{1} : Real{2}) * sign *
											                    bessel;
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
									 } catch (std::exception const&) {
										 return std::unexpected(
												 Failure{.code = FailureCode::nonconvergence});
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

	template <typename Executor, HamiltonianComponent Component>
	[[nodiscard]] auto operator()(
			Executor const& executor,
			detail::ScaledTarget<HamiltonianTarget<Real, Component>, Real> const&
					target,
			FixedDegreeRequest<Real> const& request) const
			-> std::expected<NumericalConstruction<Real>, Failure> {
		return construct_candidate(executor, target, request);
	}
};

}  // namespace qsp_tools::approximation
