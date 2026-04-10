#include "qsvt_driver.hpp"

#include <CLI/CLI.hpp>
#include <CLI/ExtraValidators.hpp>

#include <cstdlib>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include <spdlog/spdlog.h>

using qsvt::driver::InitialStatePreset;
using qsvt::driver::QSVTMethod;
using qsvt::driver::WorkflowMode;

namespace {

auto should_inject_default_solve(std::vector<std::string> const& args) -> bool {
	if (args.empty()) {
		return false;
	}
	for (auto const& arg : args) {
		if (arg == "solve" || arg == "embedded") {
			return false;
		}
		if (arg == "-h" || arg == "--help" || arg == "--version") {
			return false;
		}
	}
	return true;
}

}  // namespace

auto main(int argc, char* argv[]) -> int {
	bool verbose = false;
	bool quiet = false;

	std::string solve_matrix_path;
	std::string solve_qsp_path;
	std::filesystem::path rhs_state_file_path;
	std::string solve_init_state_choice;
	std::filesystem::path solve_state_output_path;
	std::filesystem::path solve_solution_output_path;
	std::string solve_method_choice = "generalized";
	bool solve_allow_precomputed_fallback = false;
	double solve_transform_scale = 1.0;

	std::string embedded_matrix_path;
	std::filesystem::path embedded_operator_file_path;
	std::string embedded_qsp_path;
	std::filesystem::path embedded_state_file_path;
	std::filesystem::path embedded_data_state_file_path;
	std::string embedded_init_state_choice;
	std::filesystem::path embedded_state_output_path;
	std::string embedded_postselection_choice = "auto";
	bool embedded_disable_postselection = false;
	std::string embedded_method_choice = "generalized";
	bool embedded_allow_precomputed_fallback = false;

	CLI::App app{"Quantum Singular Value Transformation (QSVT) Application"};
	app.set_version_flag("--version", "1.0.0");
	app.add_flag("-v,--verbose", verbose, "Enable verbose logging");
	app.add_flag("-q,--quiet", quiet, "Suppress informational logging");

	auto add_matrix_and_qsp = [](CLI::App& cmd,
	                             std::string& matrix_path,
	                             std::string& qsp_path) {
		cmd.add_option("-m,--matrix", matrix_path,
		               "Input matrix file (.h5 supported by the loader)")
				->required()
				->check(CLI::ExistingFile);
		cmd.add_option("--qsp,--angles", qsp_path,
		               "JSON input describing QSP/GQSP angles or a polynomial")
				->required()
				->check(CLI::ExistingFile);
	};

	auto method_choices =
			CLI::CheckedTransformer({{"generalized", "generalized"},
			                         {"classic", "classic"}},
			                        CLI::ignore_case);
	auto init_state_choices =
			CLI::CheckedTransformer({{"zero", "zero"},
			                         {"plus", "plus"},
			                         {"random", "random"}},
			                        CLI::ignore_case);
	auto postselection_choices =
			CLI::CheckedTransformer({{"auto", "auto"},
			                         {"odd", "odd"},
			                         {"even", "even"},
			                         {"none", "none"}},
			                        CLI::ignore_case);

	auto* solve_cmd =
			app.add_subcommand("solve",
			                   "Solve a full-rank square system A x = b from original-space inputs");
	add_matrix_and_qsp(*solve_cmd, solve_matrix_path, solve_qsp_path);
	solve_cmd
			->add_option("--state-output", solve_state_output_path,
			             "Write the normalized original-space solution state to an HDF5 file")
			->type_name("FILE");
	solve_cmd
			->add_option("--solution-output", solve_solution_output_path,
			             "Write the reconstructed original-space solution vector x to an HDF5 file")
			->type_name("FILE");
	solve_cmd
			->add_option("--method", solve_method_choice,
			             "QSVT implementation to use (generalized|classic)")
			->transform(method_choices)
			->type_name("METHOD");
	auto* solve_transform_scale_option =
			solve_cmd
					->add_option("--transform-scale", solve_transform_scale,
					             "Expected reciprocal scale factor c for custom solve payloads")
					->type_name("REAL");
	solve_cmd->add_flag(
			"--allow-precomputed-fallback", solve_allow_precomputed_fallback,
			"Allow fallback to built-in precomputed phases when solving the default inverse polynomial fails");
	auto* solve_state_group = solve_cmd->add_option_group(
			"Solve state initialisation",
			"Choose exactly one original-space right-hand-side source b");
	solve_state_group
			->add_option("--rhs-state-file", rhs_state_file_path,
			             "Load the original-space right-hand side b from an HDF5 file")
			->check(CLI::ExistingFile)
			->type_name("FILE");
	solve_state_group
			->add_option("--init-state", solve_init_state_choice,
			             "Initialise |b> to a preset state")
			->transform(init_state_choices)
			->type_name("PRESET");
	solve_state_group->require_option(1);

	auto* embedded_cmd = app.add_subcommand(
			"embedded",
			"Expert workflow for raw embedded-register simulation");
	embedded_cmd
			->add_option("-m,--matrix", embedded_matrix_path,
			             "Input original matrix file (.h5 supported by the loader)")
			->check(CLI::ExistingFile);
	auto* embedded_operator_option =
			embedded_cmd
					->add_option("--embedded-operator-file", embedded_operator_file_path,
					             "Load a serialized canonical block encoding instead of constructing one from --matrix")
					->check(CLI::ExistingFile)
					->type_name("FILE");
	embedded_cmd
			->add_option("--qsp,--angles", embedded_qsp_path,
			             "JSON input describing QSP/GQSP angles or a polynomial")
			->required()
			->check(CLI::ExistingFile);
	auto* embedded_state_group = embedded_cmd->add_option_group(
			"Embedded state initialisation",
			"Choose exactly one raw-register state source");
	auto* embedded_state_file_option =
			embedded_state_group
					->add_option("--state-file", embedded_state_file_path,
					             "Load a full-register embedded state from an HDF5 file")
					->check(CLI::ExistingFile)
					->type_name("FILE");
	auto* embedded_data_state_file_option =
			embedded_state_group
					->add_option("--data-state-file", embedded_data_state_file_path,
					             "Load a data-register state from an HDF5 file and embed it automatically")
					->check(CLI::ExistingFile)
					->type_name("FILE");
	embedded_state_group
			->add_option("--init-state", embedded_init_state_choice,
			             "Initialise the raw register to a preset state (zero|plus|random)")
			->transform(init_state_choices)
			->type_name("PRESET");
	embedded_state_group->require_option(1);
	auto* embedded_state_output_option =
			embedded_cmd
					->add_option("--state-output", embedded_state_output_path,
					             "Write the final raw register amplitudes to an HDF5 file")
					->type_name("FILE");
	embedded_cmd
			->add_option("--postselection", embedded_postselection_choice,
			             "Embedded generalized-QSVT postselection mode (auto|odd|even|none)")
			->transform(postselection_choices)
			->type_name("MODE");
	embedded_cmd->add_flag("--no-postselection", embedded_disable_postselection,
	                       "Disable generalized-QSVT postselection (equivalent to --postselection none)");
	embedded_cmd
			->add_option("--method", embedded_method_choice,
			             "QSVT implementation to use (generalized|classic)")
			->transform(method_choices)
			->type_name("METHOD");
	embedded_cmd->add_flag(
			"--allow-precomputed-fallback", embedded_allow_precomputed_fallback,
			"Allow fallback to built-in precomputed phases when solving the default inverse polynomial fails");

	std::vector<std::string> args;
	args.reserve(static_cast<std::size_t>(std::max(argc - 1, 0)));
	for (int i = 1; i < argc; ++i) {
		args.emplace_back(argv[i]);
	}
	if (should_inject_default_solve(args)) {
		args.insert(args.begin(), "solve");
	}

	try {
		app.parse(args);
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

	auto parse_preset = [](std::string const& value)
			-> std::optional<InitialStatePreset> {
		if (value.empty()) {
			return std::nullopt;
		}
		return qsvt::driver::parse_init_state(value);
	};

	auto parse_method_value = [](std::string const& value)
			-> std::optional<QSVTMethod> {
		return qsvt::driver::parse_method(value);
	};

	if (*solve_cmd) {
		auto const preset_state = parse_preset(solve_init_state_choice);
		if (!solve_init_state_choice.empty() && !preset_state) {
			spdlog::error("Unsupported init-state preset '{}'", solve_init_state_choice);
			return EXIT_FAILURE;
		}
		auto const method = parse_method_value(solve_method_choice);
		if (!method) {
			spdlog::error("Unsupported method '{}'", solve_method_choice);
			return EXIT_FAILURE;
		}

		bool const rhs_selected = !rhs_state_file_path.empty();
		bool const preset_selected = !solve_init_state_choice.empty();
		if (static_cast<int>(rhs_selected) + static_cast<int>(preset_selected) != 1) {
			spdlog::error(
					"'solve' requires exactly one of --rhs-state-file or --init-state");
			return EXIT_FAILURE;
		}

		qsvt::driver::CliConfig const config{
				.matrix_path = std::filesystem::path{solve_matrix_path},
				.embedded_operator_file = std::nullopt,
				.qsp_input_path = std::filesystem::path{solve_qsp_path},
				.verbose = verbose,
				.quiet = quiet,
				.workflow = WorkflowMode::Solve,
				.method = *method,
				.rhs_state_file = rhs_selected
				                          ? std::optional<std::filesystem::path>{rhs_state_file_path}
				                          : std::nullopt,
				.state_file = std::nullopt,
				.data_state_file = std::nullopt,
				.preset_state = preset_state,
				.state_output = solve_state_output_path.empty()
					                        ? std::nullopt
					                        : std::optional<std::filesystem::path>{solve_state_output_path},
				.solution_output = solve_solution_output_path.empty()
					                           ? std::nullopt
					                           : std::optional<std::filesystem::path>{solve_solution_output_path},
				.postselection = qsvt::driver::PostselectionMode::None,
				.allow_precomputed_fallback = solve_allow_precomputed_fallback,
				.transform_scale = solve_transform_scale,
				.has_transform_scale = solve_transform_scale_option->count() > 0,
		};
		return qsvt::driver::run_simulation(config);
	}

	auto const preset_state = parse_preset(embedded_init_state_choice);
	if (!embedded_init_state_choice.empty() && !preset_state) {
		spdlog::error("Unsupported init-state preset '{}'",
		              embedded_init_state_choice);
		return EXIT_FAILURE;
	}
	auto const method = parse_method_value(embedded_method_choice);
	if (!method) {
		spdlog::error("Unsupported method '{}'", embedded_method_choice);
		return EXIT_FAILURE;
	}
	bool const embedded_matrix_selected = !embedded_matrix_path.empty();
	bool const embedded_operator_selected = embedded_operator_option->count() > 0;
	if (static_cast<int>(embedded_matrix_selected) +
	            static_cast<int>(embedded_operator_selected) !=
	    1) {
		spdlog::error(
				"'embedded' requires exactly one of --matrix or --embedded-operator-file");
		return EXIT_FAILURE;
	}

	if (embedded_disable_postselection) {
		embedded_postselection_choice = "none";
	}
	auto const postselection =
			qsvt::driver::parse_postselection(embedded_postselection_choice);
	if (!postselection) {
		spdlog::error("Unsupported postselection mode '{}'",
		              embedded_postselection_choice);
		return EXIT_FAILURE;
	}

	qsvt::driver::CliConfig const config{
			.matrix_path = embedded_matrix_selected
				               ? std::optional<std::filesystem::path>{
						                 std::filesystem::path{embedded_matrix_path}}
				               : std::nullopt,
			.embedded_operator_file = embedded_operator_selected
					                         ? std::optional<std::filesystem::path>{
								                   embedded_operator_file_path}
					                         : std::nullopt,
			.qsp_input_path = std::filesystem::path{embedded_qsp_path},
			.verbose = verbose,
			.quiet = quiet,
			.workflow = WorkflowMode::Embedded,
			.method = *method,
			.rhs_state_file = std::nullopt,
			.state_file = embedded_state_file_option->count() > 0
				                      ? std::optional<std::filesystem::path>{embedded_state_file_path}
				                      : std::nullopt,
			.data_state_file = embedded_data_state_file_option->count() > 0
					                   ? std::optional<std::filesystem::path>{embedded_data_state_file_path}
					                   : std::nullopt,
			.preset_state = preset_state,
			.state_output = embedded_state_output_option->count() > 0
				                        ? std::optional<std::filesystem::path>{embedded_state_output_path}
				                        : std::nullopt,
			.solution_output = std::nullopt,
			.postselection = *postselection,
			.allow_precomputed_fallback = embedded_allow_precomputed_fallback,
			.transform_scale = 1.0,
			.has_transform_scale = false,
	};

	return qsvt::driver::run_simulation(config);
}
