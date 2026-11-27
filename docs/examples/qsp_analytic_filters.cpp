#include <qsp_approximation_filters.hpp>
#include <qsp_approximation_synthesis.hpp>

int main() {
	namespace app = qsp_tools::approximation;
	auto request = app::FixedDegreeRequest<double>::create(
			{.degree = 7,
			 .physical_domain = {2.0, 6.0},
			 .fitting_set = {{2.0, 3.5}, {4.5, 6.0}},
			 .normalization = 4.0,
			 .strict_slack = 0.0625,
			 .parity = app::ParityRequirement::odd});
	if (!request)
		return 1;
	auto executor = qsp_tools::execution::SequencedExecutor{};
	auto source = app::approximate(
			executor, app::GaussianSign<double>{.smoothing = 2.0},
			app::SignTarget<double>{.center = 4.0, .transition_width = 1.0},
			*request);
	if (!source)
		return 2;
	// The source approximates (15/64)*sign(x-4) on the two physical intervals.
	// Its numerical construction supplies no uniform fitting-error proof.
	auto result = qsp_tools::solvers::run_approximation_qsp(executor, *source);
	return result.synthesis ? 0 : 3;
}
