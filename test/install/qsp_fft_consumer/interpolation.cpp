#if __has_include(<qsp_approximation_interpolation.hpp>)
#include <qsp_approximation_interpolation.hpp>

namespace app = qsp_tools::approximation;

template <app::InterpolationGrid Grid, typename Real>
auto consume_interpolation() -> bool {
	auto request = app::FixedDegreeRequest<Real>::create(
			{.degree = 2, .physical_domain = {Real{2}, Real{6}},
			 .normalization = Real{2}});
	if (!request) return false;
	auto result = app::approximate(hpx::execution::sequenced_executor{},
		app::FftChebyshev<Grid, Real>{}, [](Real x) { return (x - Real{4}) / Real{8}; },
		*request);
	auto const epsilon = Real{64} * std::numeric_limits<Real>::epsilon();
	if (!result || std::abs(result->coefficients()[1] - Real{0.125}) > epsilon ||
	    std::abs(result->evaluate(6) - Real{0.125}) > epsilon ||
	    result->error().uniform_upper_bound) return false;
	auto options = app::ToleranceOptions<Real>{};
	options.construction.degree = 0;
	options.criterion = {.tolerance = Real{},
	                     .evidence = app::AcceptanceEvidence::equispaced_samples,
	                     .samples_per_interval = 3};
	options.limits.max_degree = 0;
	auto search = app::ToleranceRequest<Real>::create(options);
	if (!search) return false;
	auto searched = app::approximate_tolerance(hpx::execution::sequenced_executor{},
		std::tuple{app::FftChebyshev<Grid, Real>{}},
		[](Real) { return Real{0.25}; }, *search);
	return searched.result.has_value() && !searched.failure;
}

auto verify_installed_interpolation() -> bool {
	return consume_interpolation<app::InterpolationGrid::extrema, float>() &&
	       consume_interpolation<app::InterpolationGrid::extrema, double>() &&
	       consume_interpolation<app::InterpolationGrid::extrema, long double>() &&
	       consume_interpolation<app::InterpolationGrid::roots, float>() &&
	       consume_interpolation<app::InterpolationGrid::roots, double>() &&
	       consume_interpolation<app::InterpolationGrid::roots, long double>();
}
#else
auto verify_installed_interpolation() -> bool { return false; }
#endif
