#pragma once

#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <Eigen/Core>
#include <limits>
#include <numbers>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace qsvt_tools::test::dense_reference {

using complex_t = std::complex<double>;

inline constexpr auto register_qubits = std::uint32_t{5};
inline constexpr auto reference_amplitude_count = std::size_t{1}
                                                  << register_qubits;
inline constexpr auto reference_record_count = std::size_t{55};
inline constexpr auto qubit_shift = 1;
inline constexpr auto theta = 0.31;
inline constexpr auto phi = -0.27;
inline constexpr auto lambda = 0.19;
inline constexpr auto rx_angle = 0.41;
inline constexpr auto ry_angle = -0.42;
inline constexpr auto rz_angle = 0.43;
inline constexpr auto axis_angle = 0.44;
inline constexpr auto phase_shift = 0.51;
inline constexpr auto phase_gadget = -0.52;
inline constexpr auto pauli_gadget = 0.53;
inline constexpr auto projector_phase = 0.54;
inline constexpr auto controlled_global_phase = 0.37;
inline constexpr auto structural_reference_ordinal =
		std::numeric_limits<std::uint32_t>::max();

struct Control final {
	int qubit{};
	bool on{};
};

struct ReferenceKey final {
	std::uint32_t gate_ordinal{};
	std::uint32_t sample_index{};
	bool adjoint{};

	auto operator==(ReferenceKey const&) const -> bool = default;
};

struct ReferenceRecord final {
	ReferenceKey key;
	std::vector<complex_t> amplitudes;
};

inline constexpr auto reference_magic = std::uint64_t{0x515356544C454731ULL};
inline constexpr auto reference_version = std::uint32_t{1};

inline auto deterministic_state(std::uint32_t qubits) -> Eigen::VectorXcd {
	auto const dimension = static_cast<Eigen::Index>(std::size_t{1} << qubits);
	auto state = Eigen::VectorXcd{dimension};
	for (Eigen::Index index = 0; index < dimension; ++index) {
		auto const real = static_cast<double>((index * 7 + 3) % 19) - 8.75;
		auto const imag = static_cast<double>((index * 11 + 5) % 23) - 11.5;
		state(index) = complex_t{real, imag};
	}
	return state.normalized();
}

inline auto controls_match(std::size_t basis, std::span<Control const> controls)
		-> bool {
	for (auto const& control : controls) {
		auto const bit =
				(basis >> static_cast<unsigned>(control.qubit)) & std::size_t{1};
		if (bit != static_cast<std::size_t>(control.on)) {
			return false;
		}
	}
	return true;
}

inline auto local_basis(std::size_t global_basis, std::span<int const> targets)
		-> std::size_t {
	auto local = std::size_t{};
	for (std::size_t bit = 0; bit < targets.size(); ++bit) {
		local |= ((global_basis >> static_cast<unsigned>(targets[bit])) & 1U)
		         << bit;
	}
	return local;
}

inline auto replace_local_basis(std::size_t global_basis,
                                std::span<int const> targets,
                                std::size_t local) -> std::size_t {
	auto result = global_basis;
	for (std::size_t bit = 0; bit < targets.size(); ++bit) {
		auto const mask = std::size_t{1} << static_cast<unsigned>(targets[bit]);
		result &= ~mask;
		if (((local >> bit) & 1U) != 0U) {
			result |= mask;
		}
	}
	return result;
}

inline auto full_reference_matrix(Eigen::MatrixXcd const& local,
                                  std::span<int const> targets,
                                  std::span<Control const> controls,
                                  std::uint32_t qubits) -> Eigen::MatrixXcd {
	auto const dimension = std::size_t{1} << qubits;
	auto const local_dimension = std::size_t{1} << targets.size();
	if (local.rows() != static_cast<Eigen::Index>(local_dimension) ||
	    local.cols() != static_cast<Eigen::Index>(local_dimension)) {
		throw std::invalid_argument{"local reference matrix has the wrong size"};
	}
	Eigen::MatrixXcd result =
			Eigen::MatrixXcd::Zero(static_cast<Eigen::Index>(dimension),
	                           static_cast<Eigen::Index>(dimension));
	for (std::size_t column = 0; column < dimension; ++column) {
		if (!controls_match(column, controls)) {
			result(static_cast<Eigen::Index>(column),
			       static_cast<Eigen::Index>(column)) = 1.0;
			continue;
		}
		auto const local_column = local_basis(column, targets);
		for (std::size_t local_row = 0; local_row < local_dimension; ++local_row) {
			auto const row = replace_local_basis(column, targets, local_row);
			result(static_cast<Eigen::Index>(row),
			       static_cast<Eigen::Index>(column)) =
					local(static_cast<Eigen::Index>(local_row),
			          static_cast<Eigen::Index>(local_column));
		}
	}
	return result;
}

inline auto shifted_targets(std::span<int const> targets) -> std::vector<int> {
	auto result = std::vector<int>{};
	result.reserve(targets.size());
	for (auto const target : targets) {
		result.push_back(target + qubit_shift);
	}
	return result;
}

inline auto shifted_controls() -> std::vector<Control> {
	return {{2 + qubit_shift, false}, {3 + qubit_shift, true}};
}

inline auto pauli_matrix(char pauli) -> Eigen::Matrix2cd {
	switch (pauli) {
		case 'X':
			return (Eigen::Matrix2cd{} << 0.0, 1.0, 1.0, 0.0).finished();
		case 'Y':
			return (Eigen::Matrix2cd{} << 0.0, -complex_t{0.0, 1.0},
			        complex_t{0.0, 1.0}, 0.0)
			    .finished();
		case 'Z':
			return (Eigen::Matrix2cd{} << 1.0, 0.0, 0.0, -1.0).finished();
		default:
			return Eigen::Matrix2cd::Identity();
	}
}

inline auto pauli_word_matrix(std::string const& word) -> Eigen::MatrixXcd {
	auto const dimension = std::size_t{1} << word.size();
	Eigen::MatrixXcd result =
			Eigen::MatrixXcd::Zero(static_cast<Eigen::Index>(dimension),
	                           static_cast<Eigen::Index>(dimension));
	for (std::size_t column = 0; column < dimension; ++column) {
		auto row = column;
		auto coefficient = complex_t{1.0, 0.0};
		for (std::size_t bit = 0; bit < word.size(); ++bit) {
			auto const set = ((column >> bit) & 1U) != 0U;
			switch (word[bit]) {
				case 'X':
					row ^= std::size_t{1} << bit;
					break;
				case 'Y':
					row ^= std::size_t{1} << bit;
					coefficient *= set ? complex_t{0.0, -1.0} : complex_t{0.0, 1.0};
					break;
				case 'Z':
					coefficient *= set ? -1.0 : 1.0;
					break;
				default:
					break;
			}
		}
		result(static_cast<Eigen::Index>(row), static_cast<Eigen::Index>(column)) =
				coefficient;
	}
	return result;
}

inline auto axis() -> Eigen::Vector3d {
	return Eigen::Vector3d{1.0, 2.0, -2.0}.normalized();
}

inline auto axis_rotation(double angle, Eigen::Vector3d rotation_axis)
		-> Eigen::Matrix2cd {
	rotation_axis.normalize();
	auto const cosine = std::cos(angle / 2.0);
	auto const sine = std::sin(angle / 2.0);
	auto const generator =
			Eigen::Matrix2cd{rotation_axis.x() * pauli_matrix('X') +
	                     rotation_axis.y() * pauli_matrix('Y') +
	                     rotation_axis.z() * pauli_matrix('Z')};
	return cosine * Eigen::Matrix2cd::Identity() -
	       complex_t{0.0, sine} * generator;
}

inline auto gqsvt_rotation(double theta_value,
                           double phi_value,
                           double lambda_value) -> Eigen::Matrix2cd {
	auto constexpr imaginary = complex_t{0.0, 1.0};
	return (Eigen::Matrix2cd{}
	            << std::exp(imaginary * (phi_value + lambda_value)) *
	                   std::cos(theta_value),
	        std::exp(imaginary * phi_value) * std::sin(theta_value),
	        std::exp(imaginary * lambda_value) * std::sin(theta_value),
	        -std::cos(theta_value))
	    .finished();
}

inline auto swap_matrix() -> Eigen::Matrix4cd {
	return (Eigen::Matrix4cd{} << 1.0, 0.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0,
	        1.0, 0.0, 0.0, 0.0, 0.0, 0.0, 1.0)
	    .finished();
}

inline auto sqrt_swap_matrix() -> Eigen::Matrix4cd {
	auto constexpr plus = complex_t{0.5, 0.5};
	auto constexpr minus = complex_t{0.5, -0.5};
	return (Eigen::Matrix4cd{} << 1.0, 0.0, 0.0, 0.0, 0.0, plus, minus, 0.0, 0.0,
	        minus, plus, 0.0, 0.0, 0.0, 0.0, 1.0)
	    .finished();
}

inline auto all_ones_phase(std::size_t qubits, complex_t phase)
		-> Eigen::MatrixXcd {
	auto const dimension = static_cast<Eigen::Index>(std::size_t{1} << qubits);
	Eigen::MatrixXcd result = Eigen::MatrixXcd::Identity(dimension, dimension);
	result(dimension - 1, dimension - 1) = phase;
	return result;
}

inline auto phase_gadget_matrix(std::size_t qubits, double angle)
		-> Eigen::MatrixXcd {
	auto const z_word = pauli_word_matrix(std::string(qubits, 'Z'));
	return std::cos(angle / 2.0) *
	           Eigen::MatrixXcd::Identity(z_word.rows(), z_word.cols()) -
	       complex_t{0.0, std::sin(angle / 2.0)} * z_word;
}

inline auto pauli_gadget_matrix(std::string const& word, double angle)
		-> Eigen::MatrixXcd {
	auto const pauli = pauli_word_matrix(word);
	return std::cos(angle / 2.0) *
	           Eigen::MatrixXcd::Identity(pauli.rows(), pauli.cols()) -
	       complex_t{0.0, std::sin(angle / 2.0)} * pauli;
}

inline auto diagonal_values() -> Eigen::Vector4cd {
	return (Eigen::Vector4cd{} << complex_t{1.0, 0.0}, complex_t{0.0, 1.0},
	        complex_t{-1.0, 0.0}, complex_t{0.0, -1.0})
	    .finished();
}

inline auto dense_unitary_matrix() -> Eigen::Matrix4cd {
	Eigen::Matrix4cd result = Eigen::Matrix4cd::Zero();
	result(1, 0) = std::polar(1.0, 0.17);
	result(3, 1) = std::polar(1.0, -0.31);
	result(0, 2) = std::polar(1.0, 0.43);
	result(2, 3) = std::polar(1.0, -0.59);
	return result;
}

inline auto coordinate_projector_matrix() -> Eigen::Matrix4cd {
	Eigen::Matrix4cd result = Eigen::Matrix4cd::Zero();
	result(1, 1) = 1.0;
	return result;
}

inline auto isometry_value() -> Eigen::MatrixXcd {
	Eigen::MatrixXcd result = Eigen::MatrixXcd::Zero(4, 1);
	auto constexpr inv_sqrt_two = 1.0 / std::numbers::sqrt2;
	result(1, 0) = complex_t{inv_sqrt_two, 0.0};
	result(2, 0) = complex_t{0.0, inv_sqrt_two};
	return result;
}

inline auto isometry_projector_matrix() -> Eigen::Matrix4cd {
	auto const value = isometry_value();
	return (value * value.adjoint()).eval();
}

inline auto dense_projector_matrix() -> Eigen::Matrix4cd {
	Eigen::Matrix4cd result = Eigen::Matrix4cd::Zero();
	result(0, 0) = 0.5;
	result(0, 3) = complex_t{0.0, -0.5};
	result(3, 0) = complex_t{0.0, 0.5};
	result(3, 3) = 0.5;
	return result;
}

inline auto projector_phase_matrix(Eigen::MatrixXcd const& projector,
                                   double phase) -> Eigen::MatrixXcd {
	auto const positive = std::polar(1.0, phase);
	auto const negative = std::conj(positive);
	return (negative *
	            Eigen::MatrixXcd::Identity(projector.rows(), projector.cols()) +
	        (positive - negative) * projector)
	    .eval();
}

inline auto projector_reflection_matrix(Eigen::MatrixXcd const& projector)
		-> Eigen::MatrixXcd {
	return (2.0 * projector -
	        Eigen::MatrixXcd::Identity(projector.rows(), projector.cols()))
	    .eval();
}

inline auto global_phase_matrix() -> Eigen::Matrix2cd {
	return std::polar(1.0, controlled_global_phase) *
	       Eigen::Matrix2cd::Identity();
}

}  // namespace qsvt_tools::test::dense_reference
