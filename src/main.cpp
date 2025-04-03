//
// Created by Erich Essmann on 07/02/2025.
//

#include "config/eigen.hpp"
#include "qsvt.hpp"
#include "qsp.hpp"

#include <cassert>
#include <cmath>

#include <spdlog/spdlog.h>
#include <matio.h>
#include <quest.h>

/**
 * @brief Contains an input data set consisting of matrix and angles
 */
struct InputData {
    Eigen::MatrixXcd matrix;
    std::vector<std::pair<double, double>> angles;

    /**
     * @brief Returns the number of qubits required to implement the circuit
     */
    int num_qubits_required() {
	return 1 + static_cast<int>(std::log2(matrix.rows() * 4));
    }
};

/**
 * @brief Load QSVT input data from a .mat file
 *
 * @param filename The name of the file to load
 * @param input_data The structure to load the data into
 * @return bool Success or failure
 */
static bool load_data(std::string filename, InputData& input_data) {
    mat_t* matfile = Mat_Open(filename.c_str(), MAT_ACC_RDONLY);
    if (matfile == nullptr) {
	spdlog::error("Cannot open input file {}", filename);
	return false;
    }

    // read coef data (angles) first
    matvar_t* coef = Mat_VarRead(matfile, "coef");
    if (coef == nullptr) {
	spdlog::error("Cannot read coef from input file {}", filename);
	Mat_Close(matfile);
	return false;
    }

    // sanity check data type and shape
    if ((coef->data_type != MAT_T_DOUBLE) || (coef->class_type != MAT_C_DOUBLE) ||
	(coef->rank > 2) || ((coef->rank == 2) && (coef->dims[1] != 1)) ||
	(coef->isComplex != 0)) {
	spdlog::error("coef data type incorrect in {}", filename);
	Mat_Close(matfile);
	return false;
    }

    // store angle data as pairs
    double* coef_ptr = static_cast<double*>(coef->data);
    input_data.angles.reserve(coef->dims[0] / 2);
    for (size_t i = 0; i < (coef->dims[0] - 1); i += 2) {
	input_data.angles.push_back(std::pair<double, double>(coef_ptr[i], coef_ptr[i+1]));
    }
    Mat_VarFree(coef);

    // read matrix data
    matvar_t* matrix = Mat_VarRead(matfile, "matrix");
    if (matrix == nullptr) {
	spdlog::error("Cannot read matrix from input file {}", filename);
	Mat_Close(matfile);
	return false;
    }
    Mat_Close(matfile);

    // sanity check data type and shape
    if ((matrix->data_type != MAT_T_DOUBLE) || (matrix->class_type != MAT_C_DOUBLE) ||
	(matrix->rank != 2) || (matrix->isComplex == 0)) {
	spdlog::error("matrix data type incorrect in {}", filename);
	return false;
    }

    // convert matrix data
    mat_complex_split_t* matsplit = static_cast<mat_complex_split_t*>(matrix->data);
    double *realptr = static_cast<double*>(matsplit->Re);
    double *imagptr = static_cast<double*>(matsplit->Im);
    
    input_data.matrix = Eigen::Matrix<double, Eigen::Dynamic, Eigen::Dynamic>(matrix->dims[0], matrix->dims[1]);
    for (size_t i = 0; i < matrix->dims[0]; i++) {
	for (size_t j = 0; j < matrix->dims[1]; j++) {
	    input_data.matrix(i, j) = std::complex<double>(realptr[(j * matrix->dims[0]) + i], imagptr[(j * matrix->dims[0]) + i]);
	}
    }

    Mat_VarFree(matrix);

    return true;
}

int main(int argc, char* argv[]) {
    qsp_tools::say_hello();
    qsvt_tools::version();

    // check arguments and load input data file
    if (argc != 2) {
	spdlog::error("Usage: {} <input filename>", argv[0]);
	return 1;
    }

    InputData input_data;
    if (!load_data(argv[1], input_data)) return 1;

    // set up QuEST environment
    initQuESTEnv();
    int num_qubits = input_data.num_qubits_required();
    Qureg qureg = createQureg(num_qubits);
    initZeroState(qureg);

    // run QSVT
    bool result = qsvt_tools::apply_gqsvt(qureg, input_data.matrix, input_data.angles);

    // print state vector and clean up
    reportQureg(qureg);
    destroyQureg(qureg);
    finalizeQuESTEnv();

    if (!result) return 1;
    return 0;
}
