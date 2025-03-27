//
// Port of Tyson Jones' algorithm for efficient Pauli decomposition
//
#include "pauli_decomposer.hpp"

#include <spdlog/spdlog.h>
#include <cmath>
#include <string_view>

namespace qsvt_tools::pauli {


/**
 * @brief Maps a Pauli index to its name (I, X, Y, Z)
 *
 * @param idx Pauli index (0-3)
 * @return string_view Pauli name
 */
std::string_view pauli_name(uint8_t idx) {
    constexpr std::array<std::string_view, 4> names = {"I", "X", "Y", "Z"};
    return names[idx & 3];
}

/**
 * @brief Generates the Pauli string name for a given index
 *
 * @param pauli_index The index of the Pauli string
 * @param num_qubits The number of qubits
 * @return std::string The Pauli string (e.g., "XYZ")
 */
std::string pauli_string_name(uint64_t pauli_index, uint8_t num_qubits) {
    std::string result;
    result.reserve(static_cast<size_t>(num_qubits));

    // Read the Pauli operators from right to left (little-endian)
    for (int q = static_cast<int>(num_qubits) - 1; q >= 0; --q) {
        uint8_t const flag = get_pauli_flag(pauli_index, static_cast<uint8_t>(q));
        result += pauli_name(flag);
    }

    return result;
}

/**
 * @brief Create a structured result with Pauli coefficients and their string representations
 *
 * @param coeffs Vector of Pauli coefficients
 * @param num_qubits Number of qubits
 * @return std::vector<std::pair<std::string, std::complex<double>>> Pauli strings and coefficients
 */
std::vector<std::pair<std::string, std::complex<double>>>
get_named_pauli_decomposition(const Eigen::VectorXcd& coeffs, uint8_t num_qubits) {
    std::vector<std::pair<std::string, std::complex<double>>> result;
    result.reserve(static_cast<size_t>(coeffs.size()));

    const double threshold = 1e-10; // Threshold to exclude negligible terms

    for (Eigen::Index i = 0; i < coeffs.size(); ++i) {
        if (std::abs(coeffs(i)) > threshold) {
            std::string name = pauli_string_name(static_cast<uint64_t>(i), num_qubits);
            result.emplace_back(std::move(name), coeffs(i));
        }
    }

    return result;
}

} // namespace qsvt_tools::pauli