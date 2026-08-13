#include <circuit.hpp>
#include <qsp_solver.hpp>
#include <qsvt.hpp>

#include <complex>

#include <Eigen/Core>

int main() {
	using Scalar = std::complex<double>;
	using qsp_tools::polynomial::Chebyshev;
	using qsp_tools::solvers::NLFTSolver;

	Chebyshev<Scalar> target{{Scalar{0.0, 0.0}, Scalar{0.5, 0.0}}, 0};
	auto synthesis = NLFTSolver<Scalar>{}.synthesize_qsp(target);
	if (!synthesis ||
	    synthesis->converted_chebyshev_projection_residual_upper_bound() >
	        synthesis->requested_tolerance() ||
	    synthesis->converted_chebyshev_phase_response_residual_upper_bound() >
	        synthesis->requested_tolerance()) {
		return 1;
	}

	Eigen::MatrixXcd matrix = Eigen::MatrixXcd::Identity(2, 2);
	auto transform =
			qsvt_tools::create_qsvt_transform(matrix, synthesis->phases());
	if (!transform || transform->degree() == 0U ||
	    qsvt_tools::circuit::required_qubits(transform->circuit()) == 0U) {
		return 2;
	}

	return 0;
}
