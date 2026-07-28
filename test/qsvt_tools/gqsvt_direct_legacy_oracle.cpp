#if defined(__clang__)
#pragma clang diagnostic ignored "-Wc2y-extensions"
#endif

#include "circuit.hpp"
#include "encoding/projected_unitary_encoding.hpp"

#include <quest.h>
#include <qsp_solver.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <Eigen/Core>
#include <Eigen/Eigenvalues>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <ranges>
#include <stdexcept>
#include <utility>
#include <vector>

namespace {

constexpr auto reference_magic =
		std::array<char, 8>{'G', 'Q', 'S', 'V', 'T', '1', '7', '\0'};
constexpr std::uint32_t reference_version = 1U;

class ScopedQuESTEnvironment final {
 public:
	ScopedQuESTEnvironment() { initQuESTEnv(); }
	~ScopedQuESTEnvironment() {
		if (isQuESTEnvInit() != 0) {
			finalizeQuESTEnv();
		}
	}
};

class ScopedQureg final {
 public:
	explicit ScopedQureg(int qubits) : value_{createQureg(qubits)} {}
	~ScopedQureg() { destroyQureg(value_); }
	ScopedQureg(ScopedQureg const&) = delete;
	auto operator=(ScopedQureg const&) -> ScopedQureg& = delete;

	[[nodiscard]] auto get() noexcept -> Qureg& { return value_; }

 private:
	Qureg value_;
};

auto hermitian_block_encoding(Eigen::MatrixXcd const& logical, double alpha)
		-> qsvt_tools::block_encoding::BlockEncoding<Eigen::MatrixXcd> {
	auto const normalized = (logical / alpha).eval();
	Eigen::SelfAdjointEigenSolver<Eigen::MatrixXcd> solver(normalized);
	if (solver.info() != Eigen::Success) {
		throw std::runtime_error{"legacy oracle eigensolver failed"};
	}
	auto roots = solver.eigenvalues().unaryExpr([](double eigenvalue) {
		return std::sqrt(std::max(0.0, 1.0 - eigenvalue * eigenvalue));
	});
	auto const complement = (solver.eigenvectors() * roots.asDiagonal() *
	                         solver.eigenvectors().adjoint())
	                            .eval();
	auto const logical_dimension = logical.rows();
	auto oracle =
			Eigen::MatrixXcd::Zero(2 * logical_dimension, 2 * logical_dimension)
					.eval();
	oracle.topLeftCorner(logical_dimension, logical_dimension) = normalized;
	oracle.topRightCorner(logical_dimension, logical_dimension) = complement;
	oracle.bottomLeftCorner(logical_dimension, logical_dimension) = complement;
	oracle.bottomRightCorner(logical_dimension, logical_dimension) = -normalized;
	auto isometry =
			Eigen::MatrixXcd::Zero(2 * logical_dimension, logical_dimension).eval();
	isometry.topRows(logical_dimension).setIdentity();
	return {.U = std::move(oracle),
	        .PiL = isometry,
	        .PiR = std::move(isometry),
	        .alpha = alpha};
}

auto legacy_direct_transform() -> qsvt_tools::circuit::Circuit {
	constexpr auto psi = std::array{0.23, -0.41, 0.17};
	constexpr auto phi = std::array{0.37, -0.29, 0.61};
	auto sequence =
			qsp_tools::solvers::make_gqsp_control_sequence<double>(psi, phi);
	if (!sequence) {
		throw std::runtime_error{"legacy oracle control construction failed"};
	}
	auto controls = qsvt_tools::GQSVTControls::direct(std::move(*sequence));
	if (!controls) {
		throw std::runtime_error{"legacy oracle control admission failed"};
	}
	auto logical = (Eigen::Matrix2cd{} << 0.21, std::complex<double>{0.31, 0.19},
	                std::complex<double>{0.31, -0.19}, -0.43)
	                   .finished();
	auto source = hermitian_block_encoding(logical, 1.25);
	auto encoding = qsvt_tools::encoding::from_block_encoding(source);
	if (!encoding) {
		throw std::runtime_error{"legacy oracle projected encoding failed"};
	}
	auto circuit = qsvt_tools::circuit::create_gqsvt_circuit(
			*encoding, *controls, qsvt_tools::GQSVTPostselection::None,
			qsvt_tools::GQSVTStrategy::DirectHermitian);
	if (!circuit) {
		throw std::runtime_error{"legacy direct GQSVT construction failed"};
	}
	return std::move(*circuit);
}

auto execute_full_unitary(qsvt_tools::circuit::Circuit const& circuit)
		-> Eigen::MatrixXcd {
	auto const& layout = circuit.gqsvt_layout();
	if (!layout) {
		throw std::runtime_error{"legacy direct GQSVT layout is missing"};
	}
	auto const qubits = layout->total_qubits();
	auto const dimension = Eigen::Index{1} << qubits;
	auto result = Eigen::MatrixXcd{dimension, dimension};
	for (Eigen::Index column = 0; column < dimension; ++column) {
		auto owner = ScopedQureg{qubits};
		auto input = std::vector<qcomp>(static_cast<std::size_t>(dimension),
		                                qcomp{0.0, 0.0});
		input[static_cast<std::size_t>(column)] = qcomp{1.0, 0.0};
		setQuregAmps(owner.get(), 0, input);
		circuit.apply(owner.get());
		auto const output = getQuregAmps(owner.get(), 0, owner.get().numAmps);
		std::ranges::transform(output, result.col(column).begin(), [](qcomp value) {
			return std::complex<double>{std::real(value), std::imag(value)};
		});
	}
	return result;
}

template <class Value>
void write_value(std::ostream& output, Value const& value) {
	output.write(reinterpret_cast<char const*>(std::addressof(value)),
	             static_cast<std::streamsize>(sizeof(value)));
	if (!output) {
		throw std::runtime_error{"failed to write legacy GQSVT reference"};
	}
}

void write_reference(std::filesystem::path const& path,
                     Eigen::MatrixXcd const& unitary) {
	auto output = std::ofstream{path, std::ios::binary | std::ios::trunc};
	if (!output) {
		throw std::runtime_error{"failed to open legacy GQSVT reference output"};
	}
	output.write(reference_magic.data(),
	             static_cast<std::streamsize>(reference_magic.size()));
	write_value(output, reference_version);
	auto const dimension = static_cast<std::uint32_t>(unitary.rows());
	write_value(output, dimension);
	for (Eigen::Index column = 0; column < unitary.cols(); ++column) {
		for (Eigen::Index row = 0; row < unitary.rows(); ++row) {
			auto const real = std::real(unitary(row, column));
			auto const imaginary = std::imag(unitary(row, column));
			write_value(output, real);
			write_value(output, imaginary);
		}
	}
}

}  // namespace

int main(int argc, char** argv) {
	if (argc != 2) {
		std::cerr << "usage: gqsvt_direct_legacy_oracle OUTPUT\n";
		return 2;
	}
	try {
		auto const environment = ScopedQuESTEnvironment{};
		auto const circuit = legacy_direct_transform();
		write_reference(argv[1], execute_full_unitary(circuit));
		return 0;
	} catch (std::exception const& error) {
		std::cerr << error.what() << '\n';
		return 1;
	}
}
