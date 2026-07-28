#include "hadamard_driver.hpp"

#include "circuit.hpp"
#include "cli_driver.hpp"
#include "encoding/projected_unitary_encoding.hpp"
#include "gates.hpp"
#include "gqsvt.hpp"
#include "hadamard.hpp"
#include "json_reader.hpp"
#include "matrix_reader.hpp"
#include "pennylane_inverse_catalog.hpp"
#include "standard_qsvt.hpp"
#include "state_vector_io.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstdlib>
#include <expected>
#include <fstream>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include <fmt/format.h>
#include <quest.h>
#include <spdlog/spdlog.h>
#include <glaze/glaze.hpp>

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

	auto controls =
			driver_common::qsp_solvers::make_gqsp_control_sequence<double>(input.psi,
	                                                                   input.phi);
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
			std::count_if(singular_values.begin(), singular_values.end(),
	                  [rank_tol](double sigma) { return sigma > rank_tol; });
	Eigen::Index const full_rank = std::min(matrix.rows(), matrix.cols());
	if (!std::isfinite(sigma_max) || sigma_max <= rank_tol) {
		return std::unexpected(
				"qsvt-inverse requires a numerically non-singular full-rank matrix");
	}
	if (rank != full_rank || !std::isfinite(sigma_min) || sigma_min <= rank_tol) {
		return std::unexpected(fmt::format(
				"qsvt-inverse requires a full-rank matrix, but estimated rank is {} < "
				"{} (sigma_max = {:.6e}, sigma_min = {:.6e}, tol = {:.6e})",
				rank, full_rank, sigma_max, sigma_min, rank_tol));
	}

	return sigma_max / sigma_min;
}

auto solve_polynomial_controls(driver_common::PolyVariant const& poly_variant)
		-> std::expected<ControlPayload, std::string> {
	auto solver_variant =
			driver_common::make_gqsp_solver_polynomial(poly_variant);
	driver_common::qsp_solvers::NLFTSolver<driver_common::ComplexScalar> solver{};
	std::expected<driver_common::qsp_solvers::GQSPControlSequence<double>,
	              driver_common::qsp_solvers::QSPError>
			controls_expected =
					std::unexpected(driver_common::qsp_solvers::QSPError::UnknownError);
	controls_expected = std::visit(
			[&solver](auto const& poly_val) {
				return solver.find_gqsp_control_gates(poly_val);
			},
			solver_variant);
	if (!controls_expected) {
		auto const err = controls_expected.error();
		if (err ==
		    driver_common::qsp_solvers::QSPError::InvalidPolynomialNonContractive) {
			if (auto diag =
			        driver_common::estimate_unit_circle_sup_norm(solver_variant);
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
		return std::unexpected(
				fmt::format("QSP phase solver failed: {}",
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
	return driver_common::detail::with_inverse_catalog_retry<ControlPayload>(
			selection,
			{
					.relaxed_after = "NLFT synthesis failure",
					.retry_prefix = "NLFT synthesis failed",
					.exhausted_prefix = "Generalized phase solving failed",
			},
			[](inverse_catalog::Family const& family) {
				return solve_polynomial_controls(driver_common::PolyVariant{
						driver_common::make_inverse_chebyshev_polynomial(family)});
			});
}

auto parse_qsp_payload(utils::reader::json::QSPToolsInput const& payload)
		-> std::expected<ControlPayload, std::string> {
	using qsp_symmetric = qsp_tools::solvers::WxSymmetricPhases<double>;
	using qsp_laurent = qsp_tools::solvers::WxLaurentPhases<double>;
	using gqsp_phase = utils::reader::json::GQSPPhaseAngles;
	using poly = utils::reader::json::Polynomial;

	return std::visit(
			[](auto const& input) -> std::expected<ControlPayload, std::string> {
				using T = std::decay_t<decltype(input)>;
				if constexpr (std::is_same_v<T, qsp_symmetric> ||
		                  std::is_same_v<T, qsp_laurent>) {
					return std::unexpected(
							"classic QSP angle JSON is not accepted by the hadamard "
							"generalized-QSVT path; supply GQSP angles or a polynomial");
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
					[&](auto const& payload) { return parse_qsp_payload(payload); })
	    .transform_error([&](auto const& error) {
				return fmt::format("failed to parse '{}': {}", path.string(), error);
			})
	    .and_then([](auto&& parsed) { return std::move(parsed); });
}

void print_summary(qsvt_tools::hadamard::OverlapResult const& result,
                   bool include_norm) {
	fmt::print(
			"Hadamard overlap result:\n"
			"  P(0)               = {:.12f}\n"
			"  E(success)         = {:.12f}\n"
			"  2P-1               = {:.12f}\n"
			"  overlap estimate   = {:.12f}\n",
			result.real.zero_probability_conditional,
			result.total_success_probability,
			2.0 * result.real.zero_probability_conditional - 1.0,
			result.overlap.real());
	if (result.normalized_overlap) {
		fmt::print("  normalized overlap = {:.12f}\n",
		           result.normalized_overlap->real());
	}
	if (include_norm) {
		fmt::print("  |w|                = {:.12f}\n",
		           result.transformed_state_norm);
	}
}

auto identity_circuit(Eigen::Index dimension)
		-> std::expected<qsvt_tools::circuit::UnitaryCircuit, std::string> {
	if (dimension <= 1 ||
	    !std::has_single_bit(static_cast<std::uint64_t>(dimension))) {
		return std::unexpected(
				"standard mode requires a state dimension that is a power of two "
				"and at least two");
	}
	auto payload = qsvt_tools::circuit::make_unitary(
			Eigen::MatrixXcd::Identity(dimension, dimension));
	if (!payload) {
		return std::unexpected("failed to construct the identity workflow");
	}
	auto const qubits = static_cast<std::uint32_t>(
			std::countr_zero(static_cast<std::uint64_t>(dimension)));
	auto targets = std::vector<qsvt_tools::circuit::Qubit>{};
	targets.reserve(qubits);
	for (auto index = std::uint32_t{}; index < qubits; ++index) {
		targets.push_back(qsvt_tools::circuit::Qubit{index});
	}
	auto frozen = qsvt_tools::circuit::freeze(
			qsvt_tools::circuit::gate(
					qsvt_tools::gates::DenseUnitary{std::move(targets), *payload}),
			qsvt_tools::circuit::RegisterShape{qubits});
	if (!frozen) {
		return std::unexpected("failed to freeze the identity workflow");
	}
	return std::move(*frozen);
}

auto monomial_transform(Eigen::MatrixXcd const& matrix)
		-> std::expected<qsvt_tools::QSVTTransform, std::string> {
	auto phases = qsp_tools::solvers::make_pyqsp_wx_symmetric_phases<double>(
			std::array{0.26179938779914946, 0.26179938779914946});
	if (!phases) {
		return std::unexpected("failed to admit the monomial-x phase fixture");
	}
	auto transform = qsvt_tools::create_qsvt_transform(matrix, *phases);
	if (!transform) {
		return std::unexpected("failed to construct the typed matvec transform: " +
		                       transform.error().detail);
	}
	return std::move(*transform);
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

	auto states = qsvt_tools::hadamard::OverlapStates{
			.psi = *psi_result,
			.phi = *phi_result,
	};
	qsvt_tools::hadamard::OverlapOptions options{
			.active_state = true,
			.scale = 1.0,
			.solution_norm = config.solution_norm,
	};
	auto matrix = std::optional<Eigen::MatrixXcd>{};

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
		matrix = driver_common::matrix_to_dense(*matrix_result);
	}

	auto result = std::expected<qsvt_tools::hadamard::OverlapResult,
	                            qsvt_tools::hadamard::HadamardError>{
			std::unexpected(qsvt_tools::hadamard::HadamardError{
					.code = qsvt_tools::hadamard::HadamardErrorCode::invalid_layout,
					.detail = "workflow was not constructed",
					.cause = {},
			})};
	if (config.mode == Mode::Standard) {
		auto unitary = identity_circuit(states.psi.size());
		if (!unitary) {
			spdlog::error("{}", unitary.error());
			return EXIT_FAILURE;
		}
		result = qsvt_tools::hadamard::run_overlap(
				qsvt_tools::backend::quest::QuESTExecutor{}, *unitary, states, options);
	} else if (config.mode == Mode::MatVec) {
		auto transform = monomial_transform(*matrix);
		if (!transform) {
			spdlog::error("{}", transform.error());
			return EXIT_FAILURE;
		}
		options.scale = 2.0 * transform->normalization();
		result = qsvt_tools::hadamard::run_overlap(
				qsvt_tools::backend::quest::QuESTExecutor{}, *transform, states,
				options);
	}

	if (config.mode == Mode::QsvtInverse) {
		if (!config.has_scale_c) {
			spdlog::error("--scale-c is required for mode 'qsvt-inverse'");
			return EXIT_FAILURE;
		}
		auto parsed = config.qsp_input_path
		                  ? parse_qsp_payload(*config.qsp_input_path)
		                  : [&]() -> std::expected<ControlPayload, std::string> {
			auto condition_number = analyze_inverse_condition_number(*matrix);
			if (!condition_number) {
				return std::unexpected(condition_number.error());
			}
			auto selection = driver_common::select_inverse_catalog(
					*condition_number, config.inverse_max_error);
			if (!selection) {
				return std::unexpected(selection.error());
			}
			driver_common::log_inverse_selection(*selection);
			return solve_catalog_inverse_selection(*selection);
		}();
		if (!parsed) {
			spdlog::error("{}", parsed.error());
			return EXIT_FAILURE;
		}
		if (config.qsp_input_path && config.has_inverse_max_error) {
			spdlog::warn(
					"Ignoring --inverse-max-error because an explicit --qsp payload was "
					"provided");
		}
		auto admitted = qsvt_tools::GQSVTControls::direct(
				qsp_tools::solvers::GQSPControlSequence<double>{
						std::move(parsed->control_gates)});
		if (!admitted) {
			spdlog::error("Generalized controls violate the Ni convention");
			return EXIT_FAILURE;
		}
		auto encoding =
				qsvt_tools::encoding::create_projected_unitary_encoding(*matrix);
		if (!encoding) {
			spdlog::error("Failed to construct projected encoding: {}",
			              encoding.error().detail);
			return EXIT_FAILURE;
		}
		auto const postselection =
				config.postselection == PostselectionMode::Auto
						? qsvt_tools::GQSVTPostselection::Odd
						: to_library_postselection(config.postselection);
		auto transform = qsvt_tools::create_gqsvt_transform(
				*encoding, *admitted, postselection, qsvt_tools::GQSVTStrategy::Auto);
		if (!transform) {
			spdlog::error("Failed to construct typed inverse transform: {}",
			              transform.error().detail);
			return EXIT_FAILURE;
		}
		options.scale = config.scale_c;
		result = qsvt_tools::hadamard::run_overlap(
				qsvt_tools::backend::quest::QuESTExecutor{}, *transform, states,
				options);
	}

	if (!result) {
		spdlog::error("Hadamard test failed ({}): {}",
		              qsvt_tools::hadamard::to_string(result.error().code),
		              result.error().detail);
		return EXIT_FAILURE;
	}

	if (is_root) {
		auto const include_norm =
				config.mode == Mode::QsvtInverse && config.compute_modulus_pass;
		print_summary(*result, include_norm);

		JsonReport report{
				.mode = std::string(mode_label(config.mode)),
				.p_zero = result->real.zero_probability_conditional,
				.e_success = result->total_success_probability,
				.signal_2p_minus_1 =
						2.0 * result->real.zero_probability_conditional - 1.0,
				.overlap_estimate = result->overlap.real(),
				.normalized_overlap = result->normalized_overlap.transform(
						[](std::complex<double> value) { return value.real(); }),
				.w_norm = include_norm ? std::optional{result->transformed_state_norm}
		                           : std::nullopt,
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
