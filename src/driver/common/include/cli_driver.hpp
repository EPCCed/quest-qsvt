#pragma once

#include "cli_driver_types.hpp"
#include "json_reader.hpp"
#include "matrix_reader.hpp"
#include "pennylane_inverse_catalog.hpp"
#include "polynomial.hpp"
#include "qsp_solver.hpp"

#include <complex>
#include <expected>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include <fmt/format.h>
#include <spdlog/spdlog.h>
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

[[nodiscard]] auto make_chebyshev_polynomial(
		std::span<double const> coefficients) -> PolyChebyshev;

[[nodiscard]] auto make_inverse_chebyshev_polynomial(
		utils::reader::inverse::PennylaneInverseCatalog::Family const& family)
		-> PolyChebyshev;

[[nodiscard]] auto make_inverse_polynomial_payload(
		utils::reader::inverse::PennylaneInverseCatalog::Family const& family)
		-> utils::reader::json::Polynomial;

[[nodiscard]] auto select_inverse_catalog(double condition_number,
                                          double max_error)
		-> std::expected<utils::reader::inverse::PennylaneInverseCatalog::Selection,
                     std::string>;

[[nodiscard]] auto format_epsilon_bucket(double epsilon) -> std::string;

[[nodiscard]] auto format_inverse_relaxation_path(
		utils::reader::inverse::PennylaneInverseCatalog::Selection const& selection)
		-> std::string;

void log_inverse_selection(
		utils::reader::inverse::PennylaneInverseCatalog::Selection const&
				selection);

namespace detail {

struct InverseCatalogRetryMessages {
	std::string_view initial_error = "no inverse family candidates were provided";
	std::string_view relaxed_after;
	std::string_view retry_prefix;
	std::string_view exhausted_prefix;
};

template <typename Result, typename TryFamily>
[[nodiscard]] auto with_inverse_catalog_retry(
		utils::reader::inverse::PennylaneInverseCatalog::Selection const& selection,
		InverseCatalogRetryMessages messages,
		TryFamily&& try_family) -> std::expected<Result, std::string> {
	std::string last_error{messages.initial_error};
	for (std::size_t idx = 0; idx < selection.families.size(); ++idx) {
		auto const& family = selection.families[idx].get();
		auto result = [&]() {
			if constexpr (std::invocable<TryFamily&, decltype(family), std::size_t>) {
				return std::invoke(try_family, family, idx);
			} else {
				return std::invoke(try_family, family);
			}
		}();
		if (result) {
			if (idx != 0U) {
				spdlog::warn(
						"Relaxed Pennylane inverse max error to epsilon={} in kappa bucket "
						"{} after {}",
						format_epsilon_bucket(family.epsilon), selection.kappa_bucket,
						messages.relaxed_after);
			}
			return std::move(result);
		}

		last_error = result.error();
		if (idx + 1U < selection.families.size()) {
			auto const& next_family = selection.families[idx + 1U].get();
			spdlog::warn(
					"{} for Pennylane inverse family '{}' (epsilon={}): {}. Retrying "
					"with looser epsilon={}",
					messages.retry_prefix, family.id,
					format_epsilon_bucket(family.epsilon), last_error,
					format_epsilon_bucket(next_family.epsilon));
		}
	}

	if (messages.exhausted_prefix.empty()) {
		return std::unexpected(last_error);
	}
	return std::unexpected(
			fmt::format("{} for the Pennylane inverse catalog in kappa bucket {} "
	                "after trying epsilon buckets {}. Last error: {}",
	                messages.exhausted_prefix, selection.kappa_bucket,
	                format_inverse_relaxation_path(selection), last_error));
}

}  // namespace detail

[[nodiscard]] auto make_analytic_target_polynomial(PolyVariant const& poly)
		-> std::expected<PolyMonomial, std::string>;

[[nodiscard]] auto make_gqsp_solver_polynomial(PolyVariant const& poly)
		-> PolyVariant;

struct NonContractiveDiagnostic {
	double sup_norm = 0.0;
	double eta = 0.0;
};

[[nodiscard]] auto estimate_unit_circle_sup_norm(PolyVariant const& poly)
		-> std::optional<NonContractiveDiagnostic>;

[[nodiscard]] auto qsp_failure_to_string(
		qsp_solvers::PipelineFailureCode code) noexcept -> std::string_view;

/** Share numerical output for CLI use only when graph execution completed
 * cleanly; unavailable optional analysis alone does not reject the output. */
[[nodiscard]] auto qsp_numerical_output(
		qsp_solvers::PhaseSynthesisResult<double> const& result)
		-> std::expected<
				std::shared_ptr<qsp_solvers::NumericalPhaseResult<double> const>,
				std::string>;
[[nodiscard]] auto qsp_numerical_output(
		qsp_solvers::ControlSynthesisResult<double> const& result)
		-> std::expected<
				std::shared_ptr<qsp_solvers::NumericalControlResult<double> const>,
				std::string>;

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
