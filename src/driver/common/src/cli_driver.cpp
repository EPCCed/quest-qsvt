#include "cli_driver.hpp"

#include <cmath>
#include <complex>
#include <concepts>
#include <cstdlib>
#include <numbers>
#include <type_traits>

#include <fmt/format.h>
#include <quest.h>
#include <spdlog/spdlog.h>
#include <Eigen/Sparse>

namespace qsvt::cli_driver {

auto basis_name(utils::reader::json::Basis basis) -> std::string_view {
	using enum utils::reader::json::Basis;
	switch (basis) {
		case Monomial:
			return "Monomial";
		case Chebyshev:
			return "Chebyshev";
		case Hermite:
			return "Hermite";
		case Laguerre:
			return "Laguerre";
		case Jacobi:
			return "Jacobi";
		case Laurent:
			return "Laurent";
	}
	return "Unknown";
}

auto parse_postselection(std::string_view name)
		-> std::optional<PostselectionMode> {
	if (name == "auto") {
		return PostselectionMode::Auto;
	}
	if (name == "none") {
		return PostselectionMode::None;
	}
	if (name == "odd") {
		return PostselectionMode::Odd;
	}
	if (name == "even") {
		return PostselectionMode::Even;
	}
	return std::nullopt;
}

auto postselection_label(PostselectionMode mode) -> std::string_view {
	switch (mode) {
		case PostselectionMode::Auto:
			return "auto";
		case PostselectionMode::None:
			return "none";
		case PostselectionMode::Odd:
			return "odd";
		case PostselectionMode::Even:
			return "even";
	}
	return "unknown";
}

auto make_basis_params(utils::reader::json::Basis basis,
                       std::vector<double> const& parameters,
                       bool warn_unused_parameters)
		-> std::expected<qsp_poly::BasisParams<double>, std::string> {
	using Params = qsp_poly::BasisParams<double>;
	using enum utils::reader::json::Basis;
	switch (basis) {
		case Hermite: {
			auto convention = qsp_poly::HermiteConvention::Physicists;
			if (!parameters.empty() && parameters[0] == 0.0) {
				convention = qsp_poly::HermiteConvention::Probabilists;
			} else if (!parameters.empty() && parameters[0] != 1.0) {
				return std::unexpected(
						"Hermite convention must be 0 (probabilists) or 1 (physicists)");
			}
			if (warn_unused_parameters && parameters.size() > 1) {
				spdlog::warn("Ignoring {} extra parameter(s) for Hermite basis",
				             parameters.size() - 1);
			}
			return Params::hermite(convention);
		}
		case Laguerre: {
			auto const alpha = parameters.empty() ? 0.0 : parameters[0];
			if (warn_unused_parameters && parameters.size() > 1) {
				spdlog::warn("Ignoring {} extra parameter(s) for Laguerre basis",
				             parameters.size() - 1);
			}
			return Params::laguerre(alpha).transform_error([](auto) {
				return std::string{"Laguerre alpha must be finite and greater than -1"};
			});
		}
		case Jacobi: {
			if (parameters.size() < 2) {
				return std::unexpected(
						"Jacobi basis requires two parameters (alpha, beta)");
			}
			if (warn_unused_parameters && parameters.size() > 2) {
				spdlog::warn("Ignoring {} extra parameter(s) for Jacobi basis",
				             parameters.size() - 2);
			}
			return Params::jacobi(parameters[0], parameters[1])
			    .transform_error([](auto) {
						return std::string{
								"Jacobi alpha and beta must be finite and greater than -1"};
					});
		}
		default:
			if (warn_unused_parameters && !parameters.empty()) {
				spdlog::warn("Ignoring {} unused parameter(s) for {} basis",
				             parameters.size(), basis_name(basis));
			}
			return Params{};
	}
}

auto make_polynomial_variant(utils::reader::json::Polynomial const& poly,
                             bool warn_unused_parameters)
		-> std::expected<PolyVariant, std::string> {
	if (poly.coefficients.empty()) {
		return std::unexpected("Polynomial coefficients must not be empty");
	}

	auto const coeff_size = static_cast<Eigen::Index>(poly.coefficients.size());
	Eigen::Map<Eigen::VectorXd const> real_coeffs(poly.coefficients.data(),
	                                              coeff_size);
	Eigen::VectorXcd coeffs = real_coeffs.template cast<ComplexScalar>();

	auto params_expected =
			make_basis_params(poly.basis, poly.parameters, warn_unused_parameters);
	if (!params_expected) {
		return std::unexpected(params_expected.error());
	}
	auto const params = *params_expected;

	using enum utils::reader::json::Basis;
	switch (poly.basis) {
		case Monomial:
			return PolyVariant{PolyMonomial(coeffs, 0, params)};
		case Chebyshev:
			return PolyVariant{PolyChebyshev(coeffs, 0, params)};
		case Hermite:
			return PolyVariant{PolyHermite(coeffs, 0, params)};
		case Laguerre:
			return PolyVariant{PolyLaguerre(coeffs, 0, params)};
		case Jacobi:
			return PolyVariant{PolyJacobi(coeffs, 0, params)};
		case Laurent:
			return PolyVariant{PolyLaurent(coeffs, poly.minimum_order, params)};
	}

	return std::unexpected(
			fmt::format("Unsupported polynomial basis {}", basis_name(poly.basis)));
}

auto make_chebyshev_polynomial(std::span<double const> coefficients)
		-> PolyChebyshev {
	Eigen::Map<Eigen::VectorXd const> real_coeffs(
			coefficients.data(), static_cast<Eigen::Index>(coefficients.size()));
	return PolyChebyshev{real_coeffs.cast<ComplexScalar>(), 0};
}

auto make_inverse_chebyshev_polynomial(
		utils::reader::inverse::PennylaneInverseCatalog::Family const& family)
		-> PolyChebyshev {
	return make_chebyshev_polynomial(family.chebyshev_coefficients);
}

auto make_inverse_polynomial_payload(
		utils::reader::inverse::PennylaneInverseCatalog::Family const& family)
		-> utils::reader::json::Polynomial {
	return utils::reader::json::Polynomial{
			.coefficients = std::vector<double>(family.chebyshev_coefficients.begin(),
	                                        family.chebyshev_coefficients.end()),
			.basis = utils::reader::json::Basis::Chebyshev,
			.parameters = {},
			.minimum_order = 0,
	};
}

auto select_inverse_catalog(double condition_number, double max_error)
		-> std::expected<utils::reader::inverse::PennylaneInverseCatalog::Selection,
                     std::string> {
	auto selection = utils::reader::inverse::PennylaneInverseCatalog::
			select_for_condition_number(condition_number, max_error);
	if (!selection) {
		return std::unexpected(selection.error());
	}
	return *selection;
}

auto format_epsilon_bucket(double epsilon) -> std::string {
	return fmt::format("{:.3g}", epsilon);
}

auto format_inverse_relaxation_path(
		utils::reader::inverse::PennylaneInverseCatalog::Selection const& selection)
		-> std::string {
	std::string text;
	for (std::size_t idx = 0; idx < selection.families.size(); ++idx) {
		if (idx != 0U) {
			text += " -> ";
		}
		text += format_epsilon_bucket(selection.families[idx].get().epsilon);
	}
	return text;
}

void log_inverse_selection(
		utils::reader::inverse::PennylaneInverseCatalog::Selection const&
				selection) {
	auto const& family = selection.families.front().get();
	spdlog::info(
			"Using Pennylane inverse family '{}' (kappa={}, epsilon={}, degree={}, "
			"reciprocal_scale={:.12g})",
			family.id, family.kappa, format_epsilon_bucket(family.epsilon),
			family.degree, family.reciprocal_scale);
	if (selection.families.size() > 1U) {
		spdlog::info(
				"If NLFT synthesis fails, relaxing within kappa={} through epsilon "
				"buckets {}",
				selection.kappa_bucket, format_inverse_relaxation_path(selection));
	}
}

auto make_analytic_target_polynomial(PolyVariant const& poly)
		-> std::expected<PolyMonomial, std::string> {
	return std::visit(
			[](auto const& variant_poly) -> std::expected<PolyMonomial, std::string> {
				auto cheb_res =
						variant_poly.template convert_to<qsp_poly::Basis::Chebyshev>();
				if (!cheb_res) {
					return std::unexpected(
							"Failed to convert target polynomial to Chebyshev basis");
				}
				auto const cheb = cheb_res->trimmed();
				return PolyMonomial{cheb.coeffs_dense(), 0};
			},
			poly);
}

auto make_gqsp_solver_polynomial(PolyVariant const& poly) -> PolyVariant {
	return std::visit(
			[](auto const& variant_poly) -> PolyVariant {
				using PolyT = std::remove_cvref_t<decltype(variant_poly)>;
				if constexpr (PolyT::basis_v == qsp_poly::Basis::Laurent) {
					auto normalized = variant_poly.trimmed(0.0);
					if (normalized.size() == 0) {
						return PolyVariant{PolyLaurent{Eigen::VectorXcd::Zero(1), 0,
				                                   variant_poly.params()}};
					}
					// Preserve Laurent support exactly. The GQSP solver admits only
			    // analytic (nonnegative) support and must reject a negative delay;
			    // shifting here would silently change the requested polynomial.
					return PolyVariant{std::move(normalized)};
				} else {
					return PolyVariant{variant_poly};
				}
			},
			poly);
}

auto estimate_unit_circle_sup_norm(PolyVariant const& poly)
		-> std::optional<NonContractiveDiagnostic> {
	return std::visit(
			[](auto const& variant_poly) -> std::optional<NonContractiveDiagnostic> {
				using PolyT = std::remove_cvref_t<decltype(variant_poly)>;
				qsp_poly::Polynomial<std::complex<double>, qsp_poly::Basis::Laurent>
						laurent_poly;
				if constexpr (PolyT::basis_v == qsp_poly::Basis::Laurent) {
					laurent_poly = variant_poly;
				} else {
					auto monomial_res =
							variant_poly.template convert_to<qsp_poly::Basis::Monomial>();
					if (!monomial_res) {
						return std::nullopt;
					}
					auto laurent_res =
							monomial_res->template convert_to<qsp_poly::Basis::Laurent>();
					if (!laurent_res) {
						return std::nullopt;
					}
					laurent_poly = std::move(*laurent_res);
				}

				if (int const offset = laurent_poly.offset();
		        offset == std::numeric_limits<int>::min()) {
					return std::nullopt;
				} else if (offset != 0) {
					if (!laurent_poly.try_shift(-offset)) {
						return std::nullopt;
					}
				}

				auto sup_res = qsp_poly::sup_norm_on_disc(
						laurent_poly, std::complex<double>{0.0, 0.0}, 1.0);
				if (!sup_res) {
					return std::nullopt;
				}

				double const sup = static_cast<double>(sup_res->value);
				return NonContractiveDiagnostic{
						.sup_norm = sup,
						.eta = 1.0 - sup,
				};
			},
			poly);
}

auto qsp_failure_to_string(qsp_solvers::PipelineFailureCode code) noexcept
		-> std::string_view {
	using enum qsp_solvers::PipelineFailureCode;
	switch (code) {
		case invalid_request:
		case invalid_configuration:
			return "invalid solver parameters";
		case approximation_failure:
		case convergence_failure:
			return "convergence failure";
		case invalid_polynomial:
			return "invalid polynomial";
		case basis_conversion_failure:
			return "invalid polynomial: unsupported basis conversion to Laurent";
		case non_contractive_target:
			return "invalid polynomial: unit-circle sup norm must satisfy ||B||_inf "
						 "< 1";
		case numerical_failure:
			return "numerical instability";
		case resource_limit:
			return "solver resource limit";
		case executor_failure:
			return "solver executor failure";
		case unknown_failure:
			return "unknown error";
	}
	return "unknown error";
}

namespace {
auto qsp_stage_name(qsp_solvers::PipelineStage stage) -> std::string_view {
	using enum qsp_solvers::PipelineStage;
	switch (stage) {
		case validation:
			return "validation";
		case approximation:
			return "approximation";
		case materialization:
			return "materialization";
		case preparation:
			return "preparation";
		case normalization:
			return "normalization";
		case norm:
			return "norm";
		case completion:
			return "completion";
		case inverse_nlft:
			return "inverse_nlft";
		case reconstruction:
			return "reconstruction";
		case lowering:
			return "lowering";
		case report:
			return "report";
	}
	return "unknown";
}

auto qsp_infrastructure_name(qsp_solvers::PipelineInfrastructureFailureKind kind)
		-> std::string_view {
	using enum qsp_solvers::PipelineInfrastructureFailureKind;
	switch (kind) {
		case coefficient_limit:
			return "coefficient_limit";
		case work_limit:
			return "work_limit";
		case workspace_limit:
			return "workspace_limit";
		case invalid_block_policy:
			return "invalid_block_policy";
		case index_overflow:
			return "index_overflow";
		case floating_environment_capture:
			return "floating_environment_capture";
		case floating_environment_install:
			return "floating_environment_install";
		case floating_environment_restore:
			return "floating_environment_restore";
		case allocation_failure:
			return "allocation_failure";
		case length_error:
			return "length_error";
		case retention_limit:
			return "retention_limit";
		case retention_allocation_failure:
			return "retention_allocation_failure";
		case unexpected_exception:
			return "unexpected_exception";
	}
	return "unknown";
}

auto qsp_execution_failure_message(
		qsp_solvers::PipelineExecutionFailure const& failure) -> std::string {
	auto cause = std::visit(
			[](auto const& value) -> std::string {
				using Cause = std::remove_cvref_t<decltype(value)>;
				if constexpr (std::same_as<Cause,
				                           qsp_solvers::PipelineInfrastructureFailure>) {
					return fmt::format("infrastructure {} (requested={}, available={})",
					                   qsp_infrastructure_name(value.kind),
					                   value.requested, value.available);
				} else if constexpr (std::same_as<Cause,
				                                  qsp_solvers::direct_certificate::Failure>) {
					return fmt::format("direct_certificate:{}", std::to_underlying(value));
				} else if constexpr (std::same_as<Cause, qsp_tools::nlft::Error>) {
					return fmt::format("nlft:{}", std::to_underlying(value));
				} else if constexpr (std::same_as<Cause,
				                                  qsp_solvers::FastDiagnosticFailure>) {
					return fmt::format("fast_diagnostic:{}", std::to_underlying(value));
				} else {
					return fmt::format("analysis_scope:{}", std::to_underlying(value));
				}
			},
			failure.cause);
	return fmt::format(
			"QSP execution failed after numerical completion at {}:{}: {} "
			"(code={}); {}",
			qsp_stage_name(failure.location.stage), failure.location.index,
			qsp_failure_to_string(failure.code), std::to_underlying(failure.code),
			cause);
}

template <typename Result>
auto qsp_numerical_output_impl(Result const& result)
		-> std::expected<decltype(result.numerical), std::string> {
	if (result.execution_failure)
		return std::unexpected(
				qsp_execution_failure_message(*result.execution_failure));
	if (!result.numerical)
		return std::unexpected("QSP numerical output is absent");
	return result.numerical;
}
}  // namespace

auto qsp_numerical_output(qsp_solvers::PhaseSynthesisResult<double> const& result)
		-> std::expected<
				std::shared_ptr<qsp_solvers::NumericalPhaseResult<double> const>,
				std::string> {
	return qsp_numerical_output_impl(result);
}

auto qsp_numerical_output(qsp_solvers::ControlSynthesisResult<double> const& result)
		-> std::expected<
				std::shared_ptr<qsp_solvers::NumericalControlResult<double> const>,
				std::string> {
	return qsp_numerical_output_impl(result);
}

auto matrix_to_dense(utils::reader::MatrixFormat const& variant)
		-> Eigen::MatrixXcd {
	return std::visit(
			utils::reader::matrix_visitor{
					[](Eigen::MatrixXf const& matrix) -> Eigen::MatrixXcd {
						return matrix.cast<std::complex<double>>().eval();
					},
					[](Eigen::MatrixXd const& matrix) -> Eigen::MatrixXcd {
						return matrix.cast<std::complex<double>>().eval();
					},
					[](Eigen::MatrixXcf const& matrix) -> Eigen::MatrixXcd {
						return matrix.cast<std::complex<double>>().eval();
					},
					[](Eigen::MatrixXcd const& matrix) -> Eigen::MatrixXcd {
						return matrix.eval();
					},
					[](Eigen::SparseMatrix<float> const& matrix) -> Eigen::MatrixXcd {
						return Eigen::MatrixXf(matrix).cast<std::complex<double>>().eval();
					},
					[](Eigen::SparseMatrix<double> const& matrix) -> Eigen::MatrixXcd {
						return Eigen::MatrixXd(matrix).cast<std::complex<double>>().eval();
					},
					[](Eigen::SparseMatrix<std::complex<float>> const& matrix)
							-> Eigen::MatrixXcd {
						return Eigen::MatrixXcf(matrix).cast<std::complex<double>>().eval();
					},
					[](Eigen::SparseMatrix<std::complex<double>> const& matrix)
							-> Eigen::MatrixXcd { return Eigen::MatrixXcd(matrix).eval(); }},
			variant);
}

QuestEnvGuard::QuestEnvGuard() {
	if (isQuESTEnvInit() != 0) {
		return;
	}

	initQuESTEnv();
	static bool const finalize_registered = [] {
		std::atexit(+[] {
			if (isQuESTEnvInit() != 0) {
				finalizeQuESTEnv();
			}
		});
		return true;
	}();
	(void)finalize_registered;
}

static_assert(!std::is_copy_constructible_v<QuestEnvGuard>);
static_assert(!std::is_copy_assignable_v<QuestEnvGuard>);
static_assert(!std::is_move_constructible_v<QuestEnvGuard>);
static_assert(!std::is_move_assignable_v<QuestEnvGuard>);

}  // namespace qsvt::cli_driver
