#include <qsp_approximation_constrained.hpp>
#include <qsp_approximation_synthesis.hpp>
#include <qsp_executor.hpp>

namespace app = qsp_tools::approximation;

template <app::ConstrainedMethod Method>
auto check_method() -> bool {
	auto method = app::ConstrainedMinimax<Method>{};
	method.options.global_bound = 0.75;
	method.options.sampling_nodes = 5;
	method.options.separation_nodes = 129;
	auto options = app::ToleranceOptions<double>{};
	options.construction = {.degree = 1,
	                        .fitting_set = {{-1, -0.5}, {0.5, 1}},
	                        .strict_slack = 0.5,
	                        .parity = app::ParityRequirement::odd};
	options.criterion = {.tolerance = 0.626,
	                     .evidence = app::AcceptanceEvidence::equispaced_samples,
	                     .samples_per_interval = 33};
	options.limits.max_degree = 1;
	auto request = app::ToleranceRequest<double>::create(options);
	if (!request)
		return false;
	auto executor = qsp_tools::execution::SequencedExecutor{};
	auto target = [](double x) { return 1 / x; };
	auto fixed =
			app::approximate(executor, method, target, request->construction());
	if (!fixed || fixed->method() != method.name ||
	    std::abs(fixed->coefficients()[1] - 0.75) > 2e-10 ||
	    fixed->error().uniform_upper_bound || fixed->error().minimax_gap)
		return false;
	auto searched = app::approximate_tolerance(executor, std::tuple{method},
	                                           target, *request);
	if (!searched.result || searched.failure || searched.attempts != 1)
		return false;
	auto synthesized = qsp_tools::solvers::run_function_qsp(
			executor, method, target, request->construction());
	return synthesized.synthesis && synthesized.approximation &&
	       synthesized.synthesis->numerical &&
	       !synthesized.synthesis->numerical->phases.values().empty();
}

auto main() -> int {
	return check_method<app::ConstrainedMethod::simplex>() &&
	               check_method<app::ConstrainedMethod::active_set>()
						 ? 0
						 : 1;
}
