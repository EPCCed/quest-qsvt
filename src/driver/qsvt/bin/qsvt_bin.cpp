#include "qsp_execution.hpp"
#include "qsvt_driver.hpp"

#include <CLI/CLI.hpp>
#include <CLI/ExtraValidators.hpp>
#include <config/config.hpp>

#include <cstdlib>
#include <expected>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

#include <spdlog/spdlog.h>

using qsvt::driver::InitialStatePreset;
using qsvt::driver::PostselectionMode;
using qsvt::driver::QSVTMethod;
using qsvt::driver::WorkflowMode;

namespace {

struct RootArgs {
	bool verbose = false;
	bool quiet = false;
	std::string qsp_workers_name = "auto";
	std::string caliper_configuration;
	std::filesystem::path profile_output;
};

struct RootFlagOptions {
	CLI::Option* verbose;
	CLI::Option* quiet;
};

struct SolveArgs {
	std::filesystem::path matrix_path;
	std::filesystem::path qsp_path;
	std::filesystem::path rhs_state_file;
	std::string init_state_name;
	std::filesystem::path state_output;
	std::filesystem::path solution_output;
	std::string method_name = "generalized";
	std::string generalized_strategy_name = "auto";
	std::string inverse_max_error_name = "0.01";
	double transform_scale = 1.0;
	bool has_transform_scale = false;
	bool has_inverse_max_error = false;
};

struct EmbeddedArgs {
	std::filesystem::path matrix_path;
	std::filesystem::path embedded_operator_file;
	std::filesystem::path qsp_path;
	std::filesystem::path state_file;
	std::filesystem::path data_state_file;
	std::string init_state_name;
	std::filesystem::path state_output;
	std::string postselection_name = "auto";
	std::string method_name = "generalized";
	std::string generalized_strategy_name = "auto";
};

using ConfigResult = std::expected<qsvt::driver::CliConfig, std::string>;
using PresetResult =
		std::expected<std::optional<InitialStatePreset>, std::string>;
using MethodResult = std::expected<QSVTMethod, std::string>;
using PostselectionResult = std::expected<PostselectionMode, std::string>;
using StrategyResult = std::expected<qsvt_tools::GQSVTStrategy, std::string>;
using InverseErrorResult = std::expected<double, std::string>;
using ProfileResult =
		std::expected<std::optional<qsvt::driver::QspProfileConfig>, std::string>;

[[nodiscard]] auto maybe_path(std::filesystem::path const& path)
		-> std::optional<std::filesystem::path> {
	if (path.empty()) {
		return std::nullopt;
	}
	return path;
}

[[nodiscard]] auto parse_profile_request(RootArgs const& root)
		-> ProfileResult {
	auto const has_configuration = !root.caliper_configuration.empty();
	auto const has_output = !root.profile_output.empty();
	if (has_configuration != has_output) {
		return std::unexpected(
				"--caliper-config and --profile-output must be provided together");
	}
	if (!has_configuration) {
		return std::optional<qsvt::driver::QspProfileConfig>{std::nullopt};
	}
	return std::optional<qsvt::driver::QspProfileConfig>{
			qsvt::driver::QspProfileConfig{
					.configuration = root.caliper_configuration,
					.output = root.profile_output,
			}};
}

[[nodiscard]] auto parse_preset(std::string_view name) -> PresetResult {
	if (name.empty()) {
		return std::optional<InitialStatePreset>{std::nullopt};
	}
	auto const preset = qsvt::driver::parse_init_state(name);
	if (!preset) {
		return std::unexpected("unsupported init-state preset '" +
		                       std::string{name} + "'");
	}
	return preset;
}

[[nodiscard]] auto parse_method_name(std::string_view name) -> MethodResult {
	auto const method = qsvt::driver::parse_method(name);
	if (!method) {
		return std::unexpected("unsupported method '" + std::string{name} + "'");
	}
	return *method;
}

[[nodiscard]] auto parse_postselection_name(std::string_view name)
		-> PostselectionResult {
	auto const mode = qsvt::driver::parse_postselection(name);
	if (!mode) {
		return std::unexpected("unsupported postselection mode '" +
		                       std::string{name} + "'");
	}
	return *mode;
}

[[nodiscard]] auto parse_generalized_strategy_name(std::string_view name)
		-> StrategyResult {
	auto const strategy = qsvt::driver::parse_generalized_strategy(name);
	if (!strategy) {
		return std::unexpected("unsupported generalized strategy '" +
		                       std::string{name} + "'");
	}
	return *strategy;
}

[[nodiscard]] auto parse_inverse_max_error_name(std::string_view name)
		-> InverseErrorResult {
	if (name == "0.1") {
		return 0.1;
	}
	if (name == "0.01") {
		return 0.01;
	}
	if (name == "0.001") {
		return 0.001;
	}
	return std::unexpected("unsupported inverse max error '" + std::string{name} +
	                       "'");
}

void set_log_level(RootArgs const& root) {
	if (root.quiet) {
		spdlog::set_level(spdlog::level::err);
		return;
	}
	if (root.verbose) {
		spdlog::set_level(spdlog::level::debug);
		return;
	}
	spdlog::set_level(spdlog::level::info);
}

[[nodiscard]] auto build_solve_config(RootArgs const& root,
                                      SolveArgs const& raw) -> ConfigResult {
	bool const rhs_selected = !raw.rhs_state_file.empty();
	bool const preset_selected = !raw.init_state_name.empty();
	if (static_cast<int>(rhs_selected) + static_cast<int>(preset_selected) != 1) {
		return std::unexpected(
				"'solve' requires exactly one of --rhs-state-file or --init-state");
	}

	auto const method = parse_method_name(raw.method_name);
	if (!method) {
		return std::unexpected(method.error());
	}

	auto const preset = parse_preset(raw.init_state_name);
	if (!preset) {
		return std::unexpected(preset.error());
	}

	auto const generalized_strategy =
			parse_generalized_strategy_name(raw.generalized_strategy_name);
	if (!generalized_strategy) {
		return std::unexpected(generalized_strategy.error());
	}
	auto const inverse_max_error =
			parse_inverse_max_error_name(raw.inverse_max_error_name);
	if (!inverse_max_error) {
		return std::unexpected(inverse_max_error.error());
	}
	auto const qsp_workers =
			qsvt::cli_driver::parse_qsp_worker_request(root.qsp_workers_name);
	if (!qsp_workers) {
		return std::unexpected(qsp_workers.error());
	}
	auto const profile = parse_profile_request(root);
	if (!profile) {
		return std::unexpected(profile.error());
	}

	return qsvt::driver::CliConfig{
			.matrix_path = raw.matrix_path,
			.embedded_operator_file = std::nullopt,
			.qsp_input_path = maybe_path(raw.qsp_path),
			.verbose = root.verbose,
			.quiet = root.quiet,
			.workflow = WorkflowMode::Solve,
			.method = *method,
			.rhs_state_file = maybe_path(raw.rhs_state_file),
			.state_file = std::nullopt,
			.data_state_file = std::nullopt,
			.preset_state = *preset,
			.state_output = maybe_path(raw.state_output),
			.solution_output = maybe_path(raw.solution_output),
			.postselection = PostselectionMode::Auto,
			.generalized_strategy = *generalized_strategy,
			.transform_scale = raw.transform_scale,
			.has_transform_scale = raw.has_transform_scale,
			.inverse_max_error = *inverse_max_error,
			.has_inverse_max_error = raw.has_inverse_max_error,
			.qsp_workers = *qsp_workers,
			.qsp_profile = *profile,
	};
}

[[nodiscard]] auto build_embedded_config(RootArgs const& root,
                                         EmbeddedArgs const& raw)
		-> ConfigResult {
	bool const matrix_selected = !raw.matrix_path.empty();
	bool const operator_selected = !raw.embedded_operator_file.empty();
	if (static_cast<int>(matrix_selected) + static_cast<int>(operator_selected) !=
	    1) {
		return std::unexpected(
				"'embedded' requires exactly one of --matrix or "
				"--embedded-operator-file");
	}

	bool const state_selected = !raw.state_file.empty();
	bool const data_selected = !raw.data_state_file.empty();
	bool const preset_selected = !raw.init_state_name.empty();
	if (static_cast<int>(state_selected) + static_cast<int>(data_selected) +
	        static_cast<int>(preset_selected) !=
	    1) {
		return std::unexpected(
				"'embedded' requires exactly one of --state-file, --data-state-file, "
				"or --init-state");
	}

	auto const method = parse_method_name(raw.method_name);
	if (!method) {
		return std::unexpected(method.error());
	}

	auto const preset = parse_preset(raw.init_state_name);
	if (!preset) {
		return std::unexpected(preset.error());
	}

	auto const postselection = parse_postselection_name(raw.postselection_name);
	if (!postselection) {
		return std::unexpected(postselection.error());
	}

	auto const generalized_strategy =
			parse_generalized_strategy_name(raw.generalized_strategy_name);
	if (!generalized_strategy) {
		return std::unexpected(generalized_strategy.error());
	}
	auto const qsp_workers =
			qsvt::cli_driver::parse_qsp_worker_request(root.qsp_workers_name);
	if (!qsp_workers) {
		return std::unexpected(qsp_workers.error());
	}
	auto const profile = parse_profile_request(root);
	if (!profile) {
		return std::unexpected(profile.error());
	}

	return qsvt::driver::CliConfig{
			.matrix_path = maybe_path(raw.matrix_path),
			.embedded_operator_file = maybe_path(raw.embedded_operator_file),
			.qsp_input_path = maybe_path(raw.qsp_path),
			.verbose = root.verbose,
			.quiet = root.quiet,
			.workflow = WorkflowMode::Embedded,
			.method = *method,
			.rhs_state_file = std::nullopt,
			.state_file = maybe_path(raw.state_file),
			.data_state_file = maybe_path(raw.data_state_file),
			.preset_state = *preset,
			.state_output = maybe_path(raw.state_output),
			.solution_output = std::nullopt,
			.postselection = *postselection,
			.generalized_strategy = *generalized_strategy,
			.transform_scale = 1.0,
			.has_transform_scale = false,
			.inverse_max_error = 0.01,
			.has_inverse_max_error = false,
			.qsp_workers = *qsp_workers,
			.qsp_profile = *profile,
	};
}

auto configure_root(CLI::App& app, RootArgs& root) -> RootFlagOptions {
	app.set_version_flag("--version", quest_qsvt::cmake::project_version.data());
	app.failure_message(CLI::FailureMessage::help);
	app.require_subcommand(1);
	app.subcommand_fallthrough(false);
	app.fallthrough();

	auto* verbose_flag = app.add_flag("-v,--verbose", "Enable verbose logging");
	auto* quiet_flag =
			app.add_flag("-q,--quiet", "Suppress informational logging");
	app.add_option("--qsp-workers", root.qsp_workers_name,
	               "QSP synthesis workers (auto or a positive integer)")
			->type_name("auto|N")
			->capture_default_str()
			->group("Runtime");
	app.add_option("--caliper-config", root.caliper_configuration,
	               "Caliper configuration for QSP graph profiling")
			->type_name("CONFIGURATION")
			->group("Profiling");
	app.add_option("--profile-output", root.profile_output,
	               "Replace this local Caliper profile artifact")
			->type_name("FILE")
			->group("Profiling");
	verbose_flag->excludes(quiet_flag);
	quiet_flag->excludes(verbose_flag);
	return {.verbose = verbose_flag, .quiet = quiet_flag};
}

void add_shared_formatting(CLI::App& cmd) {
	cmd.option_defaults()->always_capture_default(false);
}

void add_qsp_option(CLI::App& cmd,
                    std::filesystem::path& path,
                    std::string_view group,
                    bool required) {
	auto* option =
			cmd.add_option("--qsp", path,
			               "JSON input describing QSP, GQSP, or polynomial payloads")
					->check(CLI::ExistingFile)
					->type_name("FILE")
					->group(std::string{group});
	if (required) {
		option->required();
	}
}

void configure_solve(CLI::App& cmd, SolveArgs& raw) {
	add_shared_formatting(cmd);

	auto method_choices = CLI::CheckedTransformer(
			{{"generalized", "generalized"}, {"classic", "classic"}},
			CLI::ignore_case);
	auto generalized_strategy_choices =
			CLI::CheckedTransformer({{"auto", "auto"},
			                         {"direct-hermitian", "direct-hermitian"},
			                         {"hermitianized", "hermitianized"},
			                         {"multiplication", "multiplication"}},
			                        CLI::ignore_case);
	auto inverse_error_choices = CLI::CheckedTransformer(
			{{"0.1", "0.1"}, {"0.01", "0.01"}, {"0.001", "0.001"}}, CLI::ignore_case);
	auto init_choices = CLI::CheckedTransformer(
			{{"zero", "zero"}, {"plus", "plus"}, {"random", "random"}},
			CLI::ignore_case);

	cmd.add_option("-m,--matrix", raw.matrix_path,
	               "Input original-space matrix file (.h5)")
			->required()
			->check(CLI::ExistingFile)
			->type_name("FILE")
			->group("Inputs");
	add_qsp_option(cmd, raw.qsp_path, "Inputs", false);

	auto* rhs_option =
			cmd.add_option(
						 "--rhs-state-file", raw.rhs_state_file,
						 "Load the original-space right-hand side b from an HDF5 file")
					->check(CLI::ExistingFile)
					->type_name("FILE")
					->group("State source");
	auto* init_option = cmd.add_option("--init-state", raw.init_state_name,
	                                   "Initialise |b> to a preset state")
	                        ->transform(init_choices)
	                        ->type_name("PRESET")
	                        ->group("State source");
	rhs_option->excludes(init_option);
	init_option->excludes(rhs_option);

	cmd.add_option(
				 "--state-output", raw.state_output,
				 "Write the normalized original-space solution state to an HDF5 file")
			->type_name("FILE")
			->group("Outputs");
	cmd.add_option("--solution-output", raw.solution_output,
	               "Write the reconstructed original-space solution vector x to "
	               "an HDF5 file")
			->type_name("FILE")
			->group("Outputs");

	cmd.add_option("--method", raw.method_name,
	               "QSVT implementation to use (generalized|classic)")
			->transform(method_choices)
			->type_name("METHOD")
			->capture_default_str()
			->group("Algorithm");
	cmd.add_option("--generalized-strategy", raw.generalized_strategy_name,
	               "Generalized QSVT route to use "
	               "(auto|direct-hermitian|hermitianized|multiplication)")
			->transform(generalized_strategy_choices)
			->type_name("ROUTE")
			->capture_default_str()
			->group("Algorithm");
	auto* scale_option =
			cmd.add_option(
						 "--transform-scale", raw.transform_scale,
						 "Expected reciprocal scale factor c for custom solve payloads")
					->type_name("REAL")
					->capture_default_str()
					->group("Algorithm");
	auto* inverse_error_option =
			cmd.add_option("--inverse-max-error", raw.inverse_max_error_name,
			               "Requested maximum approximation bucket for the selected "
			               "Pennylane inverse family (0.1|0.01|0.001)")
					->transform(inverse_error_choices)
					->type_name("EPS")
					->capture_default_str()
					->group("Algorithm");

	cmd.callback([&raw, scale_option, inverse_error_option]() {
		raw.has_transform_scale = scale_option->count() > 0;
		raw.has_inverse_max_error = inverse_error_option->count() > 0;
	});
}

void configure_embedded(CLI::App& cmd, EmbeddedArgs& raw) {
	add_shared_formatting(cmd);

	auto method_choices = CLI::CheckedTransformer(
			{{"generalized", "generalized"}, {"classic", "classic"}},
			CLI::ignore_case);
	auto generalized_strategy_choices =
			CLI::CheckedTransformer({{"auto", "auto"},
			                         {"direct-hermitian", "direct-hermitian"},
			                         {"hermitianized", "hermitianized"},
			                         {"multiplication", "multiplication"}},
			                        CLI::ignore_case);
	auto init_choices = CLI::CheckedTransformer(
			{{"zero", "zero"}, {"plus", "plus"}, {"random", "random"}},
			CLI::ignore_case);
	auto postselection_choices = CLI::CheckedTransformer(
			{{"auto", "auto"}, {"odd", "odd"}, {"even", "even"}, {"none", "none"}},
			CLI::ignore_case);

	auto* matrix_option =
			cmd.add_option("-m,--matrix", raw.matrix_path,
			               "Input original matrix file (.h5 supported by the loader)")
					->check(CLI::ExistingFile)
					->type_name("FILE")
					->group("Inputs");
	auto* embedded_option =
			cmd.add_option("--embedded-operator-file", raw.embedded_operator_file,
			               "Load a serialized canonical block encoding instead of "
			               "constructing one from --matrix")
					->check(CLI::ExistingFile)
					->type_name("FILE")
					->group("Inputs");
	matrix_option->excludes(embedded_option);
	embedded_option->excludes(matrix_option);

	auto* state_file_option =
			cmd.add_option("--state-file", raw.state_file,
			               "Load a full-register embedded state from an HDF5 file")
					->check(CLI::ExistingFile)
					->type_name("FILE")
					->group("State source");
	auto* data_state_option =
			cmd.add_option("--data-state-file", raw.data_state_file,
			               "Load a data-register state from an HDF5 file and embed "
			               "it automatically")
					->check(CLI::ExistingFile)
					->type_name("FILE")
					->group("State source");
	auto* init_option =
			cmd.add_option("--init-state", raw.init_state_name,
			               "Initialise the raw register to a preset state")
					->transform(init_choices)
					->type_name("PRESET")
					->group("State source");
	state_file_option->excludes(data_state_option);
	state_file_option->excludes(init_option);
	data_state_option->excludes(state_file_option);
	data_state_option->excludes(init_option);
	init_option->excludes(state_file_option);
	init_option->excludes(data_state_option);

	cmd.add_option("--state-output", raw.state_output,
	               "Write the final raw register amplitudes to an HDF5 file")
			->type_name("FILE")
			->group("Outputs");

	add_qsp_option(cmd, raw.qsp_path, "Inputs", true);
	cmd.add_option(
				 "--postselection", raw.postselection_name,
				 "Embedded generalized-QSVT postselection mode (auto|odd|even|none)")
			->transform(postselection_choices)
			->type_name("MODE")
			->capture_default_str()
			->group("Algorithm");
	cmd.add_option("--method", raw.method_name,
	               "QSVT implementation to use (generalized|classic)")
			->transform(method_choices)
			->type_name("METHOD")
			->capture_default_str()
			->group("Algorithm");
	cmd.add_option("--generalized-strategy", raw.generalized_strategy_name,
	               "Generalized QSVT route to use "
	               "(auto|direct-hermitian|hermitianized|multiplication)")
			->transform(generalized_strategy_choices)
			->type_name("ROUTE")
			->capture_default_str()
			->group("Algorithm");
}

[[nodiscard]] auto log_and_fail(std::string const& message) -> int {
	spdlog::error("{}", message);
	return EXIT_FAILURE;
}

}  // namespace

auto main(int argc, char* argv[]) -> int {
	RootArgs root{};
	SolveArgs solve{};
	EmbeddedArgs embedded{};

	CLI::App app{"Quantum Singular Value Transformation (QSVT) Application"};
	auto const root_flags = configure_root(app, root);

	auto* solve_cmd = app.add_subcommand(
			"solve",
			"Solve a full-rank square system A x = b from original-space inputs");
	configure_solve(*solve_cmd, solve);

	auto* embedded_cmd = app.add_subcommand(
			"embedded", "Expert workflow for raw embedded-register simulation");
	configure_embedded(*embedded_cmd, embedded);

	try {
		app.parse(argc, argv);
	} catch (CLI::ParseError const& e) {
		return app.exit(e);
	}
	root.verbose = root_flags.verbose->count() > 0;
	root.quiet = root_flags.quiet->count() > 0;

	set_log_level(root);

	if (solve_cmd->parsed()) {
		auto const config = build_solve_config(root, solve);
		if (!config) {
			return log_and_fail(config.error());
		}
		return qsvt::driver::run_simulation(*config);
	}

	auto const config = build_embedded_config(root, embedded);
	if (!config) {
		return log_and_fail(config.error());
	}
	return qsvt::driver::run_simulation(*config);
}
