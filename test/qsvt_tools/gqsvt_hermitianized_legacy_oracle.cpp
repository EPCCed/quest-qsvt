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
		std::array<char, 8>{'G', 'Q', 'H', '1', '8', 'L', 'E', '\0'};
constexpr std::uint32_t reference_version = 1U;

class ScopedQuESTEnvironment final {
 public:
	ScopedQuESTEnvironment() { initQuESTEnv(); }
	~ScopedQuESTEnvironment() {
		if (isQuESTEnvInit() != 0)
			finalizeQuESTEnv();
	}
};

class ScopedQureg final {
 public:
	explicit ScopedQureg(int qubits) : value_{createQureg(qubits)} {}
	~ScopedQureg() { destroyQureg(value_); }
	[[nodiscard]] auto get() noexcept -> Qureg& { return value_; }

 private:
	Qureg value_;
};

auto sqrt_positive(Eigen::MatrixXcd const& matrix) -> Eigen::MatrixXcd {
	Eigen::SelfAdjointEigenSolver<Eigen::MatrixXcd> solver(matrix);
	if (solver.info() != Eigen::Success) {
		throw std::runtime_error{"legacy Hermitianized eigensolver failed"};
	}
	auto roots = solver.eigenvalues().unaryExpr(
			[](double value) { return std::sqrt(std::max(0.0, value)); });
	return (solver.eigenvectors() * roots.asDiagonal() *
	        solver.eigenvectors().adjoint())
	    .eval();
}

auto source_encoding()
		-> qsvt_tools::block_encoding::BlockEncoding<Eigen::MatrixXcd> {
	auto matrix =
			(Eigen::Matrix2cd{} << std::complex<double>{0.21, 0.08},
	     std::complex<double>{0.31, 0.19}, std::complex<double>{-0.17, 0.11},
	     std::complex<double>{-0.23, -0.06})
					.finished();
	auto oracle = Eigen::Matrix4cd::Zero().eval();
	oracle.topLeftCorner<2, 2>() = matrix;
	oracle.topRightCorner<2, 2>() =
			sqrt_positive(Eigen::Matrix2cd::Identity() - matrix * matrix.adjoint());
	oracle.bottomLeftCorner<2, 2>() =
			sqrt_positive(Eigen::Matrix2cd::Identity() - matrix.adjoint() * matrix);
	oracle.bottomRightCorner<2, 2>() = -matrix.adjoint();
	auto isometry = Eigen::MatrixXcd::Zero(4, 2).eval();
	isometry.topRows(2).setIdentity();
	return {.U = std::move(oracle),
	        .PiL = isometry,
	        .PiR = std::move(isometry),
	        .alpha = 1.25};
}

auto controls() -> qsvt_tools::GQSVTControls {
	constexpr auto psi = std::array{0.23, -0.41, 0.17};
	constexpr auto phi = std::array{0.37, -0.29, 0.61};
	auto sequence =
			qsp_tools::solvers::make_gqsp_control_sequence<double>(psi, phi);
	if (!sequence)
		throw std::runtime_error{"legacy control construction failed"};
	auto result = qsvt_tools::GQSVTControls::direct(std::move(*sequence));
	if (!result)
		throw std::runtime_error{"legacy control admission failed"};
	return std::move(*result);
}

auto execute_full(qsvt_tools::circuit::Circuit const& circuit)
		-> Eigen::MatrixXcd {
	auto const& layout = circuit.gqsvt_layout();
	if (!layout)
		throw std::runtime_error{"legacy layout is missing"};
	auto const dimension = Eigen::Index{1} << layout->total_qubits();
	auto result = Eigen::MatrixXcd{dimension, dimension};
	for (Eigen::Index column = 0; column < dimension; ++column) {
		auto owner = ScopedQureg{layout->total_qubits()};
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

auto j_left(Eigen::MatrixXcd const& isometry) -> Eigen::MatrixXcd {
	auto result =
			Eigen::MatrixXcd::Zero(4 * isometry.rows(), isometry.cols()).eval();
	for (Eigen::Index row = 0; row < isometry.rows(); ++row) {
		result.row(4 * row) = isometry.row(row);
	}
	return result;
}

auto j_right(Eigen::MatrixXcd const& isometry) -> Eigen::MatrixXcd {
	auto result =
			Eigen::MatrixXcd::Zero(4 * isometry.rows(), isometry.cols()).eval();
	for (Eigen::Index row = 0; row < isometry.rows(); ++row) {
		result.row(4 * row + 2) = isometry.row(row);
	}
	return result;
}

template <class Value>
void write_value(std::ostream& output, Value const& value) {
	output.write(reinterpret_cast<char const*>(std::addressof(value)),
	             static_cast<std::streamsize>(sizeof(value)));
	if (!output)
		throw std::runtime_error{"failed to write legacy artifact"};
}

void write_matrix(std::ostream& output, Eigen::MatrixXcd const& matrix) {
	write_value(output, static_cast<std::uint32_t>(matrix.rows()));
	write_value(output, static_cast<std::uint32_t>(matrix.cols()));
	for (Eigen::Index column = 0; column < matrix.cols(); ++column) {
		for (Eigen::Index row = 0; row < matrix.rows(); ++row) {
			write_value(output, std::real(matrix(row, column)));
			write_value(output, std::imag(matrix(row, column)));
		}
	}
}

void write_reference(std::filesystem::path const& path) {
	auto source = source_encoding();
	auto encoding = qsvt_tools::encoding::from_block_encoding(source);
	if (!encoding)
		throw std::runtime_error{"legacy source admission failed"};
	auto admitted = controls();
	auto odd = qsvt_tools::circuit::create_gqsvt_circuit(
			*encoding, admitted, qsvt_tools::GQSVTPostselection::Odd,
			qsvt_tools::GQSVTStrategy::Hermitianized);
	auto even = qsvt_tools::circuit::create_gqsvt_circuit(
			*encoding, admitted, qsvt_tools::GQSVTPostselection::Even,
			qsvt_tools::GQSVTStrategy::Hermitianized);
	if (!odd || !even)
		throw std::runtime_error{"legacy route construction failed"};
	auto const jl = j_left(source.PiL);
	auto const jr = j_right(source.PiR);
	auto const odd_block = (jl.adjoint() * execute_full(*odd) * jr).eval();
	auto const even_block = (jr.adjoint() * execute_full(*even) * jr).eval();
	auto output = std::ofstream{path, std::ios::binary | std::ios::trunc};
	if (!output)
		throw std::runtime_error{"failed to open legacy artifact"};
	output.write(reference_magic.data(),
	             static_cast<std::streamsize>(reference_magic.size()));
	write_value(output, reference_version);
	write_matrix(output, odd_block);
	write_matrix(output, even_block);
}

}  // namespace

int main(int argc, char** argv) {
	if (argc != 2) {
		std::cerr << "usage: gqsvt_hermitianized_legacy_oracle OUTPUT\n";
		return 2;
	}
	try {
		auto const environment = ScopedQuESTEnvironment{};
		write_reference(argv[1]);
		return 0;
	} catch (std::exception const& exception) {
		std::cerr << exception.what() << '\n';
		return 1;
	}
}
