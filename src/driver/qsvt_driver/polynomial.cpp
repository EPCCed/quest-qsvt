module;

#include "config/eigen.hpp"

#include <algorithm>
#include <complex>
#include <expected>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include <Eigen/Dense>
#include <fmt/format.h>

module qsvt.driver;

import :detail;

namespace qsvt::driver::impl {

auto route_poly(
		driver_common::PolyVariant const& variant)
		-> std::expected<driver_common::PolyMonomial, std::string> {
	return std::visit(
			[](auto const& poly)
					-> std::expected<driver_common::PolyMonomial, std::string> {
				using PolyT = std::remove_cvref_t<decltype(poly)>;
				if constexpr (PolyT::basis_v ==
				              driver_common::qsp_poly::Basis::Laurent) {
					auto const trimmed = poly.trimmed(1e-12);
					auto const support = trimmed.support(1e-12);
					if (support.empty()) {
						return driver_common::PolyMonomial{
								Eigen::VectorXcd::Zero(0), 0, poly.params()};
					}
					if (support.front() < 0) {
						return std::unexpected(
								"Failed to convert the polynomial payload to monomial basis");
					}

					Eigen::VectorXcd coeffs =
							Eigen::VectorXcd::Zero(support.back() + 1);
					for (int const exponent : support) {
						coeffs(exponent) = trimmed.at(exponent);
					}
					return driver_common::PolyMonomial{
							std::move(coeffs), 0, trimmed.params()};
				}

				auto monomial =
						poly.template convert_to<driver_common::qsp_poly::Basis::Monomial>();
				if (!monomial) {
					return std::unexpected(
							"Failed to convert the polynomial payload to monomial basis");
				}
				return monomial->trimmed(1e-12);
			},
			variant);
}

auto constant_target_from_variant(driver_common::PolyVariant const& variant)
		-> std::optional<driver_common::ComplexScalar> {
	return std::visit(
			[](auto const& poly) -> std::optional<driver_common::ComplexScalar> {
				using PolyT = std::remove_cvref_t<decltype(poly)>;
				if constexpr (PolyT::basis_v ==
				              driver_common::qsp_poly::Basis::Laurent) {
					auto const support = poly.support(1e-12);
					if (support.empty()) {
						return driver_common::ComplexScalar{0.0, 0.0};
					}
					if (std::ranges::all_of(
							    support, [](int exponent) { return exponent == 0; })) {
						return poly.at(0);
					}
					return std::nullopt;
				} else {
					auto monomial =
							poly.template convert_to<
									driver_common::qsp_poly::Basis::Monomial>();
					if (!monomial) {
						return std::nullopt;
					}
					auto const trimmed = monomial->trimmed(1e-12);
					auto const support = trimmed.support(1e-12);
					if (support.empty()) {
						return driver_common::ComplexScalar{0.0, 0.0};
					}
					if (std::ranges::all_of(
							    support, [](int exponent) { return exponent == 0; })) {
						return trimmed.at(0);
					}
					return std::nullopt;
				}
			},
			variant);
}

auto classify_monomial_parity(driver_common::PolyMonomial const& polynomial,
                              double tol) -> qsvt_tools::GQSVTParity {
	auto const support = polynomial.support(tol);
	if (support.empty() ||
	    polynomial.min_order(tol).transform([](int min_order) {
								    return min_order < 0;
							    }).value_or(true)) {
		return qsvt_tools::GQSVTParity::None;
	}

	int const parity = support.front() & 1;
	if (!std::ranges::all_of(
			    support, [parity](int exponent) { return (exponent & 1) == parity; })) {
		return qsvt_tools::GQSVTParity::None;
	}
	return parity == 0 ? qsvt_tools::GQSVTParity::Even
	                   : qsvt_tools::GQSVTParity::Odd;
}

auto classify_polynomial_route(json_poly const& input)
		-> std::expected<PolynomialRouteInfo, std::string> {
	auto poly_variant =
			driver_common::make_polynomial_variant(input, true);
	if (!poly_variant) {
		return std::unexpected(poly_variant.error());
	}

	auto monomial = route_poly(*poly_variant);
	bool nonnegative_support = false;
	qsvt_tools::GQSVTParity parity = qsvt_tools::GQSVTParity::None;
	if (monomial) {
		nonnegative_support =
				monomial->min_order(1e-9)
						.transform([](int min_order) { return min_order >= 0; })
						.value_or(false);
		parity = classify_monomial_parity(*monomial);
	}
	return PolynomialRouteInfo{
			.original_variant = *poly_variant,
			.monomial = monomial ? std::optional<driver_common::PolyMonomial>{
					*monomial}
			                  : std::nullopt,
			.parity = parity,
			.multiplication_compatible =
					nonnegative_support && parity != qsvt_tools::GQSVTParity::None,
	};
}

auto compress_polynomial_by_parity(driver_common::PolyMonomial const& polynomial,
                                   qsvt_tools::GQSVTParity parity)
		-> std::expected<driver_common::PolyMonomial, std::string> {
	if (parity == qsvt_tools::GQSVTParity::None) {
		return std::unexpected(
				"Multiplication routing requires a definite odd or even polynomial");
	}

	auto const support = polynomial.support(1e-9);
	if (support.empty() ||
	    polynomial.min_order(1e-9).value_or(-1) < 0) {
		return std::unexpected(
				"Multiplication routing requires a polynomial with non-negative monomial support");
	}

	auto const matches_parity = [parity](int exponent) {
		bool const is_even = (exponent & 1) == 0;
		return (parity == qsvt_tools::GQSVTParity::Even && is_even) ||
		       (parity == qsvt_tools::GQSVTParity::Odd && !is_even);
	};
	std::vector<int> matching_support;
	std::ranges::copy_if(support, std::back_inserter(matching_support),
	                     matches_parity);
	if (matching_support.empty()) {
		return std::unexpected(
				"Reduced multiplication polynomial is empty for the requested parity");
	}

	Eigen::VectorXcd coeffs =
			Eigen::VectorXcd::Zero((std::ranges::max(matching_support) / 2) + 1);
	for (int const exponent : matching_support) {
		coeffs(exponent / 2) = polynomial.at(exponent);
	}
	return driver_common::PolyMonomial{
			std::move(coeffs), 0, polynomial.params()};
}
}  // namespace qsvt::driver::impl
