#pragma once

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "api_common.hpp"

namespace test::nlft_bench::frozen_adapter {

struct NeutralPolynomial {
	std::int64_t offset = 0;
	std::vector<scalar_type> coefficients;
};

struct NeutralPair {
	NeutralPolynomial a;
	NeutralPolynomial b;
};

template <typename Laurent>
[[nodiscard]] auto extract(Laurent const& polynomial)
		-> std::expected<NeutralPolynomial, std::string> {
	if (polynomial.size() < 0 ||
	    static_cast<std::uint64_t>(polynomial.size()) >
	        static_cast<std::uint64_t>(std::numeric_limits<std::size_t>::max())) {
		return std::unexpected("typed polynomial size is invalid");
	}
	auto coefficients = std::vector<scalar_type>{};
	coefficients.reserve(static_cast<std::size_t>(polynomial.size()));
	for (auto index = 0; index < polynomial.size(); ++index) {
		auto const value = polynomial.coeffs_dense()[index];
		if (!std::isfinite(value.real()) || !std::isfinite(value.imag())) {
			return std::unexpected("typed polynomial contains a non-finite value");
		}
		coefficients.push_back(value);
	}
	return NeutralPolynomial{.offset = polynomial.offset(),
	                         .coefficients = std::move(coefficients)};
}

template <typename Api, typename Pair>
[[nodiscard]] auto extract_pair(Pair const& pair)
		-> std::expected<NeutralPair, std::string> {
	auto a = extract(Api::scattering_a(pair));
	auto b = extract(Api::scattering_b(pair));
	if (!a || !b) {
		return std::unexpected(a ? b.error() : a.error());
	}
	return NeutralPair{.a = std::move(*a), .b = std::move(*b)};
}

[[nodiscard]] inline auto encoded_pair(exchange::ScatteringPair const& pair)
		-> NeutralPair {
	return NeutralPair{
			.a = {.offset = pair.a.offset, .coefficients = pair.a.coefficients},
			.b = {.offset = pair.b.offset, .coefficients = pair.b.coefficients}};
}

[[nodiscard]] inline auto support_end(NeutralPolynomial const& polynomial)
		-> std::optional<std::int64_t> {
	if (polynomial.coefficients.empty()) {
		return polynomial.offset - 1;
	}
	auto const extent = polynomial.coefficients.size() - 1;
	if (extent >
	        static_cast<std::size_t>(std::numeric_limits<std::int64_t>::max()) ||
	    polynomial.offset > std::numeric_limits<std::int64_t>::max() -
	                            static_cast<std::int64_t>(extent)) {
		return std::nullopt;
	}
	return polynomial.offset + static_cast<std::int64_t>(extent);
}

[[nodiscard]] inline auto coefficient(NeutralPolynomial const& polynomial,
                                      std::int64_t exponent) -> scalar_type {
	if (exponent < polynomial.offset) {
		return {};
	}
	auto const index = static_cast<std::uint64_t>(exponent - polynomial.offset);
	return index < polynomial.coefficients.size()
						 ? polynomial.coefficients[static_cast<std::size_t>(index)]
						 : scalar_type{};
}

[[nodiscard]] inline auto conjugate(NeutralPolynomial const& polynomial)
		-> std::expected<NeutralPolynomial, std::string> {
	auto const end = support_end(polynomial);
	if (!end) {
		return std::unexpected("polynomial support overflow");
	}
	auto coefficients = polynomial.coefficients;
	std::ranges::reverse(coefficients);
	std::ranges::transform(coefficients, coefficients.begin(),
	                       [](auto value) { return std::conj(value); });
	if (*end == std::numeric_limits<std::int64_t>::min()) {
		return std::unexpected("conjugate support overflow");
	}
	return NeutralPolynomial{.offset = -*end,
	                         .coefficients = std::move(coefficients)};
}

[[nodiscard]] inline auto multiply(NeutralPolynomial const& left,
                                   NeutralPolynomial const& right)
		-> std::expected<NeutralPolynomial, std::string> {
	if (left.coefficients.empty() || right.coefficients.empty()) {
		return NeutralPolynomial{};
	}
	if ((right.coefficients.size() - 1) >
	        std::numeric_limits<std::size_t>::max() - left.coefficients.size() ||
	    (right.offset > 0 &&
	     left.offset > std::numeric_limits<std::int64_t>::max() - right.offset) ||
	    (right.offset < 0 &&
	     left.offset < std::numeric_limits<std::int64_t>::min() - right.offset)) {
		return std::unexpected("polynomial product overflow");
	}
	auto result = NeutralPolynomial{
			.offset = left.offset + right.offset,
			.coefficients = std::vector<scalar_type>(
					left.coefficients.size() + right.coefficients.size() - 1,
					scalar_type{})};
	for (auto left_index = std::size_t{0}; left_index < left.coefficients.size();
	     ++left_index) {
		for (auto right_index = std::size_t{0};
		     right_index < right.coefficients.size(); ++right_index) {
			result.coefficients[left_index + right_index] +=
					left.coefficients[left_index] * right.coefficients[right_index];
		}
	}
	return result;
}

[[nodiscard]] inline auto difference_l2(NeutralPolynomial const& left,
                                        NeutralPolynomial const& right)
		-> std::expected<double, std::string> {
	auto const left_end = support_end(left);
	auto const right_end = support_end(right);
	if (!left_end || !right_end) {
		return std::unexpected("polynomial support overflow");
	}
	auto const begin = std::min(left.offset, right.offset);
	auto const end = std::max(*left_end, *right_end);
	auto sum = 0.0;
	for (auto exponent = begin; exponent <= end; ++exponent) {
		sum +=
				std::norm(coefficient(left, exponent) - coefficient(right, exponent));
		if (exponent == std::numeric_limits<std::int64_t>::max()) {
			break;
		}
	}
	return std::sqrt(sum);
}

[[nodiscard]] inline auto difference_linf(NeutralPolynomial const& left,
                                          NeutralPolynomial const& right)
		-> std::expected<double, std::string> {
	auto const left_end = support_end(left);
	auto const right_end = support_end(right);
	if (!left_end || !right_end) {
		return std::unexpected("polynomial support overflow");
	}
	auto const begin = std::min(left.offset, right.offset);
	auto const end = std::max(*left_end, *right_end);
	auto result = 0.0;
	for (auto exponent = begin; exponent <= end; ++exponent) {
		result = std::max(result, std::abs(coefficient(left, exponent) -
		                                   coefficient(right, exponent)));
		if (exponent == std::numeric_limits<std::int64_t>::max()) {
			break;
		}
	}
	return result;
}

[[nodiscard]] inline auto completion_l2(NeutralPair const& pair)
		-> std::expected<double, std::string> {
	auto a_conjugate = conjugate(pair.a);
	auto b_conjugate = conjugate(pair.b);
	if (!a_conjugate || !b_conjugate) {
		return std::unexpected(a_conjugate ? b_conjugate.error()
		                                   : a_conjugate.error());
	}
	auto aa = multiply(pair.a, *a_conjugate);
	auto bb = multiply(pair.b, *b_conjugate);
	if (!aa || !bb) {
		return std::unexpected(aa ? bb.error() : aa.error());
	}
	auto const aa_end = support_end(*aa);
	auto const bb_end = support_end(*bb);
	if (!aa_end || !bb_end) {
		return std::unexpected("completion support overflow");
	}
	auto const begin = std::min(aa->offset, bb->offset);
	auto const end = std::max(*aa_end, *bb_end);
	auto sum = 0.0;
	for (auto exponent = begin; exponent <= end; ++exponent) {
		auto value = coefficient(*aa, exponent) + coefficient(*bb, exponent);
		if (exponent == 0) {
			value -= scalar_type{1.0, 0.0};
		}
		sum += std::norm(value);
		if (exponent == std::numeric_limits<std::int64_t>::max()) {
			break;
		}
	}
	auto const result = std::sqrt(sum);
	if (!std::isfinite(result)) {
		return std::unexpected("completion residual is non-finite");
	}
	return result;
}

[[nodiscard]] inline auto roundtrip_metrics(NeutralPair const& input,
                                            NeutralPair const& reconstructed,
                                            std::size_t gamma_count)
		-> std::expected<BenchMetrics, std::string> {
	auto completion = completion_l2(input);
	auto a_l2 = difference_l2(input.a, reconstructed.a);
	auto b_l2 = difference_l2(input.b, reconstructed.b);
	auto a_linf = difference_linf(input.a, reconstructed.a);
	auto b_linf = difference_linf(input.b, reconstructed.b);
	if (!completion || !a_l2 || !b_l2 || !a_linf || !b_linf) {
		return std::unexpected("neutral roundtrip validation failed");
	}
	return BenchMetrics{.completion_error_l2 = *completion,
	                    .inlft_error_l2 = *a_l2 + *b_l2,
	                    .inlft_error_linf = std::max(*a_linf, *b_linf),
	                    .forward_error_linf = std::nullopt,
	                    .forward_reference_role = std::nullopt,
	                    .gamma_count = gamma_count,
	                    .solver_response_linf = std::nullopt};
}

[[nodiscard]] inline auto forward_metrics(NeutralPair const& reference,
                                          NeutralPair const& actual,
                                          std::size_t gamma_count,
                                          ForwardReferenceRole reference_role)
		-> std::expected<BenchMetrics, std::string> {
	if (reference_role != ForwardReferenceRole::MathematicalOracle &&
	    reference_role != ForwardReferenceRole::RegressionReference) {
		return std::unexpected("neutral forward reference role is invalid");
	}
	if (!finite_complex_coefficients(reference.a.coefficients) ||
	    !finite_complex_coefficients(reference.b.coefficients) ||
	    !finite_complex_coefficients(actual.a.coefficients) ||
	    !finite_complex_coefficients(actual.b.coefficients)) {
		return std::unexpected("neutral forward validation failed");
	}
	auto a = difference_linf(reference.a, actual.a);
	auto b = difference_linf(reference.b, actual.b);
	if (!a || !b || !std::isfinite(*a) || !std::isfinite(*b)) {
		return std::unexpected("neutral forward validation failed");
	}
	return BenchMetrics{.completion_error_l2 = std::nullopt,
	                    .inlft_error_l2 = std::nullopt,
	                    .inlft_error_linf = std::nullopt,
	                    .forward_error_linf = std::max(*a, *b),
	                    .forward_reference_role = reference_role,
	                    .gamma_count = gamma_count,
	                    .solver_response_linf = std::nullopt};
}

}  // namespace test::nlft_bench::frozen_adapter
