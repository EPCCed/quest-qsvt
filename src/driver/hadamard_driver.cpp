#include "hadamard_driver.hpp"

#include "standard_qsvt.hpp"
#include "hadamard.hpp"
#include "cli_driver.hpp"
#include "json_reader.hpp"
#include "matrix_reader.hpp"
#include "pennylane_inverse_catalog.hpp"
#include "state_vector_io.hpp"

#include <algorithm>
#include <cstdlib>
#include <cmath>
#include <complex>
#include <expected>
#include <fstream>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <span>
#include <utility>
#include <variant>
#include <vector>

#include <fmt/format.h>
#include <glaze/glaze.hpp>
#include <spdlog/spdlog.h>
#include <quest.h>

namespace qsvt::hadamard_driver {

struct JsonReport {
	std::string mode;
	double p_zero = 0.0;
	double e_success = 1.0;
	double signal_2p_minus_1 = 0.0;
	double overlap_estimate = 0.0;
	std::optional<double> normalized_overlap;
	std::optional<double> w_norm;
};

namespace {

using json_poly = utils::reader::json::Polynomial;
using inverse_catalog = utils::reader::inverse::PennylaneInverseCatalog;
using inverse_selection = inverse_catalog::Selection;
namespace driver_common = qsvt::cli_driver;

struct ControlPayload {
	std::vector<Eigen::Matrix2cd> control_gates;
};

auto gqsp_payload_to_controls(utils::reader::json::GQSPPhaseAngles const& input)
		-> std::expected<ControlPayload, std::string> {
	if (input.phi.size() != input.psi.size() || input.phi.empty()) {
		return std::unexpected(
				"gqsp phi and psi arrays must be equal and non-empty");
	}

	auto controls = driver_common::qsp_solvers::make_gqsp_control_sequence<double>(
			input.psi, input.phi);
	if (!controls) {
		return std::unexpected(
				"failed to build generalized control sequence from phi/psi arrays");
	}

	return ControlPayload{
			.control_gates = std::move(controls->gates),
	};
}

auto to_library_postselection(PostselectionMode mode)
		-> qsvt_tools::GQSVTPostselection {
	switch (mode) {
		case PostselectionMode::None:
			return qsvt_tools::GQSVTPostselection::None;
		case PostselectionMode::Even:
			return qsvt_tools::GQSVTPostselection::Even;
		case PostselectionMode::Odd:
			return qsvt_tools::GQSVTPostselection::Odd;
		case PostselectionMode::Auto:
			return qsvt_tools::GQSVTPostselection::None;
	}
	return qsvt_tools::GQSVTPostselection::None;
}

auto format_epsilon_bucket(double epsilon) -> std::string {
	return fmt::format("{:.3g}", epsilon);
}

auto format_inverse_relaxation_path(inverse_selection const& selection)
		-> std::string {
	std::string text;
	for (std::size_t idx = 0; idx < selection.families.size(); ++idx) {
		if (idx != 0U) {
			text += " -> ";
		}
		text += format_epsilon_bucket(selection.families[idx].get().epsilon);
	}
	return text;
}

void log_inverse_selection(inverse_selection const& selection) {
	auto const& family = selection.families.front().get();
	spdlog::info(
			"Using Pennylane inverse family '{}' (kappa={}, epsilon={}, degree={}, reciprocal_scale={:.12g})",
			family.id, family.kappa, format_epsilon_bucket(family.epsilon),
			family.degree, family.reciprocal_scale);
	if (selection.families.size() > 1U) {
		spdlog::info("If NLFT synthesis fails, relaxing within kappa={} through epsilon buckets {}",
		             selection.kappa_bucket,
		             format_inverse_relaxation_path(selection));
	}
}

auto analyze_inverse_condition_number(Eigen::MatrixXcd const& matrix)
		-> std::expected<double, std::string> {
	if (matrix.rows() <= 0 || matrix.cols() <= 0) {
		return std::unexpected("qsvt-inverse requires a non-empty matrix");
	}
	if (matrix.rows() != matrix.cols()) {
		return std::unexpected(fmt::format(
				"qsvt-inverse requires a square full-rank matrix, got shape {}x{}",
				matrix.rows(), matrix.cols()));
	}

	Eigen::JacobiSVD<Eigen::MatrixXcd> svd(
			matrix, Eigen::ComputeThinU | Eigen::ComputeThinV);
	Eigen::VectorXd const singular_values = svd.singularValues();
	if (singular_values.size() == 0) {
		return std::unexpected(
				"qsvt-inverse could not compute matrix singular values");
	}

	double const sigma_max = singular_values(0);
	double const sigma_min = singular_values(singular_values.size() - 1);
	double const rank_tol = std::max<double>(
			sigma_max * std::numeric_limits<double>::epsilon() *
					static_cast<double>(std::max(matrix.rows(), matrix.cols())) * 64.0,
			1e-12);
	Eigen::Index const rank =
			static_cast<Eigen::Index>(std::count_if(
					singular_values.begin(), singular_values.end(),
					[rank_tol](double sigma) { return sigma > rank_tol; }));
	Eigen::Index const full_rank = std::min(matrix.rows(), matrix.cols());
	if (!std::isfinite(sigma_max) || sigma_max <= rank_tol) {
		return std::unexpected(
				"qsvt-inverse requires a numerically non-singular full-rank matrix");
	}
	if (rank != full_rank || !std::isfinite(sigma_min) || sigma_min <= rank_tol) {
		return std::unexpected(fmt::format(
				"qsvt-inverse requires a full-rank matrix, but estimated rank is {} < {} (sigma_max = {:.6e}, sigma_min = {:.6e}, tol = {:.6e})",
				rank, full_rank, sigma_max, sigma_min, rank_tol));
	}

	return sigma_max / sigma_min;
}

auto solve_polynomial_controls(driver_common::PolyVariant const& poly_variant)
		-> std::expected<ControlPayload, std::string> {
	driver_common::qsp_solvers::NLFTSolver<driver_common::ComplexScalar> solver{};
	std::expected<driver_common::qsp_solvers::GQSPControlSequence<double>,
	              driver_common::qsp_solvers::QSPError>
			controls_expected = std::unexpected(
					driver_common::qsp_solvers::QSPError::UnknownError);
	controls_expected = std::visit(
			[&solver](auto const& poly_val) {
				return solver.find_gqsp_control_gates(poly_val);
			},
			poly_variant);
	if (!controls_expected) {
		auto const err = controls_expected.error();
		if (err == driver_common::qsp_solvers::QSPError::
				          InvalidPolynomialNonContractive) {
			if (auto diag = driver_common::estimate_unit_circle_sup_norm(poly_variant);
			    diag) {
				spdlog::error(
						"Estimated unit-circle sup norm ||B||_inf = {:.12g} "
						"(eta = 1 - ||B||_inf = {:.12g})",
						diag->sup_norm, diag->eta);
			}
			spdlog::error(
					"The NLFT solver requires strict contractivity (||B||_inf < 1). "
					"Rescale coefficients or provide explicit phases.");
		}
		return std::unexpected(fmt::format(
				"QSP phase solver failed: {}",
				driver_common::qsp_error_to_string(err)));
	}
	auto const& controls = *controls_expected;
	if (controls.gates.empty()) {
		return std::unexpected("Computed generalized control sequence is empty");
	}
	return ControlPayload{
			.control_gates = controls.gates,
	};
}

auto solve_polynomial_payload(json_poly const& poly)
		-> std::expected<ControlPayload, std::string> {
	auto poly_variant = driver_common::make_polynomial_variant(poly, true);
	if (!poly_variant) {
		return std::unexpected(poly_variant.error());
	}
	return solve_polynomial_controls(*poly_variant);
}

auto solve_catalog_inverse_selection(inverse_selection const& selection)
		-> std::expected<ControlPayload, std::string> {
	std::string last_error = "no inverse family candidates were provided";
	for (std::size_t idx = 0; idx < selection.families.size(); ++idx) {
		auto const& family = selection.families[idx].get();
		auto controls = solve_polynomial_controls(driver_common::PolyVariant{
				driver_common::make_inverse_chebyshev_polynomial(family)});
		if (controls) {
			if (idx != 0U) {
				spdlog::warn(
						"Relaxed Pennylane inverse max error to epsilon={} in kappa bucket {} after NLFT synthesis failure",
						format_epsilon_bucket(family.epsilon), selection.kappa_bucket);
			}
			return controls;
		}
		last_error = controls.error();
		if (idx + 1U < selection.families.size()) {
			auto const& next_family = selection.families[idx + 1U].get();
			spdlog::warn(
					"NLFT synthesis failed for Pennylane inverse family '{}' (epsilon={}): {}. Retrying with looser epsilon={}",
					family.id, format_epsilon_bucket(family.epsilon), last_error,
					format_epsilon_bucket(next_family.epsilon));
		}
	}

	return std::unexpected(fmt::format(
			"Generalized phase solving failed for the Pennylane inverse catalog in kappa bucket {} after trying epsilon buckets {}. Last error: {}",
			selection.kappa_bucket, format_inverse_relaxation_path(selection),
			last_error));
}

auto parse_qsp_payload(utils::reader::json::QSPToolsInput const& payload)
		-> std::expected<ControlPayload, std::string> {
	using qsp_phase = utils::reader::json::QSPPhaseAngles;
	using gqsp_phase = utils::reader::json::GQSPPhaseAngles;
	using poly = utils::reader::json::Polynomial;

	return std::visit(
			[](auto const& input)
					-> std::expected<ControlPayload, std::string> {
				using T = std::decay_t<decltype(input)>;
				if constexpr (std::is_same_v<T, qsp_phase>) {
					return std::unexpected(
							"classic QSP angle JSON is not accepted by the hadamard generalized-QSVT path; supply GQSP angles or a polynomial");
				}
				if constexpr (std::is_same_v<T, gqsp_phase>) {
					if (input.phi.size() != input.psi.size() || input.phi.empty()) {
						return std::unexpected(
								"gqsp phi and psi arrays must be equal and non-empty");
					}

					return gqsp_payload_to_controls(input);
				}
				if constexpr (std::is_same_v<T, poly>) {
					return solve_polynomial_payload(input);
				}
				return std::unexpected("unsupported qsp payload type");
			},
			payload);
}

auto parse_qsp_payload(std::filesystem::path const& path)
		-> std::expected<ControlPayload, std::string> {
	return utils::reader::json::read_json_input(path)
	        .transform(
	                [&](auto const& payload) {
		                return parse_qsp_payload(payload);
	                })
	        .transform_error([&](auto const& error) {
		        return fmt::format("failed to parse '{}': {}", path.string(), error);
	        })
	        .and_then([](auto&& parsed) { return std::move(parsed); });
}

void print_summary(qsvt_tools::hadamard::OverlapResult const& result) {
	fmt::print(
			"Hadamard overlap result:\n"
			"  P(0)               = {:.12f}\n"
			"  E(success)         = {:.12f}\n"
			"  2P-1               = {:.12f}\n"
			"  overlap estimate   = {:.12f}\n",
			result.p_zero, result.e_success, result.signal_2p_minus_1,
			result.overlap_estimate);
	if (result.normalized_overlap) {
		fmt::print("  normalized overlap = {:.12f}\n", *result.normalized_overlap);
	}
	if (result.w_norm) {
		fmt::print("  |w|                = {:.12f}\n", *result.w_norm);
	}
}

auto serialize_json_report(JsonReport const& report)
		-> std::expected<std::string, std::string> {
	auto json = glz::write_json(report);
	if (!json) {
		return std::unexpected("failed to serialize json report");
	}
	json->push_back('\n');
	return std::move(*json);
}

auto emit_json(JsonReport const& report) -> std::expected<void, std::string> {
	auto json = serialize_json_report(report);
	if (!json) {
		return std::unexpected(json.error());
	}
	fmt::print("{}", *json);
	return {};
}

auto save_json(std::filesystem::path const& path, JsonReport const& report)
		-> std::expected<void, std::string> {
	auto json = serialize_json_report(report);
	if (!json) {
		return std::unexpected(json.error());
	}

	std::ofstream out(path);
	if (!out.is_open()) {
		return std::unexpected(
				fmt::format("failed to open json report path '{}'", path.string()));
	}
	out << *json;
	if (!out.good()) {
		return std::unexpected(
				fmt::format("failed to write json report '{}'", path.string()));
	}
	return {};
}

}  // namespace

auto mode_label(Mode mode) -> std::string_view {
	switch (mode) {
		case Mode::Standard:
			return "standard";
		case Mode::MatVec:
			return "matvec";
		case Mode::QsvtInverse:
			return "qsvt-inverse";
	}
	return "unknown";
}

auto parse_postselection(std::string_view name)
		-> std::optional<PostselectionMode> {
	return driver_common::parse_postselection(name);
}

auto postselection_label(PostselectionMode mode) -> std::string_view {
	return driver_common::postselection_label(mode);
}

auto run(CliConfig const& config) -> int {
	if (config.quiet) {
		spdlog::set_level(spdlog::level::err);
	} else if (config.verbose) {
		spdlog::set_level(spdlog::level::debug);
	} else {
		spdlog::set_level(spdlog::level::info);
	}

	driver_common::QuestEnvGuard env_guard{};
	auto const quest_env = getQuESTEnv();
	bool const is_root = quest_env.rank == 0;
	bool const is_distributed = quest_env.numNodes > 1;
	if (is_distributed && !is_root) {
		spdlog::set_level(spdlog::level::off);
	}

	auto psi_result =
			utils::io::state_vector::read_state_vector(config.psi_state_path);
	if (!psi_result) {
		spdlog::error("Failed to read psi state '{}': {}",
		              config.psi_state_path.string(),
		              utils::io::state_vector::to_string(psi_result.error()));
		return EXIT_FAILURE;
	}
	auto phi_result =
			utils::io::state_vector::read_state_vector(config.phi_state_path);
	if (!phi_result) {
		spdlog::error("Failed to read phi state '{}': {}",
		              config.phi_state_path.string(),
		              utils::io::state_vector::to_string(phi_result.error()));
		return EXIT_FAILURE;
	}

	qsvt_tools::hadamard::OverlapInputs inputs{};
	inputs.psi = *psi_result;
	inputs.phi = *phi_result;
	qsvt_tools::hadamard::OverlapOptions options{
			.explicit_scale_c = config.scale_c,
			.solution_norm = config.solution_norm,
			.compute_modulus_pass = config.compute_modulus_pass,
	};

	switch (config.mode) {
		case Mode::Standard:
			inputs.mode = qsvt_tools::hadamard::HadamardMode::Standard;
			break;
		case Mode::MatVec:
			inputs.mode = qsvt_tools::hadamard::HadamardMode::MatVec;
			break;
		case Mode::QsvtInverse:
			inputs.mode = qsvt_tools::hadamard::HadamardMode::QsvtInverse;
			break;
	}

	if (config.mode == Mode::MatVec || config.mode == Mode::QsvtInverse) {
		if (!config.matrix_path) {
			spdlog::error("--matrix is required for mode '{}'",
			              mode_label(config.mode));
			return EXIT_FAILURE;
		}
		auto matrix_result = utils::reader::read_h5_matrix(*config.matrix_path);
		if (!matrix_result) {
			spdlog::error("Failed to read matrix '{}': {}",
			              config.matrix_path->string(), matrix_result.error());
			return EXIT_FAILURE;
		}
		inputs.matrix = driver_common::matrix_to_dense(*matrix_result);
	}

	if (config.mode == Mode::QsvtInverse) {
		if (!config.has_scale_c) {
			spdlog::error("--scale-c is required for mode 'qsvt-inverse'");
			return EXIT_FAILURE;
		}
		auto parsed =
				config.qsp_input_path
						? parse_qsp_payload(*config.qsp_input_path)
						: [&]() -> std::expected<ControlPayload, std::string> {
								auto condition_number =
										analyze_inverse_condition_number(*inputs.matrix);
								if (!condition_number) {
									return std::unexpected(condition_number.error());
								}
								auto selection =
										driver_common::select_inverse_catalog_for_condition_number(
												*condition_number, config.inverse_max_error);
								if (!selection) {
									return std::unexpected(selection.error());
								}
								log_inverse_selection(*selection);
								return solve_catalog_inverse_selection(*selection);
						  }();
		if (!parsed) {
			spdlog::error("{}", parsed.error());
			return EXIT_FAILURE;
		}
		if (config.qsp_input_path && config.has_inverse_max_error) {
			spdlog::warn(
					"Ignoring --inverse-max-error because an explicit --qsp payload was provided");
		}
		inputs.gqsvt_controls = parsed->control_gates;
		inputs.postselection =
				config.postselection == PostselectionMode::Auto
						? qsvt_tools::GQSVTPostselection::Odd
						: to_library_postselection(config.postselection);
	}

	auto result = qsvt_tools::hadamard::run_overlap_test(inputs, options);
	if (!result) {
		spdlog::error("Hadamard test failed: {}",
		              qsvt_tools::hadamard::to_string(result.error()));
		return EXIT_FAILURE;
	}

	if (is_root) {
		print_summary(*result);

		JsonReport report{
				.mode = std::string(mode_label(config.mode)),
				.p_zero = result->p_zero,
				.e_success = result->e_success,
				.signal_2p_minus_1 = result->signal_2p_minus_1,
				.overlap_estimate = result->overlap_estimate,
				.normalized_overlap = result->normalized_overlap,
				.w_norm = result->w_norm,
		};
		auto emit = emit_json(report);
		if (!emit) {
			spdlog::error("{}", emit.error());
			return EXIT_FAILURE;
		}

		if (config.output_json_path) {
			auto save = save_json(*config.output_json_path, report);
			if (!save) {
				spdlog::error("{}", save.error());
				return EXIT_FAILURE;
			}
		}
	}

	return EXIT_SUCCESS;
}

}  // namespace qsvt::hadamard_driver
