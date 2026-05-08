#pragma once

#include "cli_driver_types.hpp"
#include "json_reader.hpp"
#include "matrix_reader.hpp"
#include "pennylane_inverse_catalog.hpp"
#include "polynomial.hpp"
#include "qsp_solver.hpp"

#include <expected>
#include <complex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include <Eigen/Dense>

namespace qsvt::cli_driver {

namespace qsp_poly = qsp_tools::polynomial;
namespace qsp_solvers = qsp_tools::solvers;

using ComplexScalar = std::complex<double>;

using PolyMonomial =
		qsp_poly::Polynomial<ComplexScalar, qsp_poly::Basis::Monomial>;
using PolyChebyshev =
		qsp_poly::Polynomial<ComplexScalar, qsp_poly::Basis::Chebyshev>;
using PolyHermite =
		qsp_poly::Polynomial<ComplexScalar, qsp_poly::Basis::Hermite>;
using PolyLaguerre =
		qsp_poly::Polynomial<ComplexScalar, qsp_poly::Basis::Laguerre>;
using PolyJacobi =
		qsp_poly::Polynomial<ComplexScalar, qsp_poly::Basis::Jacobi>;
using PolyLaurent =
		qsp_poly::Polynomial<ComplexScalar, qsp_poly::Basis::Laurent>;

using PolyVariant =
		std::variant<PolyMonomial, PolyChebyshev, PolyHermite, PolyLaguerre,
		             PolyJacobi, PolyLaurent>;

[[nodiscard]] auto basis_name(utils::reader::json::Basis basis)
		-> std::string_view;

[[nodiscard]] auto parse_postselection(std::string_view name)
		-> std::optional<PostselectionMode>;

[[nodiscard]] auto postselection_label(PostselectionMode mode)
		-> std::string_view;

[[nodiscard]] auto make_basis_params(utils::reader::json::Basis basis,
                                     std::vector<double> const& parameters,
                                     bool warn_unused_parameters = false)
		-> std::expected<qsp_poly::BasisParams<double>, std::string>;

[[nodiscard]] auto make_polynomial_variant(
		utils::reader::json::Polynomial const& poly,
		bool warn_unused_parameters = false)
		-> std::expected<PolyVariant, std::string>;

[[nodiscard]] auto make_chebyshev_polynomial(std::span<double const> coefficients)
		-> PolyChebyshev;

[[nodiscard]] auto make_inverse_chebyshev_polynomial(
		utils::reader::inverse::PennylaneInverseCatalog::Family const& family)
		-> PolyChebyshev;

[[nodiscard]] auto make_inverse_polynomial_payload(
		utils::reader::inverse::PennylaneInverseCatalog::Family const& family)
		-> utils::reader::json::Polynomial;

[[nodiscard]] auto select_inverse_catalog_for_condition_number(
		double condition_number,
		double max_error)
		-> std::expected<utils::reader::inverse::PennylaneInverseCatalog::Selection,
		                 std::string>;

[[nodiscard]] auto format_epsilon_bucket(double epsilon) -> std::string;

[[nodiscard]] auto format_inverse_relaxation_path(
		utils::reader::inverse::PennylaneInverseCatalog::Selection const& selection)
		-> std::string;

void log_inverse_selection(
		utils::reader::inverse::PennylaneInverseCatalog::Selection const& selection);

[[nodiscard]] auto make_analytic_target_polynomial(PolyVariant const& poly)
		-> std::expected<PolyMonomial, std::string>;

struct NonContractiveDiagnostic {
	double sup_norm = 0.0;
	double eta = 0.0;
};

[[nodiscard]] auto estimate_unit_circle_sup_norm(PolyVariant const& poly)
		-> std::optional<NonContractiveDiagnostic>;

[[nodiscard]] auto qsp_error_to_string(qsp_solvers::QSPError err)
		-> std::string_view;

[[nodiscard]] auto matrix_to_dense(utils::reader::MatrixFormat const& variant)
		-> Eigen::MatrixXcd;

class QuestEnvGuard {
 public:
	QuestEnvGuard();
	QuestEnvGuard(QuestEnvGuard const&) = delete;
	auto operator=(QuestEnvGuard const&) -> QuestEnvGuard& = delete;
	QuestEnvGuard(QuestEnvGuard&&) = delete;
	auto operator=(QuestEnvGuard&&) -> QuestEnvGuard& = delete;

};

}  // namespace qsvt::cli_driver
