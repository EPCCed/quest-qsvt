#include "reciprocals.hpp"

#include <qsp_approximation_reciprocal.hpp>
#include <qsp_approximation_synthesis.hpp>

#include <cmath>

namespace qsp_reciprocal_consumer {
namespace {
namespace app = qsp_tools::approximation;

template <qsp_tools::execution::QSPExecutor Executor>
auto check(Executor executor) -> bool {
	auto run = [&](auto strategy, int degree) {
		auto request = app::FixedDegreeRequest<double>::create(
				{.degree = degree,
				 .physical_domain = {-2, 2},
				 .fitting_set = {{-2, -1}, {1, 2}},
				 .normalization = 8,
				 .strict_slack = 0.0625,
				 .required_contractivity_margin = 0.03125,
				 .parity = app::ParityRequirement::odd});
		if (!request)
			return false;
		auto source = app::approximate(
				executor, strategy, app::ReciprocalTarget<double>{.gap = 1}, *request);
		if (!source || source->method() != decltype(strategy)::name ||
		    source->domain_map().center() != 0 ||
		    source->domain_map().scale() != 2 ||
		    source->output_scale() != 0.1171875 || source->evaluate(0) != 0 ||
		    !std::isfinite(source->evaluate(1e-30)) ||
		    source->error().uniform_upper_bound ||
		    source->stored_precision() != app::ScalarPrecision::of<double>())
			return false;
		auto phase_request =
				qsp_tools::solvers::make_approximation_phase_request(*source);
		if (!phase_request)
			return false;
		auto admitted =
				qsp_tools::solvers::admit_qsp(executor, std::move(*phase_request));
		if (!admitted || !admitted->covers_margin(0.03125))
			return false;
		auto reuse = qsp_tools::solvers::make_admitted_phase_request(*admitted);
		if (!reuse)
			return false;
		auto result = qsp_tools::solvers::run_qsp(executor, std::move(*reuse));
		return result && result->numerical &&
		       !result->numerical->phases.values().empty();
	};
	return run(app::SunderhaufReciprocal<double>{}, 3) &&
	       run(app::WindowedInverse<double>{.window_degree = 4, .smoothing = 2},
	           7);
}
}  // namespace

auto verify(qsp_tools::execution::SequencedExecutor executor) -> bool {
	return check(executor);
}
auto verify(qsp_tools::execution::ScheduledExecutor executor) -> bool {
	return check(executor);
}
}  // namespace qsp_reciprocal_consumer
