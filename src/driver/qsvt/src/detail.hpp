#pragma once

#include "config/eigen.hpp"

#include "cli_driver.hpp"
#include "io_manager.hpp"
#include "pennylane_inverse_catalog.hpp"
#include "qsp_execution.hpp"
#include "qsp_observed_execution.hpp"
#include "qsvt.hpp"
#include "qsvt_driver.hpp"
#include "standard_qsvt.hpp"

#include <backend/quest_executor.hpp>
#include <backend/quest_transforms.hpp>
#include <circuit/stats.hpp>

#include <quest.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <complex>
#include <concepts>
#include <cstdlib>
#include <expected>
#include <filesystem>
#include <functional>
#include <iterator>
#include <limits>
#include <numeric>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include <fmt/format.h>
#include <spdlog/spdlog.h>
#include <Eigen/Sparse>
#include <glaze/glaze.hpp>

#if defined(QUEST_QSVT_ENABLE_CALIPER_PROFILING)
#include "qsp_caliper_profile.hpp"
#endif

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
using UnprofiledQspExecution =
		driver_common::ObservedQspExecution<driver_common::qsp_graph::NoopObserver>;
#if defined(QUEST_QSVT_ENABLE_CALIPER_PROFILING)
using ProfiledQspExecution = driver_common::ObservedQspExecution<
		driver_common::profiling::CaliperObserver>;
#endif
using BlockEncodingFactory = std::function<
		std::optional<qsvt_tools::block_encoding::BlockEncoding<Eigen::MatrixXcd>>(
				Eigen::MatrixXcd const&)>;
using RuntimeBlockEncoding =
		qsvt_tools::block_encoding::BlockEncoding<Eigen::MatrixXcd>;
using ProjectedUnitaryEncoding =
		qsvt_tools::encoding::ProjectedUnitaryEncodingCircuit;
using GQSPControlSequence = qsp_tools::solvers::GQSPControlSequence<double>;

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
	std::optional<std::string> multiplication_incompatibility;
};

struct GQSVTSpec {
	qsvt_tools::GQSVTTransform transform;
	std::size_t presentation_gate_count;
};

struct QSVTSpec {
	qsvt_tools::QSVTTransform transform;
	std::size_t presentation_phase_count;
};

using TransformSpec = std::variant<QSVTSpec, GQSVTSpec>;
using PreparedTransform =
		std::variant<qsvt_tools::backend::quest::PreparedCircuit,
		             qsvt_tools::backend::quest::PreparedTransform>;

struct TransformRunResult {
	std::optional<qsvt_tools::PostselectionResult> postselection;
	qsvt_tools::backend::quest::ExecutionStats execution;
	bool conditioned = false;
};

using DriverErrorCause =
		std::variant<std::string,
		             qsvt_tools::TransformBuildError,
		             qsvt_tools::backend::quest::PrepareError,
		             qsvt_tools::backend::quest::ExecutionError,
		             qsvt_tools::backend::quest::QuestTransformError>;

struct DriverError final {
	template <typename Error>
		requires std::constructible_from<DriverErrorCause, Error>
	DriverError(Error&& error) : cause(std::forward<Error>(error)) {}

	DriverErrorCause cause;
};

[[nodiscard]] auto format_driver_error(DriverError const& error) -> std::string;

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
auto make_direct_controls(GQSPControlSequence sequence)
		-> std::expected<qsvt_tools::GQSVTControls, std::string>;
auto make_multiplication_controls(GQSPControlSequence sequence,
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
auto embed_logical_state(qsvt_tools::LogicalSubspaceLayout const& layout,
                         Eigen::VectorXcd const& logical_state,
                         int total_qubits)
		-> std::expected<Eigen::VectorXcd, std::string>;
auto extract_logical_state(qsvt_tools::LogicalSubspaceLayout const& layout,
                           Eigen::VectorXcd const& physical_state)
		-> std::expected<Eigen::VectorXcd, std::string>;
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
auto load_projected_unitary_encoding(Eigen::MatrixXcd const& matrix,
                                     BlockEncodingFactory const& factory)
		-> std::expected<ProjectedUnitaryEncoding, DriverError>;
auto analyze_solve_matrix(Eigen::MatrixXcd const& matrix)
		-> std::expected<SolveMatrixInfo, std::string>;
auto prepare_transform(TransformSpec const& spec)
		-> std::expected<PreparedTransform, DriverError>;
auto run_transform(PreparedTransform& prepared,
                   TransformSpec const& spec,
                   Qureg& qureg,
                   WorkflowMode workflow)
		-> std::expected<TransformRunResult, DriverError>;
auto required_qubits(PreparedTransform const& prepared)
		-> std::expected<int, std::string>;
auto input_layout(TransformSpec const& spec)
		-> qsvt_tools::LogicalSubspaceLayout const&;
auto output_layout(TransformSpec const& spec) -> std::optional<
		std::reference_wrapper<qsvt_tools::LogicalSubspaceLayout const>>;
void log_storage_stats(TransformSpec const& spec,
                       PreparedTransform const& prepared,
                       TransformRunResult const& run,
                       Qureg const& qureg);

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

auto solve_controls(driver_common::QspExecutionOwner& execution,
                    driver_common::PolyVariant const& poly_variant)
		-> std::expected<GQSPControlSequence, std::string>;
auto solve_controls(UnprofiledQspExecution& execution,
                    driver_common::PolyVariant const& poly_variant)
		-> std::expected<GQSPControlSequence, std::string>;
auto solve_controls(UnprofiledQspExecution& execution,
                    driver_common::PolyVariant const& poly_variant,
                    driver_common::QspCatalogAttempt catalog)
		-> std::expected<GQSPControlSequence, std::string>;
#if defined(QUEST_QSVT_ENABLE_CALIPER_PROFILING)
auto solve_controls(ProfiledQspExecution& execution,
                    driver_common::PolyVariant const& poly_variant)
		-> std::expected<GQSPControlSequence, std::string>;
auto solve_controls(ProfiledQspExecution& execution,
                    driver_common::PolyVariant const& poly_variant,
                    driver_common::QspCatalogAttempt catalog)
		-> std::expected<GQSPControlSequence, std::string>;
#endif
auto solve_route_controls(driver_common::QspExecutionOwner& execution,
                          PolynomialRouteInfo const& route)
		-> std::expected<GQSPControlSequence, std::string>;
auto solve_route_controls(UnprofiledQspExecution& execution,
                          PolynomialRouteInfo const& route)
		-> std::expected<GQSPControlSequence, std::string>;
#if defined(QUEST_QSVT_ENABLE_CALIPER_PROFILING)
auto solve_route_controls(ProfiledQspExecution& execution,
                          PolynomialRouteInfo const& route)
		-> std::expected<GQSPControlSequence, std::string>;
#endif
auto solve_inverse_controls(driver_common::QspExecutionOwner& execution,
                            inverse_selection const& selection)
		-> std::expected<GQSPControlSequence, std::string>;
auto solve_inverse_controls(UnprofiledQspExecution& execution,
                            inverse_selection const& selection)
		-> std::expected<GQSPControlSequence, std::string>;
#if defined(QUEST_QSVT_ENABLE_CALIPER_PROFILING)
auto solve_inverse_controls(ProfiledQspExecution& execution,
                            inverse_selection const& selection)
		-> std::expected<GQSPControlSequence, std::string>;
#endif
auto solve_classic_payload_from_variant(
		driver_common::QspExecutionOwner& execution,
		driver_common::PolyVariant const& poly_variant)
		-> std::expected<ClassicPayload, std::string>;
auto solve_classic_payload_from_variant(
		UnprofiledQspExecution& execution,
		driver_common::PolyVariant const& poly_variant)
		-> std::expected<ClassicPayload, std::string>;
#if defined(QUEST_QSVT_ENABLE_CALIPER_PROFILING)
auto solve_classic_payload_from_variant(
		ProfiledQspExecution& execution,
		driver_common::PolyVariant const& poly_variant)
		-> std::expected<ClassicPayload, std::string>;
#endif
auto classic_inverse_payload(driver_common::QspExecutionOwner& execution,
                             inverse_selection const& selection)
		-> std::expected<ClassicPayload, std::string>;
auto classic_inverse_payload(UnprofiledQspExecution& execution,
                             inverse_selection const& selection)
		-> std::expected<ClassicPayload, std::string>;
#if defined(QUEST_QSVT_ENABLE_CALIPER_PROFILING)
auto classic_inverse_payload(ProfiledQspExecution& execution,
                             inverse_selection const& selection)
		-> std::expected<ClassicPayload, std::string>;
#endif

auto inverse_gqsvt_spec(driver_common::QspExecutionOwner& execution,
                        inverse_selection const& selection,
                        OperatorInput const& operator_input,
                        qsvt_tools::GQSVTStrategy requested_strategy)
		-> std::expected<GQSVTSpec, DriverError>;
auto inverse_gqsvt_spec(UnprofiledQspExecution& execution,
                        inverse_selection const& selection,
                        OperatorInput const& operator_input,
                        qsvt_tools::GQSVTStrategy requested_strategy)
		-> std::expected<GQSVTSpec, DriverError>;
#if defined(QUEST_QSVT_ENABLE_CALIPER_PROFILING)
auto inverse_gqsvt_spec(ProfiledQspExecution& execution,
                        inverse_selection const& selection,
                        OperatorInput const& operator_input,
                        qsvt_tools::GQSVTStrategy requested_strategy)
		-> std::expected<GQSVTSpec, DriverError>;
#endif
auto build_gqsvt_spec(ProjectedUnitaryEncoding const& encoding,
                      qsvt_tools::GQSVTControls const& controls,
                      qsvt_tools::GQSVTPostselection postselection,
                      qsvt_tools::GQSVTStrategy strategy)
		-> std::expected<GQSVTSpec, DriverError>;
auto build_qsvt_spec(OperatorInput const& operator_input,
                     ClassicPayload const& payload,
                     WorkflowMode workflow,
                     PostselectionMode requested_postselection)
		-> std::expected<QSVTSpec, DriverError>;
auto embedded_postselection(PostselectionMode requested,
                            qsvt_tools::GQSVTParity parity)
		-> std::expected<qsvt_tools::GQSVTPostselection, std::string>;
auto solve_postselection(qsvt_tools::GQSVTParity parity)
		-> std::expected<qsvt_tools::GQSVTPostselection, std::string>;
auto make_gqsp_spec(json_gqsp_angles const& input,
                    OperatorInput const& operator_input,
                    WorkflowMode workflow,
                    PostselectionMode requested_postselection,
                    qsvt_tools::GQSVTStrategy requested_strategy)
		-> std::expected<GQSVTSpec, DriverError>;
auto polynomial_gqsvt_spec(driver_common::QspExecutionOwner& execution,
                           json_poly const& input,
                           OperatorInput const& operator_input,
                           WorkflowMode workflow,
                           PostselectionMode requested_postselection,
                           qsvt_tools::GQSVTStrategy requested_strategy)
		-> std::expected<GQSVTSpec, DriverError>;
auto make_gqsvt_spec(driver_common::QspExecutionOwner& execution,
                     json_input const& input,
                     OperatorInput const& operator_input,
                     WorkflowMode workflow,
                     PostselectionMode requested_postselection,
                     qsvt_tools::GQSVTStrategy requested_strategy)
		-> std::expected<GQSVTSpec, DriverError>;
auto make_gqsvt_spec(UnprofiledQspExecution& execution,
                     json_input const& input,
                     OperatorInput const& operator_input,
                     WorkflowMode workflow,
                     PostselectionMode requested_postselection,
                     qsvt_tools::GQSVTStrategy requested_strategy)
		-> std::expected<GQSVTSpec, DriverError>;
#if defined(QUEST_QSVT_ENABLE_CALIPER_PROFILING)
auto make_gqsvt_spec(ProfiledQspExecution& execution,
                     json_input const& input,
                     OperatorInput const& operator_input,
                     WorkflowMode workflow,
                     PostselectionMode requested_postselection,
                     qsvt_tools::GQSVTStrategy requested_strategy)
		-> std::expected<GQSVTSpec, DriverError>;
#endif
auto resolve_classic_payload(driver_common::QspExecutionOwner& execution,
                             json_input const& input)
		-> std::expected<ClassicPayload, std::string>;
auto resolve_classic_payload(UnprofiledQspExecution& execution,
                             json_input const& input)
		-> std::expected<ClassicPayload, std::string>;
#if defined(QUEST_QSVT_ENABLE_CALIPER_PROFILING)
auto resolve_classic_payload(ProfiledQspExecution& execution,
                             json_input const& input)
		-> std::expected<ClassicPayload, std::string>;
#endif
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
