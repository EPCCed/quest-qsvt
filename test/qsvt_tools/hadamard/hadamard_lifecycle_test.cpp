#include <hadamard.hpp>

#include <circuit.hpp>
#include <gates.hpp>

#include <cmath>
#include <complex>
#include <utility>

auto main() -> int {
	initQuESTEnv();
	auto status = 0;
	{
		auto payload =
				qsvt_tools::circuit::make_unitary(Eigen::Matrix2cd::Identity());
		if (!payload) {
			status = 1;
		} else {
			auto unitary = qsvt_tools::circuit::freeze(
					qsvt_tools::circuit::gate(qsvt_tools::gates::DenseUnitary{
							{qsvt_tools::circuit::Qubit{0U}}, *payload}),
					qsvt_tools::circuit::RegisterShape{1U});
			if (!unitary) {
				status = 2;
			} else {
				auto psi = Eigen::Vector2cd{1.0, 0.0}.eval();
				auto phi = Eigen::Vector2cd{std::complex<double>{0.3, -0.4},
				                            std::sqrt(3.0) / 2.0}
				               .eval();
				auto prepared = qsvt_tools::hadamard::prepare_overlap(
						qsvt_tools::backend::quest::QuESTExecutor{}, *unitary,
						qsvt_tools::hadamard::OverlapStates{.psi = std::move(psi),
				                                        .phi = std::move(phi)});
				if (!prepared || !prepared->observe() || !prepared->observe()) {
					status = 3;
				}
			}
		}
	}
	if (isQuESTEnvInit() != 0) {
		finalizeQuESTEnv();
	}
	return status;
}
