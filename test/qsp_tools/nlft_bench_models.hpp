#pragma once

#include <algorithm>
#include <bit>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <iterator>
#include <limits>
#include <map>
#include <numbers>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include <Eigen/Eigen>
#include <hpx/modules/executors.hpp>

#include "formatter.hpp"
#include "gqsvt_controls.hpp"
#include "nlft.hpp"
#include "nlft_bench_contract.hpp"
#include "nlft_bench_exchange.hpp"
#include "polynomial.hpp"
#include "qsp_solver.hpp"
#include "weiss.hpp"

namespace test::nlft_bench {

using monomial_poly = qsp_tools::polynomial::Monomial<scalar_type>;
using chebyshev_poly = qsp_tools::polynomial::Chebyshev<scalar_type>;
using hermite_poly = qsp_tools::polynomial::Hermite<scalar_type>;
using laguerre_poly = qsp_tools::polynomial::Laguerre<scalar_type>;
using jacobi_poly = qsp_tools::polynomial::Jacobi<scalar_type>;
using laurent_poly = qsp_tools::polynomial::Laurent<scalar_type>;

using poly_variant = std::variant<monomial_poly, laurent_poly>;

#if defined(QUEST_QSVT_BENCH_API_0_3)
using SynthesisError = qsp_tools::solvers::QSPError;
template <typename Real>
using SynthesisOptions = qsp_tools::solvers::QSPParams<Real>;
#else
using SynthesisError = qsp_tools::solvers::PipelineFailureCode;
template <typename Real>
using SynthesisOptions = qsp_tools::solvers::PipelineOptions<Real>;
#endif

#if defined(QUEST_QSVT_BENCH_API_0_3)
using PhaseReport = qsp_tools::solvers::QSPAngleSynthesisReport<double>;
using ControlReport = qsp_tools::solvers::GQSPControlSynthesisReport<double>;
#else
// The timed candidate owns only its route-specific numerical result. Extra
// reconstruction/certification remains outside this numerical pipeline scope.
template <qsp_tools::solvers::PipelineRoute Route>
class CandidateSynthesisReport final {
	using pipeline_result_type =
			qsp_tools::solvers::PipelineSynthesisValue<double, Route>;

 public:
	explicit CandidateSynthesisReport(pipeline_result_type result,
	                                  double tolerance)
			: result_{std::move(result)}, tolerance_{tolerance} {}
	[[nodiscard]] auto facts() const noexcept
			-> qsp_tools::solvers::PipelineNumericalFacts<double> const& {
		return result_.numerical->facts;
	}
	[[nodiscard]] auto tolerance() const noexcept -> double { return tolerance_; }
	[[nodiscard]] auto execution_failure() const noexcept
			-> std::optional<qsp_tools::solvers::PipelineExecutionFailure> const& {
		return result_.execution_failure;
	}
	[[nodiscard]] auto phases() const noexcept
			-> qsp_tools::solvers::WxSymmetricPhases<double> const&
		requires(Route == qsp_tools::solvers::PipelineRoute::phases)
	{
		return result_.numerical->phases;
	}
	[[nodiscard]] auto controls() const noexcept
			-> qsp_tools::solvers::GQSPControlSequence<double> const&
		requires(Route == qsp_tools::solvers::PipelineRoute::controls)
	{
		return result_.numerical->controls;
	}

 private:
	pipeline_result_type result_;
	double tolerance_;
};

using PhaseReport =
		CandidateSynthesisReport<qsp_tools::solvers::PipelineRoute::phases>;
using ControlReport =
		CandidateSynthesisReport<qsp_tools::solvers::PipelineRoute::controls>;
static_assert(!std::is_same_v<PhaseReport, ControlReport>);
#endif

inline auto qsp_error_to_string(SynthesisError err) -> std::string {
	using enum SynthesisError;
	switch (err) {
#if defined(QUEST_QSVT_BENCH_API_0_3)
		case ConvergenceFailure:
			return "ConvergenceFailure";
		case InvalidParameters:
			return "InvalidParameters";
		case InvalidPolynomial:
			return "InvalidPolynomial";
		case InvalidPolynomialBasisConversion:
			return "InvalidPolynomialBasisConversion";
		case InvalidPolynomialNonContractive:
			return "InvalidPolynomialNonContractive";
		case NumericalInstability:
			return "NumericalInstability";
		case UnknownError:
			return "UnknownError";
		case ResourceLimit:
			return "ResourceLimit";
#else
		case invalid_request:
		case invalid_configuration:
			return "InvalidParameters";
		case approximation_failure:
		case convergence_failure:
			return "ConvergenceFailure";
		case invalid_polynomial:
			return "InvalidPolynomial";
		case basis_conversion_failure:
			return "InvalidPolynomialBasisConversion";
		case non_contractive_target:
			return "InvalidPolynomialNonContractive";
		case numerical_failure:
			return "NumericalInstability";
		case resource_limit:
			return "ResourceLimit";
		case executor_failure:
		case unknown_failure:
			return "UnknownError";
#endif
	}
	return "UnknownError";
}

#if defined(QUEST_QSVT_BENCH_API_0_3)
using NlftError = qsp_tools::nlft::NLFTError;
using WeissError = qsp_tools::weiss::WeissError;
#else
using NlftError = qsp_tools::nlft::Error;
using WeissError = qsp_tools::weiss::Error;
#endif

inline auto nlft_error_to_string(NlftError err) -> std::string {
	using enum NlftError;
	switch (err) {
		case InvalidInput:
			return "InvalidInput";
		case MultiplyFailed:
			return "MultiplyFailed";
		case SizeMismatch:
			return "SizeMismatch";
		case FftDomain:
			return "FftDomain";
		case ResourceLimit:
			return "ResourceLimit";
	}
	return "UnknownError";
}

inline auto polynomial_error_to_string(
		qsp_tools::polynomial::PolynomialError err) -> std::string {
	using enum qsp_tools::polynomial::PolynomialError;
	switch (err) {
		case SizeMismatch:
			return "SizeMismatch";
		case UnsupportedBasisConversion:
			return "UnsupportedBasisConversion";
		case NotLaurent:
			return "NotLaurent";
		case InvalidArgument:
			return "InvalidArgument";
		case InvalidBasisParameters:
			return "InvalidBasisParameters";
		case IncompatibleBasisParameters:
			return "IncompatibleBasisParameters";
		case ExponentRangeOverflow:
			return "ExponentRangeOverflow";
		case ResourceOverflow:
			return "ResourceOverflow";
		case AllocationFailure:
			return "AllocationFailure";
	}
	return "UnknownPolynomialError";
}

inline auto weiss_error_to_string(WeissError err) -> std::string {
	using enum WeissError;
	switch (err) {
		case InvalidConfiguration:
			return "InvalidConfiguration";
		case InvalidInterpolationInput:
			return "InvalidInterpolationInput";
		case NonFiniteInput:
			return "NonFiniteInput";
		case NonAnalyticPolynomial:
			return "NonAnalyticPolynomial";
		case InvalidPolynomial:
			return "InvalidPolynomial";
		case SupNormFailure:
			return "SupNormFailure";
		case InsufficientContractivityMargin:
			return "InsufficientContractivityMargin";
		case DirectedRoundingFailure:
			return "DirectedRoundingFailure";
		case OutwardArithmeticFailure:
			return "OutwardArithmeticFailure";
		case GridLimit:
			return "GridLimit";
		case WorkspaceLimit:
			return "WorkspaceLimit";
		case WorkLimit:
			return "WorkLimit";
		case ResourceOverflow:
			return "ResourceOverflow";
		case AllocationFailure:
			return "AllocationFailure";
		case NumericalInstability:
			return "NumericalInstability";
		case NotConverged:
			return "NotConverged";
	}
	return "UnknownError";
}

inline auto failed_completion_resource_evidence(WeissError error,
                                                double tolerance)
		-> CompletionResourceEvidence {
	auto admitted = std::optional<bool>{};
	switch (error) {
		case WeissError::NonFiniteInput:
		case WeissError::NonAnalyticPolynomial:
		case WeissError::InvalidPolynomial:
		case WeissError::InsufficientContractivityMargin:
			admitted = false;
			break;
		default:
			break;
	}
	return CompletionResourceEvidence{
			.policy_id = common_weiss_policy_id(tolerance),
			.admitted = admitted,
			.logical_work = std::nullopt,
			.work_limit = common_weiss_max_work,
			.workspace_limit_bytes = common_weiss_max_workspace_bytes};
}

inline auto failed_synthesis_resource_evidence(bool admission, double tolerance)
		-> CompletionResourceEvidence {
	return CompletionResourceEvidence{
			.policy_id = common_weiss_policy_id(tolerance),
			.admitted = admission ? std::optional<bool>{false} : std::nullopt,
			.logical_work = std::nullopt,
			.work_limit = common_weiss_max_work,
			.workspace_limit_bytes = common_weiss_max_workspace_bytes};
}

inline auto parse_basis_params(CorpusCase const& item)
		-> std::expected<qsp_tools::polynomial::BasisParams<double>, std::string> {
	using Params = qsp_tools::polynomial::BasisParams<double>;
	if (item.source_basis == "Hermite" && !item.source_parameters.empty()) {
		if (item.source_parameters[0] == 0.0) {
			return Params::hermite(
					qsp_tools::polynomial::HermiteConvention::Probabilists);
		}
		if (item.source_parameters[0] != 1.0) {
			return std::unexpected("invalid Hermite convention");
		}
		return Params::hermite(
				qsp_tools::polynomial::HermiteConvention::Physicists);
	}
	if (item.source_basis == "Laguerre") {
		return Params::laguerre(
							 item.source_parameters.empty() ? 0.0 : item.source_parameters[0])
		    .transform_error(
						[](auto) { return std::string{"invalid Laguerre alpha"}; });
	}
	if (item.source_basis == "Jacobi") {
		auto const alpha =
				item.source_parameters.empty() ? 0.0 : item.source_parameters[0];
		auto const beta =
				item.source_parameters.size() > 1 ? item.source_parameters[1] : 0.0;
		return Params::jacobi(alpha, beta).transform_error([](auto) {
			return std::string{"invalid Jacobi alpha or beta"};
		});
	}
	return Params{};
}

inline auto make_complex_coeffs(std::vector<double> const& real,
                                std::vector<double> const& imag)
		-> std::expected<Eigen::VectorX<scalar_type>, std::string> {
	if (real.size() != imag.size()) {
		return std::unexpected("mismatched real/imag coefficient arrays");
	}
	Eigen::VectorX<scalar_type> coeffs(static_cast<Eigen::Index>(real.size()));
	std::ranges::transform(
			std::views::iota(std::size_t{0}, real.size()), coeffs.begin(),
			[&](std::size_t i) { return scalar_type{real[i], imag[i]}; });
	return coeffs;
}

inline auto prepend_zeros(Eigen::VectorX<scalar_type> const& coeffs, int n)
		-> Eigen::VectorX<scalar_type> {
	if (n <= 0) {
		return coeffs;
	}
	Eigen::VectorX<scalar_type> padded(coeffs.size() + n);
	padded.setZero();
	padded.tail(coeffs.size()) = coeffs;
	return padded;
}

template <typename SourcePoly>
inline auto convert_basis_to_monomial(SourcePoly&& source_polynomial,
                                      std::string_view source_basis)
		-> std::expected<monomial_poly, std::string> {
	auto monomial_res =
			source_polynomial
					.template convert_to<qsp_tools::polynomial::Basis::Monomial>();
	if (!monomial_res) {
		return std::unexpected(
				fmt::format("{}->monomial conversion failed: {}", source_basis,
				            polynomial_error_to_string(monomial_res.error())));
	}
	return monomial_res.value();
}

inline auto build_case_polynomial(CorpusCase const& item, std::string_view mode)
		-> std::expected<poly_variant, std::string> {
	if (mode == "canonical") {
		auto coeffs = make_complex_coeffs(item.canonical_coefficients_real,
		                                  item.canonical_coefficients_imag);
		if (!coeffs) {
			return std::unexpected(coeffs.error());
		}
		if (item.canonical_minimum_order < 0) {
			return std::unexpected("canonical_minimum_order must be non-negative");
		}
		auto coeffs_adj = prepend_zeros(*coeffs, item.canonical_minimum_order);
		return poly_variant{monomial_poly{std::move(coeffs_adj), 0}};
	}

	if (mode != "native-basis") {
		return std::unexpected("mode must be canonical or native-basis");
	}

	auto coeffs = make_complex_coeffs(item.source_coefficients_real,
	                                  item.source_coefficients_imag);
	if (!coeffs) {
		return std::unexpected(coeffs.error());
	}
	auto params = parse_basis_params(item);
	if (!params) {
		return std::unexpected(params.error());
	}

	if (item.source_basis == "Monomial") {
		if (item.source_minimum_order < 0) {
			return std::unexpected(
					"monomial source_minimum_order must be non-negative");
		}
		auto coeffs_adj = prepend_zeros(*coeffs, item.source_minimum_order);
		return poly_variant{monomial_poly{std::move(coeffs_adj), 0, *params}};
	}
	if (item.source_basis == "Chebyshev") {
		if (item.source_minimum_order != 0) {
			return std::unexpected("chebyshev source_minimum_order must be zero");
		}
		auto monomial_res = convert_basis_to_monomial(
				chebyshev_poly{std::move(*coeffs), 0, *params}, "chebyshev");
		if (!monomial_res) {
			return std::unexpected(monomial_res.error());
		}
		return poly_variant{std::move(*monomial_res)};
	}
	if (item.source_basis == "Hermite") {
		if (item.source_minimum_order != 0) {
			return std::unexpected("hermite source_minimum_order must be zero");
		}
		auto monomial_res = convert_basis_to_monomial(
				hermite_poly{std::move(*coeffs), 0, *params}, "hermite");
		if (!monomial_res) {
			return std::unexpected(monomial_res.error());
		}
		return poly_variant{std::move(*monomial_res)};
	}
	if (item.source_basis == "Laguerre") {
		if (item.source_minimum_order != 0) {
			return std::unexpected("laguerre source_minimum_order must be zero");
		}
		auto monomial_res = convert_basis_to_monomial(
				laguerre_poly{std::move(*coeffs), 0, *params}, "laguerre");
		if (!monomial_res) {
			return std::unexpected(monomial_res.error());
		}
		return poly_variant{std::move(*monomial_res)};
	}
	if (item.source_basis == "Jacobi") {
		if (item.source_minimum_order != 0) {
			return std::unexpected("jacobi source_minimum_order must be zero");
		}
		auto monomial_res = convert_basis_to_monomial(
				jacobi_poly{std::move(*coeffs), 0, *params}, "jacobi");
		if (!monomial_res) {
			return std::unexpected(monomial_res.error());
		}
		return poly_variant{std::move(*monomial_res)};
	}
	if (item.source_basis == "Laurent") {
		return poly_variant{
				laurent_poly{std::move(*coeffs), item.source_minimum_order, *params}};
	}

	return std::unexpected("unsupported source_basis: " + item.source_basis);
}

inline auto to_laurent(poly_variant const& poly)
		-> std::expected<laurent_poly, std::string> {
	if (auto const* laurent = std::get_if<laurent_poly>(&poly)) {
		return *laurent;
	}
	auto const& monomial = std::get<monomial_poly>(poly);
	auto laurent_res =
			monomial.template convert_to<qsp_tools::polynomial::Basis::Laurent>();
	if (!laurent_res) {
		return std::unexpected("basis conversion failed: " +
		                       polynomial_error_to_string(laurent_res.error()));
	}
	return laurent_res.value();
}

inline auto canonicalize_scattering_target(laurent_poly target)
		-> std::expected<laurent_poly, std::string> {
	if (target.size() <= 0) {
		return std::unexpected("scattering target must not be empty");
	}
	auto const allocated_end = static_cast<std::int64_t>(target.offset()) +
	                           static_cast<std::int64_t>(target.size()) - 1;
	if (allocated_end < std::numeric_limits<int>::min() ||
	    allocated_end > std::numeric_limits<int>::max() ||
	    !target.coeffs_dense().allFinite()) {
		return std::unexpected("invalid scattering target support or coefficient");
	}

	auto const support_shift = target.offset();
	if (support_shift == std::numeric_limits<int>::min()) {
		return std::unexpected("scattering target support cannot be canonicalized");
	}
	if (support_shift != 0) {
		if (!target.try_shift(-support_shift)) {
			return std::unexpected(
					"scattering target support cannot be canonicalized");
		}
	}

	int active_size = target.size();
	while (active_size > 0 &&
	       target.coeffs_dense()[active_size - 1] == scalar_type{}) {
		--active_size;
	}
	if (active_size == 0) {
		return laurent_poly{Eigen::VectorX<scalar_type>::Zero(1), 0,
		                    target.params()};
	}
	if (active_size != target.size()) {
		return laurent_poly{target.coeffs_dense().head(active_size).eval(), 0,
		                    target.params()};
	}
	return target;
}

inline auto max_abs_diff(laurent_poly const& lhs, laurent_poly const& rhs)
		-> double {
	if (lhs.size() == 0 && rhs.size() == 0) {
		return 0.0;
	}
	auto const lhs_min = lhs.offset();
	auto const rhs_min = rhs.offset();
	auto const lhs_max =
			lhs.size() == 0 ? lhs_min - 1 : lhs.offset() + lhs.size() - 1;
	auto const rhs_max =
			rhs.size() == 0 ? rhs_min - 1 : rhs.offset() + rhs.size() - 1;

	auto const start = std::min(lhs_min, rhs_min);
	auto const stop = std::max(lhs_max, rhs_max);

	double max_val = 0.0;
	for (int k = start; k <= stop; ++k) {
		max_val = std::max(max_val, std::abs(lhs.at(k) - rhs.at(k)));
	}
	return max_val;
}

namespace api {

inline auto common_weiss_options() {
#if defined(QUEST_QSVT_BENCH_API_0_3)
	auto options = qsp_tools::weiss::WeissConfig{};
#else
	auto options = qsp_tools::weiss::Options{};
#endif
	options.max_iterations = common_weiss_max_iterations;
	options.max_grid_size = common_weiss_max_grid_size;
	options.max_workspace_bytes = common_weiss_max_workspace_bytes;
	options.max_work = common_weiss_max_work;
	// API 0.3 defaults to 2^30; the campaign deliberately overrides it to the
	// common cross-version cap encoded by the policy ID.
	return options;
}

inline auto complete(laurent_poly const& target, double tolerance) {
	auto const options = common_weiss_options();
#if defined(QUEST_QSVT_BENCH_API_0_3)
	return qsp_tools::weiss::completion(target, tolerance, options);
#else
	return qsp_tools::weiss::complete(target, tolerance, options);
#endif
}

#if !defined(QUEST_QSVT_BENCH_API_0_3)
template <typename Executor>
inline auto complete(Executor executor,
                     laurent_poly const& target,
                     double tolerance) {
	return qsp_tools::weiss::complete(std::move(executor), laurent_poly{target},
	                                  tolerance, common_weiss_options())
	    .get();
}
#endif

template <typename Report>
inline auto factor(Report const& report) -> laurent_poly const& {
#if defined(QUEST_QSVT_BENCH_API_0_3)
	return report.a();
#else
	return report.factor();
#endif
}

template <typename Report>
inline auto completion_resource_evidence(Report const& report, double tolerance)
		-> CompletionResourceEvidence {
#if defined(QUEST_QSVT_BENCH_API_0_3)
	auto const work = report.work();
#else
	auto const work = report.resources().work();
#endif
	return CompletionResourceEvidence{
			.policy_id = common_weiss_policy_id(tolerance),
			.admitted = true,
			.logical_work = static_cast<std::uint64_t>(work),
			.work_limit = common_weiss_max_work,
			.workspace_limit_bytes = common_weiss_max_workspace_bytes};
}

template <typename Reflection>
inline auto reflection_resource_evidence(Reflection const& reflection,
                                         double tolerance)
		-> CompletionResourceEvidence {
#if defined(QUEST_QSVT_BENCH_API_0_3)
	return completion_resource_evidence(reflection.completion_report(),
	                                    tolerance);
#else
	return completion_resource_evidence(reflection.completion, tolerance);
#endif
}

template <typename Factorization>
inline auto reflection_coefficients(Factorization const& result)
		-> std::vector<scalar_type> const& {
#if defined(QUEST_QSVT_BENCH_API_0_3)
	return result.gamma;
#else
	return result.reflection_coefficients;
#endif
}

template <typename Pair>
inline auto scattering_a(Pair const& result) -> laurent_poly const& {
#if defined(QUEST_QSVT_BENCH_API_0_3)
	return result.a_poly;
#else
	return result.a;
#endif
}

template <typename Pair>
inline auto scattering_b(Pair const& result) -> laurent_poly const& {
#if defined(QUEST_QSVT_BENCH_API_0_3)
	return result.b_poly;
#else
	return result.b;
#endif
}

#if defined(QUEST_QSVT_BENCH_API_0_3)
template <typename Solver, typename Poly>
inline auto synthesize_phases(Solver const& solver,
                              Poly const& poly,
                              SynthesisOptions<double> const& options) {
	return solver.synthesize_qsp(poly, options);
}

template <typename Solver, typename Poly>
inline auto synthesize_controls(Solver const& solver,
                                Poly const& poly,
                                SynthesisOptions<double> const& options) {
	return solver.synthesize_gqsp(poly, options);
}
#endif

template <typename Report>
inline auto phase_validation_tolerance(Report const& report) -> double {
#if defined(QUEST_QSVT_BENCH_API_0_3)
	return report.converted_chebyshev_phase_response_residual_upper_bound();
#else
	return report.tolerance();
#endif
}

template <typename Report>
inline auto solver_tolerance(Report const& report) -> double {
#if defined(QUEST_QSVT_BENCH_API_0_3)
	return report.requested_tolerance();
#else
	return report.tolerance();
#endif
}

template <typename Report>
inline auto synthesis_resource_evidence(Report const& report)
		-> CompletionResourceEvidence {
#if defined(QUEST_QSVT_BENCH_API_0_3)
	return completion_resource_evidence(report.reflection().completion_report(),
	                                    solver_tolerance(report));
#else
	return CompletionResourceEvidence{
			.policy_id = common_weiss_policy_id(report.tolerance()),
			.admitted = true,
			.logical_work =
					static_cast<std::uint64_t>(report.facts().completion_charged_work),
			.work_limit = common_weiss_max_work,
			.workspace_limit_bytes = common_weiss_max_workspace_bytes};
#endif
}

template <typename Reflection>
inline auto reflection_factor(Reflection const& reflection)
		-> laurent_poly const& {
#if defined(QUEST_QSVT_BENCH_API_0_3)
	return reflection.a();
#else
	return reflection.completion.factor();
#endif
}

template <typename Reflection>
inline auto reflection_target(Reflection const& reflection)
		-> laurent_poly const& {
#if defined(QUEST_QSVT_BENCH_API_0_3)
	return reflection.b();
#else
	return reflection.normalized_target;
#endif
}

template <typename Reflection>
inline auto reflection_report_coefficients(Reflection const& reflection)
		-> std::vector<scalar_type> const& {
#if defined(QUEST_QSVT_BENCH_API_0_3)
	return reflection.gamma();
#else
	return *reflection.reflection_coefficients;
#endif
}

template <typename Reflection>
inline auto reflection_support_shift(Reflection const& reflection) -> int {
#if defined(QUEST_QSVT_BENCH_API_0_3)
	return reflection.source_support_shift();
#else
	return reflection.original_support_shift;
#endif
}

}  // namespace api

#if !defined(QUEST_QSVT_BENCH_API_0_3)
inline auto pipeline_stage_name(qsp_tools::solvers::PipelineStage stage)
		-> std::string_view {
	using enum qsp_tools::solvers::PipelineStage;
	switch (stage) {
		case validation:
			return "validation";
		case approximation:
			return "approximation";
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

inline auto pipeline_infrastructure_name(
		qsp_tools::solvers::PipelineInfrastructureFailureKind kind)
		-> std::string_view {
	using enum qsp_tools::solvers::PipelineInfrastructureFailureKind;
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

template <typename Report>
inline auto candidate_execution_failure(Report const& report)
		-> std::optional<StageError> {
	namespace solvers = qsp_tools::solvers;
	if (!report.execution_failure())
		return std::nullopt;
	auto const& failure = *report.execution_failure();
	auto cause = std::visit(
			[](auto const& value) -> std::string {
				using Cause = std::remove_cvref_t<decltype(value)>;
				if constexpr (std::same_as<Cause,
				                           solvers::PipelineInfrastructureFailure>)
					return fmt::format("{}:{}:{}",
					                   pipeline_infrastructure_name(value.kind),
					                   value.requested, value.available);
				else if constexpr (std::same_as<Cause,
				                                solvers::direct_certificate::Failure>)
					return fmt::format("direct_certificate:{}",
					                   static_cast<unsigned>(value));
				else if constexpr (std::same_as<Cause, qsp_tools::nlft::Error>)
					return "nlft:" + nlft_error_to_string(value);
				else if constexpr (std::same_as<Cause, solvers::FastDiagnosticFailure>)
					return fmt::format("fast_diagnostic:{}",
					                   static_cast<unsigned>(value));
				else
					return fmt::format("analysis_scope:{}", static_cast<unsigned>(value));
			},
			failure.cause);
	// Preserve distinctions collapsed by the legacy cross-version retry label.
	auto code = [&] {
		using enum solvers::PipelineFailureCode;
		switch (failure.code) {
			case invalid_request:
				return std::string{"InvalidRequest"};
			case invalid_configuration:
				return std::string{"InvalidConfiguration"};
			case approximation_failure:
				return std::string{"ApproximationFailure"};
			case executor_failure:
				return std::string{"ExecutorFailure"};
			default:
				return qsp_error_to_string(failure.code);
		}
	}();
	return stage_error(
			fmt::format("pipeline.{}:{}", pipeline_stage_name(failure.location.stage),
			            failure.location.index),
			fmt::format("{}:{}", code, cause), false,
			api::synthesis_resource_evidence(report));
}
#endif

struct CanonicalTarget {
	laurent_poly target;
	int degree = 0;
};

struct CompletionState {
	laurent_poly target;
	laurent_poly factor;
	CompletionResourceEvidence resource_policy;
};

struct InverseState {
	// Keep completion operands outside the timed inverse result.  The frozen
	// adapters return only the inverse output, so retaining operand or evidence
	// copies here would measure harness work that is not part of inverse NLFT.
	std::vector<scalar_type> reflection_coefficients;
};

struct CompletedInverseState {
	CompletionState completion;
	InverseState inverse;
};

struct ScatteringState {
	laurent_poly factor;
	laurent_poly target;
};

template <typename Poly>
inline auto polynomial_from_exchange(exchange::Polynomial const& encoded)
		-> std::expected<Poly, StageError> {
	if (encoded.offset < std::numeric_limits<int>::min() ||
	    encoded.offset > std::numeric_limits<int>::max() ||
	    encoded.coefficients.size() >
	        static_cast<std::size_t>(std::numeric_limits<Eigen::Index>::max()) ||
	    encoded.coefficients.size() >
	        static_cast<std::size_t>(std::numeric_limits<int>::max())) {
		return std::unexpected(stage_error("input", "ExchangeShapeOverflow"));
	}
	auto coefficients = Eigen::VectorX<scalar_type>{
			static_cast<Eigen::Index>(encoded.coefficients.size())};
	std::ranges::copy(encoded.coefficients, coefficients.begin());
	auto created =
			Poly::create(std::move(coefficients), static_cast<int>(encoded.offset));
	if (!created || created->offset() != encoded.offset ||
	    created->size() != static_cast<int>(encoded.coefficients.size())) {
		return std::unexpected(stage_error("input", "ExchangeConstructionFailed"));
	}
	for (auto index = std::size_t{0}; index < encoded.coefficients.size();
	     ++index) {
		auto const actual =
				created->coeffs_dense()[static_cast<Eigen::Index>(index)];
		auto const expected = encoded.coefficients[index];
		if (std::bit_cast<std::uint64_t>(actual.real()) !=
		        std::bit_cast<std::uint64_t>(expected.real()) ||
		    std::bit_cast<std::uint64_t>(actual.imag()) !=
		        std::bit_cast<std::uint64_t>(expected.imag())) {
			return std::unexpected(stage_error("input", "ExchangeReadbackMismatch"));
		}
	}
	return std::move(*created);
}

inline auto laurent_from_exchange(exchange::Polynomial const& encoded)
		-> std::expected<laurent_poly, StageError> {
	return polynomial_from_exchange<laurent_poly>(encoded);
}

inline auto solver_from_exchange(exchange::SolverTarget const& encoded)
		-> std::expected<poly_variant, StageError> {
	auto polynomial = exchange::Polynomial{.offset = encoded.offset,
	                                       .coefficients = encoded.coefficients};
	if (encoded.basis == exchange::SolverBasis::Monomial) {
		return polynomial_from_exchange<monomial_poly>(polynomial)
		    .transform([](auto value) { return poly_variant{std::move(value)}; });
	}
	if (encoded.basis == exchange::SolverBasis::Laurent) {
		return polynomial_from_exchange<laurent_poly>(polynomial)
		    .transform([](auto value) { return poly_variant{std::move(value)}; });
	}
	return std::unexpected(stage_error("input", "UnsupportedSolverBasis"));
}

inline auto scattering_from_exchange(exchange::ScatteringPair const& encoded)
		-> std::expected<ScatteringState, StageError> {
	auto a = laurent_from_exchange(encoded.a);
	if (!a) {
		return std::unexpected(a.error());
	}
	auto b = laurent_from_exchange(encoded.b);
	if (!b) {
		return std::unexpected(b.error());
	}
	return ScatteringState{.factor = std::move(*a), .target = std::move(*b)};
}

inline auto prepare_target(poly_variant const& poly, int degree)
		-> std::expected<CanonicalTarget, StageError> {
	auto target = to_laurent(poly);
	if (!target) {
		return std::unexpected(stage_error("input", target.error()));
	}
	auto canonical = canonicalize_scattering_target(std::move(*target));
	if (!canonical) {
		return std::unexpected(stage_error("input", canonical.error()));
	}
	return CanonicalTarget{.target = std::move(*canonical), .degree = degree};
}

inline auto complete_target(CanonicalTarget const& prepared,
                            std::optional<double> tolerance = std::nullopt)
		-> std::expected<CompletionState, StageError> {
	auto const requested_tolerance =
			tolerance.value_or(recommended_tolerance(prepared.degree));
	auto completion = api::complete(prepared.target, requested_tolerance);
	if (!completion) {
		auto const admission = completion.error() == WeissError::InvalidPolynomial;
		return std::unexpected(
				stage_error(admission ? "admission" : "completion",
				            weiss_error_to_string(completion.error()), admission,
				            failed_completion_resource_evidence(completion.error(),
				                                                requested_tolerance)));
	}
	return CompletionState{.target = prepared.target,
	                       .factor = api::factor(*completion),
	                       .resource_policy = api::completion_resource_evidence(
														 *completion, requested_tolerance)};
}

#if !defined(QUEST_QSVT_BENCH_API_0_3)
template <typename Executor>
inline auto complete_target(Executor executor,
                            CanonicalTarget const& prepared,
                            std::optional<double> tolerance = std::nullopt)
		-> std::expected<CompletionState, StageError> {
	auto const requested_tolerance =
			tolerance.value_or(recommended_tolerance(prepared.degree));
	auto completion =
			api::complete(std::move(executor), prepared.target, requested_tolerance);
	if (!completion) {
		auto const admission = completion.error() == WeissError::InvalidPolynomial;
		return std::unexpected(
				stage_error(admission ? "admission" : "completion",
				            weiss_error_to_string(completion.error()), admission,
				            failed_completion_resource_evidence(completion.error(),
				                                                requested_tolerance)));
	}
	return CompletionState{.target = prepared.target,
	                       .factor = api::factor(*completion),
	                       .resource_policy = api::completion_resource_evidence(
														 *completion, requested_tolerance)};
}
#endif

inline auto inverse_from_completion(CompletionState const& completion)
		-> std::expected<InverseState, StageError> {
	auto inverse =
			qsp_tools::nlft::inverse_transform(completion.factor, completion.target);
	if (!inverse) {
		return std::unexpected(stage_error("inverse",
		                                   nlft_error_to_string(inverse.error()),
		                                   false, completion.resource_policy));
	}
	return InverseState{
			.reflection_coefficients = api::reflection_coefficients(*inverse),
	};
}

#if !defined(QUEST_QSVT_BENCH_API_0_3)
template <typename Executor>
inline auto inverse_from_completion(Executor executor,
                                    CompletionState const& completion)
		-> std::expected<InverseState, StageError> {
	auto inverse = qsp_tools::nlft::inverse_transform(
										 std::move(executor), laurent_poly{completion.factor},
										 laurent_poly{completion.target})
	                   .get();
	if (!inverse) {
		return std::unexpected(stage_error("inverse",
		                                   nlft_error_to_string(inverse.error()),
		                                   false, completion.resource_policy));
	}
	return InverseState{
			.reflection_coefficients = api::reflection_coefficients(*inverse),
	};
}
#endif

inline auto complete_and_inverse(CanonicalTarget const& target)
		-> std::expected<CompletedInverseState, StageError> {
	auto completion = complete_target(target);
	if (!completion) {
		return std::unexpected(completion.error());
	}
	auto inverse = inverse_from_completion(*completion);
	if (!inverse) {
		return std::unexpected(inverse.error());
	}
	return CompletedInverseState{.completion = std::move(*completion),
	                             .inverse = std::move(*inverse)};
}

inline auto exact_dyadic_gamma(int degree) -> std::vector<scalar_type> {
	auto const count = static_cast<std::size_t>(std::max(degree + 1, 1));
	auto gamma = std::vector<scalar_type>(count);
	std::ranges::transform(
			std::views::iota(std::size_t{0}, count), gamma.begin(), [](auto index) {
				auto const real_numerator = static_cast<int>(index % 5) - 2;
				auto const imag_numerator = static_cast<int>((index * 3) % 5) - 2;
				return scalar_type{std::ldexp(static_cast<double>(real_numerator), -8),
				                   std::ldexp(static_cast<double>(imag_numerator), -9)};
			});
	return gamma;
}

inline auto forward_from_gamma(std::vector<scalar_type> const& gamma)
		-> std::expected<ScatteringState, StageError> {
	// The frozen adapters forward their existing vector directly.  Keep this
	// wrapper equally allocation-free so the timed forward scope contains only
	// the production transform.
	auto forward = qsp_tools::nlft::forward_transform(gamma);
	if (!forward) {
		return std::unexpected(stage_error(
				"forward",
				"forward_transform:" + nlft_error_to_string(forward.error())));
	}
	return ScatteringState{.factor = api::scattering_a(*forward),
	                       .target = api::scattering_b(*forward)};
}

#if !defined(QUEST_QSVT_BENCH_API_0_3)
template <typename Executor>
inline auto forward_from_gamma(Executor executor,
                               std::vector<scalar_type> const& gamma)
		-> std::expected<ScatteringState, StageError> {
	auto forward = qsp_tools::nlft::forward_transform(
										 std::move(executor), std::vector<scalar_type>{gamma})
	                   .get();
	if (!forward) {
		return std::unexpected(stage_error(
				"forward",
				"forward_transform:" + nlft_error_to_string(forward.error())));
	}
	return ScatteringState{.factor = api::scattering_a(*forward),
	                       .target = api::scattering_b(*forward)};
}
#endif

inline auto forward_from_inverse(InverseState const& state)
		-> std::expected<ScatteringState, StageError> {
	return forward_from_gamma(state.reflection_coefficients);
}

inline auto validate_forward_fixture(ScatteringState const& reference,
                                     ScatteringState const& actual,
                                     std::size_t gamma_count,
                                     ForwardReferenceRole reference_role)
		-> std::expected<BenchMetrics, StageError> {
	if (reference_role != ForwardReferenceRole::MathematicalOracle &&
	    reference_role != ForwardReferenceRole::RegressionReference) {
		return std::unexpected(
				stage_error("validation", "forward_reference_role_invalid"));
	}
	if (!finite_complex_coefficients(reference.factor.coeffs_dense()) ||
	    !finite_complex_coefficients(reference.target.coeffs_dense()) ||
	    !finite_complex_coefficients(actual.factor.coeffs_dense()) ||
	    !finite_complex_coefficients(actual.target.coeffs_dense())) {
		return std::unexpected(
				stage_error("validation", "forward_fixture_nonfinite"));
	}
	auto const error = std::max(max_abs_diff(reference.factor, actual.factor),
	                            max_abs_diff(reference.target, actual.target));
	if (!std::isfinite(error)) {
		return std::unexpected(
				stage_error("validation", "forward_fixture_nonfinite"));
	}
	return BenchMetrics{.completion_error_l2 = std::nullopt,
	                    .inlft_error_l2 = std::nullopt,
	                    .inlft_error_linf = std::nullopt,
	                    .forward_error_linf = error,
	                    .forward_reference_role = reference_role,
	                    .gamma_count = gamma_count,
	                    .solver_response_linf = std::nullopt};
}

inline auto validate_roundtrip(CompletionState const& completion,
                               InverseState const& state,
                               ScatteringState const& forward)
		-> std::expected<BenchMetrics, StageError> {
	auto aa = completion.factor * completion.factor.conjugate();
	if (!aa) {
		return std::unexpected(stage_error(
				"validation", "a*a*:" + polynomial_error_to_string(aa.error())));
	}
	auto bb = completion.target * completion.target.conjugate();
	if (!bb) {
		return std::unexpected(stage_error(
				"validation", "b*b*:" + polynomial_error_to_string(bb.error())));
	}
	auto const one = laurent_poly{{scalar_type{1.0, 0.0}}, 0};
	auto completion_residual =
			std::move(aa)
					.and_then([&bb](auto const& factor_product) {
						return std::move(bb).and_then(
								[&factor_product](auto const& target_product) {
									return factor_product + target_product;
								});
					})
					.and_then([&one](auto const& sum) { return sum - one; });
	if (!completion_residual) {
		return std::unexpected(stage_error(
				"validation",
				"completion_arithmetic:" +
						polynomial_error_to_string(completion_residual.error())));
	}
	auto a_difference = forward.factor - completion.factor;
	auto b_difference = forward.target - completion.target;
	if (!a_difference || !b_difference) {
		return std::unexpected(
				stage_error("validation", "forward_roundtrip_arithmetic"));
	}
	return BenchMetrics{
			.completion_error_l2 = std::abs(completion_residual->l2_norm()),
			.inlft_error_l2 =
					std::abs(a_difference->l2_norm()) + std::abs(b_difference->l2_norm()),
			.inlft_error_linf =
					std::max(max_abs_diff(completion.factor, forward.factor),
					         max_abs_diff(completion.target, forward.target)),
			.forward_error_linf = std::nullopt,
			.forward_reference_role = std::nullopt,
			.gamma_count = state.reflection_coefficients.size(),
			.solver_response_linf = std::nullopt,
	};
}

inline auto validate_roundtrip(CompletedInverseState const& state,
                               ScatteringState const& forward)
		-> std::expected<BenchMetrics, StageError> {
	return validate_roundtrip(state.completion, state.inverse, forward);
}

inline auto validate_roundtrip(CompletionState const& completion,
                               InverseState const& state)
		-> std::expected<BenchMetrics, StageError> {
	auto forward = forward_from_inverse(state);
	if (!forward) {
		return std::unexpected(forward.error());
	}
	return validate_roundtrip(completion, state, *forward);
}

inline auto validate_roundtrip(CompletedInverseState const& state)
		-> std::expected<BenchMetrics, StageError> {
	return validate_roundtrip(state.completion, state.inverse);
}

inline auto compute_kernel_metrics(
		poly_variant const& poly,
		int degree,
		std::optional<double> tol_override = std::nullopt)
		-> std::expected<BenchMetrics, StageError> {
	auto target = prepare_target(poly, degree);
	if (!target) {
		return std::unexpected(target.error());
	}
	auto completion = complete_target(*target, tol_override);
	if (!completion) {
		return std::unexpected(completion.error());
	}
	auto inverse = inverse_from_completion(*completion);
	if (!inverse) {
		return std::unexpected(inverse.error());
	}
	return validate_roundtrip(*completion, *inverse);
}

inline auto wx_signal(double x) -> Eigen::Matrix2cd {
	auto const sine = std::sqrt(std::max(0.0, 1.0 - x * x));
	return (Eigen::Matrix2cd{} << x, scalar_type{0.0, sine},
	        scalar_type{0.0, sine}, x)
	    .finished();
}

inline auto z_phase(double phase) -> Eigen::Matrix2cd {
	return (Eigen::Matrix2cd{} << std::exp(scalar_type{0.0, phase}), 0.0, 0.0,
	        std::exp(scalar_type{0.0, -phase}))
	    .finished();
}

inline auto evaluate_phase_sequence(std::span<double const> phases, double x)
		-> std::optional<Eigen::Matrix2cd> {
	if (phases.empty()) {
		return std::nullopt;
	}
	auto sequence = z_phase(phases.front());
	auto const signal = wx_signal(x);
	for (std::size_t index = 1; index < phases.size(); ++index) {
		sequence = (sequence * signal * z_phase(phases[index])).eval();
	}
	return sequence;
}

inline auto evaluate_control_sequence(
		std::vector<Eigen::Matrix2cd> const& controls,
		scalar_type z) -> std::optional<Eigen::Matrix2cd> {
	if (controls.empty()) {
		return std::nullopt;
	}
	auto sequence = controls.front();
	auto const signal = (Eigen::Matrix2cd{} << z, 0.0, 0.0, 1.0).finished();
	for (std::size_t index = 1; index < controls.size(); ++index) {
		sequence = (sequence * signal * controls[index]).eval();
	}
	return sequence;
}

inline auto evaluate(poly_variant const& poly, scalar_type point)
		-> scalar_type {
	return std::visit([&](auto const& value) { return value.evaluate(point); },
	                  poly);
}

inline auto evaluate(laurent_poly const& poly, scalar_type point)
		-> scalar_type {
	return poly.evaluate(point);
}

inline auto response_roundoff(std::size_t count) -> double {
	return 256.0 * static_cast<double>(count + 1) *
	       std::numeric_limits<double>::epsilon();
}

inline auto validate_phase_response(std::span<double const> phases,
                                    poly_variant const& poly,
                                    double tolerance)
		-> std::expected<double, StageError> {
	if (!std::isfinite(tolerance) || tolerance < 0.0 || phases.empty()) {
		return std::unexpected(stage_error("validation", "invalid_phase_response"));
	}
	auto maximum = 0.0;
	for (int sample = 0; sample <= 64; ++sample) {
		auto const x = -1.0 + 2.0 * static_cast<double>(sample) / 64.0;
		auto const sequence = evaluate_phase_sequence(phases, x);
		if (!sequence) {
			return std::unexpected(stage_error("validation", "empty_phase_sequence"));
		}
		auto const target = std::real(evaluate(poly, scalar_type{x, 0.0}));
		maximum =
				std::max(maximum, std::abs(std::imag((*sequence)(0, 0)) - target));
	}
	auto const allowed = tolerance + response_roundoff(phases.size());
	if (!std::isfinite(maximum) || maximum > allowed) {
		return std::unexpected(
				stage_error("validation", "phase_response_mismatch"));
	}
	return maximum;
}

template <typename Target>
inline auto validate_control_response(
		std::vector<Eigen::Matrix2cd> const& controls,
		Target const& target,
		double tolerance) -> std::expected<double, StageError> {
	if (!std::isfinite(tolerance) || tolerance < 0.0 || controls.empty()) {
		return std::unexpected(
				stage_error("validation", "invalid_control_response"));
	}
	auto maximum = 0.0;
	for (int sample = 0; sample < 64; ++sample) {
		auto const angle =
				2.0 * std::numbers::pi * (static_cast<double>(sample) + 0.5) / 64.0;
		auto const z = std::exp(scalar_type{0.0, angle});
		auto const sequence = evaluate_control_sequence(controls, z);
		if (!sequence) {
			return std::unexpected(
					stage_error("validation", "empty_control_sequence"));
		}
		maximum =
				std::max(maximum, std::abs((*sequence)(0, 0) - evaluate(target, z)));
	}
	auto const allowed =
			std::max(tolerance, 5.0e-8) + response_roundoff(controls.size());
	if (!std::isfinite(maximum) || maximum > allowed) {
		return std::unexpected(
				stage_error("validation", "control_response_mismatch"));
	}
	return maximum;
}

#if defined(QUEST_QSVT_BENCH_API_0_3)
template <typename Report>
inline auto reflection_state(Report const& report) -> CompletedInverseState {
	auto const& reflection = report.reflection();
	auto const resource = api::reflection_resource_evidence(
			reflection, api::solver_tolerance(report));
	return CompletedInverseState{
			.completion = {.target = api::reflection_target(reflection),
			               .factor = api::reflection_factor(reflection),
			               .resource_policy = resource},
			.inverse = {.reflection_coefficients =
			                api::reflection_report_coefficients(reflection)}};
}

#endif

inline auto validate_phase_report(PhaseReport const& report,
                                  poly_variant const& poly)
		-> std::expected<double, StageError> {
#if !defined(QUEST_QSVT_BENCH_API_0_3)
	if (auto failure = candidate_execution_failure(report))
		return std::unexpected(std::move(*failure));
#endif
	auto const& values = report.phases().values();
	auto response =
			validate_phase_response(std::span<double const>{values}, poly,
			                        api::phase_validation_tolerance(report));
	if (!response) {
		return std::unexpected(response.error());
	}
#if defined(QUEST_QSVT_BENCH_API_0_3)
	auto gamma = std::vector<scalar_type>{};
	gamma.reserve(values.size());
	std::ranges::transform(values, std::back_inserter(gamma), [](double phase) {
		return scalar_type{std::tan(phase), 0.0};
	});
	auto reconstructed = qsp_tools::nlft::forward_transform(gamma);
	if (!reconstructed) {
		return std::unexpected(stage_error(
				"validation",
				"phase_forward:" + nlft_error_to_string(reconstructed.error())));
	}
	auto const error = max_abs_diff(api::reflection_target(report.reflection()),
	                                api::scattering_b(*reconstructed));
	if (!std::isfinite(error) || error > api::phase_validation_tolerance(report) +
	                                         response_roundoff(values.size())) {
		return std::unexpected(
				stage_error("validation", "phase_coefficient_mismatch"));
	}
#endif
	return *response;
}

inline auto validate_control_sequence(
		qsp_tools::solvers::GQSPControlSequence<double> sequence)
		-> std::expected<void, StageError> {
	auto admitted = qsvt_tools::GQSVTControls::direct(std::move(sequence));
	if (!admitted) {
		return std::unexpected(
				stage_error("validation",
				            fmt::format("control_admission:{}",
				                        static_cast<unsigned>(admitted.error().code))));
	}
	return {};
}

inline auto validate_control_report(ControlReport const& report,
                                    poly_variant const& poly)
		-> std::expected<double, StageError> {
#if !defined(QUEST_QSVT_BENCH_API_0_3)
	if (auto failure = candidate_execution_failure(report))
		return std::unexpected(std::move(*failure));
#endif
#if defined(QUEST_QSVT_BENCH_API_0_3)
	auto intended = to_laurent(poly);
	if (!intended) {
		return std::unexpected(stage_error("validation", intended.error()));
	}
	auto const& actual_target = api::reflection_target(report.reflection());
	if (api::reflection_support_shift(report.reflection()) != 0 ||
	    actual_target.offset() != intended->offset() ||
	    actual_target.size() != intended->size() ||
	    max_abs_diff(actual_target, *intended) != 0.0) {
		return std::unexpected(
				stage_error("validation", "control_target_mismatch"));
	}
#else
	// The control route lifts non-Laurent Chebyshev coefficients analytically
	// to the circle. Construct that interpretation outside the timed graph;
	// sampled matrix action below remains independent of synthesis evidence.
	auto intended = std::visit(
			[](auto const& source) -> std::expected<laurent_poly, StageError> {
				using Source = std::remove_cvref_t<decltype(source)>;
				if constexpr (std::same_as<Source, laurent_poly>) {
					return source;
				} else {
					auto converted = source.template convert_to<
							qsp_tools::polynomial::Basis::Chebyshev>();
					if (!converted)
						return std::unexpected(
								stage_error("validation",
								            "control_basis_conversion:" +
								                polynomial_error_to_string(converted.error())));
					if (converted->size() == 0)
						return laurent_poly{{scalar_type{}}, 0};
					return laurent_poly{converted->coeffs_dense(), 0};
				}
			},
			poly);
	if (!intended)
		return std::unexpected(intended.error());
#endif
	auto admitted = validate_control_sequence(report.controls());
	if (!admitted) {
		return std::unexpected(admitted.error());
	}
	auto response = validate_control_response(report.controls().gates,
#if defined(QUEST_QSVT_BENCH_API_0_3)
	                                          poly,
#else
	                                          *intended,
#endif
	                                          api::solver_tolerance(report));
	if (!response) {
		return std::unexpected(response.error());
	}
	return *response;
}

#if !defined(QUEST_QSVT_BENCH_API_0_3)
inline auto candidate_synthesis_options(
		int degree,
		std::optional<SynthesisOptions<double>> override = std::nullopt)
		-> SynthesisOptions<double> {
	if (override) {
		return std::move(*override);
	}

	auto const tolerance = recommended_tolerance(degree);
	return SynthesisOptions<double>{
			.projection_tolerance = tolerance,
			.completion_tolerance = tolerance,
			.preparation = {.max_coefficients = common_weiss_max_grid_size,
			                .max_workspace_bytes = common_weiss_max_workspace_bytes,
			                .max_work = common_weiss_max_work},
			.norm = {.max_grid_size = common_weiss_max_grid_size,
			         .max_workspace_bytes = common_weiss_max_workspace_bytes,
			         .max_work = common_weiss_max_work},
			.completion = {.max_iterations = common_weiss_max_iterations,
			               .max_grid_size = common_weiss_max_grid_size,
			               .max_workspace_bytes = common_weiss_max_workspace_bytes,
			               .max_work = common_weiss_max_work},
			.lowering = {.max_workspace_bytes = common_weiss_max_workspace_bytes,
			             .max_work = common_weiss_max_work}};
}

template <qsp_tools::solvers::PipelineRoute Route>
using CandidateReport =
		std::conditional_t<Route == qsp_tools::solvers::PipelineRoute::phases,
		                   PhaseReport,
		                   ControlReport>;

template <qsp_tools::solvers::PipelineRoute Route, typename Executor>
inline auto run_candidate_solver_once(Executor executor,
                                      poly_variant const& poly,
                                      SynthesisOptions<double> const& options)
		-> std::expected<CandidateReport<Route>, StageError> {
	// Request construction and the caller-owned graph root form the candidate's
	// full-pipeline timing boundary; validation remains a separate harness step.
	return std::visit(
			[executor = std::move(executor), &options](auto const& polynomial)
					-> std::expected<CandidateReport<Route>, StageError> {
				auto request = [&]() {
					if constexpr (Route == qsp_tools::solvers::PipelineRoute::phases) {
						return qsp_tools::solvers::make_polynomial_phase_request(polynomial,
						                                                         options);
					} else {
						return qsp_tools::solvers::make_polynomial_control_request(
								polynomial, options);
					}
				}();
				if (!request) {
					return std::unexpected(stage_error(
							"synthesis", qsp_error_to_string(request.error().code()), false,
							failed_synthesis_resource_evidence(
									false, options.completion_tolerance)));
				}

				auto result =
						qsp_tools::solvers::run_qsp(executor, std::move(*request));
				if (!result) {
					auto const admission =
							result.error().code() ==
							qsp_tools::solvers::PipelineFailureCode::non_contractive_target;
					return std::unexpected(
							stage_error(admission ? "admission" : "synthesis",
							            qsp_error_to_string(result.error().code()), admission,
							            failed_synthesis_resource_evidence(
															admission, options.completion_tolerance)));
				}

				auto report = CandidateReport<Route>{std::move(*result),
				                                     options.completion_tolerance};
				if (auto failure = candidate_execution_failure(report))
					return std::unexpected(std::move(*failure));
				return report;
			},
			poly);
}
#endif

#if !defined(QUEST_QSVT_BENCH_API_0_3)
template <typename Executor>
inline auto run_solver_once(
		Executor executor,
		poly_variant const& poly,
		int degree,
		std::optional<SynthesisOptions<double>> params_override = std::nullopt)
		-> std::expected<ControlReport, StageError> {
	return run_candidate_solver_once<qsp_tools::solvers::PipelineRoute::controls>(
			std::move(executor), poly,
			candidate_synthesis_options(degree, std::move(params_override)));
}

template <typename Executor>
inline auto run_phase_solver_once(
		Executor executor,
		poly_variant const& poly,
		int degree,
		std::optional<SynthesisOptions<double>> params_override = std::nullopt)
		-> std::expected<PhaseReport, StageError> {
	return run_candidate_solver_once<qsp_tools::solvers::PipelineRoute::phases>(
			std::move(executor), poly,
			candidate_synthesis_options(degree, std::move(params_override)));
}
#endif

inline auto run_solver_once(
		poly_variant const& poly,
		int degree,
		std::optional<SynthesisOptions<double>> params_override = std::nullopt)
		-> std::expected<ControlReport, StageError> {
#if defined(QUEST_QSVT_BENCH_API_0_3)
	auto solver = qsp_tools::solvers::NLFTSolver<scalar_type>{};
	auto params = params_override.value_or(SynthesisOptions<double>{});
	if (!params_override.has_value()) {
		params.tolerance = recommended_tolerance(degree);
		params.max_iterations = static_cast<decltype(params.max_iterations)>(
				common_weiss_max_iterations);
		params.max_grid_size = common_weiss_max_grid_size;
		params.max_workspace_bytes = common_weiss_max_workspace_bytes;
		params.max_work = common_weiss_max_work;
	}

	auto controls_res = std::visit(
			[&](auto const& p) {
				return api::synthesize_controls(solver, p, params);
			},
			poly);
	if (!controls_res) {
		auto const admission =
				controls_res.error() == SynthesisError::InvalidPolynomialNonContractive;
		return std::unexpected(stage_error(
				admission ? "admission" : "synthesis",
				qsp_error_to_string(controls_res.error()), admission,
				failed_synthesis_resource_evidence(admission, params.tolerance)));
	}
	return std::move(*controls_res);
#else
	return run_solver_once(hpx::execution::sequenced_executor{}, poly, degree,
	                       std::move(params_override));
#endif
}

inline auto run_phase_solver_once(
		poly_variant const& poly,
		int degree,
		std::optional<SynthesisOptions<double>> params_override = std::nullopt)
		-> std::expected<PhaseReport, StageError> {
#if defined(QUEST_QSVT_BENCH_API_0_3)
	auto solver = qsp_tools::solvers::NLFTSolver<scalar_type>{};
	auto params = params_override.value_or(SynthesisOptions<double>{});
	if (!params_override.has_value()) {
		params.tolerance = recommended_tolerance(degree);
		params.max_iterations = static_cast<decltype(params.max_iterations)>(
				common_weiss_max_iterations);
		params.max_grid_size = common_weiss_max_grid_size;
		params.max_workspace_bytes = common_weiss_max_workspace_bytes;
		params.max_work = common_weiss_max_work;
	}
	auto phases = std::visit(
			[&](auto const& p) { return api::synthesize_phases(solver, p, params); },
			poly);
	if (!phases) {
		auto const admission =
				phases.error() == SynthesisError::InvalidPolynomialNonContractive;
		return std::unexpected(stage_error(
				admission ? "admission" : "synthesis",
				qsp_error_to_string(phases.error()), admission,
				failed_synthesis_resource_evidence(admission, params.tolerance)));
	}
	return std::move(*phases);
#else
	return run_phase_solver_once(hpx::execution::sequenced_executor{}, poly,
	                             degree, std::move(params_override));
#endif
}

}  // namespace test::nlft_bench
