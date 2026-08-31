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
#include "qsp_execution.hpp"
#include "standard_qsvt.hpp"
#include "state_vector_io.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <complex>
#include <concepts>
#include <cstdint>
#include <cstdlib>
#include <expected>
#include <fstream>
#include <functional>
#include <limits>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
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
using ControlSequence = qsp_tools::solvers::GQSPControlSequence<double>;

constexpr auto error_label(qsvt_tools::TransformBuildErrorCode code)
		-> std::string_view {
	using enum qsvt_tools::TransformBuildErrorCode;
	switch (code) {
		case invalid_encoding:
			return "invalid-encoding";
		case invalid_phase_sequence:
			return "invalid-phase-sequence";
		case invalid_layout:
			return "invalid-layout";
		case unsupported_route:
			return "unsupported-route";
		case invalid_route_contract:
			return "invalid-route-contract";
		case circuit_build_failed:
			return "circuit-build-failed";
		case circuit_freeze_failed:
			return "circuit-freeze-failed";
	}
	return "unknown";
}

constexpr auto error_label(qsvt_tools::backend::quest::PrepareErrorCode code)
		-> std::string_view {
	using enum qsvt_tools::backend::quest::PrepareErrorCode;
	switch (code) {
		case environment_inactive:
			return "environment-inactive";
		case lowering_failed:
			return "lowering-failed";
		case size_overflow:
			return "size-overflow";
		case quest_validation_incompatible:
			return "quest-validation-incompatible";
	}
	return "unknown";
}

constexpr auto error_label(qsvt_tools::backend::quest::ExecutionErrorCode code)
		-> std::string_view {
	using enum qsvt_tools::backend::quest::ExecutionErrorCode;
	switch (code) {
		case invalid_prepared_circuit:
			return "invalid-prepared-circuit";
		case environment_inactive:
			return "environment-inactive";
		case invalid_qureg:
			return "invalid-qureg";
		case insufficient_qubits:
			return "insufficient-qubits";
		case distributed_matrix_too_large:
			return "distributed-matrix-too-large";
		case numeric_environment_changed:
			return "numeric-environment-changed";
		case validation_epsilon_changed:
			return "validation-epsilon-changed";
		case preparation_failed:
			return "preparation-failed";
	}
	return "unknown";
}

constexpr auto error_label(
		qsvt_tools::backend::quest::QuregScalarInvariant code) -> std::string_view {
	using enum qsvt_tools::backend::quest::QuregScalarInvariant;
	switch (code) {
		case nonpositive_num_qubits:
			return "nonpositive-num-qubits";
		case invalid_density_flag:
			return "invalid-density-flag";
		case amplitude_exponent_overflow:
			return "amplitude-exponent-overflow";
		case amplitude_count_mismatch:
			return "amplitude-count-mismatch";
	}
	return "unknown";
}

constexpr auto error_label(qsvt_tools::TransformExecutionErrorCode code)
		-> std::string_view {
	using enum qsvt_tools::TransformExecutionErrorCode;
	switch (code) {
		case invalid_layout:
			return "invalid-layout";
		case invalid_register:
			return "invalid-register";
		case resource_preparation_failed:
			return "resource-preparation-failed";
		case input_postselection_failed:
			return "input-postselection-failed";
		case circuit_execution_failed:
			return "circuit-execution-failed";
		case bridge_postselection_failed:
			return "bridge-postselection-failed";
		case continuation_execution_failed:
			return "continuation-execution-failed";
		case output_postselection_failed:
			return "output-postselection-failed";
		case probability_read_failed:
			return "probability-read-failed";
		case conditioning_failed:
			return "conditioning-failed";
		case invalid_probability:
			return "invalid-probability";
		case stale_postselection_result:
			return "stale-postselection-result";
		case zero_success_probability:
			return "zero-success-probability";
	}
	return "unknown";
}

constexpr auto error_label(qsvt_tools::hadamard::HadamardErrorCode code)
		-> std::string_view {
	using enum qsvt_tools::hadamard::HadamardErrorCode;
	switch (code) {
		case invalid_state_dimension:
			return "invalid-state-dimension";
		case state_not_normalized:
			return "state-not-normalized";
		case invalid_scale:
			return "invalid-scale";
		case invalid_layout:
			return "invalid-layout";
		case circuit_construction_failed:
			return "circuit-construction-failed";
		case resource_preparation_failed:
			return "resource-preparation-failed";
		case execution_failed:
			return "execution-failed";
		case probability_read_failed:
			return "probability-read-failed";
	}
	return "unknown";
}

auto instruction_context(std::optional<std::size_t> instruction)
		-> std::string {
	return instruction ? fmt::format(" at instruction {}", *instruction)
	                   : std::string{};
}

auto format_prepare_error(qsvt_tools::backend::quest::PrepareError const& error)
		-> std::string {
	return fmt::format(
			"QuEST preparation failed [{}]{}: {}", error_label(error.code),
			instruction_context(error.instruction_index), error.detail);
}

auto format_execution_error(
		qsvt_tools::backend::quest::ExecutionError const& error) -> std::string {
	auto const invariant = error.qureg_invariant
	                           ? fmt::format(" (Qureg invariant: {})",
	                                         error_label(*error.qureg_invariant))
	                           : std::string{};
	auto const cause =
			error.preparation_cause
					? fmt::format("; cause: {}",
	                      format_prepare_error(*error.preparation_cause))
					: std::string{};
	return fmt::format("QuEST execution failed [{}]{}{}: {}{}",
	                   error_label(error.code),
	                   instruction_context(error.instruction_index), invariant,
	                   error.detail, cause);
}

auto format_transform_execution_error(
		qsvt_tools::backend::quest::QuestTransformError const& error)
		-> std::string {
	auto const cause = std::visit(
			[](auto const& value) -> std::string {
				using Cause = std::remove_cvref_t<decltype(value)>;
				if constexpr (std::same_as<Cause, std::monostate>) {
					return {};
				} else if constexpr (std::same_as<
																 Cause,
																 qsvt_tools::backend::quest::PrepareError>) {
					return fmt::format("; cause: {}", format_prepare_error(value));
				} else {
					return fmt::format("; cause: {}", format_execution_error(value));
				}
			},
			error.cause);
	return fmt::format("Transform execution failed [{}]: {}{}",
	                   error_label(error.context.code), error.context.detail,
	                   cause);
}

auto gqsp_payload_to_controls(utils::reader::json::GQSPPhaseAngles const& input)
		-> std::expected<ControlSequence, std::string> {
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

	return std::move(*controls);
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

using PipelineResult = driver_common::qsp_solvers::PipelineResult<double>;
using ControlResult = std::expected<ControlSequence, std::string>;

template <typename Solve>
	requires std::same_as<
			std::invoke_result_t<Solve&, driver_common::QspExecutionOwner&>,
			ControlResult>
[[nodiscard]] auto with_qsp_execution(driver_common::QspWorkerEvidence evidence,
                                      Solve&& solve) -> ControlResult {
	auto execution_expected =
			driver_common::QspExecutionOwner::create(std::move(evidence));
	if (!execution_expected) {
		return std::unexpected(fmt::format(
				"QSP execution infrastructure failed: {}", execution_expected.error()));
	}
	auto execution = std::move(*execution_expected);
	if (auto ready = execution.ensure_started(); !ready) {
		return std::unexpected(
				fmt::format("QSP execution infrastructure failed: {}", ready.error()));
	}

	auto result = std::invoke(solve, execution);
	if (auto finished = execution.finish(); !finished) {
		return std::unexpected(fmt::format(
				"QSP execution infrastructure failed: {}", finished.error()));
	}
	return result;
}

[[nodiscard]] auto run_control_pipeline(
		driver_common::QspExecutionOwner& execution,
		driver_common::PolyVariant polynomial)
		-> std::expected<PipelineResult, std::string> {
	return execution.visit([&](auto const& executor) {
		return std::visit(
				[&]<typename Polynomial>(Polynomial&& value) -> PipelineResult {
					auto request =
							driver_common::qsp_solvers::make_polynomial_control_request(
									std::forward<Polynomial>(value));
					if (!request) {
						return std::unexpected(std::move(request.error()));
					}
					return driver_common::qsp_solvers::run_qsp(executor,
			                                               std::move(*request));
				},
				std::move(polynomial));
	});
}

auto solve_polynomial_controls(driver_common::QspExecutionOwner& execution,
                               driver_common::PolyVariant const& poly_variant)
		-> std::expected<ControlSequence, std::string> {
	auto solver_variant =
			driver_common::make_gqsp_solver_polynomial(poly_variant);
	auto invoked = run_control_pipeline(execution, std::move(solver_variant));
	if (!invoked) {
		return std::unexpected(fmt::format(
				"QSP execution infrastructure failed: {}", invoked.error()));
	}
	auto report_expected = std::move(*invoked);
	if (!report_expected) {
		auto const code = report_expected.error().code();
		if (code == driver_common::qsp_solvers::PipelineFailureCode::
		                non_contractive_target) {
			auto diagnostic_variant =
					driver_common::make_gqsp_solver_polynomial(poly_variant);
			if (auto diag =
			        driver_common::estimate_unit_circle_sup_norm(diagnostic_variant);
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
		                driver_common::qsp_failure_to_string(code)));
	}
	auto outcome = std::move(*report_expected).into_outcome();
	auto* control_outcome =
			std::get_if<driver_common::qsp_solvers::ControlPipelineOutcome<double>>(
					&outcome);
	if (control_outcome == nullptr) {
		return std::unexpected("QSP pipeline returned the wrong route outcome");
	}
	if (control_outcome->controls.gates.empty()) {
		return std::unexpected("Computed generalized control sequence is empty");
	}
	return std::move(control_outcome->controls);
}

auto solve_polynomial_payload(
		json_poly const& poly,
		driver_common::QspWorkerEvidence const& worker_evidence)
		-> std::expected<ControlSequence, std::string> {
	auto poly_variant = driver_common::make_polynomial_variant(poly, true);
	if (!poly_variant) {
		return std::unexpected(poly_variant.error());
	}
	return with_qsp_execution(
			worker_evidence, [&](driver_common::QspExecutionOwner& execution) {
				return solve_polynomial_controls(execution, *poly_variant);
			});
}

auto solve_catalog_inverse_selection(
		inverse_selection const& selection,
		driver_common::QspWorkerEvidence const& worker_evidence)
		-> std::expected<ControlSequence, std::string> {
	return with_qsp_execution(
			worker_evidence, [&](driver_common::QspExecutionOwner& execution) {
				return driver_common::detail::with_inverse_catalog_retry<
						ControlSequence>(
						selection,
						{
								.relaxed_after = "NLFT synthesis failure",
								.retry_prefix = "NLFT synthesis failed",
								.exhausted_prefix = "Generalized phase solving failed",
						},
						[&](inverse_catalog::Family const& family) {
							return solve_polynomial_controls(
									execution,
									driver_common::PolyVariant{
											driver_common::make_inverse_chebyshev_polynomial(
													family)});
						});
			});
}

auto parse_qsp_payload(utils::reader::json::QSPToolsInput const& payload,
                       driver_common::QspWorkerEvidence const& worker_evidence)
		-> std::expected<ControlSequence, std::string> {
	using qsp_symmetric = qsp_tools::solvers::WxSymmetricPhases<double>;
	using qsp_laurent = qsp_tools::solvers::WxLaurentPhases<double>;
	using gqsp_phase = utils::reader::json::GQSPPhaseAngles;
	using poly = utils::reader::json::Polynomial;

	return std::visit(
			[&](auto const& input) -> std::expected<ControlSequence, std::string> {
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
					return solve_polynomial_payload(input, worker_evidence);
				}
				return std::unexpected("unsupported qsp payload type");
			},
			payload);
}

auto parse_qsp_payload(std::filesystem::path const& path,
                       driver_common::QspWorkerEvidence const& worker_evidence)
		-> std::expected<ControlSequence, std::string> {
	return utils::reader::json::read_json_input(path)
	    .transform([&](auto const& payload) {
				return parse_qsp_payload(payload, worker_evidence);
			})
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
	auto targets = std::vector<qsvt_tools::circuit::Qubit>(qubits);
	std::ranges::transform(
			std::views::iota(std::uint32_t{}, qubits), targets.begin(),
			[](std::uint32_t index) { return qsvt_tools::circuit::Qubit{index}; });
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
		-> std::expected<qsvt_tools::QSVTTransform,
                     qsvt_tools::TransformBuildError> {
	auto phases = qsp_tools::solvers::make_pyqsp_wx_symmetric_phases<double>(
			std::array{0.7853981633974483, 0.7853981633974483});
	if (!phases) {
		return std::unexpected(qsvt_tools::TransformBuildError{
				.code = qsvt_tools::TransformBuildErrorCode::invalid_phase_sequence,
				.cause = {},
				.detail = "failed to admit the monomial-x phase fixture",
		});
	}
	return qsvt_tools::create_qsvt_transform(matrix, *phases);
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

namespace detail {

auto format_transform_build_error(qsvt_tools::TransformBuildError const& error)
		-> std::string {
	auto const cause = std::visit(
			[](auto const& value) -> std::string {
				using Cause = std::remove_cvref_t<decltype(value)>;
				if constexpr (std::same_as<Cause, std::monostate>) {
					return {};
				} else {
					return fmt::format("; cause: {}", value);
				}
			},
			error.cause);
	return fmt::format("Transform build failed [{}]: {}{}",
	                   error_label(error.code), error.detail, cause);
}

auto format_hadamard_error(qsvt_tools::hadamard::HadamardError const& error)
		-> std::string {
	auto const cause = std::visit(
			[](auto const& value) -> std::string {
				using Cause = std::remove_cvref_t<decltype(value)>;
				if constexpr (std::same_as<Cause, std::monostate>) {
					return {};
				} else if constexpr (std::same_as<
																 Cause,
																 qsvt_tools::backend::quest::PrepareError>) {
					return fmt::format("; cause: {}", format_prepare_error(value));
				} else if constexpr (std::same_as<
																 Cause,
																 qsvt_tools::backend::quest::ExecutionError>) {
					return fmt::format("; cause: {}", format_execution_error(value));
				} else {
					return fmt::format("; cause: {}",
			                       format_transform_execution_error(value));
				}
			},
			error.cause);
	return fmt::format("Hadamard test failed [{}]: {}{}", error_label(error.code),
	                   error.detail, cause);
}

}  // namespace detail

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

namespace {

auto run_with_active_environment(CliConfig const& config) -> int {
	if (config.quiet) {
		spdlog::set_level(spdlog::level::err);
	} else if (config.verbose) {
		spdlog::set_level(spdlog::level::debug);
	} else {
		spdlog::set_level(spdlog::level::info);
	}

	auto const quest_env = getQuESTEnv();
	bool const is_root = quest_env.rank == 0;
	bool const is_distributed = quest_env.numNodes > 1;
	if (is_distributed && !is_root) {
		spdlog::set_level(spdlog::level::off);
	}
	auto const qsp_worker_evidence = driver_common::resolve_qsp_worker_request(
			config.qsp_workers, driver_common::qsp_available_worker_count(),
			is_distributed);
	if (!qsp_worker_evidence) {
		spdlog::error("{}", qsp_worker_evidence.error());
		return EXIT_FAILURE;
	}
	spdlog::debug(
			"QSP worker policy: requested={}, available={}, effective={}, "
			"distributed={}",
			qsp_worker_evidence->requested
					? std::to_string(*qsp_worker_evidence->requested)
					: std::string{"auto"},
			qsp_worker_evidence->available, qsp_worker_evidence->effective,
			qsp_worker_evidence->distributed);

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
			spdlog::error("{}",
			              detail::format_transform_build_error(transform.error()));
			return EXIT_FAILURE;
		}
		options.scale = transform->normalization();
		result = qsvt_tools::hadamard::run_overlap(
				qsvt_tools::backend::quest::QuESTExecutor{}, *transform, states,
				options);
	}

	if (config.mode == Mode::QsvtInverse) {
		if (!config.has_scale_c) {
			spdlog::error("--scale-c is required for mode 'qsvt-inverse'");
			return EXIT_FAILURE;
		}
		auto parsed =
				config.qsp_input_path
						? parse_qsp_payload(*config.qsp_input_path, *qsp_worker_evidence)
						: [&]() -> std::expected<ControlSequence, std::string> {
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
			return solve_catalog_inverse_selection(*selection, *qsp_worker_evidence);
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
		auto admitted =
				qsvt_tools::GQSVTControls::direct(std::move(parsed).value());
		if (!admitted) {
			spdlog::error("Generalized controls violate the Ni convention");
			return EXIT_FAILURE;
		}
		auto encoding =
				qsvt_tools::encoding::create_projected_unitary_encoding(*matrix);
		if (!encoding) {
			spdlog::error("Failed to construct projected encoding: {}",
			              detail::format_transform_build_error(encoding.error()));
			return EXIT_FAILURE;
		}
		auto const postselection =
				config.postselection == PostselectionMode::Auto
						? qsvt_tools::GQSVTPostselection::Odd
						: to_library_postselection(config.postselection);
		auto transform = qsvt_tools::create_gqsvt_transform(
				*encoding, *admitted, postselection, qsvt_tools::GQSVTStrategy::Auto);
		if (!transform) {
			spdlog::error("Failed to construct inverse transform: {}",
			              detail::format_transform_build_error(transform.error()));
			return EXIT_FAILURE;
		}
		options.scale = config.scale_c;
		result = qsvt_tools::hadamard::run_overlap(
				qsvt_tools::backend::quest::QuESTExecutor{}, *transform, states,
				options);
	}

	if (!result) {
		spdlog::error("{}", detail::format_hadamard_error(result.error()));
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

}  // namespace

auto run(CliConfig const& config) -> int {
	driver_common::QuestEnvGuard environment{};
	return run_with_active_environment(config);
}

}  // namespace qsvt::hadamard_driver
