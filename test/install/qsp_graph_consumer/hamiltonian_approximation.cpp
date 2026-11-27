#include <qsp_approximation_hamiltonian.hpp>
#include <qsp_approximation_synthesis.hpp>

#include <cmath>

namespace app = qsp_tools::approximation;
namespace solvers = qsp_tools::solvers;

auto main() -> int {
	auto request = app::FixedDegreeRequest<double>::create(
			{.degree = 12,
			 .physical_domain = {-2, 2},
			 .normalization = 2,
			 .strict_slack = 0.125,
			 .parity = app::ParityRequirement::odd});
	if (!request)
		return 1;
	auto target = app::HamiltonianSine<double>{-0.5};
	auto factorial =
			app::select_jacobi_anger_degree<app::JacobiAngerTail::factorial>(
					target, *request, {.tolerance = 1e-6});
	auto kapteyn = app::select_jacobi_anger_degree<app::JacobiAngerTail::kapteyn>(
			target, *request, {.tolerance = 1e-6});
	if (!factorial || !kapteyn || factorial->request.degree() != 7 ||
	    kapteyn->request.degree() != 8)
		return 2;
	auto executor = qsp_tools::execution::SequencedExecutor{};
	auto source = app::approximate(executor, app::JacobiAnger<double>{}, target,
	                               kapteyn->request);
	if (!source || source->error().uniform_upper_bound ||
	    std::abs(source->evaluate(0.5) - 0.4375 * std::sin(-0.25)) > 1e-6)
		return 3;
	auto synthesized = solvers::run_approximation_qsp(executor, *source);
	if (!synthesized.synthesis || !synthesized.synthesis->numerical)
		return 4;
	return 0;
}
