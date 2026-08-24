#pragma once

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstddef>
#include <expected>
#include <limits>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "nlft_bench_exchange.hpp"

namespace test::nlft_bench::oracle {

inline constexpr auto direct_fixture_limit = std::size_t{257};

[[nodiscard]] inline auto multiply(exchange::Polynomial const& lhs,
                                   exchange::Polynomial const& rhs)
		-> exchange::Polynomial {
	auto result = exchange::Polynomial{
			.offset = lhs.offset + rhs.offset,
			.coefficients = std::vector<std::complex<double>>(
					lhs.coefficients.size() + rhs.coefficients.size() - 1)};
	for (auto left = std::size_t{0}; left < lhs.coefficients.size(); ++left) {
		for (auto right = std::size_t{0}; right < rhs.coefficients.size();
		     ++right) {
			result.coefficients[left + right] +=
					lhs.coefficients[left] * rhs.coefficients[right];
		}
	}
	return result;
}

[[nodiscard]] inline auto conjugate(exchange::Polynomial const& value)
		-> exchange::Polynomial {
	auto coefficients = value.coefficients;
	std::ranges::reverse(coefficients);
	std::ranges::transform(coefficients, coefficients.begin(),
	                       [](auto scalar) { return std::conj(scalar); });
	return {.offset = -(value.offset +
	                    static_cast<std::int64_t>(value.coefficients.size()) - 1),
	        .coefficients = std::move(coefficients)};
}

[[nodiscard]] inline auto add(exchange::Polynomial const& lhs,
                              exchange::Polynomial const& rhs,
                              double rhs_sign) -> exchange::Polynomial {
	auto const first = std::min(lhs.offset, rhs.offset);
	auto const lhs_last =
			lhs.offset + static_cast<std::int64_t>(lhs.coefficients.size()) - 1;
	auto const rhs_last =
			rhs.offset + static_cast<std::int64_t>(rhs.coefficients.size()) - 1;
	auto const last = std::max(lhs_last, rhs_last);
	auto result =
			exchange::Polynomial{.offset = first,
	                         .coefficients = std::vector<std::complex<double>>(
															 static_cast<std::size_t>(last - first + 1))};
	for (auto index = std::size_t{0}; index < lhs.coefficients.size(); ++index) {
		result.coefficients[static_cast<std::size_t>(lhs.offset - first) + index] +=
				lhs.coefficients[index];
	}
	for (auto index = std::size_t{0}; index < rhs.coefficients.size(); ++index) {
		result.coefficients[static_cast<std::size_t>(rhs.offset - first) + index] +=
				rhs_sign * rhs.coefficients[index];
	}
	return result;
}

/**
 * Direct left-to-right transfer recurrence used only as an independent,
 * bounded fixture oracle. It deliberately does not call an NLFT API.
 */
[[nodiscard]] inline auto direct_forward(
		std::span<std::complex<double> const> reflection_coefficients)
		-> std::expected<std::pair<exchange::Polynomial, exchange::Polynomial>,
                     std::string> {
	if (reflection_coefficients.empty() ||
	    reflection_coefficients.size() > direct_fixture_limit) {
		return std::unexpected("direct forward oracle fixture is out of bounds");
	}
	auto a = exchange::Polynomial{
			.offset = 0, .coefficients = {std::complex<double>{1.0, 0.0}}};
	auto b = exchange::Polynomial{
			.offset = 0, .coefficients = {std::complex<double>{0.0, 0.0}}};
	for (auto index = std::size_t{0}; index < reflection_coefficients.size();
	     ++index) {
		auto const gamma = reflection_coefficients[index];
		if (!std::isfinite(gamma.real()) || !std::isfinite(gamma.imag())) {
			return std::unexpected("direct forward oracle input is non-finite");
		}
		auto const inverse_norm = 1.0 / std::sqrt(1.0 + std::norm(gamma));
		auto const step_a = exchange::Polynomial{
				.offset = 0, .coefficients = {std::complex<double>{inverse_norm, 0.0}}};
		auto const step_b =
				exchange::Polynomial{.offset = static_cast<std::int64_t>(index),
		                         .coefficients = {gamma * inverse_norm}};
		auto next_a =
				add(multiply(a, step_a), multiply(b, conjugate(step_b)), -1.0);
		auto next_b = add(multiply(a, step_b), multiply(b, conjugate(step_a)), 1.0);
		a = std::move(next_a);
		b = std::move(next_b);
	}
	auto const degree =
			static_cast<std::int64_t>(reflection_coefficients.size()) - 1;
	if (a.offset != -degree || b.offset != 0 ||
	    a.coefficients.size() != reflection_coefficients.size() ||
	    b.coefficients.size() != reflection_coefficients.size()) {
		return std::unexpected("direct forward oracle produced an invalid shape");
	}
	return std::pair{std::move(a), std::move(b)};
}

}  // namespace test::nlft_bench::oracle
