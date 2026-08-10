#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <algorithm>
#include <array>
#include <complex>
#include <expected>
#include <limits>
#include <type_traits>
#include <utility>

#include "polynomial.hpp"

namespace polynomial = qsp_tools::polynomial;

namespace {

template <typename Polynomial>
concept ShiftablePolynomial = requires(Polynomial value) { value.shift(1); };

template <typename Value, typename Error>
auto require_value(std::expected<Value, Error> result) -> Value {
	REQUIRE(result.has_value());
	return std::move(*result);
}

template <typename Polynomial>
void require_incompatible_arithmetic(Polynomial const& lhs,
                                     Polynomial const& rhs) {
	auto const sum = lhs + rhs;
	REQUIRE_FALSE(sum.has_value());
	REQUIRE(sum.error() ==
	        polynomial::PolynomialError::IncompatibleBasisParameters);

	auto const difference = lhs - rhs;
	REQUIRE_FALSE(difference.has_value());
	REQUIRE(difference.error() ==
	        polynomial::PolynomialError::IncompatibleBasisParameters);

	auto const product = lhs * rhs;
	REQUIRE_FALSE(product.has_value());
	REQUIRE(product.error() ==
	        polynomial::PolynomialError::IncompatibleBasisParameters);
}

}  // namespace

TEST_CASE("Only Laurent polynomials expose exponent shifts",
          "[unit][polynomial][shift]") {
	STATIC_REQUIRE(ShiftablePolynomial<polynomial::Laurent<double>>);
	STATIC_REQUIRE_FALSE(ShiftablePolynomial<polynomial::Monomial<double>>);
	STATIC_REQUIRE_FALSE(ShiftablePolynomial<polynomial::Chebyshev<double>>);
}

TEST_CASE("Hermite H1 and H2 follow the selected normalization",
          "[unit][polynomial][basis-identities]") {
	using Catch::Matchers::WithinAbs;
	using Params = polynomial::BasisParams<double>;
	using H = polynomial::Hermite<double>;

	auto const physicists =
			Params::hermite(polynomial::HermiteConvention::Physicists);
	H const h1{{0.0, 1.0}, 0, physicists};
	H const h2{{0.0, 0.0, 1.0}, 0, physicists};
	REQUIRE_THAT(h1.evaluate(1.5), WithinAbs(3.0, 1e-14));
	REQUIRE_THAT(h2.evaluate(0.0), WithinAbs(-2.0, 1e-14));
	REQUIRE_THAT(h2.evaluate(1.5), WithinAbs(7.0, 1e-14));

	auto const h1_monomial =
			require_value(h1.convert_to<polynomial::Basis::Monomial>());
	auto const h2_monomial =
			require_value(h2.convert_to<polynomial::Basis::Monomial>());
	REQUIRE_THAT(h1_monomial.at(0), WithinAbs(0.0, 1e-14));
	REQUIRE_THAT(h1_monomial.at(1), WithinAbs(2.0, 1e-14));
	REQUIRE_THAT(h2_monomial.at(0), WithinAbs(-2.0, 1e-14));
	REQUIRE_THAT(h2_monomial.at(1), WithinAbs(0.0, 1e-14));
	REQUIRE_THAT(h2_monomial.at(2), WithinAbs(4.0, 1e-14));

	auto const probabilists =
			Params::hermite(polynomial::HermiteConvention::Probabilists);
	H const he1{{0.0, 1.0}, 0, probabilists};
	H const he2{{0.0, 0.0, 1.0}, 0, probabilists};
	REQUIRE_THAT(he1.evaluate(1.5), WithinAbs(1.5, 1e-14));
	REQUIRE_THAT(he2.evaluate(0.0), WithinAbs(-1.0, 1e-14));
	REQUIRE_THAT(he2.evaluate(1.5), WithinAbs(1.25, 1e-14));
}

TEST_CASE("Jacobi recurrence reproduces Legendre P2",
          "[unit][polynomial][basis-identities]") {
	using Catch::Matchers::WithinAbs;
	using J = polynomial::Jacobi<double>;
	auto const legendre =
			require_value(polynomial::BasisParams<double>::jacobi(0.0, 0.0));
	J const p2{{0.0, 0.0, 1.0}, 0, legendre};

	REQUIRE_THAT(p2.evaluate(-1.0), WithinAbs(1.0, 1e-14));
	REQUIRE_THAT(p2.evaluate(0.0), WithinAbs(-0.5, 1e-14));
	REQUIRE_THAT(p2.evaluate(1.0), WithinAbs(1.0, 1e-14));

	auto const monomial =
			require_value(p2.convert_to<polynomial::Basis::Monomial>());
	REQUIRE_THAT(monomial.at(0), WithinAbs(-0.5, 1e-14));
	REQUIRE_THAT(monomial.at(1), WithinAbs(0.0, 1e-14));
	REQUIRE_THAT(monomial.at(2), WithinAbs(1.5, 1e-14));
}

TEST_CASE("Jacobi recurrence preserves asymmetric P2 identities",
          "[unit][polynomial][basis-identities]") {
	using Catch::Matchers::WithinAbs;
	using J = polynomial::Jacobi<double>;
	auto const jacobi_21 =
			require_value(polynomial::BasisParams<double>::jacobi(2.0, 1.0));
	J const p2{{0.0, 0.0, 1.0}, 0, jacobi_21};

	REQUIRE_THAT(p2.evaluate(-1.0), WithinAbs(3.0, 1e-14));
	REQUIRE_THAT(p2.evaluate(0.0), WithinAbs(-0.75, 1e-14));
	REQUIRE_THAT(p2.evaluate(0.5), WithinAbs(1.3125, 1e-14));
	REQUIRE_THAT(p2.evaluate(1.0), WithinAbs(6.0, 1e-14));

	auto const monomial =
			require_value(p2.convert_to<polynomial::Basis::Monomial>());
	REQUIRE_THAT(monomial.at(0), WithinAbs(-0.75, 1e-14));
	REQUIRE_THAT(monomial.at(1), WithinAbs(1.5, 1e-14));
	REQUIRE_THAT(monomial.at(2), WithinAbs(5.25, 1e-14));
}

TEST_CASE("Ordinary truncation retains original degree indices",
          "[unit][polynomial][truncate]") {
	using Catch::Matchers::WithinAbs;
	polynomial::Monomial<double> const source{{1.0, 2.0, 3.0, 4.0}};

	auto const truncated = source.truncate(2, 3);
	REQUIRE(truncated.offset() == 0);
	REQUIRE(truncated.size() == 4);
	REQUIRE_THAT(truncated.at(0), WithinAbs(0.0, 1e-14));
	REQUIRE_THAT(truncated.at(1), WithinAbs(0.0, 1e-14));
	REQUIRE_THAT(truncated.at(2), WithinAbs(3.0, 1e-14));
	REQUIRE_THAT(truncated.at(3), WithinAbs(4.0, 1e-14));
	REQUIRE_THAT(truncated.evaluate(2.0), WithinAbs(44.0, 1e-14));

	polynomial::Laurent<double> const laurent{{1.0, 2.0, 3.0, 4.0}, -1};
	auto const laurent_truncated = laurent.truncate(1, 2);
	REQUIRE(laurent_truncated.offset() == 1);
	REQUIRE(laurent_truncated.size() == 2);
	REQUIRE_THAT(laurent_truncated.at(1), WithinAbs(3.0, 1e-14));
	REQUIRE_THAT(laurent_truncated.at(2), WithinAbs(4.0, 1e-14));
}

TEST_CASE("Basis parameters validate orthogonal-family domains",
          "[unit][polynomial][parameters][typestate]") {
	using Params = polynomial::BasisParams<double>;
	using Error = polynomial::PolynomialError;
	using ValidatedParams = std::expected<Params, Error>;

	STATIC_REQUIRE_FALSE(std::is_aggregate_v<Params>);
	STATIC_REQUIRE_FALSE(std::is_constructible_v<Params, double>);
	STATIC_REQUIRE(
			std::same_as<decltype(Params::laguerre(0.0)), ValidatedParams>);
	STATIC_REQUIRE(
			std::same_as<decltype(Params::jacobi(0.0, 0.0)), ValidatedParams>);
	STATIC_REQUIRE_FALSE(
			std::is_constructible_v<polynomial::Jacobi<double>, Eigen::VectorXd, int,
	                            ValidatedParams>);

	REQUIRE(Params::laguerre(0.0).has_value());
	REQUIRE(Params::laguerre(-0.999).has_value());
	REQUIRE_FALSE(Params::laguerre(-1.0).has_value());
	REQUIRE(Params::laguerre(-1.0).error() == Error::InvalidBasisParameters);
	REQUIRE_FALSE(
			Params::laguerre(std::numeric_limits<double>::infinity()).has_value());
	REQUIRE_FALSE(
			Params::laguerre(std::numeric_limits<double>::quiet_NaN()).has_value());

	REQUIRE(Params::jacobi(2.0, 1.0).has_value());
	REQUIRE(Params::jacobi(-0.999, -0.5).has_value());
	REQUIRE_FALSE(Params::jacobi(-1.0, 0.0).has_value());
	REQUIRE(Params::jacobi(-1.0, 0.0).error() == Error::InvalidBasisParameters);
	REQUIRE_FALSE(Params::jacobi(0.0, -1.0).has_value());
	REQUIRE_FALSE(Params::jacobi(std::numeric_limits<double>::quiet_NaN(), 0.0)
	                  .has_value());
	REQUIRE_FALSE(
			Params::jacobi(0.0, std::numeric_limits<double>::infinity()).has_value());
}

TEST_CASE("Checked arithmetic rejects incompatible orthogonal parameters",
          "[unit][polynomial][parameters][arithmetic]") {
	using Params = polynomial::BasisParams<double>;
	using Error = polynomial::PolynomialError;
	using Hermite = polynomial::Hermite<double>;

	auto const physicists =
			Params::hermite(polynomial::HermiteConvention::Physicists);
	auto const probabilists =
			Params::hermite(polynomial::HermiteConvention::Probabilists);
	Hermite const physicists_poly{{1.0, 1.0}, 0, physicists};
	Hermite const probabilists_poly{{1.0, 1.0}, 0, probabilists};
	require_incompatible_arithmetic(physicists_poly, probabilists_poly);

	bool continued_after_failure = false;
	auto const chained =
			(physicists_poly + probabilists_poly)
					.and_then([&](Hermite const& sum) {
						continued_after_failure = true;
						return sum * physicists_poly;
					})
					.transform([](Hermite const& result) { return result.at(0); });
	REQUIRE_FALSE(chained.has_value());
	REQUIRE(chained.error() == Error::IncompatibleBasisParameters);
	REQUIRE_FALSE(continued_after_failure);

	auto const laguerre_quarter = require_value(Params::laguerre(0.25));
	auto const laguerre_half = require_value(Params::laguerre(0.5));
	require_incompatible_arithmetic(
			polynomial::Laguerre<double>{{1.0, 1.0}, 0, laguerre_quarter},
			polynomial::Laguerre<double>{{1.0, 1.0}, 0, laguerre_half});

	auto const jacobi_21 = require_value(Params::jacobi(2.0, 1.0));
	auto const jacobi_12 = require_value(Params::jacobi(1.0, 2.0));
	require_incompatible_arithmetic(
			polynomial::Jacobi<double>{{1.0, 1.0}, 0, jacobi_21},
			polynomial::Jacobi<double>{{1.0, 1.0}, 0, jacobi_12});
}

TEST_CASE("Unparameterized bases ignore irrelevant parameter storage",
          "[unit][polynomial][parameters][arithmetic][typestate]") {
	using Params = polynomial::BasisParams<double>;
	using Poly = polynomial::Monomial<double>;
	using Operation = std::expected<Poly, polynomial::PolynomialError>;
	auto const hermite =
			Params::hermite(polynomial::HermiteConvention::Probabilists);
	auto const jacobi = require_value(Params::jacobi(2.0, 1.0));

	polynomial::Monomial<double> const lhs{{1.0, 2.0}, 0, hermite};
	polynomial::Monomial<double> const rhs{{3.0, 4.0}, 0, jacobi};

	STATIC_REQUIRE(std::same_as<decltype(lhs + rhs), Operation>);
	STATIC_REQUIRE(std::same_as<decltype(lhs - rhs), Operation>);
	STATIC_REQUIRE(std::same_as<decltype(lhs * rhs), Operation>);
	REQUIRE((lhs + rhs).has_value());
	REQUIRE((lhs - rhs).has_value());
	REQUIRE((lhs * rhs).has_value());

	auto const chained =
			(lhs + rhs)
					.and_then([&rhs](Poly const& sum) { return sum * rhs; })
					.transform([](Poly const& result) { return result.at(0); });
	REQUIRE(chained.has_value());
	REQUIRE(*chained == 12.0);
}

TEST_CASE("Empty products preserve compatible orthogonal-family parameters",
          "[unit][polynomial][parameters][empty-parameters]") {
	using Params = polynomial::BasisParams<double>;

	SECTION("Probabilists Hermite") {
		auto const params =
				Params::hermite(polynomial::HermiteConvention::Probabilists);
		polynomial::Hermite<double> const empty{polynomial::Hermite<double>::Vec{},
		                                        0, params};
		polynomial::Hermite<double> const nonzero{{1.0, 2.0}, 0, params};
		auto const product = empty * nonzero;

		REQUIRE(product.has_value());
		REQUIRE(product->size() == 0);
		REQUIRE(product->params().hermite_convention() ==
		        polynomial::HermiteConvention::Probabilists);
		REQUIRE((*product + empty).has_value());
	}

	SECTION("Generalized Laguerre") {
		auto const params = require_value(Params::laguerre(0.25));
		polynomial::Laguerre<double> const empty{
				polynomial::Laguerre<double>::Vec{}, 0, params};
		polynomial::Laguerre<double> const nonzero{{1.0}, 0, params};
		auto const product = empty * nonzero;

		REQUIRE(product.has_value());
		REQUIRE(product->size() == 0);
		REQUIRE(product->params().laguerre_alpha() == 0.25);
		REQUIRE((*product + empty).has_value());
	}

	SECTION("Jacobi") {
		auto const params = require_value(Params::jacobi(2.0, 1.0));
		polynomial::Jacobi<double> const empty{polynomial::Jacobi<double>::Vec{}, 0,
		                                       params};
		polynomial::Jacobi<double> const nonzero{{1.0}, 0, params};
		auto const product = empty * nonzero;

		REQUIRE(product.has_value());
		REQUIRE(product->size() == 0);
		REQUIRE(product->params().jacobi_alpha() == 2.0);
		REQUIRE(product->params().jacobi_beta() == 1.0);
		REQUIRE((*product + empty).has_value());
	}
}

TEST_CASE("Empty orthogonal conversion round trips preserve parameters",
          "[unit][polynomial][parameters][empty-parameters]") {
	using Params = polynomial::BasisParams<double>;

	SECTION("Probabilists Hermite") {
		auto const params =
				Params::hermite(polynomial::HermiteConvention::Probabilists);
		polynomial::Hermite<double> const source{polynomial::Hermite<double>::Vec{},
		                                         0, params};
		auto const monomial =
				require_value(source.convert_to<polynomial::Basis::Monomial>());
		auto const restored =
				require_value(monomial.convert_to<polynomial::Basis::Hermite>());

		REQUIRE(restored.size() == 0);
		REQUIRE(restored.params().hermite_convention() ==
		        polynomial::HermiteConvention::Probabilists);
	}

	SECTION("Generalized Laguerre") {
		auto const params = require_value(Params::laguerre(0.25));
		polynomial::Laguerre<double> const source{
				polynomial::Laguerre<double>::Vec{}, 0, params};
		auto const monomial =
				require_value(source.convert_to<polynomial::Basis::Monomial>());
		auto const restored =
				require_value(monomial.convert_to<polynomial::Basis::Laguerre>());

		REQUIRE(restored.size() == 0);
		REQUIRE(restored.params().laguerre_alpha() == 0.25);
	}

	SECTION("Jacobi") {
		auto const params = require_value(Params::jacobi(2.0, 1.0));
		polynomial::Jacobi<double> const source{polynomial::Jacobi<double>::Vec{},
		                                        0, params};
		auto const monomial =
				require_value(source.convert_to<polynomial::Basis::Monomial>());
		auto const restored =
				require_value(monomial.convert_to<polynomial::Basis::Jacobi>());

		REQUIRE(restored.size() == 0);
		REQUIRE(restored.params().jacobi_alpha() == 2.0);
		REQUIRE(restored.params().jacobi_beta() == 1.0);
	}
}

TEST_CASE("Monomial companion matrices preserve polynomial roots",
          "[unit][polynomial][companion]") {
	using Catch::Matchers::WithinAbs;

	polynomial::Monomial<double> const quadratic{{1.0, -3.0, 2.0}};
	auto const quadratic_companion = polynomial::make_colleague_matrix(quadratic);
	REQUIRE(quadratic_companion.rows() == 2);
	REQUIRE(quadratic_companion.cols() == 2);

	Eigen::EigenSolver<Eigen::MatrixXd> solver(quadratic_companion, false);
	std::array<double, 2> roots{solver.eigenvalues()[0].real(),
	                            solver.eigenvalues()[1].real()};
	std::ranges::sort(roots);
	REQUIRE_THAT(roots[0], WithinAbs(0.5, 1e-14));
	REQUIRE_THAT(roots[1], WithinAbs(1.0, 1e-14));

	polynomial::Monomial<double> const linear{{-6.0, 2.0}};
	auto const linear_companion = polynomial::make_colleague_matrix(linear);
	REQUIRE(linear_companion.rows() == 1);
	REQUIRE(linear_companion.cols() == 1);
	REQUIRE_THAT(linear_companion(0, 0), WithinAbs(3.0, 1e-14));

	polynomial::Monomial<double> const constant{4.0};
	auto const constant_companion = polynomial::make_colleague_matrix(constant);
	REQUIRE(constant_companion.rows() == 0);
	REQUIRE(constant_companion.cols() == 0);
}

TEST_CASE("Complex interval extrema use squared-modulus critical points",
          "[unit][polynomial][complex-extrema]") {
	using Catch::Matchers::WithinAbs;
	using Complex = std::complex<double>;

	polynomial::Monomial<Complex> const p{
			{Complex{0.0, 1.0}, Complex{0.0, 2.0}, Complex{0.0, -1.0}}};
	auto const result = polynomial::sup_norm_on_interval(p, 0.0, 2.0);

	REQUIRE(result.has_value());
	REQUIRE_THAT(result->value, WithinAbs(2.0, 1e-12));
	REQUIRE_THAT(result->x_argmax, WithinAbs(1.0, 1e-12));
}
