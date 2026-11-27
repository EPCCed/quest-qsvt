#include <qsp_approximation_reciprocal.hpp>
#include <qsp_approximation_synthesis.hpp>

int main() {
	namespace app = qsp_tools::approximation;
	auto request = app::FixedDegreeRequest<double>::create(
			{.degree = 7,
			 .physical_domain = {-2.0, 2.0},
			 .fitting_set = {{-2.0, -1.0}, {1.0, 2.0}},
			 .normalization = 8.0,
			 .strict_slack = 0.0625,
			 .required_contractivity_margin = 0.03125,
			 .parity = app::ParityRequirement::odd});
	if (!request)
		return 1;
	auto executor = qsp_tools::execution::SequencedExecutor{};
	auto source =
			app::approximate(executor, app::SunderhaufReciprocal<double>{},
			                 app::ReciprocalTarget<double>{.gap = 1.0}, *request);
	if (!source)
		return 2;
	// The polynomial represents (15/128)/x on the physical fitting intervals.
	// Synthesis still admits its actual stored target, including central growth.
	auto result = qsp_tools::solvers::run_approximation_qsp(executor, *source);
	return result.synthesis ? 0 : 3;
}
