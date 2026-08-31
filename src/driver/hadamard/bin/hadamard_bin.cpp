#include "hadamard_driver.hpp"
#include "qsp_execution.hpp"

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

namespace {

struct RootArgs {
	std::filesystem::path psi_state_path;
	std::filesystem::path phi_state_path;
	std::filesystem::path output_json_path;
	bool verbose = false;
	bool quiet = false;
	std::string qsp_workers_name = "auto";
};

struct RootFlagOptions {
	CLI::Option* verbose;
	CLI::Option* quiet;
};

struct MatVecArgs {
	std::filesystem::path matrix_path;
};

struct InverseArgs {
	std::filesystem::path matrix_path;
	std::filesystem::path qsp_path;
	std::string postselection_name = "auto";
	double scale_c = 1.0;
	std::optional<double> solution_norm;
	bool no_modulus_pass = false;
	std::string inverse_max_error_name = "0.01";
	bool has_inverse_max_error = false;
};

using ConfigResult =
		std::expected<qsvt::hadamard_driver::CliConfig, std::string>;
using PostselectionResult =
		std::expected<qsvt::hadamard_driver::PostselectionMode, std::string>;
using InverseErrorResult = std::expected<double, std::string>;
using QspWorkerResult =
		std::expected<qsvt::cli_driver::QspWorkerRequest, std::string>;

[[nodiscard]] auto maybe_path(std::filesystem::path const& path)
		-> std::optional<std::filesystem::path> {
	if (path.empty()) {
		return std::nullopt;
	}
	return path;
}

[[nodiscard]] auto parse_postselection_name(std::string_view name)
		-> PostselectionResult {
	auto const mode = qsvt::hadamard_driver::parse_postselection(name);
	if (!mode) {
		return std::unexpected("unsupported postselection mode '" +
		                       std::string{name} + "'");
	}
	return *mode;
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

[[nodiscard]] auto parse_qsp_workers(RootArgs const& root) -> QspWorkerResult {
	return qsvt::cli_driver::parse_qsp_worker_request(root.qsp_workers_name);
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

auto configure_root(CLI::App& app, RootArgs& root) -> RootFlagOptions {
	app.set_version_flag("--version", quest_qsvt::cmake::project_version.data());
	app.failure_message(CLI::FailureMessage::help);
	app.require_subcommand(1);
	app.subcommand_fallthrough(false);
	app.fallthrough();

	auto* psi_option = app.add_option("--psi-state", root.psi_state_path,
	                                  "Input HDF5 state vector for |psi>")
	                       ->required()
	                       ->check(CLI::ExistingFile)
	                       ->type_name("FILE")
	                       ->group("Inputs");
	auto* phi_option = app.add_option("--phi-state", root.phi_state_path,
	                                  "Input HDF5 state vector for |phi>")
	                       ->required()
	                       ->check(CLI::ExistingFile)
	                       ->type_name("FILE")
	                       ->group("Inputs");
	(void)psi_option;
	(void)phi_option;

	app.add_option("--output-json", root.output_json_path,
	               "Optional output path for a JSON report")
			->type_name("FILE")
			->group("Outputs");
	app.add_option("--qsp-workers", root.qsp_workers_name,
	               "QSP synthesis workers (auto or a positive integer)")
			->type_name("auto|N")
			->capture_default_str()
			->group("Runtime");
	auto* verbose_flag = app.add_flag("-v,--verbose", "Enable verbose logging");
	auto* quiet_flag =
			app.add_flag("-q,--quiet", "Suppress informational logging");
	verbose_flag->excludes(quiet_flag);
	quiet_flag->excludes(verbose_flag);
	return {.verbose = verbose_flag, .quiet = quiet_flag};
}

void configure_subcommand(CLI::App& cmd) {
	(void)cmd;
}

void configure_standard(CLI::App& cmd) {
	configure_subcommand(cmd);
}

void configure_matvec(CLI::App& cmd, MatVecArgs& raw) {
	configure_subcommand(cmd);
	cmd.add_option("--matrix", raw.matrix_path, "Input matrix file (.h5)")
			->required()
			->check(CLI::ExistingFile)
			->type_name("FILE")
			->group("Inputs");
}

void configure_inverse(CLI::App& cmd, InverseArgs& raw) {
	configure_subcommand(cmd);

	auto postselection_choices = CLI::CheckedTransformer(
			{{"auto", "auto"}, {"odd", "odd"}, {"even", "even"}, {"none", "none"}},
			CLI::ignore_case);
	auto inverse_error_choices = CLI::CheckedTransformer(
			{{"0.1", "0.1"}, {"0.01", "0.01"}, {"0.001", "0.001"}}, CLI::ignore_case);

	cmd.add_option("--matrix", raw.matrix_path, "Input matrix file (.h5)")
			->required()
			->check(CLI::ExistingFile)
			->type_name("FILE")
			->group("Inputs");
	cmd.add_option("--qsp", raw.qsp_path,
	               "QSP/GQSP angle JSON or polynomial JSON (optional; omitted "
	               "uses the vendored Pennylane inverse family)")
			->check(CLI::ExistingFile)
			->type_name("FILE")
			->group("Inputs");
	cmd.add_option("--postselection", raw.postselection_name,
	               "Postselection mode: auto|odd|even|none")
			->transform(postselection_choices)
			->type_name("MODE")
			->capture_default_str()
			->group("Algorithm");
	cmd.add_option("--scale-c", raw.scale_c,
	               "Explicit scaling constant C used in overlap=(2P-1)*C*E")
			->required()
			->type_name("REAL")
			->group("Algorithm");
	cmd.add_option("--solution-norm", raw.solution_norm,
	               "Optional solution norm used for normalized overlap output")
			->type_name("REAL")
			->group("Algorithm");
	auto* no_modulus_option =
			cmd.add_flag("--no-modulus-pass",
	                 "Disable the extra modulus pass used for inexact QSVT")
					->disable_flag_override()
					->group("Algorithm");
	auto* inverse_error_option =
			cmd.add_option("--inverse-max-error", raw.inverse_max_error_name,
	                   "Requested maximum approximation bucket for the selected "
	                   "Pennylane inverse family (0.1|0.01|0.001)")
					->transform(inverse_error_choices)
					->type_name("EPS")
					->capture_default_str()
					->group("Algorithm");

	cmd.callback([&raw, inverse_error_option, no_modulus_option]() {
		raw.no_modulus_pass = no_modulus_option->count() > 0;
		raw.has_inverse_max_error = inverse_error_option->count() > 0;
	});
}

[[nodiscard]] auto build_standard_config(RootArgs const& root) -> ConfigResult {
	auto const qsp_workers = parse_qsp_workers(root);
	if (!qsp_workers) {
		return std::unexpected(qsp_workers.error());
	}
	return qsvt::hadamard_driver::CliConfig{
			.mode = qsvt::hadamard_driver::Mode::Standard,
			.psi_state_path = root.psi_state_path,
			.phi_state_path = root.phi_state_path,
			.matrix_path = std::nullopt,
			.qsp_input_path = std::nullopt,
			.postselection = qsvt::hadamard_driver::PostselectionMode::Auto,
			.scale_c = 1.0,
			.has_scale_c = false,
			.solution_norm = std::nullopt,
			.compute_modulus_pass = true,
			.inverse_max_error = 0.01,
			.has_inverse_max_error = false,
			.output_json_path = maybe_path(root.output_json_path),
			.verbose = root.verbose,
			.quiet = root.quiet,
			.qsp_workers = *qsp_workers,
	};
}

[[nodiscard]] auto build_matvec_config(RootArgs const& root,
                                       MatVecArgs const& raw) -> ConfigResult {
	auto const qsp_workers = parse_qsp_workers(root);
	if (!qsp_workers) {
		return std::unexpected(qsp_workers.error());
	}
	return qsvt::hadamard_driver::CliConfig{
			.mode = qsvt::hadamard_driver::Mode::MatVec,
			.psi_state_path = root.psi_state_path,
			.phi_state_path = root.phi_state_path,
			.matrix_path = raw.matrix_path,
			.qsp_input_path = std::nullopt,
			.postselection = qsvt::hadamard_driver::PostselectionMode::Auto,
			.scale_c = 1.0,
			.has_scale_c = false,
			.solution_norm = std::nullopt,
			.compute_modulus_pass = true,
			.inverse_max_error = 0.01,
			.has_inverse_max_error = false,
			.output_json_path = maybe_path(root.output_json_path),
			.verbose = root.verbose,
			.quiet = root.quiet,
			.qsp_workers = *qsp_workers,
	};
}

[[nodiscard]] auto build_inverse_config(RootArgs const& root,
                                        InverseArgs const& raw)
		-> ConfigResult {
	auto const postselection = parse_postselection_name(raw.postselection_name);
	if (!postselection) {
		return std::unexpected(postselection.error());
	}
	auto const inverse_max_error =
			parse_inverse_max_error_name(raw.inverse_max_error_name);
	if (!inverse_max_error) {
		return std::unexpected(inverse_max_error.error());
	}
	auto const qsp_workers = parse_qsp_workers(root);
	if (!qsp_workers) {
		return std::unexpected(qsp_workers.error());
	}

	return qsvt::hadamard_driver::CliConfig{
			.mode = qsvt::hadamard_driver::Mode::QsvtInverse,
			.psi_state_path = root.psi_state_path,
			.phi_state_path = root.phi_state_path,
			.matrix_path = raw.matrix_path,
			.qsp_input_path = maybe_path(raw.qsp_path),
			.postselection = *postselection,
			.scale_c = raw.scale_c,
			.has_scale_c = true,
			.solution_norm = raw.solution_norm,
			.compute_modulus_pass = !raw.no_modulus_pass,
			.inverse_max_error = *inverse_max_error,
			.has_inverse_max_error = raw.has_inverse_max_error,
			.output_json_path = maybe_path(root.output_json_path),
			.verbose = root.verbose,
			.quiet = root.quiet,
			.qsp_workers = *qsp_workers,
	};
}

[[nodiscard]] auto log_and_fail(std::string const& message) -> int {
	spdlog::error("{}", message);
	return EXIT_FAILURE;
}

}  // namespace

auto main(int argc, char* argv[]) -> int {
	RootArgs root{};
	MatVecArgs matvec{};
	InverseArgs inverse{};

	CLI::App app{"Hadamard overlap-test driver"};
	auto const root_flags = configure_root(app, root);

	auto* standard_cmd =
			app.add_subcommand("standard", "Run the standard Hadamard overlap test");
	configure_standard(*standard_cmd);

	auto* matvec_cmd = app.add_subcommand(
			"matvec", "Run the matrix-vector modified Hadamard test");
	configure_matvec(*matvec_cmd, matvec);

	auto* inverse_cmd = app.add_subcommand(
			"qsvt-inverse", "Run the QSVT-inverse modified Hadamard test");
	configure_inverse(*inverse_cmd, inverse);

	try {
		app.parse(argc, argv);
	} catch (CLI::ParseError const& e) {
		return app.exit(e);
	}
	root.verbose = root_flags.verbose->count() > 0;
	root.quiet = root_flags.quiet->count() > 0;

	set_log_level(root);

	if (standard_cmd->parsed()) {
		auto const config = build_standard_config(root);
		if (!config) {
			return log_and_fail(config.error());
		}
		return qsvt::hadamard_driver::run(*config);
	}
	if (matvec_cmd->parsed()) {
		auto const config = build_matvec_config(root, matvec);
		if (!config) {
			return log_and_fail(config.error());
		}
		return qsvt::hadamard_driver::run(*config);
	}

	auto const config = build_inverse_config(root, inverse);
	if (!config) {
		return log_and_fail(config.error());
	}
	return qsvt::hadamard_driver::run(*config);
}
