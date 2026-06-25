#include "config/eigen.hpp"

#include "standard_qsvt.hpp"
#include "cli_driver.hpp"
#include "io_manager.hpp"
#include "pennylane_inverse_catalog.hpp"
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
#include <iterator>
#include <limits>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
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
using inverse_catalog = utils::reader::inverse::PennylaneInverseCatalog;
using inverse_selection = inverse_catalog::Selection;
using inverse_family = inverse_catalog::Family;

namespace driver_common = qsvt::cli_driver;
using BlockEncodingFactory =
		std::function<std::optional<qsvt_tools::block_encoding::BlockEncoding<Eigen::MatrixXcd>>(
				Eigen::MatrixXcd const&)>;
using RuntimeBlockEncoding =
		qsvt_tools::block_encoding::BlockEncoding<Eigen::MatrixXcd>;
using ProjectedUnitaryEncoding =
		qsvt_tools::encoding::ProjectedUnitaryEncodingCircuit;

template <typename T>
constexpr bool always_false_v = false;

struct MatrixGeometry {
	Eigen::Index original_rows = 0;
	Eigen::Index original_cols = 0;
	Eigen::Index padded_rows = 0;
	Eigen::Index padded_cols = 0;
	Eigen::Index block_dimension = 0;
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
	bool uses_catalog_inverse = false;
};

struct PolynomialRouteInfo {
	driver_common::PolyVariant original_variant;
	std::optional<driver_common::PolyMonomial> monomial;
	qsvt_tools::GQSVTParity parity = qsvt_tools::GQSVTParity::None;
	bool multiplication_compatible = false;
};

struct GeneralizedBuildSpec {
	qsvt_tools::circuit::Circuit circuit;
	qsvt_tools::GQSVTStrategy strategy =
			qsvt_tools::GQSVTStrategy::Hermitianized;
	qsvt_tools::GQSVTPostselection postselection =
			qsvt_tools::GQSVTPostselection::None;
	qsvt_tools::GQSVTParity parity = qsvt_tools::GQSVTParity::None;
	std::size_t control_gate_count = 0;
	int total_qubits = 0;
};

auto build_generalized_circuit_spec(
		Eigen::MatrixXcd const& matrix,
		BlockEncodingFactory block_encoding_factory,
		qsvt_tools::GQSVTControls const& controls,
		qsvt_tools::GQSVTPostselection postselection,
		qsvt_tools::GQSVTStrategy strategy)
		-> std::expected<GeneralizedBuildSpec, std::string>;

auto resolve_embedded_postselection_for_polynomial(
		PostselectionMode requested,
		qsvt_tools::GQSVTParity parity)
		-> std::expected<qsvt_tools::GQSVTPostselection, std::string>;

auto resolve_solve_postselection_for_generalized(
		qsvt_tools::GQSVTParity parity)
		-> std::expected<qsvt_tools::GQSVTPostselection, std::string>;

auto resolve_generalized_strategy(
		qsvt_tools::GQSVTStrategy requested_strategy,
		bool projected_hermitian,
		bool multiplication_compatible,
		qsvt_tools::GQSVTPostselection resolved_postselection)
		-> std::expected<qsvt_tools::GQSVTStrategy, std::string>;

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

auto postselection_to_parity(qsvt_tools::GQSVTPostselection postselection)
		-> qsvt_tools::GQSVTParity {
	switch (postselection) {
		case qsvt_tools::GQSVTPostselection::Odd:
			return qsvt_tools::GQSVTParity::Odd;
		case qsvt_tools::GQSVTPostselection::Even:
			return qsvt_tools::GQSVTParity::Even;
		case qsvt_tools::GQSVTPostselection::None:
			return qsvt_tools::GQSVTParity::None;
	}
	return qsvt_tools::GQSVTParity::None;
}

auto parity_to_postselection(qsvt_tools::GQSVTParity parity)
		-> qsvt_tools::GQSVTPostselection {
	switch (parity) {
		case qsvt_tools::GQSVTParity::Odd:
			return qsvt_tools::GQSVTPostselection::Odd;
		case qsvt_tools::GQSVTParity::Even:
			return qsvt_tools::GQSVTPostselection::Even;
		case qsvt_tools::GQSVTParity::None:
			return qsvt_tools::GQSVTPostselection::None;
	}
	return qsvt_tools::GQSVTPostselection::None;
}

auto make_multiplication_controls(
		std::vector<Eigen::Matrix2cd> gates,
		qsvt_tools::GQSVTPostselection postselection)
		-> std::expected<qsvt_tools::GQSVTControls, std::string> {
	switch (postselection) {
		case qsvt_tools::GQSVTPostselection::Odd:
			return qsvt_tools::GQSVTControls::multiplication_odd(std::move(gates));
		case qsvt_tools::GQSVTPostselection::Even:
			return qsvt_tools::GQSVTControls::multiplication_even(std::move(gates));
		case qsvt_tools::GQSVTPostselection::None:
			return std::unexpected(
					"Multiplication controls require odd or even postselection");
	}
	return std::unexpected("Unsupported multiplication postselection");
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

auto gqsvt_parity_label(qsvt_tools::GQSVTParity parity) -> std::string_view {
	using enum qsvt_tools::GQSVTParity;
	switch (parity) {
		case None:
			return "none";
		case Odd:
			return "odd";
		case Even:
			return "even";
	}
	return "unknown";
}

auto gqsvt_strategy_label(qsvt_tools::GQSVTStrategy strategy)
		-> std::string_view {
	using enum qsvt_tools::GQSVTStrategy;
	switch (strategy) {
		case Auto:
			return "auto";
		case DirectHermitian:
			return "direct-hermitian";
		case Hermitianized:
			return "hermitianized";
		case Multiplication:
			return "multiplication";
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

auto capture_block_encoding_factory(RuntimeBlockEncoding const& encoding)
		-> BlockEncodingFactory {
	return [encoding](Eigen::MatrixXcd const&)
			       -> std::optional<RuntimeBlockEncoding> { return encoding; };
}

auto load_runtime_block_encoding(OperatorInput const& input)
		-> std::expected<RuntimeBlockEncoding, std::string> {
	auto encoding_opt = input.factory ? input.factory(input.matrix)
	                                  : qsvt_tools::block_encoding::create_block_encoding(
			                                            input.matrix);
	if (!encoding_opt) {
		return std::unexpected(
				"Failed to construct the canonical block encoding for generalized QSVT");
	}
	return *encoding_opt;
}

auto load_projected_unitary_encoding(Eigen::MatrixXcd const& matrix,
                                     BlockEncodingFactory const& factory)
		-> std::expected<ProjectedUnitaryEncoding, std::string> {
	auto encoding_opt = factory ? factory(matrix)
	                            : qsvt_tools::block_encoding::create_block_encoding(
			                                      matrix);
	if (!encoding_opt) {
		return std::unexpected(
				"Failed to construct the canonical block encoding for circuit QSVT");
	}
	auto projected =
			qsvt_tools::encoding::from_block_encoding(*encoding_opt, 1e-12);
	if (!projected) {
		return std::unexpected(
				"Failed to lift the block encoding into a projected-unitary circuit encoding");
	}
	return *projected;
}

auto is_projected_hermitian(RuntimeBlockEncoding const& encoding,
                            double tolerance = 1e-12) -> bool {
	if (encoding.PiL.cols() != encoding.PiR.cols()) {
		return false;
	}
	auto const u_diff =
			(encoding.U - encoding.U.adjoint()).lpNorm<Eigen::Infinity>();
	auto const pi_diff =
			(encoding.PiL - encoding.PiR).lpNorm<Eigen::Infinity>();
	return u_diff <= tolerance && pi_diff <= tolerance;
}

auto monomial_route_polynomial_from_variant(
		driver_common::PolyVariant const& variant)
		-> std::expected<driver_common::PolyMonomial, std::string> {
	return std::visit(
			[](auto const& poly)
					-> std::expected<driver_common::PolyMonomial, std::string> {
				using PolyT = std::remove_cvref_t<decltype(poly)>;
				if constexpr (PolyT::basis_v ==
				              driver_common::qsp_poly::Basis::Laurent) {
					auto const trimmed = poly.trimmed(1e-12);
					auto const support = trimmed.support(1e-12);
					if (support.empty()) {
						return driver_common::PolyMonomial{
								Eigen::VectorXcd::Zero(0), 0, poly.params()};
					}
					if (support.front() < 0) {
						return std::unexpected(
								"Failed to convert the polynomial payload to monomial basis");
					}

					Eigen::VectorXcd coeffs =
							Eigen::VectorXcd::Zero(support.back() + 1);
					for (int const exponent : support) {
						coeffs(exponent) = trimmed.at(exponent);
					}
					return driver_common::PolyMonomial{
							std::move(coeffs), 0, trimmed.params()};
				}

				auto monomial =
						poly.template convert_to<driver_common::qsp_poly::Basis::Monomial>();
				if (!monomial) {
					return std::unexpected(
							"Failed to convert the polynomial payload to monomial basis");
				}
				return monomial->trimmed(1e-12);
			},
			variant);
}

auto constant_target_from_variant(driver_common::PolyVariant const& variant)
		-> std::optional<driver_common::ComplexScalar> {
	return std::visit(
			[](auto const& poly) -> std::optional<driver_common::ComplexScalar> {
				using PolyT = std::remove_cvref_t<decltype(poly)>;
				if constexpr (PolyT::basis_v ==
				              driver_common::qsp_poly::Basis::Laurent) {
					auto const support = poly.support(1e-12);
					if (support.empty()) {
						return driver_common::ComplexScalar{0.0, 0.0};
					}
					if (std::ranges::all_of(
							    support, [](int exponent) { return exponent == 0; })) {
						return poly.at(0);
					}
					return std::nullopt;
				} else {
					auto monomial =
							poly.template convert_to<
									driver_common::qsp_poly::Basis::Monomial>();
					if (!monomial) {
						return std::nullopt;
					}
					auto const trimmed = monomial->trimmed(1e-12);
					auto const support = trimmed.support(1e-12);
					if (support.empty()) {
						return driver_common::ComplexScalar{0.0, 0.0};
					}
					if (std::ranges::all_of(
							    support, [](int exponent) { return exponent == 0; })) {
						return trimmed.at(0);
					}
					return std::nullopt;
				}
			},
			variant);
}

auto classify_monomial_parity(driver_common::PolyMonomial const& polynomial,
                              double tol = 1e-9) -> qsvt_tools::GQSVTParity {
	auto const support = polynomial.support(tol);
	if (support.empty() ||
	    polynomial.min_order(tol).transform([](int min_order) {
								    return min_order < 0;
							    }).value_or(true)) {
		return qsvt_tools::GQSVTParity::None;
	}

	int const parity = support.front() & 1;
	if (!std::ranges::all_of(
			    support, [parity](int exponent) { return (exponent & 1) == parity; })) {
		return qsvt_tools::GQSVTParity::None;
	}
	return parity == 0 ? qsvt_tools::GQSVTParity::Even
	                   : qsvt_tools::GQSVTParity::Odd;
}

auto classify_polynomial_route(json_poly const& input)
		-> std::expected<PolynomialRouteInfo, std::string> {
	auto poly_variant =
			driver_common::make_polynomial_variant(input, true);
	if (!poly_variant) {
		return std::unexpected(poly_variant.error());
	}

	auto monomial = monomial_route_polynomial_from_variant(*poly_variant);
	bool nonnegative_support = false;
	qsvt_tools::GQSVTParity parity = qsvt_tools::GQSVTParity::None;
	if (monomial) {
		nonnegative_support =
				monomial->min_order(1e-9)
						.transform([](int min_order) { return min_order >= 0; })
						.value_or(false);
		parity = classify_monomial_parity(*monomial);
	}
	return PolynomialRouteInfo{
			.original_variant = *poly_variant,
			.monomial = monomial ? std::optional<driver_common::PolyMonomial>{
					*monomial}
			                  : std::nullopt,
			.parity = parity,
			.multiplication_compatible =
					nonnegative_support && parity != qsvt_tools::GQSVTParity::None,
	};
}

auto compress_polynomial_by_parity(driver_common::PolyMonomial const& polynomial,
                                   qsvt_tools::GQSVTParity parity)
		-> std::expected<driver_common::PolyMonomial, std::string> {
	if (parity == qsvt_tools::GQSVTParity::None) {
		return std::unexpected(
				"Multiplication routing requires a definite odd or even polynomial");
	}

	auto const support = polynomial.support(1e-9);
	if (support.empty() ||
	    polynomial.min_order(1e-9).value_or(-1) < 0) {
		return std::unexpected(
				"Multiplication routing requires a polynomial with non-negative monomial support");
	}

	auto const matches_parity = [parity](int exponent) {
		bool const is_even = (exponent & 1) == 0;
		return (parity == qsvt_tools::GQSVTParity::Even && is_even) ||
		       (parity == qsvt_tools::GQSVTParity::Odd && !is_even);
	};
	std::vector<int> matching_support;
	std::ranges::copy_if(support, std::back_inserter(matching_support),
	                     matches_parity);
	if (matching_support.empty()) {
		return std::unexpected(
				"Reduced multiplication polynomial is empty for the requested parity");
	}

	Eigen::VectorXcd coeffs =
			Eigen::VectorXcd::Zero((std::ranges::max(matching_support) / 2) + 1);
	for (int const exponent : matching_support) {
		coeffs(exponent / 2) = polynomial.at(exponent);
	}
	return driver_common::PolyMonomial{
			std::move(coeffs), 0, polynomial.params()};
}

auto synthesize_constant_generalized_controls(
		driver_common::PolyVariant const& poly_variant)
		-> std::expected<std::optional<std::vector<Eigen::Matrix2cd>>, std::string> {
	auto constant_target = constant_target_from_variant(poly_variant);
	if (!constant_target) {
		return std::optional<std::vector<Eigen::Matrix2cd>>{};
	}

	std::complex<double> const constant = *constant_target;
	double const magnitude_sq = std::norm(constant);
	if (!std::isfinite(magnitude_sq) || magnitude_sq > 1.0 + 1e-12) {
		return std::unexpected(fmt::format(
				"Constant generalized polynomial must satisfy |c| <= 1, got |c| = {:.12g}",
				std::abs(constant)));
	}

	double const off_diagonal =
			std::sqrt(std::max(0.0, 1.0 - magnitude_sq));
	Eigen::Matrix2cd gate;
	gate << constant, off_diagonal, off_diagonal, -std::conj(constant);
	return std::optional<std::vector<Eigen::Matrix2cd>>{
			std::vector<Eigen::Matrix2cd>{gate}};
}

auto solve_generalized_controls_from_variant(
		driver_common::PolyVariant const& poly_variant)
		-> std::expected<std::vector<Eigen::Matrix2cd>, std::string> {
	auto constant_controls = synthesize_constant_generalized_controls(poly_variant);
	if (!constant_controls) {
		return std::unexpected(constant_controls.error());
	}
	if (constant_controls->has_value()) {
		return **constant_controls;
	}

	auto solver_variant = driver_common::make_gqsp_solver_polynomial(poly_variant);
	driver_common::qsp_solvers::NLFTSolver<driver_common::ComplexScalar> solver{};
	auto controls_expected = std::visit(
			[&solver](auto const& poly_val) {
				return solver.find_gqsp_control_gates(poly_val);
			},
			solver_variant);
	if (!controls_expected) {
		auto const err = controls_expected.error();
		spdlog::error("QSP phase solver failed: {}",
		              driver_common::qsp_error_to_string(err));
		if (err == driver_common::qsp_solvers::QSPError::
				          InvalidPolynomialNonContractive) {
			auto analytic_target =
					driver_common::make_analytic_target_polynomial(solver_variant);
			if (analytic_target) {
				driver_common::PolyVariant analytic_variant{*analytic_target};
				if (auto diag =
						        driver_common::estimate_unit_circle_sup_norm(
								        analytic_variant);
				    diag) {
					spdlog::error(
							"Estimated unit-circle sup norm ||P||_inf = {:.12g} "
							"(eta = 1 - ||P||_inf = {:.12g})",
							diag->sup_norm, diag->eta);
				}
			} else if (auto diag =
					           driver_common::estimate_unit_circle_sup_norm(
							       solver_variant);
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
		return std::unexpected(std::string{"Generalized phase solving failed"});
	}

	auto const& controls = controls_expected.value();
	if (controls.gates.empty()) {
		return std::unexpected("Computed generalized control sequence is empty");
	}
	return controls.gates;
}

auto solve_generalized_controls_from_polynomial(
		PolynomialRouteInfo const& route)
		-> std::expected<std::vector<Eigen::Matrix2cd>, std::string> {
	return solve_generalized_controls_from_variant(route.original_variant);
}

auto solve_generalized_controls_from_inverse_selection(
		inverse_selection const& selection)
		-> std::expected<std::vector<Eigen::Matrix2cd>, std::string> {
	return driver_common::detail::with_inverse_catalog_retry<
			std::vector<Eigen::Matrix2cd>>(
			selection,
			{
					.relaxed_after = "NLFT synthesis failure",
					.retry_prefix = "NLFT synthesis failed",
					.exhausted_prefix = "Generalized phase solving failed",
			},
			[](inverse_family const& family) {
				return solve_generalized_controls_from_variant(
						driver_common::PolyVariant{
								driver_common::make_inverse_chebyshev_polynomial(family)});
			});
}

auto solve_classic_payload_from_variant(driver_common::PolyVariant const& poly_variant)
		-> std::expected<ClassicPayload, std::string> {
	driver_common::qsp_solvers::NLFTSolver<driver_common::ComplexScalar> solver{};
	auto phases_expected = std::visit(
			[&solver](auto const& poly_val) {
				return solver.find_qsp_angles(poly_val);
			},
			poly_variant);
	if (!phases_expected) {
		auto const err = phases_expected.error();
		spdlog::error("Classic QSP angle synthesis failed: {}",
		              driver_common::qsp_error_to_string(err));
		if (err == driver_common::qsp_solvers::QSPError::
				          InvalidPolynomialNonContractive) {
			if (auto diag =
					        driver_common::estimate_unit_circle_sup_norm(
									poly_variant);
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
}

auto resolve_classic_payload_from_inverse_selection(
		inverse_selection const& selection)
		-> std::expected<ClassicPayload, std::string> {
	return driver_common::detail::with_inverse_catalog_retry<ClassicPayload>(
			selection,
			{
					.relaxed_after = "classic NLFT synthesis failure",
					.retry_prefix = "Classic NLFT synthesis failed",
					.exhausted_prefix = "Classic phase solving failed",
			},
			[](inverse_family const& family) {
				return solve_classic_payload_from_variant(driver_common::PolyVariant{
						driver_common::make_inverse_chebyshev_polynomial(family)});
			});
}

auto build_generalized_spec_from_inverse_selection(
		inverse_selection const& selection,
		OperatorInput const& operator_input,
		qsvt_tools::GQSVTStrategy requested_strategy)
		-> std::expected<GeneralizedBuildSpec, std::string> {
	auto runtime_encoding = load_runtime_block_encoding(operator_input);
	if (!runtime_encoding) {
		return std::unexpected(runtime_encoding.error());
	}

	auto polynomial_route = classify_polynomial_route(
			driver_common::make_inverse_polynomial_payload(
					selection.families.front().get()));
	if (!polynomial_route) {
		return std::unexpected(polynomial_route.error());
	}

	auto const postselection =
			resolve_solve_postselection_for_generalized(polynomial_route->parity);
	if (!postselection) {
		return std::unexpected(postselection.error());
	}

	auto strategy = resolve_generalized_strategy(
			requested_strategy, is_projected_hermitian(*runtime_encoding),
			polynomial_route->multiplication_compatible, *postselection);
	if (!strategy) {
		return std::unexpected(strategy.error());
	}

	auto const build_original_route =
			[&](qsvt_tools::GQSVTStrategy original_strategy)
					-> std::expected<GeneralizedBuildSpec, std::string> {
				auto controls =
						solve_generalized_controls_from_inverse_selection(selection);
				if (!controls) {
					return std::unexpected(controls.error());
				}
				return build_generalized_circuit_spec(
						operator_input.matrix,
						capture_block_encoding_factory(*runtime_encoding),
						qsvt_tools::GQSVTControls::direct(std::move(*controls)),
						*postselection, original_strategy);
			};

	if (*strategy == qsvt_tools::GQSVTStrategy::Multiplication) {
		if (!polynomial_route->monomial.has_value()) {
			if (requested_strategy != qsvt_tools::GQSVTStrategy::Auto) {
				return std::unexpected(
						"Multiplication routing requires a polynomial payload convertible to non-negative monomial support");
			}
			spdlog::warn(
					"Falling back to hermitianized generalized routing because multiplication preprocessing requires a monomial conversion");
			return build_original_route(qsvt_tools::GQSVTStrategy::Hermitianized);
		}

		auto reduced_poly = compress_polynomial_by_parity(
				*polynomial_route->monomial,
				postselection_to_parity(*postselection));
		if (reduced_poly) {
			auto reduced_controls =
					driver_common::detail::with_inverse_catalog_retry<
							std::vector<Eigen::Matrix2cd>>(
							selection,
							{
									.initial_error =
											"reduced multiplication polynomial could not be synthesized",
									.relaxed_after =
											"multiplication-route NLFT synthesis failure",
									.retry_prefix =
											"Multiplication-route NLFT synthesis failed",
									.exhausted_prefix = "",
							},
							[postselection](inverse_family const& family)
									-> std::expected<std::vector<Eigen::Matrix2cd>, std::string> {
								auto family_route = classify_polynomial_route(
										driver_common::make_inverse_polynomial_payload(family));
								if (!family_route || !family_route->monomial.has_value()) {
									return std::unexpected(
											family_route ? "inverse family lost monomial form" :
											               family_route.error());
								}

								auto family_reduced = compress_polynomial_by_parity(
										*family_route->monomial,
										postselection_to_parity(*postselection));
								if (!family_reduced) {
									return std::unexpected(family_reduced.error());
								}

								return solve_generalized_controls_from_variant(
										driver_common::PolyVariant{*family_reduced});
							});
			if (reduced_controls) {
				auto typed_controls = make_multiplication_controls(
						std::move(*reduced_controls), *postselection);
				if (!typed_controls) {
					return std::unexpected(typed_controls.error());
				}
				return build_generalized_circuit_spec(
						operator_input.matrix,
						capture_block_encoding_factory(*runtime_encoding),
						*typed_controls, *postselection,
						qsvt_tools::GQSVTStrategy::Multiplication);
			}

			if (requested_strategy != qsvt_tools::GQSVTStrategy::Auto) {
				return std::unexpected(reduced_controls.error());
			}
			spdlog::warn(
					"Falling back to hermitianized generalized routing after multiplication synthesis failed: {}",
					reduced_controls.error());
		} else if (requested_strategy != qsvt_tools::GQSVTStrategy::Auto) {
			return std::unexpected(reduced_poly.error());
		} else {
			spdlog::warn(
					"Falling back to hermitianized generalized routing because multiplication preprocessing is incompatible: {}",
					reduced_poly.error());
		}

		return build_original_route(qsvt_tools::GQSVTStrategy::Hermitianized);
	}

	return build_original_route(*strategy);
}

auto build_generalized_circuit_spec(
		Eigen::MatrixXcd const& matrix,
		BlockEncodingFactory block_encoding_factory,
		qsvt_tools::GQSVTControls const& controls,
		qsvt_tools::GQSVTPostselection postselection,
		qsvt_tools::GQSVTStrategy strategy)
		-> std::expected<GeneralizedBuildSpec, std::string> {
	auto encoding = load_projected_unitary_encoding(matrix, block_encoding_factory);
	if (!encoding) {
		return std::unexpected(encoding.error());
	}
	auto circuit = qsvt_tools::create_gqsvt_circuit(
			*encoding, controls, postselection, strategy);
	if (!circuit) {
		return std::unexpected("Failed to build generalized QSVT circuit");
	}
	auto const& layout_opt = circuit->generalized_layout();
	if (!layout_opt.has_value()) {
		return std::unexpected(
				"Generalized QSVT circuit was built without layout metadata");
	}
	auto const layout = *layout_opt;
	return GeneralizedBuildSpec{
			.circuit = std::move(*circuit),
			.strategy = layout.strategy,
			.postselection = postselection,
			.parity = layout.parity,
			.control_gate_count = controls.gates.size(),
			.total_qubits = layout.total_qubits(),
	};
}

auto resolve_embedded_postselection_for_polynomial(
		PostselectionMode requested,
		qsvt_tools::GQSVTParity parity)
		-> std::expected<qsvt_tools::GQSVTPostselection, std::string> {
	if (requested == PostselectionMode::Auto) {
		return parity_to_postselection(parity);
	}
	auto const resolved = to_library_postselection(requested);
	auto const requested_parity = postselection_to_parity(resolved);
	if (parity != qsvt_tools::GQSVTParity::None &&
	    requested_parity != qsvt_tools::GQSVTParity::None &&
	    requested_parity != parity) {
		return std::unexpected(fmt::format(
				"Requested {} postselection, but the polynomial payload has {} parity",
				gqsvt_postselection_label(resolved), gqsvt_parity_label(parity)));
	}
	return resolved;
}

auto resolve_solve_postselection_for_generalized(
		qsvt_tools::GQSVTParity parity)
		-> std::expected<qsvt_tools::GQSVTPostselection, std::string> {
	if (parity == qsvt_tools::GQSVTParity::Even) {
		return std::unexpected(
				"Solve workflow requires an odd generalized transform; even postselection is not supported");
	}
	return qsvt_tools::GQSVTPostselection::Odd;
}

auto resolve_generalized_strategy(
		qsvt_tools::GQSVTStrategy requested_strategy,
		bool projected_hermitian,
		bool multiplication_compatible,
		qsvt_tools::GQSVTPostselection resolved_postselection)
		-> std::expected<qsvt_tools::GQSVTStrategy, std::string> {
	using enum qsvt_tools::GQSVTStrategy;
	switch (requested_strategy) {
		case Auto:
			if (projected_hermitian) {
				return DirectHermitian;
			}
			if (multiplication_compatible &&
			    resolved_postselection != qsvt_tools::GQSVTPostselection::None) {
				return Multiplication;
			}
			return Hermitianized;
		case DirectHermitian:
			if (!projected_hermitian) {
				return std::unexpected(
						"Direct Hermitian generalized QSVT requires a projected-Hermitian block encoding");
			}
			return DirectHermitian;
		case Hermitianized:
			return Hermitianized;
		case Multiplication:
			if (!multiplication_compatible) {
				return std::unexpected(
						"Multiplication generalized QSVT requires a polynomial payload with definite odd or even parity in non-negative monomial support");
			}
			if (resolved_postselection == qsvt_tools::GQSVTPostselection::None) {
				return std::unexpected(
						"Multiplication generalized QSVT requires odd or even postselection");
			}
			return Multiplication;
	}
	return std::unexpected("Unsupported generalized QSVT strategy");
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
			std::count_if(
					singular_values.begin(), singular_values.end(),
					[rank_tol](double sigma) { return sigma > rank_tol; });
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
		qsvt_tools::circuit::Circuit const& circuit,
		qsvt_tools::GQSVTPostselection postselection,
		bool renormalize_postselection) -> bool {
	auto const status = qsvt_tools::apply_gqsvt_checked(
			qureg, circuit, postselection, renormalize_postselection);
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
	auto encoding = load_projected_unitary_encoding(matrix, block_encoding_factory);
	if (!encoding) {
		spdlog::error("QSVT circuit encoding failed: {}", encoding.error());
		return false;
	}
	auto const status = qsvt_tools::apply_qsvt_checked(
			qureg, *encoding, phases, lambda, postselection);
	if (status == qsvt_tools::QSVTApplyStatus::Success) {
		return true;
	}
	spdlog::error("QSVT application failed: {}",
	              qsvt_tools::qsvt_apply_status_label(status));
	return false;
}

auto build_generalized_spec_from_gqsp(
		json_gqsp_angles const& input,
		OperatorInput const& operator_input,
		WorkflowMode workflow,
		PostselectionMode requested_postselection,
		qsvt_tools::GQSVTStrategy requested_strategy)
		-> std::expected<GeneralizedBuildSpec, std::string> {
	auto runtime_encoding = load_runtime_block_encoding(operator_input);
	if (!runtime_encoding) {
		return std::unexpected(runtime_encoding.error());
	}

	if (input.phi.size() != input.psi.size() || input.phi.empty()) {
		return std::unexpected(
				"GQSP phase arrays phi and psi must be equal and non-empty");
	}

	auto const postselection =
			workflow == WorkflowMode::Solve
					? resolve_solve_postselection_for_generalized(
							  qsvt_tools::GQSVTParity::Odd)
					: std::expected<qsvt_tools::GQSVTPostselection, std::string>{
							  requested_postselection == PostselectionMode::Auto
									  ? qsvt_tools::GQSVTPostselection::None
									  : to_library_postselection(requested_postselection)};
	if (!postselection) {
		return std::unexpected(postselection.error());
	}

	auto strategy = resolve_generalized_strategy(
			requested_strategy, is_projected_hermitian(*runtime_encoding), false,
			*postselection);
	if (!strategy) {
		return std::unexpected(strategy.error());
	}

	auto const controls =
			driver_common::qsp_solvers::make_gqsp_control_sequence<double>(
					input.psi, input.phi);
	if (!controls) {
		return std::unexpected(
				"Failed to construct generalized control sequence from phi/psi payload");
	}
	return build_generalized_circuit_spec(operator_input.matrix,
	                                      capture_block_encoding_factory(
			                                      *runtime_encoding),
	                                      qsvt_tools::GQSVTControls::direct(
			                                      std::move(controls->gates)),
	                                      *postselection,
	                                      *strategy);
}

auto build_generalized_spec_from_polynomial(
		json_poly const& input,
		OperatorInput const& operator_input,
		WorkflowMode workflow,
		PostselectionMode requested_postselection,
		qsvt_tools::GQSVTStrategy requested_strategy)
		-> std::expected<GeneralizedBuildSpec, std::string> {
	auto runtime_encoding = load_runtime_block_encoding(operator_input);
	if (!runtime_encoding) {
		return std::unexpected(runtime_encoding.error());
	}

	auto polynomial_route = classify_polynomial_route(input);
	if (!polynomial_route) {
		return std::unexpected(polynomial_route.error());
	}

	auto const postselection =
			workflow == WorkflowMode::Solve
					? resolve_solve_postselection_for_generalized(
							  polynomial_route->parity)
					: resolve_embedded_postselection_for_polynomial(
							  requested_postselection, polynomial_route->parity);
	if (!postselection) {
		return std::unexpected(postselection.error());
	}

	auto strategy = resolve_generalized_strategy(
			requested_strategy, is_projected_hermitian(*runtime_encoding),
			polynomial_route->multiplication_compatible, *postselection);
	if (!strategy) {
		return std::unexpected(strategy.error());
	}

	auto const build_original_route =
			[&](qsvt_tools::GQSVTStrategy original_strategy)
					-> std::expected<GeneralizedBuildSpec, std::string> {
				auto controls = solve_generalized_controls_from_polynomial(
						*polynomial_route);
				if (!controls) {
					return std::unexpected(controls.error());
				}
				return build_generalized_circuit_spec(
						operator_input.matrix,
						capture_block_encoding_factory(*runtime_encoding),
						qsvt_tools::GQSVTControls::direct(std::move(*controls)),
						*postselection, original_strategy);
			};

	if (*strategy == qsvt_tools::GQSVTStrategy::Multiplication) {
		if (!polynomial_route->monomial.has_value()) {
			if (requested_strategy != qsvt_tools::GQSVTStrategy::Auto) {
				return std::unexpected(
						"Multiplication routing requires a polynomial payload convertible to non-negative monomial support");
			}
			spdlog::warn(
					"Falling back to hermitianized generalized routing because multiplication preprocessing requires a monomial conversion");
			return build_original_route(qsvt_tools::GQSVTStrategy::Hermitianized);
		}

		auto reduced_poly = compress_polynomial_by_parity(
				*polynomial_route->monomial,
				postselection_to_parity(*postselection));
		if (reduced_poly) {
			auto reduced_controls = solve_generalized_controls_from_variant(
					driver_common::PolyVariant{*reduced_poly});
			if (reduced_controls) {
				auto typed_controls = make_multiplication_controls(
						std::move(*reduced_controls), *postselection);
				if (!typed_controls) {
					return std::unexpected(typed_controls.error());
				}
				return build_generalized_circuit_spec(
						operator_input.matrix,
						capture_block_encoding_factory(*runtime_encoding),
						*typed_controls, *postselection,
						qsvt_tools::GQSVTStrategy::Multiplication);
			}
			if (requested_strategy != qsvt_tools::GQSVTStrategy::Auto) {
				return std::unexpected(reduced_controls.error());
			}
			spdlog::warn(
					"Falling back to hermitianized generalized routing after multiplication synthesis failed: {}",
					reduced_controls.error());
		} else if (requested_strategy != qsvt_tools::GQSVTStrategy::Auto) {
			return std::unexpected(reduced_poly.error());
		} else {
			spdlog::warn(
					"Falling back to hermitianized generalized routing because multiplication preprocessing is incompatible: {}",
					reduced_poly.error());
		}

		return build_original_route(qsvt_tools::GQSVTStrategy::Hermitianized);
	}

	return build_original_route(*strategy);
}

auto resolve_generalized_build_spec(
		json_input const& input,
		OperatorInput const& operator_input,
		WorkflowMode workflow,
		PostselectionMode requested_postselection,
		qsvt_tools::GQSVTStrategy requested_strategy)
		-> std::expected<GeneralizedBuildSpec, std::string> {
	return std::visit(
			[&](auto const& payload)
					-> std::expected<GeneralizedBuildSpec, std::string> {
				using T = std::decay_t<decltype(payload)>;
				if constexpr (std::is_same_v<T, json_qsp_angles>) {
					return std::unexpected(
							"Generalized QSVT does not accept classic QSP angle JSON; use --method classic or supply GQSP angles.");
				} else if constexpr (std::is_same_v<T, json_gqsp_angles>) {
					return build_generalized_spec_from_gqsp(
							payload, operator_input, workflow, requested_postselection,
							requested_strategy);
				} else if constexpr (std::is_same_v<T, json_poly>) {
					return build_generalized_spec_from_polynomial(
							payload, operator_input, workflow, requested_postselection,
							requested_strategy);
				} else {
					static_assert(always_false_v<T>, "Unhandled generalized payload type");
				}
			},
			input);
}

auto resolve_classic_payload(json_input const& input)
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
					auto poly_variant =
							driver_common::make_polynomial_variant(payload, true);
					if (!poly_variant) {
						return std::unexpected(poly_variant.error());
					}
					return solve_classic_payload_from_variant(*poly_variant);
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

				auto const cheb = cheb_res->trimmed();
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
					auto poly_variant =
							driver_common::make_polynomial_variant(payload, true);
					if (!poly_variant) {
						return std::unexpected(poly_variant.error());
					}
					return validate_solve_polynomial(*poly_variant);
				}
				return {};
			},
			input);
}

auto resolve_inverse_selection(SolveMatrixInfo const& info, CliConfig const& config)
		-> std::expected<inverse_selection, std::string> {
	return driver_common::select_inverse_catalog_for_condition_number(
			info.condition_number, config.inverse_max_error);
}

auto resolve_solve_scale(CliConfig const& config, inverse_family const* family)
		-> std::expected<SolveScale, std::string> {
	SolveScale scale{};
	if (family != nullptr) {
		if (config.has_transform_scale) {
			spdlog::warn(
					"Ignoring --transform-scale because omitted --qsp uses the selected Pennylane inverse family reciprocal scale");
		}
		scale.reciprocal_scale = family->reciprocal_scale;
		scale.uses_catalog_inverse = true;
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

auto parse_generalized_strategy(std::string_view name)
		-> std::optional<qsvt_tools::GQSVTStrategy> {
	using enum qsvt_tools::GQSVTStrategy;
	if (name == "auto") {
		return Auto;
	}
	if (name == "direct-hermitian") {
		return DirectHermitian;
	}
	if (name == "hermitianized") {
		return Hermitianized;
	}
	if (name == "multiplication") {
		return Multiplication;
	}
	return std::nullopt;
}

auto generalized_strategy_label(qsvt_tools::GQSVTStrategy strategy)
		-> std::string_view {
	return gqsvt_strategy_label(strategy);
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
	bool const rhs_selected = static_cast<bool>(config.rhs_state_file);
	bool const state_file_selected = static_cast<bool>(config.state_file);
	bool const data_state_selected = static_cast<bool>(config.data_state_file);
	bool const preset_selected = static_cast<bool>(config.preset_state);
	bool const matrix_selected = static_cast<bool>(config.matrix_path);
	bool const embedded_operator_selected =
			static_cast<bool>(config.embedded_operator_file);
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
			    static_cast<bool>(config.state_output) ||
					    static_cast<bool>(config.solution_output),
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
				detail::convert_to_dense(*matrix_result);
		auto info_expected = analyze_solve_matrix(problem_matrix);
		if (!info_expected) {
			spdlog::error("{}", info_expected.error());
			return EXIT_FAILURE;
		}
		solve_info = std::move(*info_expected);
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
		Eigen::MatrixXcd const matrix = detail::convert_to_dense(*matrix_result);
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
		auto const& stored = *stored_result;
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
										stored.U.rows(),
						},
				.factory = make_block_encoding_factory(stored),
				.alpha = stored.alpha,
		};
		spdlog::info(
				"Loaded serialized block encoding: original {}x{}, padded {}x{}, block dimension {}",
				stored.original_rows, stored.original_cols, stored.padded_rows,
				stored.padded_cols, stored.padded_rows + stored.padded_cols);
	}

	std::optional<json_input> qsp_payload;
	std::optional<inverse_selection> inverse_plan;
	if (config.qsp_input_path) {
		if (!config.quiet) {
			spdlog::info("Loading QSP input from {}", config.qsp_input_path->string());
		}
		auto parsed_qsp =
				utils::reader::json::read_json_input(*config.qsp_input_path);
		if (!parsed_qsp) {
			spdlog::error("Failed to parse QSP JSON: {}", parsed_qsp.error());
			return EXIT_FAILURE;
		}
		qsp_payload = std::move(*parsed_qsp);
		if (config.workflow == WorkflowMode::Solve &&
		    config.has_inverse_max_error) {
			spdlog::warn(
					"Ignoring --inverse-max-error because an explicit --qsp payload was provided");
		}
	} else if (config.workflow == WorkflowMode::Solve) {
		auto selection = resolve_inverse_selection(*solve_info, config);
		if (!selection) {
			spdlog::error("{}", selection.error());
			return EXIT_FAILURE;
		}
		driver_common::log_inverse_selection(*selection);
		inverse_plan = std::move(*selection);
	} else {
		spdlog::error(
				"Embedded workflow requires an explicit QSP payload");
		return EXIT_FAILURE;
	}

	std::optional<SolveScale> solve_scale;
	if (config.workflow == WorkflowMode::Solve) {
		if (qsp_payload) {
			auto payload_valid = validate_solve_payload(*qsp_payload);
			if (!payload_valid) {
				spdlog::error("{}", payload_valid.error());
				return EXIT_FAILURE;
			}
		}
		auto const* selected_family =
				inverse_plan ? &inverse_plan->families.front().get() : nullptr;
		auto scale_expected = resolve_solve_scale(config, selected_family);
		if (!scale_expected) {
			spdlog::error("{}", scale_expected.error());
			return EXIT_FAILURE;
		}
		solve_scale = *scale_expected;
	}

	std::optional<GeneralizedBuildSpec> generalized_spec;
	std::optional<ClassicPayload> classic_payload;
	std::optional<std::size_t> classic_phase_count;
	if (config.method == QSVTMethod::Generalized) {
		auto spec_expected =
				qsp_payload
						? resolve_generalized_build_spec(
								  *qsp_payload, operator_input, config.workflow,
								  config.postselection,
								  config.generalized_strategy)
						: build_generalized_spec_from_inverse_selection(
								  *inverse_plan, operator_input,
								  config.generalized_strategy);
		if (!spec_expected) {
			spdlog::error("{}", spec_expected.error());
			return EXIT_FAILURE;
		}
		generalized_spec = std::move(spec_expected.value());
		spdlog::info(
				"Applying {} QSVT with {} generalized control gates (route = {}, postselection = {}, parity = {})",
				method_label(config.method), generalized_spec->control_gate_count,
				gqsvt_strategy_label(generalized_spec->strategy),
				gqsvt_postselection_label(generalized_spec->postselection),
				gqsvt_parity_label(generalized_spec->parity));
	} else {
		auto payload_expected =
				qsp_payload ? resolve_classic_payload(*qsp_payload)
				            : resolve_classic_payload_from_inverse_selection(
								      *inverse_plan);
		if (!payload_expected) {
			spdlog::error("{}", payload_expected.error());
			return EXIT_FAILURE;
		}
		classic_payload = std::move(*payload_expected);
		classic_phase_count = classic_payload->phases.size();
	}

	int total_qubits = 0;
	if (generalized_spec) {
		total_qubits = generalized_spec->total_qubits;
	} else {
		auto const qubits_expected =
				detail::compute_required_qubits(operator_input.geometry.block_dimension,
				                               config.method);
		if (!qubits_expected) {
			spdlog::error("{}", qubits_expected.error());
			return EXIT_FAILURE;
		}
		total_qubits = qubits_expected.value();
	}

	QuregGuard qureg_guard{total_qubits};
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

		Eigen::VectorXcd full_state;
		if (generalized_spec) {
			auto const& layout = generalized_spec->circuit.generalized_layout().value();
			auto embedded = qsvt_tools::circuit::embed_logical_state(
					layout.input, rhs_padded, qureg.numQubits);
			if (!embedded) {
				spdlog::error(
						"Failed to embed the solve right-hand-side into the generalized circuit layout");
				return EXIT_FAILURE;
			}
			full_state = std::move(*embedded);
		} else {
			full_state = embed_original_rhs_classic(rhs_padded, qureg.numQubits);
		}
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
		Eigen::VectorXcd full_state;
		if (generalized_spec) {
			auto const& layout = generalized_spec->circuit.generalized_layout().value();
			auto embedded = qsvt_tools::circuit::embed_logical_state(
					layout.input, padded, qureg.numQubits);
			if (!embedded) {
				spdlog::error(
						"Failed to embed the data-state payload into the generalized circuit layout");
				return EXIT_FAILURE;
			}
			full_state = std::move(*embedded);
		} else {
			full_state = embed_original_rhs_classic(padded, qureg.numQubits);
		}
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
	if (generalized_spec) {
		applied = apply_gqsvt_with_diagnostics(
				qureg, generalized_spec->circuit, generalized_spec->postselection,
				config.workflow == WorkflowMode::Embedded);
	} else {
		auto const& payload = *classic_payload;
		auto const postselection =
				resolve_classic_postselection(config.postselection);
		spdlog::info("Applying classic QSVT with {} phase angles (λ = {:.6f})",
		             payload.phases.size(), payload.lambda);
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
			static_cast<bool>(config.state_output);
	bool const need_solve_outputs =
			config.workflow == WorkflowMode::Solve &&
			(static_cast<bool>(config.state_output) ||
			 static_cast<bool>(config.solution_output));
	if (need_embedded_state_output || need_solve_outputs) {
		auto const amps = getQuregAmps(qureg, 0, qureg.numAmps);
		auto const full_state = qcomp_vector_to_eigen(amps);

		if (config.workflow == WorkflowMode::Embedded) {
			if (config.state_output &&
			    !write_state_vector(*config.state_output, full_state)) {
				return EXIT_FAILURE;
			}
		} else {
			Eigen::VectorXcd extracted_padded;
			if (generalized_spec) {
				auto const& layout_opt =
						generalized_spec->circuit.generalized_layout();
				if (!layout_opt || !layout_opt->output.has_value()) {
					spdlog::error(
							"Generalized solve extraction requires an output layout");
					return EXIT_FAILURE;
				}
				auto extracted = qsvt_tools::circuit::extract_logical_state(
						full_state, *layout_opt->output);
				if (!extracted) {
					spdlog::error(
							"Failed to extract the generalized solve output from the circuit layout");
					return EXIT_FAILURE;
				}
				extracted_padded = std::move(*extracted);
			} else {
				extracted_padded = extract_classic_solution(
						full_state, solve_info->solve_geometry.padded_rows,
						classic_phase_count.value_or(0U));
			}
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
