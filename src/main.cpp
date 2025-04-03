//
// Created by Erich Essmann on 07/02/2025.
//

#include "config/eigen.hpp"
#include "qsvt.hpp"
#include "qsp.hpp"
#include "matlab_loader.hpp"

#include <cassert>
#include <cmath>
#include <string>
#include <iostream>

#include <CLI/CLI.hpp>
#include <spdlog/spdlog.h>
#include <quest.h>

/**
 * @brief Application entry point
 * 
 * @param argc Number of command line arguments
 * @param argv Command line arguments
 * @return int Exit code (0 for success, non-zero for errors)
 */
int main(int argc, char* argv[]) 
{
    // Set up command line argument parsing
    CLI::App app{"Quantum Singular Value Transformation (QSVT) Application"};
    app.set_version_flag("--version", "1.0.0");
    
    std::string input_filename;
    app.add_option("-i,--input", input_filename, "Input MATLAB .mat file containing matrix and angles")
        ->required()
        ->check(CLI::ExistingFile);
    
    bool verbose = false;
    app.add_flag("-v,--verbose", verbose, "Enable verbose output");
    
    bool quiet = false;
    app.add_flag("-q,--quiet", quiet, "Suppress all output except errors");
    
    // Parse command line arguments
    try {
        app.parse(argc, argv);
    } catch (const CLI::ParseError &e) {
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
        qsp_tools::say_hello();
        qsvt_tools::version();
        spdlog::info("Processing input file: {}", input_filename);
    }
    
    // Load input data file
    auto input_data_result = utils::load_matlab_data(input_filename);
    
    if (!input_data_result) {
        spdlog::error("{}", utils::get_matlab_error_message(input_data_result.error(), input_filename));
        return 1;
    }
    
    const auto& input_data = input_data_result.value();
    
    // Log matrix and angles information if verbose
    if (verbose) {
        spdlog::debug("Matrix dimensions: {} x {}", 
                    input_data.matrix.rows(), input_data.matrix.cols());
        spdlog::debug("Number of angle pairs: {}", input_data.angles.size());
    }

    // Set up QuEST environment
    initQuESTEnv();
    int num_qubits = input_data.num_qubits_required();
    
    if (verbose) {
        spdlog::debug("Number of qubits required: {}", num_qubits);
    }
    
    Qureg qureg = createQureg(num_qubits);
    initZeroState(qureg);

    // Run QSVT
    spdlog::info("Applying GQSVT...");
    bool result = qsvt_tools::apply_gqsvt(qureg, input_data.matrix, input_data.angles);

    if (result) {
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

    return result ? 0 : 1;
}
