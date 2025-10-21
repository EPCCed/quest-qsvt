//
// Created by Erich Essmann on 07/02/2025.
//

#include "config/eigen.hpp"
#include "qsp.hpp"
#include "qsvt.hpp"

#include <cassert>
#include <cmath>
#include <iostream>
#include <string>

#include <fmt/format.h>
#include <fmt/os.h>
#include <fmt/std.h>
#include <quest.h>
#include <spdlog/spdlog.h>
#include <CLI/CLI.hpp>

#include "matrix_loader.hpp"

/**
 * @brief Application entry point
 *
 * @param argc Number of command line arguments
 * @param argv Command line arguments
 * @return int Exit code (0 for success, non-zero for errors)
 */
int main(int argc, char* argv[]) {
	// Set up command line argument parsing
	CLI::App app{"Quantum Singular Value Transformation (QSVT) Application"};
	app.set_version_flag("--version", "1.0.0");

	std::string input_filename;
	std::string angle_filename;
	std::string poly_filename;
	// TODO: numpy matrix sparse format instead
	app.add_option("-m,--matrix", input_filename,
	               "Input numpy .npz file containing matrix")
			->required()
			->check(CLI::ExistingFile);

	app.add_option("-a,--angles", angle_filename,
	               "Input json file containing qsp angles")
			->required()
			->check(CLI::ExistingFile);

	app.add_option("-p,--polynomial", poly_filename,
	               "Input json file containing polynomial coefficients")
			->required()
			->check(CLI::ExistingFile);

	bool verbose = false;
	app.add_flag("-v,--verbose", verbose, "Enable verbose output");

	bool quiet = false;
	app.add_flag("-q,--quiet", quiet, "Suppress all output except errors");

	// Parse command line arguments
	try {
		app.parse(argc, argv);
	} catch (CLI::ParseError const& e) {
		return app.exit(e);
	}

	// Configure logging
	if (quiet) {
		spdlog::set_level(spdlog::level::err);
	} else if (verbose) {
		spdlog::set_level(spdlog::level::debug);
	} else {
		spdlog::set_level(spdlog::level::info);
	}

	// Print header information
	if (!quiet) {
		qsvt_tools::version();
		spdlog::info("Processing input file: {}", input_filename);
	}

	// Load input data file
	std::filesystem::path const mat_path(input_filename);
	auto input_data_result = utils::loader::read_h5_matrix(mat_path);

	if (!input_data_result) {
		auto err_str = fmt::format("{}", input_data_result.error());
		spdlog::error("{}", input_data_result.error());
		return 1;
	}

	auto const& input_data = input_data_result.value();

	// Log matrix and angles information if verbose
	if (verbose) {
		std::visit(
				[](auto mat) {
					spdlog::debug("Matrix dimensions: {} x {}", mat.rows(), mat.cols());
					spdlog::debug("Number of angle pairs: {}", mat.size());
				},
				input_data);
	}

	// Set up QuEST environment
	initQuESTEnv();
	int num_qubits = 2;  // input_data.num_qubits_required();

	if (verbose) {
		spdlog::debug("Number of qubits required: {}", num_qubits);
	}

	Qureg qureg = createQureg(num_qubits);
	// TODO: Specify State vector
	initPlusState(qureg);

	// Run QSVT
	spdlog::info("Applying GQSVT...");
	// bool result =
	//		qsvt_tools::apply_gqsvt(qureg, input_data, {});  // input_data.angles);

	if (false) {
		spdlog::info("GQSVT applied successfully");
	} else {
		spdlog::error("Failed to apply GQSVT");
	}

	// Print state vector and clean up
	if (!quiet) {
		spdlog::info("Final quantum state:");
		reportQureg(qureg);
	}

	destroyQureg(qureg);
	finalizeQuESTEnv();

	// TODO: c shim for matrix invert
	// fortran shim
	// TODO: input plain qssp angles as json
	// TODO: input(mat, angles) by 20/10/2025, C/Fortran static library target,
	// plain QSVT, Encoding,

	// return result ? 0 : 1;
}
