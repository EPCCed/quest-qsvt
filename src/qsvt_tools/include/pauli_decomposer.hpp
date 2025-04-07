//
// Port of Tyson Jones' algorithm for efficient Pauli decomposition
//
#pragma once

#include "config/eigen.hpp"

#include <array>
#include <bit>
#include <cmath>
#include <complex>
#include <Eigen/Dense>
#include <new>
#include <span>
#include <vector>

/**
 * @brief Namespace for Pauli decomposition functionality
 * 
 * This namespace provides utilities for decomposing quantum operators 
 * into linear combinations of Pauli tensors. It implements an efficient
 * algorithm based on Gray codes to compute the Pauli coefficients for any
 * quantum matrix, using parallelization for better performance.
 */
namespace qsvt_tools::pauli {

/**
 * @brief Pauli matrices used in the decomposition
 *
 * Index 0: I (identity)
 * Index 1: X (Pauli-X)
 * Index 2: Y (Pauli-Y)
 * Index 3: Z (Pauli-Z)
 */
inline std::array const PAULI_MATRICES = {
	// Identity
	(Eigen::Matrix2cd() << 1.0, 0.0, 0.0, 1.0).finished(),
	// X
	(Eigen::Matrix2cd() << 0.0, 1.0, 1.0, 0.0).finished(),
	// Y
	(Eigen::Matrix2cd() << 0.0,
	 std::complex<double>(0.0, -1.0),
	 std::complex<double>(0.0, 1.0),
	 0.0)
		.finished(),
	// Z
	(Eigen::Matrix2cd() << 1.0, 0.0, 0.0, -1.0).finished()};

/**
 * @brief Extracts the Pauli flag (0,1,2,3) for a specific qubit position
 *
 * @param pauli_index The index of the Pauli string
 * @param position The qubit position
 * @return uint8_t The Pauli flag (0=I, 1=X, 2=Y, 3=Z)
 */
inline uint8_t get_pauli_flag(uint64_t pauli_index, uint8_t position) {
  return static_cast<uint8_t>((pauli_index >> (2 * position)) & 3);
}

/**
 * @brief Creates a bitmask where 1 indicates X or Y Pauli at that position
 *
 * @param pauli_index The index of the Pauli string
 * @param num_qubits The number of qubits
 * @return uint64_t The bitmask
 */
inline uint64_t get_mask_of_xy(uint64_t pauli_index, uint8_t num_qubits) {
  uint64_t mask = 0;

  for (uint8_t t = 0; t < num_qubits; ++t) {
	uint8_t p = get_pauli_flag(pauli_index, t);
	// Check if Pauli is X or Y (values 1 or 2)
	bool is_xy = (p > 0) && (p < 3);
	mask |= (is_xy ? 1ULL : 0ULL) << t;
  }

  return mask;
}

/**
 * @brief Gets the value of the Pauli matrix element for a specific
 * configuration
 *
 * @param pauli_index The index of the Pauli string
 * @param position The qubit position
 * @param state_index The state index
 * @param mask The bitmask of X/Y Paulis
 * @return std::complex<double> The matrix element
 */
inline std::complex<double> get_pauli_elem(uint64_t pauli_index,
										   uint8_t position,
										   uint64_t state_index,
										   uint64_t mask) {
  uint8_t const p = get_pauli_flag(pauli_index, position);
  uint8_t const a = static_cast<uint8_t>((state_index >> position) & 1);
  uint8_t const b = a ^ static_cast<uint8_t>((mask >> position) & 1);
  return PAULI_MATRICES[p](a, b);
}

/**
 * @brief Computes the product of Pauli elements for a specific state
 *
 * @param pauli_index The index of the Pauli string
 * @param state_index The state index
 * @param mask The bitmask of X/Y Paulis
 * @param num_qubits The number of qubits
 * @return std::complex<double> The product
 */
inline std::complex<double> get_factor(uint64_t pauli_index,
									   uint64_t state_index,
									   uint64_t mask,
									   uint8_t num_qubits) {
  std::complex<double> factor = 1.0;

  for (uint8_t t = 0; t < num_qubits; ++t) {
	factor *= get_pauli_elem(pauli_index, t, state_index, mask);
  }

  return factor;
}

/**
 * @brief Computes the Gray code for a given index
 *
 * @param n The index
 * @return uint64_t The Gray code
 */
inline uint64_t get_gray_code(uint64_t n) {
  return n ^ (n >> 1);
}

/**
 * @brief Finds the position of the bit that has changed between two Gray codes
 *
 * @param i First Gray code
 * @param j Second Gray code
 * @return uint8_t The position of the changed bit
 */
inline uint8_t get_changed_bit(uint64_t i, uint64_t j) {
  uint64_t diff = i ^ j;
  // Use built-in functions with explicit casts to avoid warnings
  if (diff == 0) {
	return 0;  // No bits differ
  }

  // Return position of the least significant bit that is set
  return static_cast<uint8_t>(std::countr_zero(diff));
}

/**
 * @brief Calculate a single Pauli coefficient using the fast algorithm
 *
 * @param pauli_index The index of the Pauli string
 * @param matrix The input matrix
 * @param num_qubits The number of qubits
 * @return std::complex<double> The coefficient
 */
template <typename Derived>
std::complex<double> calc_pauli_coeff_fast(
	uint64_t pauli_index,
	Eigen::MatrixBase<Derived> const& matrix,
	uint8_t num_qubits) {
  std::complex<double> coeff = 0.0;
  uint64_t mask = get_mask_of_xy(pauli_index, num_qubits);
  uint64_t dim = 1ULL << num_qubits;

  // Evaluate factor_0 in full
  std::complex<double> factor = get_factor(pauli_index, 0, mask, num_qubits);
  coeff += factor * matrix(static_cast<Eigen::Index>(mask), 0);

  // Recurrently evaluate factor_i
  for (uint64_t k = 1; k < dim; ++k) {
	uint64_t i = get_gray_code(k);
	uint64_t j = get_gray_code(k - 1);
	uint8_t t = get_changed_bit(i, j);

	std::complex<double> c = get_pauli_elem(pauli_index, t, i, mask);
	std::complex<double> d = get_pauli_elem(pauli_index, t, j, mask);
	uint64_t f = i ^ mask;

	// By revising one term in factor's product
	factor *= c / d;
	coeff += factor * matrix(static_cast<Eigen::Index>(f), static_cast<Eigen::Index>(i));
  }

  coeff /= static_cast<double>(dim);
  return coeff;
}

/**
 * @brief Calculate all Pauli coefficients for the given matrix
 *
 * @param matrix The input matrix
 * @param num_qubits The number of qubits
 * @return Eigen::VectorXcd Vector of all Pauli coefficients
 */
template <typename Derived>
Eigen::VectorXcd get_all_pauli_coefficients(
	Eigen::MatrixBase<Derived> const& matrix,
	uint8_t num_qubits) {
  uint64_t const num_coeffs = 1ULL << (2 * num_qubits);
  Eigen::VectorXcd coeffs(num_coeffs);

  constexpr int cache_line_size = std::hardware_destructive_interference_size;
  constexpr int elems_per_cache_line =
	  cache_line_size / sizeof(std::complex<double>);
  constexpr int chunk_size = std::max(16, elems_per_cache_line);

#pragma omp parallel default(none) shared(coeffs, matrix, num_coeffs, num_qubits)
  {
	std::vector<std::pair<Eigen::Index, std::complex<double>>> local_results;
	local_results.reserve(chunk_size * 2);

#pragma omp for schedule(dynamic, chunk_size) nowait
	for (uint64_t n = 0; n < num_coeffs; ++n) {
	  local_results.emplace_back(n, calc_pauli_coeff_fast(n, matrix, num_qubits));
	}

#pragma omp critical
	{
	  for (auto const& [idx, val] : local_results) {
		coeffs(idx) = val;
	  }
	}
  }

  return coeffs;
}

/**
 * @brief Calculate all Pauli coefficients and return as a vector
 *
 * @param matrix The input matrix
 * @return Eigen::VectorXcd Vector of all Pauli coefficients
 */
template <typename Derived>
Eigen::VectorXcd decompose_matrix_to_pauli(
	Eigen::MatrixBase<Derived> const& matrix) {
  // Determine number of qubits from matrix dimensions
  uint64_t matrix_dim = static_cast<uint64_t>(matrix.rows());
  uint8_t num_qubits = static_cast<uint8_t>(std::log2(matrix_dim));

  // Verify matrix is square and dimensions are power of 2
  if (matrix.rows() != matrix.cols() || (1ULL << num_qubits) != matrix_dim) {
	throw std::invalid_argument(
		"Matrix dimensions must be square and a power of 2");
  }

  return get_all_pauli_coefficients(matrix, num_qubits);
}

/**
 * @brief Create a structured result with Pauli coefficients and their string
 * representations
 *
 * @param coeffs Vector of Pauli coefficients
 * @param num_qubits Number of qubits
 * @return std::vector<std::pair<std::string, std::complex<double>>> Pauli
 * strings and coefficients
 */
std::vector<std::pair<std::string, std::complex<double>>>
get_named_pauli_decomposition(Eigen::VectorXcd const& coeffs,
							  uint8_t num_qubits);

/**
 * @brief Generates the Pauli string name for a given index
 *
 * @param pauli_index The index of the Pauli string
 * @param num_qubits The number of qubits
 * @return std::string The Pauli string (e.g., "XYZ")
 */
std::string pauli_string_name(uint64_t pauli_index, uint8_t num_qubits);

}  // namespace qsvt_tools::pauli