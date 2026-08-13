#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <algorithm>
#include <array>
#include <complex>
#include <expected>
#include <limits>
#include <memory>
#include <type_traits>
#include <utility>

#include "config/config.hpp"
#include "polynomial.hpp"

namespace polynomial = qsp_tools::polynomial;

namespace {

template <typename Polynomial>
concept ShiftablePolynomial = requires(Polynomial value) { value.shift(1); };

template <typename Polynomial>
concept LegacyShiftResult = requires(Polynomial value) {
	{ value.shift(1) } -> std::same_as<Polynomial&>;
};

template <typename Polynomial>
concept TypedShiftResult = requires(Polynomial value) {
	{
		value.try_shift(1)
	} -> std::same_as<std::expected<void, polynomial::PolynomialError>>;
};

template <typename Polynomial>
concept ResizableDenseCoefficientStorage =
		requires(Polynomial value) { value.coeffs_dense().conservativeResize(2); };

template <typename Polynomial>
concept ResizableBasisCoefficientStorage =
		requires(Polynomial value) { value.coeffs().conservativeResize(2); };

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

TEST_CASE("The 0.4 polynomial mutation contract is versioned",
          "[unit][polynomial][api][migration]") {
	STATIC_REQUIRE(quest_qsvt::cmake::project_version_major == 0);
	STATIC_REQUIRE(quest_qsvt::cmake::project_version_minor == 4);
	STATIC_REQUIRE(quest_qsvt::cmake::project_version_patch == 0);
	STATIC_REQUIRE_FALSE(
			ResizableDenseCoefficientStorage<polynomial::Monomial<double>>);
	STATIC_REQUIRE_FALSE(
			ResizableBasisCoefficientStorage<polynomial::Monomial<double>>);
}

TEST_CASE("Only Laurent polynomials expose exponent shifts",
          "[unit][polynomial][shift]") {
	STATIC_REQUIRE(ShiftablePolynomial<polynomial::Laurent<double>>);
	STATIC_REQUIRE(LegacyShiftResult<polynomial::Laurent<double>>);
	STATIC_REQUIRE(TypedShiftResult<polynomial::Laurent<double>>);
	STATIC_REQUIRE_FALSE(ShiftablePolynomial<polynomial::Monomial<double>>);
	STATIC_REQUIRE_FALSE(ShiftablePolynomial<polynomial::Chebyshev<double>>);
}

TEST_CASE("Polynomial exponent ranges fail closed at integer boundaries",
          "[unit][polynomial][exponents][overflow]") {
	using Error = polynomial::PolynomialError;
	using Laurent = polynomial::Laurent<double>;
	using Monomial = polynomial::Monomial<double>;
	using Vec = Laurent::Vec;
	auto const int_min = std::numeric_limits<int>::min();
	auto const int_max = std::numeric_limits<int>::max();
	STATIC_REQUIRE_FALSE(ResizableDenseCoefficientStorage<Laurent>);
	STATIC_REQUIRE_FALSE(ResizableBasisCoefficientStorage<Monomial>);

	auto invalid = Laurent::create(Vec::Ones(2), int_max);
	REQUIRE_FALSE(invalid.has_value());
	CHECK(invalid.error() == Error::ExponentRangeOverflow);
	CHECK_THROWS_AS(Laurent(Vec::Ones(2), int_max), std::length_error);

	auto low = require_value(Laurent::create(Vec::Ones(1), int_min));
	auto high = require_value(Laurent::create(Vec::Ones(1), int_max));
	CHECK(low.allocated_range() == std::pair{int_min, int_min});
	CHECK(high.allocated_range() == std::pair{int_max, int_max});
	CHECK(std::as_const(low).at(int_max) == 0.0);
	CHECK(std::as_const(high).at(int_min) == 0.0);
	CHECK(low.evaluate(1.0) == 1.0);
	CHECK(high.evaluate(1.0) == 1.0);
	CHECK(low.effective_order_wide() ==
	      static_cast<std::size_t>(int_max) + std::size_t{1});
	CHECK_THROWS_AS(low.effective_order(), std::length_error);
	CHECK(high.effective_order_wide() == static_cast<std::size_t>(int_max));
	CHECK(high.effective_order() == int_max);
	CHECK(fmt::format("{}", low) == fmt::format("1·x^{}", int_min));
	CHECK(fmt::format("{}", high) == fmt::format("1·x^{}", int_max));

	auto shifted_high = high.try_shift(1);
	REQUIRE_FALSE(shifted_high.has_value());
	CHECK(shifted_high.error() == Error::ExponentRangeOverflow);
	CHECK(high.offset() == int_max);
	CHECK_THROWS_AS(high.shift(1), std::length_error);
	CHECK(high.offset() == int_max);
	auto shifted_low = low.try_shift(-1);
	REQUIRE_FALSE(shifted_low.has_value());
	CHECK(shifted_low.error() == Error::ExponentRangeOverflow);
	CHECK(low.offset() == int_min);
	auto chainable = require_value(Laurent::create({1.0}, 0));
	CHECK(std::addressof(chainable.shift(1)) == std::addressof(chainable));
	CHECK(chainable.offset() == 1);

	auto const sum = low + high;
	REQUIRE_FALSE(sum.has_value());
	CHECK(sum.error() == Error::ExponentRangeOverflow);
	auto const difference = low - high;
	REQUIRE_FALSE(difference.has_value());
	CHECK(difference.error() == Error::ExponentRangeOverflow);

	auto one = require_value(Laurent::create(Vec::Ones(1), 1));
	auto const product = high * one;
	REQUIRE_FALSE(product.has_value());
	CHECK(product.error() == Error::ExponentRangeOverflow);

	auto const derivative = low.derivative();
	REQUIRE_FALSE(derivative.has_value());
	CHECK(derivative.error() == Error::ExponentRangeOverflow);
	auto const integral = high.integral();
	REQUIRE_FALSE(integral.has_value());
	CHECK(integral.error() == Error::ExponentRangeOverflow);

	auto const reflected = low.try_conjugate();
	REQUIRE_FALSE(reflected.has_value());
	CHECK(reflected.error() == Error::ExponentRangeOverflow);

	auto singleton = require_value(Laurent::create({2.0}, 5));
	auto singleton_sharp = singleton.try_sharp();
	REQUIRE(singleton_sharp.has_value());
	CHECK(singleton_sharp->allocated_range() == std::pair{1, 1});
	CHECK(std::as_const(*singleton_sharp).at(1) == 2.0);

	auto displaced = require_value(Laurent::create({2.0, 3.0}, 2));
	auto displaced_sharp = displaced.try_sharp();
	REQUIRE(displaced_sharp.has_value());
	CHECK(displaced_sharp->allocated_range() == std::pair{1, 2});
	CHECK(std::as_const(*displaced_sharp).at(1) == 3.0);
	CHECK(std::as_const(*displaced_sharp).at(2) == 2.0);

	auto const low_sharp = low.try_sharp();
	REQUIRE_FALSE(low_sharp.has_value());
	CHECK(low_sharp.error() == Error::ExponentRangeOverflow);

	auto const before = low.allocated_range();
	auto const growth = low.set_coefficient(int_max, 2.0);
	REQUIRE_FALSE(growth.has_value());
	CHECK(growth.error() == Error::ExponentRangeOverflow);
	CHECK(low.allocated_range() == before);

	auto endpoint_result = high.try_truncate(int_min, int_max);
	REQUIRE_FALSE(endpoint_result.has_value());
	CHECK(endpoint_result.error() == Error::ExponentRangeOverflow);
	endpoint_result = high.try_truncate(int_max, int_max);
	REQUIRE(endpoint_result.has_value());
	auto const& endpoint = *endpoint_result;
	CHECK(endpoint.size() == 1);
	CHECK(endpoint.offset() == int_max);
	CHECK(std::as_const(endpoint).at(int_max) == 1.0);

	auto padded = require_value(Laurent::create({1.0}, 0));
	auto padded_result = padded.try_truncate(-1, 1);
	REQUIRE(padded_result.has_value());
	CHECK(padded_result->allocated_range() == std::pair{-1, 1});
	CHECK(padded_result->size() == 3);
	CHECK(std::as_const(*padded_result).at(-1) == 0.0);
	CHECK(std::as_const(*padded_result).at(0) == 1.0);
	CHECK(std::as_const(*padded_result).at(1) == 0.0);

	auto const zero_roots = high.try_evaluate_at_roots_of_unity(0);
	REQUIRE_FALSE(zero_roots.has_value());
	CHECK(zero_roots.error() == Error::InvalidArgument);
	if constexpr (std::numeric_limits<std::size_t>::max() >
	              static_cast<std::size_t>(
										std::numeric_limits<Eigen::Index>::max())) {
		auto const too_many_roots = high.try_evaluate_at_roots_of_unity(
				static_cast<std::size_t>(std::numeric_limits<Eigen::Index>::max()) + 1);
		REQUIRE_FALSE(too_many_roots.has_value());
		CHECK(too_many_roots.error() == Error::ResourceOverflow);
	}
	if constexpr (std::numeric_limits<std::size_t>::max() >
	              static_cast<std::size_t>(std::numeric_limits<int>::max())) {
		using Chebyshev = polynomial::Chebyshev<double>;
		Chebyshev const chebyshev{Chebyshev::Vec::Ones(1)};
		auto const too_many_general_roots =
				chebyshev.try_evaluate_at_roots_of_unity(
						static_cast<std::size_t>(std::numeric_limits<int>::max()) + 1);
		REQUIRE_FALSE(too_many_general_roots.has_value());
		CHECK(too_many_general_roots.error() == Error::ResourceOverflow);
		auto const too_many_root_pairs = chebyshev.try_roots_of_unity_with_values(
				static_cast<std::size_t>(std::numeric_limits<int>::max()) + 1);
		REQUIRE_FALSE(too_many_root_pairs.has_value());
		CHECK(too_many_root_pairs.error() == Error::ResourceOverflow);
	}
	CHECK(Laurent{}.effective_order() == 0);
	CHECK(Laurent{}.effective_order_wide() == 0);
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
