#include "config/eigen.hpp"

#include "standard_qsvt.hpp"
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
#include <functional>
#include <limits>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <system_error>
#include <variant>
#include <vector>

#include <Eigen/Sparse>
#include <fmt/format.h>
#include <glaze/glaze.hpp>
#include <spdlog/spdlog.h>

namespace qsvt::driver {
namespace {

using MatrixVariant = detail::MatrixVariant;

using json_poly = utils::reader::json::Polynomial;
using json_qsp_angles = utils::reader::json::QSPPhaseAngles;
using json_gqsp_angles = utils::reader::json::GQSPPhaseAngles;
using json_input = utils::reader::json::QSPToolsInput;

namespace driver_common = qsvt::cli_driver;
using BlockEncodingFactory =
		std::function<std::optional<qsvt_tools::block_encoding::BlockEncoding<Eigen::MatrixXcd>>(
				Eigen::MatrixXcd const&)>;

template <typename T>
constexpr bool always_false_v = false;

struct MatrixGeometry {
	Eigen::Index original_rows = 0;
	Eigen::Index original_cols = 0;
	Eigen::Index padded_rows = 0;
	Eigen::Index padded_cols = 0;
	Eigen::Index block_dimension = 0;
};

struct GeneralizedPayload {
	std::vector<Eigen::Matrix2cd> control_gates;
	qsvt_tools::GQSVTPostselection postselection =
			qsvt_tools::GQSVTPostselection::None;
};

struct ClassicPayload {
	std::vector<double> phases;
	double lambda = 0.0;
};

struct OperatorInput {
	Eigen::MatrixXcd matrix;
	MatrixGeometry geometry;
	BlockEncodingFactory factory;
	double alpha = 0.0;
};

struct SolveMatrixInfo {
	Eigen::MatrixXcd problem_matrix;
	Eigen::MatrixXcd solve_matrix;
	MatrixGeometry problem_geometry;
	MatrixGeometry solve_geometry;
	double sigma_max = 0.0;
	double sigma_min = 0.0;
	double condition_number = 0.0;
	Eigen::Index rank = 0;
};

struct SolveScale {
	double reciprocal_scale = 1.0;
	bool is_default_inverse = false;
};

auto padded_dimension(Eigen::Index dim) -> Eigen::Index {
	return static_cast<Eigen::Index>(
			std::bit_ceil(static_cast<std::uint64_t>(std::max<Eigen::Index>(1, dim))));
}

auto describe_matrix_geometry(Eigen::MatrixXcd const& matrix) -> MatrixGeometry {
	MatrixGeometry geometry;
	geometry.original_rows = matrix.rows();
	geometry.original_cols = matrix.cols();
	geometry.padded_rows = padded_dimension(matrix.rows());
	geometry.padded_cols = padded_dimension(matrix.cols());
	geometry.block_dimension =
			padded_dimension(geometry.padded_rows + geometry.padded_cols);
	return geometry;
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
	return qsvt_tools::GQSVTPostselection::None;
}

auto resolve_generalized_postselection(WorkflowMode workflow,
                                       PostselectionMode requested,
                                       std::string_view input_kind)
		-> qsvt_tools::GQSVTPostselection {
	(void)workflow;
	(void)input_kind;
	if (requested == PostselectionMode::Auto) {
		return qsvt_tools::GQSVTPostselection::None;
	}
	return to_library_postselection(requested);
}

auto resolve_classic_postselection(PostselectionMode requested)
		-> qsvt_tools::GQSVTPostselection {
	if (requested == PostselectionMode::Auto) {
		return qsvt_tools::GQSVTPostselection::None;
	}
	return to_library_postselection(requested);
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

struct QuregGuard {
	explicit QuregGuard(int num_qubits) : qureg{createQureg(num_qubits)} {}
	~QuregGuard() { destroyQureg(qureg); }

	QuregGuard(QuregGuard const&) = delete;
	auto operator=(QuregGuard const&) -> QuregGuard& = delete;
	QuregGuard(QuregGuard&&) = delete;
	auto operator=(QuregGuard&&) -> QuregGuard& = delete;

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

auto load_vector(std::filesystem::path const& path,
                 std::string_view label,
                 bool require_normalized) -> std::expected<Eigen::VectorXcd, std::string> {
	auto state_result = utils::io::state_vector::read_state_vector(path);
	if (!state_result) {
		return std::unexpected(fmt::format(
				"Failed to load {} '{}': {}", label, path.string(),
				utils::io::state_vector::to_string(state_result.error())));
	}
	if (state_result->size() <= 0) {
		return std::unexpected(
				fmt::format("{} '{}' must not be empty", label, path.string()));
	}
	double const squared_norm = state_result->squaredNorm();
	if (!std::isfinite(squared_norm) || squared_norm <= 1e-30) {
		return std::unexpected(fmt::format(
				"{} '{}' must have non-zero finite norm", label, path.string()));
	}
	if (require_normalized && std::abs(squared_norm - 1.0) > 1e-9) {
		return std::unexpected(fmt::format(
				"{} '{}' must be normalised (squared norm {:.6f})",
				label, path.string(), squared_norm));
	}
	return *state_result;
}

auto make_preset_state(Eigen::Index dim, InitialStatePreset preset)
		-> Eigen::VectorXcd {
	Eigen::VectorXcd state = Eigen::VectorXcd::Zero(dim);
	switch (preset) {
		case InitialStatePreset::Zero:
			state(0) = std::complex<double>{1.0, 0.0};
			return state;
		case InitialStatePreset::Plus:
			state.setConstant(std::complex<double>{1.0 / std::sqrt(static_cast<double>(dim)),
			                                     0.0});
			return state;
		case InitialStatePreset::Random: {
			std::mt19937_64 rng(std::random_device{}());
			std::normal_distribution<double> dist(0.0, 1.0);
			for (Eigen::Index i = 0; i < dim; ++i) {
				state(i) = std::complex<double>{dist(rng), dist(rng)};
			}
			state.normalize();
			return state;
		}
	}
	state(0) = std::complex<double>{1.0, 0.0};
	return state;
}

auto embed_original_rhs_generalized(Eigen::VectorXcd const& rhs, int total_qubits)
		-> Eigen::VectorXcd {
	Eigen::VectorXcd full =
			Eigen::VectorXcd::Zero(static_cast<Eigen::Index>(1ULL << total_qubits));
	for (Eigen::Index i = 0; i < rhs.size(); ++i) {
		auto const idx =
				(static_cast<std::size_t>(i) << 2U) | static_cast<std::size_t>(0b10U);
		full(static_cast<Eigen::Index>(idx)) = rhs(i);
	}
	return full;
}

auto embed_original_rhs_classic(Eigen::VectorXcd const& rhs, int total_qubits)
		-> Eigen::VectorXcd {
	Eigen::VectorXcd full =
			Eigen::VectorXcd::Zero(static_cast<Eigen::Index>(1ULL << total_qubits));
	for (Eigen::Index i = 0; i < rhs.size(); ++i) {
		auto const idx = static_cast<std::size_t>(i) << 1U;
		full(static_cast<Eigen::Index>(idx)) = rhs(i);
	}
	return full;
}

auto extract_generalized_left_block(Eigen::VectorXcd const& state,
                                    Eigen::Index padded_dim)
		-> Eigen::VectorXcd {
	Eigen::VectorXcd out = Eigen::VectorXcd::Zero(padded_dim);
	for (Eigen::Index i = 0; i < padded_dim; ++i) {
		auto const base = static_cast<std::size_t>(i) << 2U;
		out(i) =
				state(static_cast<Eigen::Index>(base | static_cast<std::size_t>(0b00U)));
	}
	return out;
}

auto extract_classic_solution(Eigen::VectorXcd const& state,
                              Eigen::Index padded_dim,
                              std::size_t phase_count) -> Eigen::VectorXcd {
	(void)phase_count;
	Eigen::VectorXcd result = Eigen::VectorXcd::Zero(padded_dim);
	for (Eigen::Index i = 0; i < padded_dim; ++i) {
		auto const full_index = static_cast<std::size_t>(i) << 1U;
		result(i) = state(static_cast<Eigen::Index>(full_index));
	}
	return result;
}

auto crop_original_solution(Eigen::VectorXcd const& padded_solution,
                            Eigen::Index original_dim) -> Eigen::VectorXcd {
	return padded_solution.head(original_dim);
}

auto normalize_solution(Eigen::VectorXcd solution)
		-> std::expected<Eigen::VectorXcd, std::string> {
	double const norm = solution.norm();
	if (!std::isfinite(norm) || norm <= 1e-15) {
		return std::unexpected(std::string{"Extracted solution block has zero norm"});
	}
	solution /= norm;
	return solution;
}

auto write_state_vector(std::filesystem::path const& output_path,
                        Eigen::VectorXcd const& state) -> bool {
	if (auto parent = output_path.parent_path(); !parent.empty()) {
		std::error_code ec;
		std::filesystem::create_directories(parent, ec);
		if (ec) {
			spdlog::error("Failed to create directories for '{}': {}",
			              parent.string(), ec.message());
			return false;
		}
	}

	auto write_result =
			utils::io::state_vector::write_state_vector(output_path, state);
	if (!write_result) {
		spdlog::error("Failed to write state vector '{}': {}",
		              output_path.string(),
		              utils::io::state_vector::to_string(write_result.error()));
		return false;
	}
	return true;
}

auto make_runtime_block_encoding(
		utils::io::block_encoding::StoredBlockEncoding const& stored)
		-> qsvt_tools::block_encoding::BlockEncoding<Eigen::MatrixXcd> {
	return qsvt_tools::block_encoding::BlockEncoding<Eigen::MatrixXcd>{
			.U = stored.U,
			.PiL = stored.PiL,
			.PiR = stored.PiR,
			.alpha = stored.alpha,
	};
}

auto make_block_encoding_factory(
		utils::io::block_encoding::StoredBlockEncoding const& stored)
		-> BlockEncodingFactory {
	auto runtime_encoding = make_runtime_block_encoding(stored);
	return [runtime_encoding](Eigen::MatrixXcd const&)
			       -> std::optional<
					       qsvt_tools::block_encoding::BlockEncoding<Eigen::MatrixXcd>> {
		return runtime_encoding;
	};
}

auto analyze_solve_matrix(Eigen::MatrixXcd const& matrix)
		-> std::expected<SolveMatrixInfo, std::string> {
	if (matrix.rows() <= 0 || matrix.cols() <= 0) {
		return std::unexpected("Solve workflow requires a non-empty matrix");
	}
	if (matrix.rows() != matrix.cols()) {
		return std::unexpected(fmt::format(
				"Solve workflow currently supports full-rank square matrices only; got shape {}x{}",
				matrix.rows(), matrix.cols()));
	}

	Eigen::JacobiSVD<Eigen::MatrixXcd> svd(
			matrix, Eigen::ComputeThinU | Eigen::ComputeThinV);
	Eigen::VectorXd const singular_values = svd.singularValues();
	if (singular_values.size() == 0) {
		return std::unexpected(
				"Solve workflow could not compute matrix singular values");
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
				"Solve workflow requires a numerically non-singular full-rank matrix");
	}
	if (rank != full_rank || !std::isfinite(sigma_min) || sigma_min <= rank_tol) {
		return std::unexpected(fmt::format(
				"Solve workflow requires a full-rank matrix, but estimated rank is {} < {} (sigma_max = {:.6e}, sigma_min = {:.6e}, tol = {:.6e})",
				rank, full_rank, sigma_max, sigma_min, rank_tol));
	}

	double const condition_number = sigma_max / sigma_min;
	SolveMatrixInfo info{
			.problem_matrix = matrix,
			.solve_matrix = matrix.adjoint(),
			.problem_geometry = describe_matrix_geometry(matrix),
			.solve_geometry = describe_matrix_geometry(matrix.adjoint()),
			.sigma_max = sigma_max,
			.sigma_min = sigma_min,
			.condition_number = condition_number,
			.rank = rank,
	};

	spdlog::info(
			"Solve matrix diagnostics: shape {}x{}, rank {}, sigma_max {:.6e}, sigma_min {:.6e}, kappa {:.6e}",
			matrix.rows(), matrix.cols(), rank, sigma_max, sigma_min, condition_number);
	return info;
}

auto apply_gqsvt_with_diagnostics(
		Qureg& qureg,
		Eigen::MatrixXcd const& matrix,
		std::vector<Eigen::Matrix2cd> const& control_gates,
		qsvt_tools::GQSVTPostselection postselection,
		BlockEncodingFactory block_encoding_factory = {}) -> bool {
	auto const status = qsvt_tools::apply_gqsvt_checked(
			qureg, matrix, control_gates, postselection, true, 1e-12,
			std::move(block_encoding_factory));
	if (status == qsvt_tools::GQSVTApplyStatus::Success) {
		return true;
	}
	spdlog::error("GQSVT application failed: {}",
	              qsvt_tools::gqsvt_apply_status_label(status));
	return false;
}

auto apply_qsvt_with_diagnostics(
		Qureg& qureg,
		Eigen::MatrixXcd const& matrix,
		std::vector<double> const& phases,
		double lambda,
		qsvt_tools::GQSVTPostselection postselection,
		BlockEncodingFactory block_encoding_factory = {}) -> bool {
	auto const status = qsvt_tools::apply_qsvt_checked(
			qureg, matrix, phases, lambda, postselection,
			std::move(block_encoding_factory));
	if (status == qsvt_tools::QSVTApplyStatus::Success) {
		return true;
	}
	spdlog::error("QSVT application failed: {}",
	              qsvt_tools::qsvt_apply_status_label(status));
	return false;
}

auto generalized_payload_from_gqsp(
		json_gqsp_angles const& input,
		WorkflowMode workflow,
		PostselectionMode requested_postselection)
		-> std::expected<GeneralizedPayload, std::string> {
	bool const using_legacy_phi = input.theta.empty();
	auto const& theta_x = using_legacy_phi ? input.phi : input.theta;
	auto const& psi_z = input.psi;
	if (theta_x.size() != psi_z.size() || theta_x.empty()) {
		return std::unexpected(
				"GQSP phase arrays theta/phi and psi must be equal and non-empty");
	}
	if (using_legacy_phi) {
		spdlog::warn(
				"GQSP JSON field 'phi' is deprecated; use 'theta' instead");
	}
	return GeneralizedPayload{
			.control_gates =
					driver_common::make_gqsvt_control_gates(theta_x, psi_z, input.lambda),
			.postselection = resolve_generalized_postselection(workflow,
			                                                  requested_postselection,
			                                                  "gqsp"),
	};
}

auto generalized_payload_from_polynomial(
		json_poly const& input,
		WorkflowMode workflow,
		PostselectionMode requested_postselection,
		bool allow_precomputed_fallback)
		-> std::expected<GeneralizedPayload, std::string> {
	bool const is_default_inverse =
			utils::reader::json::defaults::is_inverse_2507_15537_kappa2_degree15(
					input);
	auto poly_variant = [&]() -> std::expected<driver_common::PolyVariant, std::string> {
		if (is_default_inverse) {
			return driver_common::PolyVariant{
					driver_common::make_default_inverse_chebyshev_polynomial()};
		}
		return driver_common::make_polynomial_variant(input, true);
	}();
	if (!poly_variant) {
		return std::unexpected(poly_variant.error());
	}

	driver_common::qsp_solvers::NLFTSolver<driver_common::ComplexScalar> solver{};
	std::expected<driver_common::qsp_solvers::GQSPControlSequence<double>,
	              driver_common::qsp_solvers::QSPError>
			controls_expected = std::unexpected(
					driver_common::qsp_solvers::QSPError::UnknownError);
	controls_expected = std::visit(
			[&solver](auto const& poly_val) {
				return solver.find_gqsp_control_gates(poly_val);
			},
			*poly_variant);
	if (!controls_expected) {
		auto const err = controls_expected.error();
		spdlog::error("QSP phase solver failed: {}",
		              driver_common::qsp_error_to_string(err));
		if (err == driver_common::qsp_solvers::QSPError::
				          InvalidPolynomialNonContractive) {
			auto analytic_target = driver_common::make_analytic_target_polynomial(*poly_variant);
			if (analytic_target) {
				driver_common::PolyVariant analytic_variant{*analytic_target};
				if (auto diag =
						        driver_common::estimate_unit_circle_sup_norm(analytic_variant);
				    diag) {
					spdlog::error(
							"Estimated unit-circle sup norm ||P||_inf = {:.12g} "
							"(eta = 1 - ||P||_inf = {:.12g})",
							diag->sup_norm, diag->eta);
				}
			} else if (auto diag =
					           driver_common::estimate_unit_circle_sup_norm(*poly_variant);
			           diag) {
				spdlog::error(
						"Estimated unit-circle sup norm ||P||_inf = {:.12g} "
						"(eta = 1 - ||P||_inf = {:.12g})",
						diag->sup_norm, diag->eta);
			}
			spdlog::error(
					"The generalized NLFT solver requires strict contractivity of the analytic GQSP polynomial on the unit circle (||P||_inf < 1). "
					"Rescale coefficients or provide explicit phases.");
		}

		if (driver_common::should_use_precomputed_default_fallback(
				    is_default_inverse, allow_precomputed_fallback)) {
			auto const fallback =
					utils::reader::json::defaults::inverse_2507_15537_kappa2_degree15_gqsp();
			auto fallback_payload = generalized_payload_from_gqsp(
					fallback, workflow, requested_postselection);
			if (!fallback_payload) {
				return std::unexpected(fallback_payload.error());
			}
			spdlog::warn(
					"Using precomputed generalized fallback phases for the default inverse polynomial");
			return fallback_payload;
		}

		if (is_default_inverse && !allow_precomputed_fallback) {
			spdlog::info(
					"Re-run with --allow-precomputed-fallback to permit built-in precomputed phases for the default inverse polynomial.");
		}
		return std::unexpected(std::string{"Generalized phase solving failed"});
	}

	auto const& controls = controls_expected.value();
	if (controls.gates.empty()) {
		return std::unexpected(
				"Computed generalized control sequence is empty");
	}

	return GeneralizedPayload{
			.control_gates = controls.gates,
			.postselection = resolve_generalized_postselection(workflow,
			                                                  requested_postselection,
			                                                  "polynomial"),
	};
}

auto resolve_generalized_payload(json_input const& input,
                                 WorkflowMode workflow,
                                 PostselectionMode requested_postselection,
                                 bool allow_precomputed_fallback)
		-> std::expected<GeneralizedPayload, std::string> {
	return std::visit(
			[&](auto const& payload) -> std::expected<GeneralizedPayload, std::string> {
				using T = std::decay_t<decltype(payload)>;
				if constexpr (std::is_same_v<T, json_qsp_angles>) {
					return std::unexpected(
							"Generalized QSVT does not accept classic QSP angle JSON; use --method classic or supply GQSP angles.");
				} else if constexpr (std::is_same_v<T, json_gqsp_angles>) {
					return generalized_payload_from_gqsp(
							payload, workflow, requested_postselection);
				} else if constexpr (std::is_same_v<T, json_poly>) {
					return generalized_payload_from_polynomial(
							payload, workflow, requested_postselection,
							allow_precomputed_fallback);
				} else {
					static_assert(always_false_v<T>, "Unhandled generalized payload type");
				}
			},
			input);
}

auto resolve_classic_payload(json_input const& input,
                             bool allow_precomputed_fallback)
		-> std::expected<ClassicPayload, std::string> {
	return std::visit(
			[&](auto const& payload) -> std::expected<ClassicPayload, std::string> {
				using T = std::decay_t<decltype(payload)>;
				if constexpr (std::is_same_v<T, json_qsp_angles>) {
					if (payload.angles.empty()) {
						return std::unexpected(std::string{"QSP phase list is empty"});
					}
					return ClassicPayload{
							.phases = payload.angles,
							.lambda = 0.0,
					};
				} else if constexpr (std::is_same_v<T, json_gqsp_angles>) {
					return std::unexpected(
							"Classic QSVT does not accept GQSP angle JSON; pass QSP angles or a compatible polynomial.");
				} else if constexpr (std::is_same_v<T, json_poly>) {
					bool const is_default_inverse =
							utils::reader::json::defaults::
									is_inverse_2507_15537_kappa2_degree15(payload);
					if (allow_precomputed_fallback && is_default_inverse) {
						spdlog::warn(
								"--allow-precomputed-fallback is ignored in classic mode because no native classic fallback phase set is bundled.");
					}
					auto poly_variant = [&]() -> std::expected<driver_common::PolyVariant,
					                                           std::string> {
						if (is_default_inverse) {
							return driver_common::PolyVariant{
									driver_common::make_default_inverse_chebyshev_polynomial()};
						}
						return driver_common::make_polynomial_variant(payload, true);
					}();
					if (!poly_variant) {
						return std::unexpected(poly_variant.error());
					}
					driver_common::qsp_solvers::NLFTSolver<driver_common::ComplexScalar>
							solver{};
					auto phases_expected = std::visit(
							[&solver](auto const& poly_val) {
								return solver.find_qsp_angles(poly_val);
							},
							*poly_variant);
					if (!phases_expected) {
						auto const err = phases_expected.error();
						spdlog::error("Classic QSP angle synthesis failed: {}",
						              driver_common::qsp_error_to_string(err));
						if (err == driver_common::qsp_solvers::QSPError::
								          InvalidPolynomialNonContractive) {
							if (auto diag =
									        driver_common::estimate_unit_circle_sup_norm(
													*poly_variant);
							    diag) {
								spdlog::error(
										"Estimated unit-circle sup norm ||B||_inf = {:.12g} "
										"(eta = 1 - ||B||_inf = {:.12g})",
										diag->sup_norm, diag->eta);
							}
						}
						return std::unexpected(std::string{"Classic angle synthesis failed"});
					}
					return ClassicPayload{
							.phases = std::move(phases_expected->angles),
							.lambda = 0.0,
					};
				} else {
					static_assert(always_false_v<T>, "Unhandled classic payload type");
				}
			},
			input);
}

auto validate_solve_polynomial(driver_common::PolyVariant const& poly)
		-> std::expected<void, std::string> {
	return std::visit(
			[](auto const& variant_poly) -> std::expected<void, std::string> {
				auto cheb_res = variant_poly.template convert_to<
						qsp_tools::polynomial::Basis::Chebyshev>();
				if (!cheb_res) {
					return std::unexpected(
							"Solve workflow could not convert the polynomial payload to Chebyshev basis");
				}

				auto const cheb = cheb_res.value().trimmed();
				double const coeff_tol = 1e-9;
				std::optional<int> parity;
				for (int degree = 0; degree < cheb.size(); ++degree) {
					auto const coeff = cheb.coeffs_dense()(degree);
					if (std::abs(std::imag(coeff)) > coeff_tol) {
						return std::unexpected(
								"Solve workflow only supports real odd reciprocal-style polynomial payloads");
					}
					if (std::abs(coeff) <= coeff_tol) {
						continue;
					}

					int const degree_parity = degree & 1;
					if (!parity) {
						parity = degree_parity;
						continue;
					}
					if (*parity != degree_parity) {
						return std::unexpected(
								"Solve workflow only supports definite-odd polynomial payloads; use 'embedded' for even or parity-mixed transforms");
					}
				}

				if (!parity || *parity != 1) {
					return std::unexpected(
							"Solve workflow only supports definite-odd polynomial payloads; use 'embedded' for even or parity-mixed transforms");
				}
				return {};
			},
			poly);
}

auto validate_solve_payload(json_input const& input)
		-> std::expected<void, std::string> {
	return std::visit(
			[](auto const& payload) -> std::expected<void, std::string> {
				using T = std::decay_t<decltype(payload)>;
				if constexpr (std::is_same_v<T, json_poly>) {
					auto poly_variant = [&]() -> std::expected<driver_common::PolyVariant,
					                                           std::string> {
						if (utils::reader::json::defaults::
								    is_inverse_2507_15537_kappa2_degree15(payload)) {
							return driver_common::PolyVariant{
									driver_common::make_default_inverse_chebyshev_polynomial()};
						}
						return driver_common::make_polynomial_variant(payload, true);
					}();
					if (!poly_variant) {
						return std::unexpected(poly_variant.error());
					}
					return validate_solve_polynomial(*poly_variant);
				}
				return {};
			},
			input);
}

auto resolve_solve_scale(json_input const& input, CliConfig const& config)
		-> std::expected<SolveScale, std::string> {
	SolveScale scale{};
	std::visit(
			[&](auto const& payload) {
				using T = std::decay_t<decltype(payload)>;
				if constexpr (std::is_same_v<T, json_poly>) {
					scale.is_default_inverse =
							utils::reader::json::defaults::
									is_inverse_2507_15537_kappa2_degree15(payload);
				}
			},
			input);

	if (scale.is_default_inverse) {
		if (config.has_transform_scale) {
			spdlog::warn(
					"Ignoring --transform-scale for the built-in default inverse payload; using the bundled safety scale");
		}
		scale.reciprocal_scale =
				utils::reader::json::defaults::inverse_2507_15537_safety_scale;
	} else {
		scale.reciprocal_scale = config.transform_scale;
	}

	if (!std::isfinite(scale.reciprocal_scale) ||
	    std::abs(scale.reciprocal_scale) <= 1e-15) {
		return std::unexpected(
				"Solve workflow requires a non-zero finite transform scale");
	}
	return scale;
}

auto validate_default_inverse_contract(SolveMatrixInfo const& info)
		-> std::expected<void, std::string> {
	double const sigma_ratio = info.sigma_min / info.sigma_max;
	double const required_min =
			1.0 / utils::reader::json::defaults::inverse_2507_15537_kappa;
	if (sigma_ratio + 1e-12 < required_min) {
		return std::unexpected(fmt::format(
				"The built-in default inverse polynomial is only valid when the normalized singular values lie in [{:.6f}, 1]. "
				"Observed sigma_min / alpha = {:.6f} (alpha = {:.6e}, sigma_min = {:.6e}, kappa ~= {:.6e}).",
				required_min, sigma_ratio, info.sigma_max, info.sigma_min,
				info.condition_number));
	}
	return {};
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
	return driver_common::postselection_label(
			static_cast<driver_common::PostselectionMode>(mode));
}

auto parse_method(std::string_view name) -> std::optional<QSVTMethod> {
	if (name == "generalized") {
		return QSVTMethod::Generalized;
	}
	if (name == "classic") {
		return QSVTMethod::Classic;
	}
	return std::nullopt;
}

auto method_label(QSVTMethod method) -> std::string_view {
	switch (method) {
		case QSVTMethod::Generalized:
			return "generalized";
		case QSVTMethod::Classic:
			return "classic";
	}
	return "unknown";
}

namespace detail {

auto convert_to_dense(MatrixVariant const& variant) -> Eigen::MatrixXcd {
	return driver_common::matrix_to_dense(variant);
}

auto compute_required_qubits(Eigen::Index block_dimension, QSVTMethod method)
		-> std::expected<int, std::string> {
	auto const block_dimension_u64 =
			static_cast<std::uint64_t>(block_dimension);

	if (!std::has_single_bit(block_dimension_u64)) {
		auto const message = fmt::format(
				"Block-encoding dimension {} is not a power of two; cannot construct a {} QSVT circuit.",
				block_dimension, method_label(method));
		return std::unexpected(message);
	}

	int const query_qubits = std::countr_zero(block_dimension_u64);
	if (method == QSVTMethod::Generalized) {
		return query_qubits + 2;
	}
	return query_qubits + 1;
}

auto compute_required_qubits(Eigen::MatrixXcd const& matrix, QSVTMethod method)
		-> std::expected<int, std::string> {
	auto const geometry = describe_matrix_geometry(matrix);
	if (auto qubits = compute_required_qubits(geometry.block_dimension, method);
	    !qubits) {
		return std::unexpected(fmt::format(
				"Block-encoding dimension {} (rows {}, cols {}) is not a power of two after padding; cannot construct a {} QSVT circuit.",
				geometry.block_dimension, geometry.padded_rows, geometry.padded_cols,
				method_label(method)));
	} else {
		return qubits;
	}
}

}  // namespace detail

auto run_simulation(CliConfig const& config) -> int {
	bool const rhs_selected = config.rhs_state_file.has_value();
	bool const state_file_selected = config.state_file.has_value();
	bool const data_state_selected = config.data_state_file.has_value();
	bool const preset_selected = config.preset_state.has_value();
	bool const matrix_selected = config.matrix_path.has_value();
	bool const embedded_operator_selected =
			config.embedded_operator_file.has_value();
	driver_common::QuestEnvGuard env_guard{};
	auto const quest_env = getQuESTEnv();
	bool const is_root = quest_env.rank == 0;
	bool const is_distributed = quest_env.numNodes > 1;

	// Multiple MPI ranks execute the same CLI code path, so keep user-facing
	// logs on rank 0 until rank-safe gather/write support is implemented.
	if (is_distributed && !is_root) {
		spdlog::set_level(spdlog::level::off);
	}

	if (config.workflow == WorkflowMode::Solve) {
		int const selected_sources = static_cast<int>(rhs_selected) +
		                             static_cast<int>(preset_selected);
		if (selected_sources != 1) {
			spdlog::error(
					"Solve workflow requires exactly one of rhs-state-file or init-state");
			return EXIT_FAILURE;
		}
		if (!matrix_selected || embedded_operator_selected) {
			spdlog::error(
					"Solve workflow requires --matrix and does not accept --embedded-operator-file");
			return EXIT_FAILURE;
		}
		if (config.solution_output && config.solution_output->empty()) {
			spdlog::error("Solution output path must not be empty");
			return EXIT_FAILURE;
		}
	} else {
		int const selected_sources = static_cast<int>(state_file_selected) +
		                             static_cast<int>(data_state_selected) +
		                             static_cast<int>(preset_selected);
		if (selected_sources != 1) {
			spdlog::error(
					"Embedded workflow requires exactly one of state-file, data-state-file or init-state");
			return EXIT_FAILURE;
		}
		if (static_cast<int>(matrix_selected) +
		            static_cast<int>(embedded_operator_selected) !=
		    1) {
			spdlog::error(
					"Embedded workflow requires exactly one of matrix or embedded-operator-file");
			return EXIT_FAILURE;
		}
		if (config.solution_output) {
			spdlog::error(
					"solution-output is only available in the solve workflow");
			return EXIT_FAILURE;
		}
	}

	auto const reject_distributed_feature = [&](bool condition,
	                                            std::string_view message) -> bool {
		if (!is_distributed || !condition) {
			return false;
		}
		if (is_root) {
			spdlog::error("{}", message);
		}
		return true;
	};

	if (reject_distributed_feature(
			    config.workflow == WorkflowMode::Solve,
			    "Distributed MPI runs do not yet support the solve workflow because reconstructing the physical solution still requires full-state extraction.")) {
		return EXIT_FAILURE;
	}
	if (reject_distributed_feature(
			    config.state_output.has_value() || config.solution_output.has_value(),
			    "Distributed MPI runs do not yet support --state-output or --solution-output because rank-safe full-state gather/write support is not implemented.")) {
		return EXIT_FAILURE;
	}
	if (reject_distributed_feature(
			    config.verbose,
			    "Distributed MPI runs do not yet support verbose full-state reporting.")) {
		return EXIT_FAILURE;
	}

	if (!config.quiet && is_root) {
		qsvt_tools::version();
	}

	std::optional<SolveMatrixInfo> solve_info;
	OperatorInput operator_input{};
	if (config.workflow == WorkflowMode::Solve) {
		if (!config.quiet) {
			spdlog::info("Loading original problem matrix from {}",
			             config.matrix_path->string());
		}
		auto const matrix_result = utils::reader::read_h5_matrix(*config.matrix_path);
		if (!matrix_result) {
			spdlog::error("Matrix load failed");
			return EXIT_FAILURE;
		}

		Eigen::MatrixXcd const problem_matrix =
				detail::convert_to_dense(matrix_result.value());
		auto info_expected = analyze_solve_matrix(problem_matrix);
		if (!info_expected) {
			spdlog::error("{}", info_expected.error());
			return EXIT_FAILURE;
		}
		solve_info = std::move(info_expected.value());
		operator_input = OperatorInput{
				.matrix = solve_info->solve_matrix,
				.geometry = solve_info->solve_geometry,
				.factory = {},
				.alpha = solve_info->sigma_max,
		};
		spdlog::info(
				"Solve workflow uses A^† for reciprocal SVT: input dimension {}, output dimension {}, method {}",
				solve_info->problem_geometry.original_rows,
				solve_info->problem_geometry.original_cols, method_label(config.method));
	} else if (matrix_selected) {
		if (!config.quiet) {
			spdlog::info("Loading matrix from {}", config.matrix_path->string());
		}
		auto const matrix_result = utils::reader::read_h5_matrix(*config.matrix_path);
		if (!matrix_result) {
			spdlog::error("Matrix load failed");
			return EXIT_FAILURE;
		}
		Eigen::MatrixXcd const matrix = detail::convert_to_dense(matrix_result.value());
		operator_input = OperatorInput{
				.matrix = matrix,
				.geometry = describe_matrix_geometry(matrix),
				.factory = {},
				.alpha = 0.0,
		};
		spdlog::info("Loaded matrix of size {} x {}", matrix.rows(), matrix.cols());
	} else {
		if (!config.quiet) {
			spdlog::info("Loading serialized block encoding from {}",
			             config.embedded_operator_file->string());
		}
		auto stored_result =
				utils::io::block_encoding::read_block_encoding(
						*config.embedded_operator_file);
		if (!stored_result) {
			spdlog::error("Failed to load embedded operator '{}': {}",
			              config.embedded_operator_file->string(),
			              utils::io::block_encoding::to_string(stored_result.error()));
			return EXIT_FAILURE;
		}
		auto const& stored = stored_result.value();
		operator_input = OperatorInput{
				.matrix = Eigen::MatrixXcd::Zero(
						static_cast<Eigen::Index>(stored.original_rows),
						static_cast<Eigen::Index>(stored.original_cols)),
				.geometry =
						MatrixGeometry{
								.original_rows =
										static_cast<Eigen::Index>(stored.original_rows),
								.original_cols =
										static_cast<Eigen::Index>(stored.original_cols),
								.padded_rows =
										static_cast<Eigen::Index>(stored.padded_rows),
								.padded_cols =
										static_cast<Eigen::Index>(stored.padded_cols),
								.block_dimension =
										static_cast<Eigen::Index>(stored.U.rows()),
						},
				.factory = make_block_encoding_factory(stored),
				.alpha = stored.alpha,
		};
		spdlog::info(
				"Loaded serialized block encoding: original {}x{}, padded {}x{}, block dimension {}",
				stored.original_rows, stored.original_cols, stored.padded_rows,
				stored.padded_cols, stored.padded_rows + stored.padded_cols);
	}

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

	std::optional<SolveScale> solve_scale;
	if (config.workflow == WorkflowMode::Solve) {
		auto payload_valid = validate_solve_payload(qsp_result.value());
		if (!payload_valid) {
			spdlog::error("{}", payload_valid.error());
			return EXIT_FAILURE;
		}
		auto scale_expected = resolve_solve_scale(qsp_result.value(), config);
		if (!scale_expected) {
			spdlog::error("{}", scale_expected.error());
			return EXIT_FAILURE;
		}
		solve_scale = scale_expected.value();
		if (solve_scale->is_default_inverse) {
			auto contract_valid = validate_default_inverse_contract(*solve_info);
			if (!contract_valid) {
				spdlog::error("{}", contract_valid.error());
				return EXIT_FAILURE;
			}
		}
	}

	auto const qubits_expected =
			detail::compute_required_qubits(operator_input.geometry.block_dimension,
			                               config.method);
	if (!qubits_expected) {
		spdlog::error("{}", qubits_expected.error());
		return EXIT_FAILURE;
	}

	QuregGuard qureg_guard{qubits_expected.value()};
	auto& qureg = qureg_guard.qureg;
	std::optional<double> rhs_norm;

	if (config.workflow == WorkflowMode::Solve) {
		Eigen::VectorXcd rhs_original;
		if (rhs_selected) {
			auto rhs_expected = load_vector(
					*config.rhs_state_file, "right-hand-side vector", false);
			if (!rhs_expected) {
				spdlog::error("{}", rhs_expected.error());
				return EXIT_FAILURE;
			}
			if (rhs_expected->size() >
			    solve_info->problem_geometry.original_rows) {
				spdlog::error(
						"Right-hand-side vector '{}' has {} amplitudes but the linear system requires dimension {}",
						config.rhs_state_file->string(), rhs_expected->size(),
						solve_info->problem_geometry.original_rows);
				return EXIT_FAILURE;
			}
			rhs_original = Eigen::VectorXcd::Zero(
					solve_info->problem_geometry.original_rows);
			rhs_original.head(rhs_expected->size()) = *rhs_expected;
		} else {
			rhs_original = make_preset_state(
					solve_info->problem_geometry.original_rows, *config.preset_state);
		}
		rhs_norm = rhs_original.norm();
		if (!std::isfinite(*rhs_norm) || *rhs_norm <= 1e-15) {
			spdlog::error("Solve workflow requires a non-zero right-hand-side vector");
			return EXIT_FAILURE;
		}

		Eigen::VectorXcd rhs_padded =
				Eigen::VectorXcd::Zero(solve_info->solve_geometry.padded_cols);
		rhs_padded.head(rhs_original.size()) = rhs_original / *rhs_norm;

		Eigen::VectorXcd const full_state =
				(config.method == QSVTMethod::Generalized)
						? embed_original_rhs_generalized(rhs_padded, qureg.numQubits)
						: embed_original_rhs_classic(rhs_padded, qureg.numQubits);
		auto amps = eigen_to_qcomp_vector(full_state);
		initArbitraryPureState(qureg, amps.data());
	} else if (state_file_selected) {
		auto state_expected = load_vector(*config.state_file, "state vector", true);
		if (!state_expected) {
			spdlog::error("{}", state_expected.error());
			return EXIT_FAILURE;
		}
		if (state_expected->size() != static_cast<Eigen::Index>(qureg.numAmps)) {
			spdlog::error(
					"State vector '{}' has {} amplitudes but register requires {} for {} qubits",
					config.state_file->string(), state_expected->size(), qureg.numAmps,
					qureg.numQubits);
			return EXIT_FAILURE;
		}
		auto amps = eigen_to_qcomp_vector(*state_expected);
		initArbitraryPureState(qureg, amps.data());
	} else if (data_state_selected) {
		auto data_expected =
				load_vector(*config.data_state_file, "data state vector", true);
		if (!data_expected) {
			spdlog::error("{}", data_expected.error());
			return EXIT_FAILURE;
		}
		if (data_expected->size() > operator_input.geometry.original_cols) {
			spdlog::error(
					"Data state '{}' has {} amplitudes but the original problem dimension is {}",
					config.data_state_file->string(), data_expected->size(),
					operator_input.geometry.original_cols);
			return EXIT_FAILURE;
		}
		Eigen::VectorXcd padded =
				Eigen::VectorXcd::Zero(operator_input.geometry.padded_cols);
		padded.head(data_expected->size()) = *data_expected;
		Eigen::VectorXcd const full_state =
				(config.method == QSVTMethod::Generalized)
						? embed_original_rhs_generalized(padded, qureg.numQubits)
						: embed_original_rhs_classic(padded, qureg.numQubits);
		auto amps = eigen_to_qcomp_vector(full_state);
		initArbitraryPureState(qureg, amps.data());
	} else {
		switch (*config.preset_state) {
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

	bool applied = false;
	std::optional<std::size_t> classic_phase_count;
	if (config.method == QSVTMethod::Generalized) {
		auto payload_expected = resolve_generalized_payload(
				qsp_result.value(), config.workflow, config.postselection,
				config.allow_precomputed_fallback);
		if (!payload_expected) {
			spdlog::error("{}", payload_expected.error());
			return EXIT_FAILURE;
		}
		auto const& payload = payload_expected.value();
		spdlog::info(
				"Applying {} QSVT with {} generalized control gates (postselection = {})",
				method_label(config.method), payload.control_gates.size(),
				gqsvt_postselection_label(payload.postselection));
		applied = apply_gqsvt_with_diagnostics(
				qureg, operator_input.matrix, payload.control_gates,
				payload.postselection, operator_input.factory);
	} else {
		auto payload_expected =
				resolve_classic_payload(qsp_result.value(),
				                        config.allow_precomputed_fallback);
		if (!payload_expected) {
			spdlog::error("{}", payload_expected.error());
			return EXIT_FAILURE;
		}
		auto const& payload = payload_expected.value();
		auto const postselection =
				resolve_classic_postselection(config.postselection);
		spdlog::info("Applying classic QSVT with {} phase angles (λ = {:.6f})",
		             payload.phases.size(), payload.lambda);
		classic_phase_count = payload.phases.size();
		applied = apply_qsvt_with_diagnostics(
				qureg, operator_input.matrix, payload.phases, payload.lambda,
				postselection, operator_input.factory);
	}

	if (!applied) {
		spdlog::error("Failed to apply {} QSVT transformation",
		              method_label(config.method));
		return EXIT_FAILURE;
	}

	spdlog::info("{} QSVT transformation applied successfully",
	             method_label(config.method));

	bool const need_embedded_state_output =
			config.workflow == WorkflowMode::Embedded &&
			config.state_output.has_value();
	bool const need_solve_outputs =
			config.workflow == WorkflowMode::Solve &&
			(config.state_output.has_value() || config.solution_output.has_value());
	if (need_embedded_state_output || need_solve_outputs) {
		auto const amps = getQuregAmps(qureg, 0, qureg.numAmps);
		auto const full_state = qcomp_vector_to_eigen(amps);

		if (config.workflow == WorkflowMode::Embedded) {
			if (config.state_output &&
			    !write_state_vector(*config.state_output, full_state)) {
				return EXIT_FAILURE;
			}
		} else {
			Eigen::VectorXcd const extracted_padded =
					(config.method == QSVTMethod::Generalized)
							? extract_generalized_left_block(
									  full_state, solve_info->solve_geometry.padded_rows)
							: extract_classic_solution(
									  full_state, solve_info->solve_geometry.padded_rows,
									  classic_phase_count.value_or(0U));
			double const physical_scale =
					solve_info->sigma_max * solve_scale->reciprocal_scale;
			Eigen::VectorXcd const solution_padded =
					extracted_padded * (*rhs_norm / physical_scale);
			Eigen::VectorXcd const solution =
					crop_original_solution(solution_padded,
					                      solve_info->problem_geometry.original_cols);

			if (config.solution_output &&
			    !write_state_vector(*config.solution_output, solution)) {
				return EXIT_FAILURE;
			}
			if (config.state_output) {
				auto normalized = normalize_solution(solution);
				if (!normalized) {
					spdlog::error("{}", normalized.error());
					return EXIT_FAILURE;
				}
				if (!write_state_vector(*config.state_output, *normalized)) {
					return EXIT_FAILURE;
				}
			}
		}
	}

	if (config.verbose) {
		spdlog::info("Final quantum state amplitudes:");
		reportQureg(qureg);
	}

	return EXIT_SUCCESS;
}

}  // namespace qsvt::driver
