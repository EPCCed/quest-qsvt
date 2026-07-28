#pragma once

#include "config/eigen.hpp"

#include "cli_driver.hpp"
#include "io_manager.hpp"
#include "pennylane_inverse_catalog.hpp"
#include "qsvt.hpp"
#include "qsvt_driver.hpp"
#include "standard_qsvt.hpp"

#include <quest.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <complex>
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

#include <fmt/format.h>
#include <spdlog/spdlog.h>
#include <Eigen/Sparse>
#include <glaze/glaze.hpp>

namespace qsvt::driver::impl {

using MatrixVariant = ::qsvt::driver::detail::MatrixVariant;

using json_poly = utils::reader::json::Polynomial;
using json_qsp_symmetric = qsp_tools::solvers::WxSymmetricPhases<double>;
using json_qsp_laurent = qsp_tools::solvers::WxLaurentPhases<double>;
using json_gqsp_angles = utils::reader::json::GQSPPhaseAngles;
using json_input = utils::reader::json::QSPToolsInput;
using inverse_catalog = utils::reader::inverse::PennylaneInverseCatalog;
using inverse_selection = inverse_catalog::Selection;
using inverse_family = inverse_catalog::Family;

namespace driver_common = qsvt::cli_driver;
using BlockEncodingFactory = std::function<
		std::optional<qsvt_tools::block_encoding::BlockEncoding<Eigen::MatrixXcd>>(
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
	std::variant<json_qsp_symmetric, json_qsp_laurent> phases;
};

[[nodiscard]] inline auto phase_count_of(ClassicPayload const& payload)
		-> std::size_t {
	return std::visit([](auto const& phases) { return phases.values().size(); },
	                  payload.phases);
}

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

struct GQSVTSpec {
	qsvt_tools::circuit::Circuit circuit;
	qsvt_tools::GQSVTStrategy strategy = qsvt_tools::GQSVTStrategy::Hermitianized;
	qsvt_tools::GQSVTPostselection postselection =
			qsvt_tools::GQSVTPostselection::None;
	qsvt_tools::GQSVTParity parity = qsvt_tools::GQSVTParity::None;
	std::size_t control_gate_count = 0;
	int total_qubits = 0;
};

struct QuregGuard {
	explicit QuregGuard(int num_qubits) : qureg{createQureg(num_qubits)} {}
	~QuregGuard() { destroyQureg(qureg); }

	QuregGuard(QuregGuard const&) = delete;
	auto operator=(QuregGuard const&) -> QuregGuard& = delete;
	QuregGuard(QuregGuard&&) = delete;
	auto operator=(QuregGuard&&) -> QuregGuard& = delete;

	Qureg qureg;
};

auto padded_dimension(Eigen::Index dim) -> Eigen::Index;
auto describe_matrix_geometry(Eigen::MatrixXcd const& matrix) -> MatrixGeometry;
auto to_library_postselection(PostselectionMode mode)
		-> qsvt_tools::GQSVTPostselection;
auto postselection_to_parity(qsvt_tools::GQSVTPostselection postselection)
		-> qsvt_tools::GQSVTParity;
auto parity_to_postselection(qsvt_tools::GQSVTParity parity)
		-> qsvt_tools::GQSVTPostselection;
auto make_direct_controls(std::vector<Eigen::Matrix2cd> gates)
		-> std::expected<qsvt_tools::GQSVTControls, std::string>;
auto make_multiplication_controls(std::vector<Eigen::Matrix2cd> gates,
                                  qsvt_tools::GQSVTPostselection postselection)
		-> std::expected<qsvt_tools::GQSVTControls, std::string>;
auto resolve_classic_postselection(PostselectionMode requested)
		-> qsvt_tools::GQSVTPostselection;
auto gqsvt_postselection_label(qsvt_tools::GQSVTPostselection mode)
		-> std::string_view;
auto gqsvt_parity_label(qsvt_tools::GQSVTParity parity) -> std::string_view;
auto gqsvt_strategy_label(qsvt_tools::GQSVTStrategy strategy)
		-> std::string_view;

auto eigen_to_qcomp_vector(Eigen::VectorXcd const& vec) -> std::vector<qcomp>;
auto qcomp_vector_to_eigen(std::vector<qcomp> const& amps) -> Eigen::VectorXcd;
auto load_vector(std::filesystem::path const& path,
                 std::string_view label,
                 bool require_normalized)
		-> std::expected<Eigen::VectorXcd, std::string>;
auto make_preset_state(Eigen::Index dim, InitialStatePreset preset)
		-> Eigen::VectorXcd;
auto embed_original_rhs_classic(Eigen::VectorXcd const& rhs, int total_qubits)
		-> Eigen::VectorXcd;
auto extract_classic_solution(Eigen::VectorXcd const& state,
                              Eigen::Index padded_dim,
                              std::size_t phase_count) -> Eigen::VectorXcd;
auto crop_original_solution(Eigen::VectorXcd const& padded_solution,
                            Eigen::Index original_dim) -> Eigen::VectorXcd;
auto normalize_solution(Eigen::VectorXcd solution)
		-> std::expected<Eigen::VectorXcd, std::string>;
auto write_state_vector(std::filesystem::path const& output_path,
                        Eigen::VectorXcd const& state) -> bool;
auto make_runtime_block_encoding(
		utils::io::block_encoding::StoredBlockEncoding const& stored)
		-> qsvt_tools::block_encoding::BlockEncoding<Eigen::MatrixXcd>;
auto make_block_encoding_factory(
		utils::io::block_encoding::StoredBlockEncoding const& stored)
		-> BlockEncodingFactory;
auto capture_block_encoding_factory(RuntimeBlockEncoding const& encoding)
		-> BlockEncodingFactory;
auto load_runtime_block_encoding(OperatorInput const& input)
		-> std::expected<RuntimeBlockEncoding, std::string>;
auto load_projected_unitary_encoding(Eigen::MatrixXcd const& matrix,
                                     BlockEncodingFactory const& factory)
		-> std::expected<ProjectedUnitaryEncoding, std::string>;
auto is_projected_hermitian(RuntimeBlockEncoding const& encoding,
                            double tolerance = 1e-12) -> bool;
auto analyze_solve_matrix(Eigen::MatrixXcd const& matrix)
		-> std::expected<SolveMatrixInfo, std::string>;
auto run_gqsvt(Qureg& qureg,
               qsvt_tools::circuit::Circuit const& circuit,
               qsvt_tools::GQSVTPostselection postselection,
               bool renormalize_postselection) -> bool;
auto run_qsvt(Qureg& qureg,
              Eigen::MatrixXcd const& matrix,
              ClassicPayload const& payload,
              qsvt_tools::GQSVTPostselection postselection,
              BlockEncodingFactory block_encoding_factory = {}) -> bool;

auto route_poly(driver_common::PolyVariant const& variant)
		-> std::expected<driver_common::PolyMonomial, std::string>;
auto constant_target_from_variant(driver_common::PolyVariant const& variant)
		-> std::optional<driver_common::ComplexScalar>;
auto classify_monomial_parity(driver_common::PolyMonomial const& polynomial,
                              double tol = 1e-9) -> qsvt_tools::GQSVTParity;
auto classify_polynomial_route(json_poly const& input)
		-> std::expected<PolynomialRouteInfo, std::string>;
auto compress_polynomial_by_parity(
		driver_common::PolyMonomial const& polynomial,
		qsvt_tools::GQSVTParity parity)
		-> std::expected<driver_common::PolyMonomial, std::string>;

auto constant_controls(driver_common::PolyVariant const& poly_variant)
		-> std::expected<std::optional<std::vector<Eigen::Matrix2cd>>, std::string>;
auto solve_controls(driver_common::PolyVariant const& poly_variant)
		-> std::expected<std::vector<Eigen::Matrix2cd>, std::string>;
auto solve_route_controls(PolynomialRouteInfo const& route)
		-> std::expected<std::vector<Eigen::Matrix2cd>, std::string>;
auto solve_inverse_controls(inverse_selection const& selection)
		-> std::expected<std::vector<Eigen::Matrix2cd>, std::string>;
auto solve_classic_payload_from_variant(
		driver_common::PolyVariant const& poly_variant)
		-> std::expected<ClassicPayload, std::string>;
auto classic_inverse_payload(inverse_selection const& selection)
		-> std::expected<ClassicPayload, std::string>;

auto inverse_gqsvt_spec(inverse_selection const& selection,
                        OperatorInput const& operator_input,
                        qsvt_tools::GQSVTStrategy requested_strategy)
		-> std::expected<GQSVTSpec, std::string>;
auto build_gqsvt_spec(Eigen::MatrixXcd const& matrix,
                      BlockEncodingFactory block_encoding_factory,
                      qsvt_tools::GQSVTControls const& controls,
                      qsvt_tools::GQSVTPostselection postselection,
                      qsvt_tools::GQSVTStrategy strategy)
		-> std::expected<GQSVTSpec, std::string>;
auto embedded_postselection(PostselectionMode requested,
                            qsvt_tools::GQSVTParity parity)
		-> std::expected<qsvt_tools::GQSVTPostselection, std::string>;
auto solve_postselection(qsvt_tools::GQSVTParity parity)
		-> std::expected<qsvt_tools::GQSVTPostselection, std::string>;
auto resolve_generalized_strategy(
		qsvt_tools::GQSVTStrategy requested_strategy,
		bool projected_hermitian,
		bool multiplication_compatible,
		qsvt_tools::GQSVTPostselection resolved_postselection)
		-> std::expected<qsvt_tools::GQSVTStrategy, std::string>;
auto make_gqsp_spec(json_gqsp_angles const& input,
                    OperatorInput const& operator_input,
                    WorkflowMode workflow,
                    PostselectionMode requested_postselection,
                    qsvt_tools::GQSVTStrategy requested_strategy)
		-> std::expected<GQSVTSpec, std::string>;
auto polynomial_gqsvt_spec(json_poly const& input,
                           OperatorInput const& operator_input,
                           WorkflowMode workflow,
                           PostselectionMode requested_postselection,
                           qsvt_tools::GQSVTStrategy requested_strategy)
		-> std::expected<GQSVTSpec, std::string>;
auto make_gqsvt_spec(json_input const& input,
                     OperatorInput const& operator_input,
                     WorkflowMode workflow,
                     PostselectionMode requested_postselection,
                     qsvt_tools::GQSVTStrategy requested_strategy)
		-> std::expected<GQSVTSpec, std::string>;
auto resolve_classic_payload(json_input const& input)
		-> std::expected<ClassicPayload, std::string>;
auto validate_solve_polynomial(driver_common::PolyVariant const& poly)
		-> std::expected<void, std::string>;
auto validate_solve_payload(json_input const& input)
		-> std::expected<void, std::string>;
auto resolve_inverse_selection(SolveMatrixInfo const& info,
                               CliConfig const& config)
		-> std::expected<inverse_selection, std::string>;
auto resolve_solve_scale(CliConfig const& config, inverse_family const* family)
		-> std::expected<SolveScale, std::string>;

}  // namespace qsvt::driver::impl
