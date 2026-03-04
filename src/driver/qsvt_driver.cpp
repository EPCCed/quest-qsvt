#include "config/eigen.hpp"

#include "compatibility.hpp"
#include "default_qsp_polynomials.hpp"
#include "cli_driver.hpp"
#include "io_manager.hpp"
#include "qsvt_driver.hpp"
#include "qsvt.hpp"

#include <quest.h>

#include <algorithm>
#include <bit>
#include <complex>
#include <cmath>
#include <cstdlib>
#include <expected>
#include <filesystem>
#include <numeric>
#include <ranges>
#include <span>
#include <string>
#include <system_error>
#include <variant>
#include <vector>

#include <Eigen/Sparse>
#include <glaze/glaze.hpp>
#include <fmt/format.h>
#include <spdlog/spdlog.h>

namespace qsvt::driver {
namespace {

using MatrixVariant = detail::MatrixVariant;

using json_poly = utils::reader::json::Polynomial;
using json_qsp_angles = utils::reader::json::QSPPhaseAngles;
using json_gqsp_angles = utils::reader::json::GQSPPhaseAngles;

namespace driver_common = qsvt::cli_driver;

template <typename T>
constexpr bool always_false_v = false;

auto padded_dimension(Eigen::Index dim) -> Eigen::Index {
	return static_cast<Eigen::Index>(
			std::bit_ceil(static_cast<std::uint64_t>(std::max<Eigen::Index>(1, dim))));
}

auto to_common_postselection(PostselectionMode mode)
		-> driver_common::PostselectionMode {
	switch (mode) {
		case PostselectionMode::Auto:
			return driver_common::PostselectionMode::Auto;
		case PostselectionMode::None:
			return driver_common::PostselectionMode::None;
		case PostselectionMode::Odd:
			return driver_common::PostselectionMode::Odd;
		case PostselectionMode::Even:
			return driver_common::PostselectionMode::Even;
	}
	return driver_common::PostselectionMode::Auto;
}

struct QuregGuard {
	explicit QuregGuard(int num_qubits) : qureg{createQureg(num_qubits)} {}


	QuregGuard(QuregGuard const&) = delete;
	auto operator=(QuregGuard const&) -> QuregGuard& = delete;
	QuregGuard(QuregGuard&&) = delete;
	auto operator=(QuregGuard&&) -> QuregGuard& = delete;

	~QuregGuard() { destroyQureg(qureg); }

	// Allow implicit conversion to Qureg for easy usage
	operator Qureg&() { return qureg; }
	operator const Qureg&() const { return qureg; }
	Qureg& operator*() { return qureg; }
	const Qureg& operator*() const { return qureg; }
	Qureg* operator->() { return &qureg; }
	const Qureg* operator->() const { return &qureg; }

	Qureg qureg;
};

auto eigen_to_qcomp_vector(Eigen::VectorXcd const& vec) -> std::vector<qcomp> {
	std::vector<qcomp> result(static_cast<std::size_t>(vec.size()));
	std::ranges::copy(vec, result.begin());
	return result;
}

auto qcomp_vector_to_eigen(std::vector<qcomp> const& amps) -> Eigen::VectorXcd {
	Eigen::VectorXcd vec(static_cast<Eigen::Index>(amps.size()));
	for (Eigen::Index i = 0; i < vec.size(); ++i) {
		vec(i) = amps[static_cast<std::size_t>(i)];
	}
	return vec;
}

auto to_library_postselection(PostselectionMode mode)
		-> qsvt_tools::GQSVTPostselection {
	switch (mode) {
		case PostselectionMode::None:
			return qsvt_tools::GQSVTPostselection::None;
		case PostselectionMode::Odd:
			return qsvt_tools::GQSVTPostselection::Odd;
		case PostselectionMode::Even:
			return qsvt_tools::GQSVTPostselection::Even;
		case PostselectionMode::Auto:
			break;
	}
	return qsvt_tools::GQSVTPostselection::Odd;
}

auto resolve_postselection_from_gqsp_angles(
			PostselectionMode mode) -> qsvt_tools::GQSVTPostselection {
	if (mode == PostselectionMode::Auto) {
		return qsvt_tools::GQSVTPostselection::Odd;
	}
	return to_library_postselection(mode);
}

auto resolve_postselection_from_qsp_angles(
		PostselectionMode mode) -> qsvt_tools::GQSVTPostselection {
	if (mode == PostselectionMode::Auto) {
		return qsvt_tools::GQSVTPostselection::None;
	}
	return to_library_postselection(mode);
}

auto resolve_postselection_from_polynomial(PostselectionMode mode)
			-> qsvt_tools::GQSVTPostselection {
	if (mode == PostselectionMode::Auto) {
		return qsvt_tools::GQSVTPostselection::None;
	}
	return to_library_postselection(mode);
}

auto gqsvt_postselection_label(qsvt_tools::GQSVTPostselection mode)
		-> std::string_view {
	using enum qsvt_tools::GQSVTPostselection;
	switch (mode) {
		case None:
			return "none";
		case Odd:
			return "odd";
		case Even:
			return "even";
	}
	return "unknown";
}

auto apply_gqsvt_with_diagnostics(
		Qureg& qureg,
		Eigen::MatrixXcd const& matrix,
		std::vector<std::pair<double, double>> const& angles,
		double lambda,
		qsvt_tools::GQSVTPostselection postselection) -> bool {
	auto const status = qsvt_tools::apply_gqsvt_checked(qureg, matrix, angles, lambda,
	                                                    postselection);
	if (status == qsvt_tools::GQSVTApplyStatus::Success) {
		return true;
	}
	spdlog::error("GQSVT application failed: {}",
	              qsvt_tools::gqsvt_apply_status_label(status));
	return false;
}

}  // namespace

auto parse_init_state(std::string_view name)
		-> std::optional<InitialStatePreset> {
	using enum InitialStatePreset;
	if (name == "zero") {
		return Zero;
	}
	if (name == "plus") {
		return Plus;
	}
	if (name == "random") {
		return Random;
	}
	return std::nullopt;
}

auto init_state_label(InitialStatePreset preset) -> std::string_view {
	using enum InitialStatePreset;
	switch (preset) {
		case Zero:
			return "zero";
		case Plus:
			return "plus";
		case Random:
			return "random";
	}
	return "unknown";
}

auto parse_postselection(std::string_view name)
		-> std::optional<PostselectionMode> {
	auto parsed = driver_common::parse_postselection(name);
	if (!parsed) {
		return std::nullopt;
	}
	switch (*parsed) {
		case driver_common::PostselectionMode::Auto:
			return PostselectionMode::Auto;
		case driver_common::PostselectionMode::None:
			return PostselectionMode::None;
		case driver_common::PostselectionMode::Odd:
			return PostselectionMode::Odd;
		case driver_common::PostselectionMode::Even:
			return PostselectionMode::Even;
	}
	return std::nullopt;
}

auto postselection_label(PostselectionMode mode) -> std::string_view {
	return driver_common::postselection_label(to_common_postselection(mode));
}

namespace detail {

auto convert_to_dense(MatrixVariant const& variant) -> Eigen::MatrixXcd {
	return driver_common::matrix_to_dense(variant);
}

auto compute_required_qubits(Eigen::MatrixXcd const& matrix)
		-> std::expected<int, std::string> {
	auto const padded_rows = padded_dimension(matrix.rows());
	auto const padded_cols = padded_dimension(matrix.cols());

	auto const block_dimension =
			static_cast<std::uint64_t>(padded_rows + padded_cols);

	if (!std::has_single_bit(block_dimension)) {
		auto const message = fmt::format(
				"Block-encoding dimension {} (rows {}, cols {}) is not a power of "
				"two after padding; cannot construct GQSVT circuit.",
				block_dimension, padded_rows, padded_cols);
		return std::unexpected(message);
	}

	int const target_qubits = std::countr_zero(block_dimension);
	constexpr int ancilla_qubits = 2;
	return target_qubits + ancilla_qubits;
}

}  // namespace detail

auto run_simulation(CliConfig const& config) -> int {
	bool const state_file_selected = config.state_file.has_value();
	bool const data_state_file_selected = config.data_state_file.has_value();
	bool const preset_selected = config.preset_state.has_value();
	bool const state_output_requested = config.state_output.has_value();

	int const selected_state_sources = static_cast<int>(state_file_selected) +
	                                   static_cast<int>(data_state_file_selected) +
	                                   static_cast<int>(preset_selected);
	if (selected_state_sources != 1) {
		spdlog::error(
				"Configuration must provide exactly one of state-file, data-state-file or init-state");
		return EXIT_FAILURE;
	}

	if (!config.quiet) {
		qsvt_tools::version();
		spdlog::info("Loading matrix from {}", config.matrix_path.string());
	}

	auto const matrix_result =
			utils::reader::read_h5_matrix(config.matrix_path);
	if (!matrix_result) {
		spdlog::error("Matrix load failed");
		return EXIT_FAILURE;
	}

	Eigen::MatrixXcd const matrix = detail::convert_to_dense(matrix_result.value());
	spdlog::info("Loaded matrix of size {} x {}", matrix.rows(), matrix.cols());

	if (!config.quiet) {
		spdlog::info("Loading QSP input from {}", config.qsp_input_path.string());
	}

	auto const qsp_result =
			utils::reader::json::read_json_input(config.qsp_input_path);
	if (!qsp_result) {
		spdlog::error("Failed to parse QSP JSON: {}",
		              glz::format_error(qsp_result.error()));
		return EXIT_FAILURE;
	}

	auto const qubits_expected = detail::compute_required_qubits(matrix);
	if (!qubits_expected) {
		spdlog::error("{}", qubits_expected.error());
		return EXIT_FAILURE;
	}

	driver_common::QuestEnvGuard env_guard{};
	QuregGuard qureg_guard{qubits_expected.value()};
	auto& qureg = qureg_guard.qureg;

	if (state_file_selected) {
		if (!config.quiet) {
			spdlog::info("Preparing register from state vector {}",
			             config.state_file->string());
		}
		auto state_result = utils::io::state_vector::read_state_vector(*config.state_file);
		if (!state_result) {
			spdlog::error("Failed to load state vector '{}': {}",
			              config.state_file->string(),
			              utils::io::state_vector::to_string(state_result.error()));
			return EXIT_FAILURE;
		}
		if (state_result->size() != static_cast<Eigen::Index>(qureg.numAmps)) {
			spdlog::error(
					"State vector '{}' has {} amplitudes but register requires {} "
					"for {} qubits",
					config.state_file->string(), state_result->size(), qureg.numAmps,
					qureg.numQubits);
			return EXIT_FAILURE;
		}
		double const squared_norm = state_result->squaredNorm();
		if (!std::isfinite(squared_norm) ||
		    std::abs(squared_norm - 1.0) > 1e-9) {
			spdlog::error(
					"State vector '{}' must be normalised (squared norm {:.6f})",
					config.state_file->string(), squared_norm);
			return EXIT_FAILURE;
		}
		auto amplitudes = eigen_to_qcomp_vector(*state_result);
		initArbitraryPureState(qureg, amplitudes.data());
	} else if (data_state_file_selected) {
		if (!config.quiet) {
			spdlog::info("Preparing register from data-state vector {}",
			             config.data_state_file->string());
		}
		auto state_result =
				utils::io::state_vector::read_state_vector(*config.data_state_file);
		if (!state_result) {
			spdlog::error("Failed to load data-state vector '{}': {}",
			              config.data_state_file->string(),
			              utils::io::state_vector::to_string(state_result.error()));
			return EXIT_FAILURE;
		}
		if (state_result->size() <= 0) {
			spdlog::error("Data-state vector '{}' must not be empty",
			              config.data_state_file->string());
			return EXIT_FAILURE;
		}
		if (qureg.numAmps % 4 != 0) {
			spdlog::error(
					"Register amplitude count {} is incompatible with two ancilla qubits",
					qureg.numAmps);
			return EXIT_FAILURE;
		}
		Eigen::Index const data_dim = static_cast<Eigen::Index>(qureg.numAmps / 4);
		if (state_result->size() > data_dim) {
			spdlog::error(
					"Data-state vector '{}' has {} amplitudes but data register allows "
					"at most {} (total qubits {}, ancilla qubits 2)",
					config.data_state_file->string(), state_result->size(), data_dim,
					qureg.numQubits);
			return EXIT_FAILURE;
		}
		double const squared_norm = state_result->squaredNorm();
		if (!std::isfinite(squared_norm) ||
		    std::abs(squared_norm - 1.0) > 1e-9) {
			spdlog::error(
					"Data-state vector '{}' must be normalised (squared norm {:.6f})",
					config.data_state_file->string(), squared_norm);
			return EXIT_FAILURE;
		}

		Eigen::VectorXcd embedded =
				Eigen::VectorXcd::Zero(static_cast<Eigen::Index>(qureg.numAmps));
		for (Eigen::Index i = 0; i < state_result->size(); ++i) {
			std::size_t const idx =
					(static_cast<std::size_t>(i) << 2U) | std::size_t{0b10U};
			embedded(static_cast<Eigen::Index>(idx)) = (*state_result)(i);
		}
		auto amplitudes = eigen_to_qcomp_vector(embedded);
		initArbitraryPureState(qureg, amplitudes.data());
	} else {
		auto const preset = config.preset_state.value();
		if (!config.quiet) {
			spdlog::info("Preparing register in '{}' preset state",
			             init_state_label(preset));
		}
		switch (preset) {
			case InitialStatePreset::Zero:
				initZeroState(qureg);
				break;
			case InitialStatePreset::Plus:
				initPlusState(qureg);
				break;
			case InitialStatePreset::Random:
				setSeedsToDefault();
				initRandomPureState(qureg);
				break;
		}
	}

	auto const apply_from_input = [&](auto const& input) -> bool {
		using InputT = std::decay_t<decltype(input)>;
		if constexpr (std::is_same_v<InputT, json_qsp_angles>) {
			if (input.angles.empty()) {
				spdlog::error("QSP phase list is empty");
				return false;
			}
			auto postselection =
					resolve_postselection_from_qsp_angles(config.postselection);
			spdlog::info(
					"Applying QSVT with {} phase angles (postselection = {})",
					input.angles.size(), gqsvt_postselection_label(postselection));
			return qsvt_tools::apply_qsvt(qureg, matrix, input.angles, 0.0,
			                              postselection);
		} else if constexpr (std::is_same_v<InputT, json_gqsp_angles>) {
			if (!input.theta.empty() && !input.phi.empty() &&
			    input.theta != input.phi) {
				spdlog::error("GQSP payload contains both theta and legacy phi with "
				              "different values");
				return false;
			}

			bool const using_legacy_phi = input.theta.empty();
			auto const& theta_x = using_legacy_phi ? input.phi : input.theta;
			auto const& psi_z = input.psi;
			if (theta_x.size() != psi_z.size()) {
				spdlog::error(
						"GQSP phase arrays theta/phi (size {}) and psi (size {}) must "
						"be equal length",
						theta_x.size(), psi_z.size());
				return false;
			}
			if (theta_x.empty()) {
				spdlog::error("GQSP phase arrays must not be empty");
				return false;
			}
			if (using_legacy_phi) {
				spdlog::warn("GQSP JSON field 'phi' is deprecated; use 'theta' to "
				             "match qsp_tools conventions");
			}

			auto postselection =
					resolve_postselection_from_gqsp_angles(config.postselection);
			auto angles = driver_common::make_gqsvt_angles(theta_x, psi_z);
			spdlog::info(
					"Applying GQSVT with {} (theta_x, psi_z) angle pairs (λ = {:.6f}, "
					"postselection = {})",
					angles.size(), input.lambda,
					gqsvt_postselection_label(postselection));
			return apply_gqsvt_with_diagnostics(qureg, matrix, angles, input.lambda,
			                                    postselection);
		} else if constexpr (std::is_same_v<InputT, json_poly>) {
			bool const is_default_inverse =
					utils::reader::json::defaults::is_inverse_2507_15537_kappa2_degree15(
							input);

			auto poly_variant_expected =
					driver_common::make_polynomial_variant(input, true);
			if (!poly_variant_expected) {
				spdlog::error("Polynomial input invalid: {}",
				              poly_variant_expected.error());
				return false;
			}
			driver_common::qsp_solvers::NLFTSolver<driver_common::ComplexScalar>
					solver{};
			auto poly_variant = poly_variant_expected.value();
			auto phases_expected = std::visit(
					[&solver](auto const& poly_val) {
						return solver.find_phases(poly_val);
					},
					poly_variant);

			if (!phases_expected) {
				auto const err = phases_expected.error();
				spdlog::error("QSP phase solver failed: {}",
				              driver_common::qsp_error_to_string(err));
				if (err == driver_common::qsp_solvers::QSPError::
						          InvalidPolynomialNonContractive) {
					if (auto diag =
							        driver_common::estimate_unit_circle_sup_norm(poly_variant);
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

				if (driver_common::should_use_precomputed_default_fallback(
						    is_default_inverse, config.allow_precomputed_fallback)) {
					auto const fallback_gqsp =
							utils::reader::json::defaults::inverse_2507_15537_kappa2_degree15_gqsp();
					auto const& theta_x = fallback_gqsp.theta;
					auto const& psi_z = fallback_gqsp.psi;
					if (theta_x.size() != psi_z.size() || theta_x.empty()) {
						spdlog::error(
								"Built-in fallback GQSP phases are inconsistent (theta={}, psi={})",
								theta_x.size(), psi_z.size());
						return false;
					}

					auto postselection =
							resolve_postselection_from_polynomial(config.postselection);
					auto angles = driver_common::make_gqsvt_angles(theta_x, psi_z);
					spdlog::warn(
							"Using precomputed GQSP phase fallback for default polynomial "
							"(kappa=2, degree=15) because phase solving failed; "
							"postselection = {}",
							gqsvt_postselection_label(postselection));
					return apply_gqsvt_with_diagnostics(qureg, matrix, angles,
					                                    fallback_gqsp.lambda,
					                                    postselection);
				}

				if (is_default_inverse && !config.allow_precomputed_fallback) {
					spdlog::info(
							"Re-run with --allow-precomputed-fallback to permit built-in "
							"precomputed phases when default polynomial solving fails.");
				}
				return false;
			}

			auto const& phases = phases_expected.value();
			if (phases.theta.size() != phases.psi.size()) {
				spdlog::error(
						"Computed GQSP phases have mismatched lengths (θ={}, ψ={})",
						phases.theta.size(), phases.psi.size());
				return false;
			}

			auto angles = driver_common::solver_phases_to_gqsvt_angles(phases);

			auto postselection =
					resolve_postselection_from_polynomial(config.postselection);

			spdlog::info(
					"Derived {} GQSP (theta_x, psi_z) angle pairs from polynomial; "
					"applying GQSVT (λ = {:.6f}, postselection = {})",
					angles.size(), phases.lambda,
					gqsvt_postselection_label(postselection));

			return apply_gqsvt_with_diagnostics(qureg, matrix, angles, phases.lambda,
			                                    postselection);
		} else {
			static_assert(always_false_v<InputT>, "Unhandled QSP input type");
		}
	};

	bool const applied = std::visit(apply_from_input, qsp_result.value());
	if (!applied) {
		spdlog::error("Failed to apply QSVT/GQSVT transformation");
		return EXIT_FAILURE;
	}

	spdlog::info("QSVT/GQSVT transformation applied successfully");

	if (state_output_requested) {
		auto const& output_path = *config.state_output;
		if (!config.quiet) {
			spdlog::info("Writing final state to {}", output_path.string());
		}
		if (auto parent = output_path.parent_path(); !parent.empty()) {
			std::error_code ec;
			std::filesystem::create_directories(parent, ec);
			if (ec) {
				spdlog::error("Failed to create directories for '{}': {}",
				              parent.string(), ec.message());
				return EXIT_FAILURE;
			}
		}
		auto amps = getQuregAmps(qureg, 0, qureg.numAmps);
		auto final_state = qcomp_vector_to_eigen(amps);
		auto write_result =
				utils::io::state_vector::write_state_vector(output_path, final_state);
		if (!write_result) {
			spdlog::error("Failed to write state vector '{}': {}",
			              output_path.string(),
			              utils::io::state_vector::to_string(write_result.error()));
			return EXIT_FAILURE;
		}
	}

	if (config.verbose) {
		spdlog::info("Final quantum state amplitudes:");
		reportQureg(qureg);
	}

	return EXIT_SUCCESS;
}

}  // namespace qsvt::driver
