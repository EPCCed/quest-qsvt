module;
#include "config/eigen.hpp"

#include <bit>
#include <Eigen/Eigen>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

export module matlab;

export namespace utils::matlab {

/**
 * @brief Contains an input data set consisting of matrix and angles for QSVT
 */
struct InputData {
	Eigen::MatrixXcd matrix;
	std::vector<std::pair<double, double>> angles;

	/**
	 * @brief Returns the number of qubits required to implement the circuit
	 * @return int The number of qubits needed
	 */
	[[nodiscard]] auto num_qubits_required() const -> int {
		return std::bit_width(static_cast<std::uint64_t>(matrix.rows() * 4));
	}
};

/**
 * @brief Error types that can occur during MATLAB file loading
 */
enum class MatlabLoadError {
	FileOpenError,
	MissingCoefficients,
	InvalidCoefficientFormat,
	MissingMatrix,
	InvalidMatrixFormat
};

/**
 * @brief Get a descriptive error message for a MatlabLoadError
 *
 * @param error The error type
 * @param filename The filename that was being loaded
 * @return std::string A human-readable error message
 */
[[nodiscard]] auto get_matlab_error_message(MatlabLoadError error,
                                            std::string_view filename)
		-> std::string;

/**
 * @brief Load QSVT input data from a .mat file
 *
 * @param filename The name of the file to load
 * @return std::expected<InputData, MatlabLoadError> The loaded data or an error
 */
[[nodiscard]] auto load_matlab_data(std::string_view filename)
		-> std::expected<InputData, MatlabLoadError>;

}  // namespace utils