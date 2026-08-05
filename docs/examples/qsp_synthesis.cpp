#include <circuit.hpp>
#include <qsp_solver.hpp>
#include <qsvt.hpp>

#include <complex>

#include <Eigen/Core>

int main() {
	using Scalar = std::complex<double>;
	using qsp_tools::polynomial::Monomial;
	using qsp_tools::solvers::NLFTSolver;

	Monomial<Scalar> target{{Scalar{0.0, 0.0}, Scalar{0.5, 0.0}}, 0};
	auto phases = NLFTSolver<Scalar>{}.find_qsp_angles(target);
	if (!phases) {
		return 1;
	}

	Eigen::MatrixXcd matrix = Eigen::MatrixXcd::Identity(2, 2);
	auto transform = qsvt_tools::create_qsvt_transform(matrix, *phases);
	if (!transform || transform->degree() == 0U ||
	    qsvt_tools::circuit::required_qubits(transform->circuit()) == 0U) {
		return 2;
	}

	return 0;
}
