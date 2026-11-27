#include "analytic_filters.hpp"

#include <qsp_approximation_filters.hpp>
#include <qsp_approximation_synthesis.hpp>

#include <cmath>
#include <tuple>

namespace qsp_filter_consumer {
namespace {
namespace app = qsp_tools::approximation;

template <qsp_tools::execution::QSPExecutor Executor>
auto check(Executor executor) -> bool {
	auto sign_request = app::FixedDegreeRequest<double>::create(
			{.degree = 1,
			 .physical_domain = {2, 6},
			 .fitting_set = {{2, 3.5}, {4.5, 6}},
			 .normalization = 4,
			 .strict_slack = 0.0625,
			 .parity = app::ParityRequirement::odd});
	auto window_request = app::FixedDegreeRequest<double>::create(
			{.degree = 4,
			 .fitting_set = {{-1, -0.625}, {-0.375, 0.375}, {0.625, 1}},
			 .strict_slack = 0.0625,
			 .parity = app::ParityRequirement::even});
	auto isolated_request = app::FixedDegreeRequest<double>::create(
			{.degree = 2,
			 .fitting_set = {{-1, -0.125}, {0, 0}, {0.125, 1}},
			 .strict_slack = 0.0625,
			 .parity = app::ParityRequirement::even});
	if (!sign_request || !window_request || !isolated_request)
		return false;
	auto sign = app::SignTarget<double>{.center = 4, .transition_width = 1};
	auto window = app::WindowTarget<double>{.half_width = 0.5,
	                                       .transition_width = 0.25};
	auto erf = app::approximate(executor, app::ErfSign<double>{.smoothing = 2},
	                            sign, *sign_request);
	auto gaussian = app::approximate(executor, app::GaussianSign<double>{.smoothing = 2},
	                                 sign, *sign_request);
	auto erf_window = app::approximate(executor, app::ErfWindow<double>{.smoothing = 2},
	                                   window, *window_request);
	auto gaussian_window = app::approximate(executor, app::GaussianWindow<double>{.smoothing = 2},
	                                        window, *window_request);
	auto isolated = app::approximate(executor, app::LinTongIsolated<double>{},
	                                 app::IsolatedTarget<double>{.gap = 0.125},
	                                 *isolated_request);
	if (!erf || !gaussian || !erf_window || !gaussian_window || !isolated ||
	    erf->coefficients()[0] != 0 || gaussian->coefficients()[0] != 0 ||
	    erf_window->coefficients()[1] != 0 || gaussian_window->coefficients()[1] != 0 ||
	    std::abs(isolated->evaluate(0) - 0.9375) > 1e-14 ||
	    gaussian->domain_map().center() != 4 || gaussian->error().uniform_upper_bound)
		return false;
	auto result = qsp_tools::solvers::run_approximation_qsp(executor, *gaussian);
	return result.synthesis && result.synthesis->numerical && result.approximation &&
	       !result.synthesis->numerical->phases.values().empty();
}
}  // namespace

auto verify(qsp_tools::execution::SequencedExecutor executor) -> bool {
	return check(executor);
}
auto verify(qsp_tools::execution::ScheduledExecutor executor) -> bool {
	return check(executor);
}
}  // namespace qsp_filter_consumer
