#include <circuit.hpp>
#include <qsp_solver.hpp>
#include <qsvt.hpp>

#include <hpx/modules/executors.hpp>

#include <complex>
#include <utility>

#include <Eigen/Core>

int main() {
	using Scalar = std::complex<double>;
	using qsp_tools::polynomial::Chebyshev;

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

	Eigen::MatrixXcd matrix = Eigen::MatrixXcd::Identity(2, 2);
	auto transform =
			qsvt_tools::create_qsvt_transform(matrix, synthesis->numerical->phases);
	if (!transform || transform->degree() == 0U ||
	    qsvt_tools::circuit::required_qubits(transform->circuit()) == 0U) {
		return 2;
	}

	return 0;
}
