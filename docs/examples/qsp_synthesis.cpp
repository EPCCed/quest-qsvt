#include <circuit.hpp>
#include <qsp_solver.hpp>
#include <qsvt.hpp>

#include <hpx/modules/executors.hpp>

#include <complex>
#include <utility>
#include <variant>

#include <Eigen/Core>

int main() {
	using Scalar = std::complex<double>;
	using qsp_tools::polynomial::Chebyshev;
	using qsp_tools::solvers::PhasePipelineOutcome;

	auto request = qsp_tools::solvers::make_polynomial_phase_request(
			Chebyshev<Scalar>{{Scalar{0.0, 0.0}, Scalar{0.5, 0.0}}, 0});
	if (!request) {
		return 1;
	}
	auto admitted = qsp_tools::solvers::admit_qsp(
			hpx::execution::sequenced_executor{}, std::move(*request));
	if (!admitted) {
		return 1;
	}
	auto reuse = qsp_tools::solvers::make_admitted_phase_request(*admitted);
	if (!reuse) {
		return 1;
	}
	auto synthesis = qsp_tools::solvers::run_qsp(
			hpx::execution::sequenced_executor{}, std::move(*reuse));
	if (!synthesis) {
		return 1;
	}
	auto const* phase_outcome =
			std::get_if<PhasePipelineOutcome<double>>(&synthesis->outcome());
	if (phase_outcome == nullptr ||
	    phase_outcome->evidence.projection_upper_bound >
	        synthesis->options().projection_tolerance ||
	    phase_outcome->evidence.exported_phase_certificate
	            .response_upper_bound() >
	        synthesis->options().phase_response_tolerance) {
		return 1;
	}

	Eigen::MatrixXcd matrix = Eigen::MatrixXcd::Identity(2, 2);
	auto transform =
			qsvt_tools::create_qsvt_transform(matrix, phase_outcome->phases);
	if (!transform || transform->degree() == 0U ||
	    qsvt_tools::circuit::required_qubits(transform->circuit()) == 0U) {
		return 2;
	}

	return 0;
}
