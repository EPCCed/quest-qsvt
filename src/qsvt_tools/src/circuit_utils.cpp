module;

#include <algorithm>
#include <bit>
#include <complex>
#include <cstdint>
#include <iterator>

#include <Eigen/Dense>
#include <range/v3/range/conversion.hpp>
#include <range/v3/view/iota.hpp>
#include <range/v3/view/transform.hpp>

module qsvt.tools.circuit;

namespace qsvt_tools::circuit {

auto projector_from_isometry(Eigen::MatrixXcd const& isometry)
		-> Eigen::MatrixXcd {
	return (isometry * isometry.adjoint()).eval();
}

auto projector_phase_unitary(Eigen::MatrixXcd const& projector, double phase)
		-> Eigen::MatrixXcd {
	std::complex<double> const positive =
			std::exp(std::complex<double>{0.0, phase});
	std::complex<double> const negative = std::conj(positive);
	return (negative * Eigen::MatrixXcd::Identity(projector.rows(), projector.cols()) +
	        (positive - negative) * projector)
			.eval();
}

auto qubits_for_dimension(Eigen::Index dimension) -> std::optional<int> {
	if (dimension <= 0) {
		return std::nullopt;
	}
	auto const unsigned_dimension = static_cast<std::uint64_t>(dimension);
	if (!std::has_single_bit(unsigned_dimension)) {
		return std::nullopt;
	}
	return static_cast<int>(std::countr_zero(unsigned_dimension));
}

auto contiguous_qubit_range(int start, int count) -> std::vector<int> {
	if (count <= 0) {
		return {};
	}
	return ranges::views::iota(0, count) |
	       ranges::views::transform([start](int offset) { return start + offset; }) |
	       ranges::to<std::vector>();
}

auto shifted_qubits(std::span<int const> qubits, int offset) -> std::vector<int> {
	std::vector<int> shifted;
	shifted.reserve(qubits.size());
	std::ranges::transform(qubits, std::back_inserter(shifted),
	                       [offset](int qubit) { return qubit + offset; });
	return shifted;
}

}  // namespace qsvt_tools::circuit
