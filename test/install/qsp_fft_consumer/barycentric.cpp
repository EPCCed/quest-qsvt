#include <qsp_approximation_barycentric.hpp>

#include <cmath>
#include <tuple>

auto verify_barycentric() -> bool {
	namespace app = qsp_tools::approximation;
	auto request = app::FixedDegreeRequest<double>::create(
			{.degree = 1, .physical_domain = {2, 6}, .normalization = 2});
	if (!request)
		return false;
	auto method = app::BarycentricRemez<double>{};
	auto result = app::approximate(hpx::execution::sequenced_executor{}, method,
			[](double x) { return (x - 4) / 8; }, *request);
	if (!result || result->method() != "barycentric_remez" ||
	    std::abs(result->evaluate(6) - 0.125) > 1e-12 ||
	    result->error().uniform_upper_bound || result->error().minimax_gap)
		return false;
	auto options = app::ToleranceOptions<double>{};
	options.construction = request->options();
	options.criterion = {.tolerance = 1e-12,
	                     .evidence = app::AcceptanceEvidence::equispaced_samples,
	                     .samples_per_interval = 17};
	options.limits.max_degree = 1;
	auto tolerance = app::ToleranceRequest<double>::create(options);
	if (!tolerance)
		return false;
	auto search = app::approximate_tolerance(hpx::execution::sequenced_executor{},
			std::tuple{method}, [](double x) { return (x - 4) / 8; }, *tolerance);
	return search.result.has_value() && !search.failure && search.stage_count == 1;
}
