#include "hadamard_driver.hpp"

#include <CLI/CLI.hpp>
#include <CLI/ExtraValidators.hpp>

#include <cstdlib>
#include <filesystem>
#include <string>

#include <spdlog/spdlog.h>

auto main(int argc, char* argv[]) -> int {
	using qsvt::hadamard_driver::CliConfig;
	using qsvt::hadamard_driver::Mode;
	using qsvt::hadamard_driver::PostselectionMode;

	std::string mode_name = "standard";
	std::filesystem::path psi_state_path;
	std::filesystem::path phi_state_path;
	std::filesystem::path matrix_path;
	std::filesystem::path qsp_path;
	std::string postselection_name = "auto";
	double scale_c = 1.0;
	double solution_norm = 1.0;
	std::filesystem::path output_json_path;
	bool verbose = false;
	bool quiet = false;
	bool no_modulus_pass = false;
	bool allow_precomputed_fallback = false;

	CLI::App app{"Hadamard overlap-test driver"};
	app.set_version_flag("--version", "1.0.0");

	app.add_option("--mode", mode_name, "Test mode: standard|matvec|qsvt-inverse")
			->check(CLI::IsMember({"standard", "matvec", "qsvt-inverse"}));

	auto* psi_option =
			app.add_option("--psi-state", psi_state_path,
			               "Input HDF5 state vector for |psi>")
					->required(true)
					->check(CLI::ExistingFile);
	(void)psi_option;

	auto* phi_option =
			app.add_option("--phi-state", phi_state_path,
			               "Input HDF5 state vector for |phi>")
					->required(true)
					->check(CLI::ExistingFile);
	(void)phi_option;

	auto* matrix_option =
			app.add_option("--matrix", matrix_path, "Input matrix file (.h5)")
					->check(CLI::ExistingFile);
	auto* qsp_option =
			app.add_option("--qsp", qsp_path,
			               "QSP/GQSP angle JSON or polynomial JSON (optional for qsvt-inverse; built-in 2507.15537 default is used if omitted)")
					->check(CLI::ExistingFile);

	app.add_option("--postselection", postselection_name,
	               "Postselection mode: auto|odd|even|none")
			->check(CLI::IsMember({"auto", "odd", "even", "none"}));

	auto* scale_option = app.add_option(
			"--scale-c", scale_c,
			"Explicit scaling constant C used in overlap=(2P-1)*C*E (required for qsvt-inverse)");

	auto* solution_norm_option =
			app.add_option("--solution-norm", solution_norm,
			               "Optional solution norm used for normalized overlap output");

	auto* output_json_option =
			app.add_option("--output-json", output_json_path,
			               "Optional output path for a JSON report");

	app.add_flag("--no-modulus-pass", no_modulus_pass,
	             "Disable the extra modulus pass used for inexact QSVT");
	app.add_flag("--allow-precomputed-fallback", allow_precomputed_fallback,
	             "Allow fallback to built-in precomputed GQSP phases when solving the default polynomial fails");
	app.add_flag("-v,--verbose", verbose, "Enable verbose logging");
	app.add_flag("-q,--quiet", quiet, "Suppress informational logging");

	try {
		app.parse(argc, argv);
	} catch (CLI::ParseError const& e) {
		return app.exit(e);
	}

	auto mode = qsvt::hadamard_driver::parse_mode(mode_name);
	if (!mode) {
		spdlog::error("Unsupported mode '{}'", mode_name);
		return EXIT_FAILURE;
	}
	auto postselection =
			qsvt::hadamard_driver::parse_postselection(postselection_name);
	if (!postselection) {
		spdlog::error("Unsupported postselection mode '{}'", postselection_name);
		return EXIT_FAILURE;
	}

	CliConfig config{
			.mode = *mode,
			.psi_state_path = psi_state_path,
			.phi_state_path = phi_state_path,
			.matrix_path =
					(matrix_option->count() > 0)
							? std::optional<std::filesystem::path>{matrix_path}
							: std::nullopt,
			.qsp_input_path =
					(qsp_option->count() > 0)
							? std::optional<std::filesystem::path>{qsp_path}
							: std::nullopt,
			.postselection = *postselection,
			.scale_c = scale_c,
			.has_scale_c = scale_option->count() > 0,
				.solution_norm = (solution_norm_option->count() > 0)
					                    ? std::optional<double>{solution_norm}
					                    : std::nullopt,
				.compute_modulus_pass = !no_modulus_pass,
				.allow_precomputed_fallback = allow_precomputed_fallback,
				.output_json_path = (output_json_option->count() > 0)
					                        ? std::optional<std::filesystem::path>{output_json_path}
					                        : std::nullopt,
			.verbose = verbose,
			.quiet = quiet,
	};

	return qsvt::hadamard_driver::run(config);
}
