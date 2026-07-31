#include "detail.hpp"

namespace qsvt::driver::impl {
namespace {
auto classify_support_parity(std::vector<int> const& support)
		-> qsvt_tools::GQSVTParity {
	if (support.empty()) {
		return qsvt_tools::GQSVTParity::None;
	}
	int const parity = support.front() & 1;
	if (!std::ranges::all_of(support, [parity](int exponent) {
				return (exponent & 1) == parity;
			})) {
		return qsvt_tools::GQSVTParity::None;
	}
	return parity == 0 ? qsvt_tools::GQSVTParity::Even
	                   : qsvt_tools::GQSVTParity::Odd;
}

auto classify_native_parity(driver_common::PolyVariant const& variant)
		-> qsvt_tools::GQSVTParity {
	return std::visit(
			[](auto const& poly) {
				using PolyT = std::remove_cvref_t<decltype(poly)>;
				if (!poly.coeffs_dense().allFinite()) {
					return qsvt_tools::GQSVTParity::None;
				}
				if constexpr (PolyT::basis_v ==
		                      driver_common::qsp_poly::Basis::Monomial ||
		                  PolyT::basis_v ==
		                      driver_common::qsp_poly::Basis::Chebyshev ||
		                  PolyT::basis_v ==
		                      driver_common::qsp_poly::Basis::Hermite ||
		                  PolyT::basis_v ==
		                      driver_common::qsp_poly::Basis::Laurent) {
					return classify_support_parity(poly.support(1e-9));
				}
				return qsvt_tools::GQSVTParity::None;
			},
			variant);
}
}  // namespace

auto route_poly(driver_common::PolyVariant const& variant)
		-> std::expected<driver_common::PolyMonomial, std::string> {
	return std::visit(
			[](auto const& poly)
					-> std::expected<driver_common::PolyMonomial, std::string> {
				using PolyT = std::remove_cvref_t<decltype(poly)>;
				if (!poly.coeffs_dense().allFinite()) {
					return std::unexpected(
							"Multiplication routing requires finite polynomial coefficients");
				}
				if constexpr (PolyT::basis_v ==
		                  driver_common::qsp_poly::Basis::Monomial) {
					return poly.trimmed(1e-12);
				}
				if constexpr (PolyT::basis_v ==
		                  driver_common::qsp_poly::Basis::Laurent) {
					auto const trimmed = poly.trimmed(1e-12);
					auto const support = trimmed.support(1e-12);
					if (support.empty()) {
						return driver_common::PolyMonomial{Eigen::VectorXcd::Zero(0), 0,
				                                       poly.params()};
					}
					if (support.front() < 0) {
						return std::unexpected(
								"Failed to convert the polynomial payload to monomial basis");
					}

					Eigen::VectorXcd coeffs = Eigen::VectorXcd::Zero(support.back() + 1);
					for (int const exponent : support) {
						coeffs(exponent) = trimmed.at(exponent);
					}
					return driver_common::PolyMonomial{std::move(coeffs), 0,
			                                       trimmed.params()};
				}
				return std::unexpected(
						"Multiplication routing only supports polynomial payloads already "
						"expressed in Monomial basis or Laurent basis with non-negative "
						"support");
			},
			variant);
}

auto constant_target_from_variant(driver_common::PolyVariant const& variant)
		-> std::optional<driver_common::ComplexScalar> {
	return std::visit(
			[](auto const& poly) -> std::optional<driver_common::ComplexScalar> {
				if (!poly.coeffs_dense().allFinite()) {
					return std::nullopt;
				}
				auto const support = poly.support(1e-12);
				if (support.empty()) {
					return driver_common::ComplexScalar{0.0, 0.0};
				}
				if (std::ranges::all_of(support,
		                            [](int exponent) { return exponent == 0; })) {
					return poly.at(0);
				}
				return std::nullopt;
			},
			variant);
}

auto classify_monomial_parity(driver_common::PolyMonomial const& polynomial,
                              double tol) -> qsvt_tools::GQSVTParity {
	if (!polynomial.coeffs_dense().allFinite()) {
		return qsvt_tools::GQSVTParity::None;
	}
	auto const support = polynomial.support(tol);
	if (support.empty() ||
	    polynomial.min_order(tol)
	        .transform([](int min_order) { return min_order < 0; })
	        .value_or(true)) {
		return qsvt_tools::GQSVTParity::None;
	}

	return classify_support_parity(support);
}

auto classify_polynomial_route(json_poly const& input)
		-> std::expected<PolynomialRouteInfo, std::string> {
	auto poly_variant = driver_common::make_polynomial_variant(input, true);
	if (!poly_variant) {
		return std::unexpected(poly_variant.error());
	}

	auto const parity = classify_native_parity(*poly_variant);
	auto monomial = route_poly(*poly_variant);
	bool nonnegative_support = false;
	if (monomial) {
		nonnegative_support =
				monomial->min_order(1e-9)
						.transform([](int min_order) { return min_order >= 0; })
						.value_or(false);
	}
	bool const preserves_parity =
			monomial && classify_monomial_parity(*monomial) == parity;
	bool const multiplication_compatible =
			monomial && nonnegative_support &&
			parity != qsvt_tools::GQSVTParity::None && preserves_parity;
	auto incompatibility = std::optional<std::string>{};
	if (!multiplication_compatible) {
		if (!monomial) {
			incompatibility = monomial.error();
		} else if (parity == qsvt_tools::GQSVTParity::None) {
			incompatibility =
					"Multiplication routing requires a polynomial payload with definite "
					"odd or even parity in non-negative monomial support";
		} else if (!nonnegative_support) {
			incompatibility =
					"Multiplication routing requires a polynomial with non-negative "
					"monomial support";
		} else {
			incompatibility =
					"Multiplication routing reduction does not preserve the native "
					"polynomial parity";
		}
	}
	return PolynomialRouteInfo{
			.original_variant = *poly_variant,
			.monomial = monomial
	                    ? std::optional<driver_common::PolyMonomial>{*monomial}
	                    : std::nullopt,
			.parity = parity,
			.multiplication_compatible = multiplication_compatible,
			.multiplication_incompatibility = std::move(incompatibility),
	};
}

auto compress_polynomial_by_parity(
		driver_common::PolyMonomial const& polynomial,
		qsvt_tools::GQSVTParity parity)
		-> std::expected<driver_common::PolyMonomial, std::string> {
	if (parity == qsvt_tools::GQSVTParity::None) {
		return std::unexpected(
				"Multiplication routing requires a definite odd or even polynomial");
	}
	if (!polynomial.coeffs_dense().allFinite()) {
		return std::unexpected(
				"Multiplication routing requires finite polynomial coefficients");
	}

	auto const support = polynomial.support(1e-9);
	if (support.empty() || polynomial.min_order(1e-9).value_or(-1) < 0) {
		return std::unexpected(
				"Multiplication routing requires a polynomial with non-negative "
				"monomial support");
	}

	auto const matches_parity = [parity](int exponent) {
		bool const is_even = (exponent & 1) == 0;
		return (parity == qsvt_tools::GQSVTParity::Even && is_even) ||
		       (parity == qsvt_tools::GQSVTParity::Odd && !is_even);
	};
	if (!std::ranges::all_of(support, matches_parity)) {
		return std::unexpected(
				"Multiplication routing requires a polynomial payload with definite "
				"odd or even parity in non-negative monomial support");
	}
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
	auto reduced =
			driver_common::PolyMonomial{std::move(coeffs), 0, polynomial.params()};
	if (!reduced.coeffs_dense().allFinite()) {
		return std::unexpected(
				"Multiplication routing reduction produced non-finite coefficients");
	}
	return reduced;
}
}  // namespace qsvt::driver::impl
