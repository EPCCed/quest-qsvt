#pragma once

#include "cli_driver_types.hpp"
#include "json_reader.hpp"
#include "matrix_reader.hpp"
#include "polynomial.hpp"
#include "qsp_solver.hpp"

#include <complex>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include <boost/scope/defer.hpp>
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
using PolyJacobi = qsp_poly::Polynomial<ComplexScalar, qsp_poly::Basis::Jacobi>;
using PolyLaurent =
		qsp_poly::Polynomial<ComplexScalar, qsp_poly::Basis::Laurent>;

using PolyVariant = std::variant<PolyMonomial,
                                 PolyChebyshev,
                                 PolyHermite,
                                 PolyLaguerre,
                                 PolyJacobi,
                                 PolyLaurent>;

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

[[nodiscard]] auto qsp_error_to_string(qsp_solvers::QSPError err)
		-> std::string_view;

[[nodiscard]] auto make_gqsvt_angles(std::span<double const> theta_x,
                                     std::span<double const> psi_z)
		-> std::vector<std::pair<double, double>>;

[[nodiscard]] auto solver_phases_to_gqsvt_angles(
		qsp_solvers::QSPPhases<double> const& phases)
		-> std::vector<std::pair<double, double>>;

[[nodiscard]] auto matrix_to_dense(utils::reader::MatrixFormat const& variant)
		-> Eigen::MatrixXcd;

class QuestEnvGuard {
 public:
	QuestEnvGuard();

 private:
	boost::scope::defer_guard<void (*)()> finalize_guard_;
};

}  // namespace qsvt::cli_driver
