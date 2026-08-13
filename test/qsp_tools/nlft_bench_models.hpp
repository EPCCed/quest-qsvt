#pragma once

#include <algorithm>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <map>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include <Eigen/Eigen>

#include "formatter.hpp"
#include "nlft.hpp"
#include "polynomial.hpp"
#include "qsp_solver.hpp"
#include "weiss.hpp"

namespace test::nlft_bench {

using scalar_type = std::complex<double>;
using monomial_poly = qsp_tools::polynomial::Monomial<scalar_type>;
using chebyshev_poly = qsp_tools::polynomial::Chebyshev<scalar_type>;
using hermite_poly = qsp_tools::polynomial::Hermite<scalar_type>;
using laguerre_poly = qsp_tools::polynomial::Laguerre<scalar_type>;
using jacobi_poly = qsp_tools::polynomial::Jacobi<scalar_type>;
using laurent_poly = qsp_tools::polynomial::Laurent<scalar_type>;

using poly_variant = std::variant<monomial_poly, laurent_poly>;

struct CorpusCase {
	std::string case_id;
	std::string family;
	std::string source_basis;
	std::vector<double> source_parameters;
	int source_minimum_order = 0;
	std::vector<double> source_coefficients_real;
	std::vector<double> source_coefficients_imag;
	std::vector<double> canonical_coefficients_real;
	std::vector<double> canonical_coefficients_imag;
	int canonical_minimum_order = 0;
	int degree = 0;
	double eta_target = 0.5;
	double sup_norm_estimate = 0.0;
	std::vector<std::string> tags;
};

struct BenchMetrics {
	double completion_error_l2 = 0.0;
	double inlft_error_l2 = 0.0;
	double inlft_error_linf = 0.0;
	std::size_t gamma_count = 0;
};

#if defined(QUEST_QSVT_BENCH_API_0_3)
using SynthesisError = qsp_tools::solvers::QSPError;
template <typename Real>
using SynthesisOptions = qsp_tools::solvers::QSPParams<Real>;
#else
using SynthesisError = qsp_tools::solvers::SynthesisError;
template <typename Real>
using SynthesisOptions = qsp_tools::solvers::SynthesisOptions<Real>;
#endif

inline auto qsp_error_to_string(SynthesisError err) -> std::string {
	using enum SynthesisError;
	switch (err) {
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

inline auto recommended_tolerance(int degree) -> double {
	return degree <= 10000 ? 1e-12 : 1e-10;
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

inline auto complete(laurent_poly const& target, double tolerance) {
#if defined(QUEST_QSVT_BENCH_API_0_3)
	return qsp_tools::weiss::completion(target, tolerance);
#else
	return qsp_tools::weiss::complete(target, tolerance);
#endif
}

template <typename Report>
inline auto factor(Report const& report) -> laurent_poly const& {
#if defined(QUEST_QSVT_BENCH_API_0_3)
	return report.a();
#else
	return report.factor();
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

template <typename Solver, typename Poly>
inline auto synthesize_phases(Solver const& solver,
                              Poly const& poly,
                              SynthesisOptions<double> const& options) {
#if defined(QUEST_QSVT_BENCH_API_0_3)
	return solver.synthesize_qsp(poly, options);
#else
	return solver.synthesize_phases(poly, options);
#endif
}

template <typename Solver, typename Poly>
inline auto synthesize_controls(Solver const& solver,
                                Poly const& poly,
                                SynthesisOptions<double> const& options) {
#if defined(QUEST_QSVT_BENCH_API_0_3)
	return solver.synthesize_gqsp(poly, options);
#else
	return solver.synthesize_controls(poly, options);
#endif
}

}  // namespace api

struct CanonicalTarget {
	laurent_poly target;
	int degree = 0;
};

struct CompletionState {
	laurent_poly target;
	laurent_poly factor;
};

struct InverseState {
	laurent_poly target;
	laurent_poly factor;
	std::vector<scalar_type> reflection_coefficients;
};

inline auto prepare_target(poly_variant const& poly, int degree)
		-> std::expected<CanonicalTarget, std::string> {
	auto target = to_laurent(poly);
	if (!target) {
		return std::unexpected(target.error());
	}
	auto canonical = canonicalize_scattering_target(std::move(*target));
	if (!canonical) {
		return std::unexpected(canonical.error());
	}
	return CanonicalTarget{.target = std::move(*canonical), .degree = degree};
}

inline auto complete_target(CanonicalTarget const& prepared,
                            std::optional<double> tolerance = std::nullopt)
		-> std::expected<CompletionState, std::string> {
	auto completion =
			api::complete(prepared.target,
	                  tolerance.value_or(recommended_tolerance(prepared.degree)));
	if (!completion) {
		return std::unexpected("weiss completion failed: " +
		                       weiss_error_to_string(completion.error()));
	}
	return CompletionState{.target = prepared.target,
	                       .factor = api::factor(*completion)};
}

inline auto inverse_from_completion(CompletionState const& completion)
		-> std::expected<InverseState, std::string> {
	auto inverse =
			qsp_tools::nlft::inverse_transform(completion.factor, completion.target);
	if (!inverse) {
		return std::unexpected("inverse_transform failed: " +
		                       nlft_error_to_string(inverse.error()));
	}
	return InverseState{
			.target = completion.target,
			.factor = completion.factor,
			.reflection_coefficients = api::reflection_coefficients(*inverse),
	};
}

inline auto complete_and_inverse(CanonicalTarget const& target)
		-> std::expected<InverseState, std::string> {
	auto completion = complete_target(target);
	if (!completion) {
		return std::unexpected(completion.error());
	}
	return inverse_from_completion(*completion);
}

inline auto validate_roundtrip(InverseState const& state)
		-> std::expected<BenchMetrics, std::string> {
	auto aa = state.factor * state.factor.conjugate();
	if (!aa) {
		return std::unexpected("a*a* multiply failed: " +
		                       polynomial_error_to_string(aa.error()));
	}
	auto bb = state.target * state.target.conjugate();
	if (!bb) {
		return std::unexpected("b*b* multiply failed: " +
		                       polynomial_error_to_string(bb.error()));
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
		return std::unexpected(
				"completion arithmetic failed: " +
				polynomial_error_to_string(completion_residual.error()));
	}

	auto forward =
			qsp_tools::nlft::forward_transform(state.reflection_coefficients);
	if (!forward) {
		return std::unexpected("forward_transform failed: " +
		                       nlft_error_to_string(forward.error()));
	}
	auto const& reconstructed_a = api::scattering_a(*forward);
	auto const& reconstructed_b = api::scattering_b(*forward);
	auto a_difference = reconstructed_a - state.factor;
	auto b_difference = reconstructed_b - state.target;
	if (!a_difference || !b_difference) {
		return std::unexpected("forward roundtrip arithmetic failed");
	}
	return BenchMetrics{
			.completion_error_l2 = std::abs(completion_residual->l2_norm()),
			.inlft_error_l2 =
					std::abs(a_difference->l2_norm()) + std::abs(b_difference->l2_norm()),
			.inlft_error_linf = std::max(max_abs_diff(state.factor, reconstructed_a),
	                                 max_abs_diff(state.target, reconstructed_b)),
			.gamma_count = state.reflection_coefficients.size(),
	};
}

inline auto compute_kernel_metrics(
		poly_variant const& poly,
		int degree,
		std::optional<double> tol_override = std::nullopt)
		-> std::expected<BenchMetrics, std::string> {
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
	return validate_roundtrip(*inverse);
}

inline auto run_solver_once(
		poly_variant const& poly,
		int degree,
		std::optional<SynthesisOptions<double>> params_override = std::nullopt)
		-> std::expected<std::size_t, std::string> {
	auto solver = qsp_tools::solvers::NLFTSolver<scalar_type>{};
	auto params = params_override.value_or(SynthesisOptions<double>{});
	if (!params_override.has_value()) {
		params.tolerance = recommended_tolerance(degree);
	}

	auto controls_res = std::visit(
			[&](auto const& p) {
				return api::synthesize_controls(solver, p, params);
			},
			poly);
	if (!controls_res) {
		return std::unexpected("find_controls failed: " +
		                       qsp_error_to_string(controls_res.error()));
	}
	return controls_res->controls().gates.size();
}

inline auto run_phase_solver_once(
		poly_variant const& poly,
		int degree,
		std::optional<SynthesisOptions<double>> params_override = std::nullopt)
		-> std::expected<std::size_t, std::string> {
	auto solver = qsp_tools::solvers::NLFTSolver<scalar_type>{};
	auto params = params_override.value_or(SynthesisOptions<double>{});
	if (!params_override.has_value()) {
		params.tolerance = recommended_tolerance(degree);
	}
	auto phases = std::visit(
			[&](auto const& p) { return api::synthesize_phases(solver, p, params); },
			poly);
	if (!phases) {
		return std::unexpected("synthesize_phases failed: " +
		                       qsp_error_to_string(phases.error()));
	}
	return phases->phases().values().size();
}

}  // namespace test::nlft_bench
