#include "qsvt_driver.hpp"

#include <CLI/CLI.hpp>
#include <CLI/ExtraValidators.hpp>

#include <cstdlib>
#include <filesystem>
#include <optional>
#include <string>

#include <spdlog/spdlog.h>

using qsvt::driver::InitialStatePreset;

auto main(int argc, char* argv[]) -> int {
	std::string matrix_path;
	std::string qsp_path;
	bool verbose = false;
	bool quiet = false;
	std::filesystem::path state_file_path;
	std::filesystem::path data_state_file_path;
	std::string init_state_choice;
	std::filesystem::path state_output_path;
	std::string postselection_choice = "auto";
	bool disable_postselection = false;
	bool allow_precomputed_fallback = false;

	CLI::App app{"Quantum Singular Value Transformation (QSVT) Application"};
	app.set_version_flag("--version", "1.0.0");

	auto* matrix_option = app.add_option(
			"-m,--matrix", matrix_path,
			"Input matrix file (.h5 supported by the loader)");
	matrix_option->required(true);
	matrix_option->check(CLI::ExistingFile);

	auto* qsp_option =
			app.add_option("--qsp,--angles", qsp_path,
			               "JSON input describing QSP/GQSP angles or a polynomial");
	qsp_option->required(true);
	qsp_option->check(CLI::ExistingFile);

	app.add_flag("-v,--verbose", verbose, "Enable verbose logging");
	app.add_flag("-q,--quiet", quiet, "Suppress informational logging");

	auto* state_group = app.add_option_group(
			"State initialisation",
			"Select how to prepare the initial quantum state (choose exactly one)");
	auto* state_file_option =
			state_group
					->add_option("--state-file", state_file_path,
					             "Load an initial pure state from an HDF5 file")
					->check(CLI::ExistingFile)
					->type_name("FILE");
	auto* data_state_file_option =
			state_group
					->add_option("--data-state-file", data_state_file_path,
					             "Load a data-register state from an HDF5 file and embed it automatically")
					->check(CLI::ExistingFile)
					->type_name("FILE");
	auto state_choices =
			CLI::CheckedTransformer({{"zero", "zero"},
			                         {"plus", "plus"},
			                         {"random", "random"}},
			                        CLI::ignore_case);
	auto* init_state_option =
			state_group
					->add_option("--init-state", init_state_choice,
					             "Initialise the register to a preset state (zero|plus|random)")
					->transform(state_choices)
					->type_name("PRESET");
	state_group->require_option(1);

	auto* state_output_option =
			app.add_option("--state-output", state_output_path,
			               "Write the final state amplitudes to an HDF5 file")
			        ->type_name("FILE");

	auto postselection_choices =
			CLI::CheckedTransformer({{"auto", "auto"},
			                         {"odd", "odd"},
			                         {"even", "even"},
			                         {"none", "none"}},
			                        CLI::ignore_case);
	app.add_option("--postselection", postselection_choice,
	               "GQSVT postselection mode (auto|odd|even|none)")
	        ->transform(postselection_choices)
	        ->type_name("MODE");
	app.add_flag("--no-postselection", disable_postselection,
	             "Disable GQSVT postselection (equivalent to --postselection none)");
	app.add_flag("--allow-precomputed-fallback", allow_precomputed_fallback,
	             "Allow fallback to built-in precomputed GQSP phases when solving the default polynomial fails");

	try {
		app.parse(argc, argv);
	} catch (CLI::ParseError const& e) {
		return app.exit(e);
	}

	if (quiet) {
		spdlog::set_level(spdlog::level::err);
	} else if (verbose) {
		spdlog::set_level(spdlog::level::debug);
	} else {
		spdlog::set_level(spdlog::level::info);
	}

	bool const state_file_selected = state_file_option->count() > 0;
	bool const data_state_file_selected = data_state_file_option->count() > 0;
	bool const init_state_selected = init_state_option->count() > 0;
	bool const state_output_requested = state_output_option->count() > 0;

	std::optional<InitialStatePreset> preset_state;
	if (init_state_selected) {
		auto parsed = qsvt::driver::parse_init_state(init_state_choice);
		if (!parsed) {
			spdlog::error("Unsupported init-state preset '{}'", init_state_choice);
			return EXIT_FAILURE;
		}
		preset_state = parsed;
	}

	if (disable_postselection) {
		postselection_choice = "none";
	}
	auto postselection_mode =
			qsvt::driver::parse_postselection(postselection_choice);
	if (!postselection_mode) {
		spdlog::error("Unsupported postselection mode '{}'", postselection_choice);
		return EXIT_FAILURE;
	}

	qsvt::driver::CliConfig const config{
			.matrix_path = std::filesystem::path{matrix_path},
			.qsp_input_path = std::filesystem::path{qsp_path},
			.verbose = verbose,
				.quiet = quiet,
				.state_file = state_file_selected
				                      ? std::optional<std::filesystem::path>{state_file_path}
				                      : std::nullopt,
				.data_state_file = data_state_file_selected
					                   ? std::optional<std::filesystem::path>{data_state_file_path}
					                   : std::nullopt,
				.preset_state = preset_state,
				.state_output = state_output_requested
					                        ? std::optional<std::filesystem::path>{state_output_path}
					                        : std::nullopt,
				.postselection = *postselection_mode,
				.allow_precomputed_fallback = allow_precomputed_fallback};

	return qsvt::driver::run_simulation(config);
}
