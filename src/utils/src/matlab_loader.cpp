#include "matlab_loader.hpp"
#include <matio.h>
#include <spdlog/spdlog.h>
#include <complex>
#include <memory>
#include <ranges>
#include <string>
#include <format>

namespace utils {

/**
 * @brief Wrapper class for MATLAB file handle with RAII semantics
 */
class MatlabFile {
public:
    /**
     * @brief Constructor that opens a MATLAB file
     * 
     * @param filename Path to the MATLAB file to open
     */
    explicit MatlabFile(std::string_view filename) 
        : file_{Mat_Open(filename.data(), MAT_ACC_RDONLY)}
    {
    }

    /**
     * @brief Destructor that closes the file if open
     */
    ~MatlabFile() 
    {
        if (file_) {
            Mat_Close(file_);
        }
    }

    // Disable copy operations
    MatlabFile(const MatlabFile&) = delete;
    MatlabFile& operator=(const MatlabFile&) = delete;

    // Allow move operations
    MatlabFile(MatlabFile&& other) noexcept : file_{other.file_} 
    {
        other.file_ = nullptr;
    }
    
    MatlabFile& operator=(MatlabFile&& other) noexcept 
    {
        if (this != &other) {
            if (file_) {
                Mat_Close(file_);
            }
            file_ = other.file_;
            other.file_ = nullptr;
        }
        return *this;
    }

    /**
     * @brief Check if file is open
     * 
     * @return true if file is open
     * @return false if file is not open
     */
    [[nodiscard]] explicit operator bool() const noexcept 
    {
        return file_ != nullptr;
    }

    /**
     * @brief Get the raw MATLAB file handle
     * 
     * @return mat_t* The file handle
     */
    [[nodiscard]] auto get() const noexcept -> mat_t* 
    {
        return file_;
    }

private:
    mat_t* file_;
};

/**
 * @brief Wrapper class for MATLAB variable with RAII semantics
 */
class MatlabVar {
public:
    /**
     * @brief Constructor that reads a variable from a file
     * 
     * @param file The MATLAB file to read from
     * @param name The name of the variable to read
     */
    MatlabVar(const MatlabFile& file, const char* name)
        : var_{Mat_VarRead(file.get(), name)}
    {
    }

    /**
     * @brief Destructor that frees the variable if allocated
     */
    ~MatlabVar() 
    {
        if (var_) {
            Mat_VarFree(var_);
        }
    }

    // Disable copy operations
    MatlabVar(const MatlabVar&) = delete;
    MatlabVar& operator=(const MatlabVar&) = delete;

    // Allow move operations
    MatlabVar(MatlabVar&& other) noexcept : var_{other.var_} 
    {
        other.var_ = nullptr;
    }
    
    MatlabVar& operator=(MatlabVar&& other) noexcept 
    {
        if (this != &other) {
            if (var_) {
                Mat_VarFree(var_);
            }
            var_ = other.var_;
            other.var_ = nullptr;
        }
        return *this;
    }

    /**
     * @brief Check if variable was successfully read
     * 
     * @return true if variable is valid
     * @return false if variable is invalid
     */
    [[nodiscard]] explicit operator bool() const noexcept 
    {
        return var_ != nullptr;
    }

    /**
     * @brief Get the raw MATLAB variable handle
     * 
     * @return matvar_t* The variable handle
     */
    [[nodiscard]] auto get() const noexcept -> matvar_t* 
    {
        return var_;
    }

private:
    matvar_t* var_;
};

auto get_matlab_error_message(MatlabLoadError error, std::string_view filename) -> std::string
{
    switch (error) {
        case MatlabLoadError::FileOpenError:
            return std::format("Cannot open input file {}", filename);
        case MatlabLoadError::MissingCoefficients:
            return std::format("Cannot read coefficients from input file {}", filename);
        case MatlabLoadError::InvalidCoefficientFormat:
            return std::format("Coefficient data has incorrect format in {}", filename);
        case MatlabLoadError::MissingMatrix:
            return std::format("Cannot read matrix from input file {}", filename);
        case MatlabLoadError::InvalidMatrixFormat:
            return std::format("Matrix data has incorrect format in {}", filename);
        default:
            return std::format("Unknown error loading file {}", filename);
    }
}

/**
 * @brief Extract angle pairs from a MATLAB coefficient variable
 * 
 * @param coef The MATLAB variable containing coefficients
 * @return std::vector<std::pair<double, double>> Vector of angle pairs
 */
[[nodiscard]] auto extract_angle_pairs(const MatlabVar& coef) -> std::vector<std::pair<double, double>>
{
    const double* coef_ptr = static_cast<double*>(coef.get()->data);
    const size_t num_elements = coef.get()->dims[0];
    
    std::vector<std::pair<double, double>> angles;
    angles.reserve(num_elements / 2);
    
    // Group elements into pairs using ranges
    for (size_t i = 0; i < (num_elements - 1); i += 2) {
        angles.emplace_back(coef_ptr[i], coef_ptr[i+1]);
    }
    
    return angles;
}

/**
 * @brief Extract complex matrix from a MATLAB matrix variable
 * 
 * @param matrix The MATLAB variable containing the matrix
 * @return Eigen::MatrixXcd The extracted complex matrix
 */
[[nodiscard]] auto extract_complex_matrix(const MatlabVar& matrix) -> Eigen::MatrixXcd
{
    const auto* matrix_var = matrix.get();
    const auto* matsplit = static_cast<mat_complex_split_t*>(matrix_var->data);
    const double* realptr = static_cast<double*>(matsplit->Re);
    const double* imagptr = static_cast<double*>(matsplit->Im);
    
    const size_t rows = matrix_var->dims[0];
    const size_t cols = matrix_var->dims[1];
    
    Eigen::MatrixXcd result(rows, cols);
    
    for (size_t i = 0; i < rows; i++) {
        for (size_t j = 0; j < cols; j++) {
            const size_t idx = (j * rows) + i;
            result(i, j) = std::complex<double>(realptr[idx], imagptr[idx]);
        }
    }
    
    return result;
}

/**
 * @brief Validate coefficient data format
 * 
 * @param coef The MATLAB variable to validate
 * @return true if valid
 * @return false if invalid
 */
[[nodiscard]] auto is_valid_coefficient_format(const MatlabVar& coef) -> bool
{
    const auto* var = coef.get();
    return (var->data_type == MAT_T_DOUBLE) && 
           (var->class_type == MAT_C_DOUBLE) &&
           (var->rank <= 2) && 
           ((var->rank != 2) || (var->dims[1] == 1)) &&
           (var->isComplex == 0);
}

/**
 * @brief Validate matrix data format
 * 
 * @param matrix The MATLAB variable to validate
 * @return true if valid
 * @return false if invalid
 */
[[nodiscard]] auto is_valid_matrix_format(const MatlabVar& matrix) -> bool
{
    const auto* var = matrix.get();
    return (var->data_type == MAT_T_DOUBLE) && 
           (var->class_type == MAT_C_DOUBLE) &&
           (var->rank == 2) && 
           (var->isComplex == 1);
}

auto load_matlab_data(std::string_view filename) -> std::expected<InputData, MatlabLoadError>
{
    // Open the MATLAB file
    MatlabFile matfile(filename);
    if (!matfile) {
        spdlog::error("Cannot open input file {}", filename);
        return std::unexpected(MatlabLoadError::FileOpenError);
    }

    // Read coefficient data
    MatlabVar coef(matfile, "coef");
    if (!coef) {
        spdlog::error("Cannot read coefficients from input file {}", filename);
        return std::unexpected(MatlabLoadError::MissingCoefficients);
    }

    // Validate coefficient format
    if (!is_valid_coefficient_format(coef)) {
        spdlog::error("Coefficient data has incorrect format in {}", filename);
        return std::unexpected(MatlabLoadError::InvalidCoefficientFormat);
    }

    // Read matrix data
    MatlabVar matrix(matfile, "matrix");
    if (!matrix) {
        spdlog::error("Cannot read matrix from input file {}", filename);
        return std::unexpected(MatlabLoadError::MissingMatrix);
    }

    // Validate matrix format
    if (!is_valid_matrix_format(matrix)) {
        spdlog::error("Matrix data has incorrect format in {}", filename);
        return std::unexpected(MatlabLoadError::InvalidMatrixFormat);
    }

    // Create and populate the result
    InputData result;
    result.angles = extract_angle_pairs(coef);
    result.matrix = extract_complex_matrix(matrix);

    return result;
}

} // namespace utils