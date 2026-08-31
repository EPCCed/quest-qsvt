#include <array>
#include <cmath>
#include <complex>
#include <cstddef>
#include <expected>
#include <limits>
#include <vector>

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_all.hpp>

#include "nlft.hpp"
#include "polynomial.hpp"

using namespace qsp_tools;
using namespace qsp_tools::polynomial;
using namespace qsp_tools::nlft;
using namespace Catch;

TEST_CASE("Forward NLFT applies its support delay once and roundtrips",
          "[unit][nlft][support]") {
	using S = std::complex<double>;
	std::vector<S> const gamma{S{0.15, -0.05}, S{-0.2, 0.1}, S{0.05, 0.25}};

	for (int const delay : {3, -4, std::numeric_limits<int>::min()}) {
		nlft::ForwardResult<S> forward = std::unexpected(nlft::Error::InvalidInput);
		INFO("delay=" << delay);
		REQUIRE_NOTHROW(forward = nlft::forward_transform(gamma, delay));
		REQUIRE(forward.has_value());
		CHECK(forward->a.offset() == -2);
		CHECK(forward->a.size() == 3);
		CHECK(forward->b.offset() == delay);
		CHECK(forward->b.size() == 3);

		auto inverse = nlft::inverse_transform(forward->a, forward->b);
		REQUIRE(inverse.has_value());
		REQUIRE(inverse->reflection_coefficients.size() == gamma.size());
		for (std::size_t idx = 0; idx < gamma.size(); ++idx) {
			CHECK_THAT(std::abs(inverse->reflection_coefficients[idx] - gamma[idx]),
			           Matchers::WithinAbs(0.0, 1e-12));
		}
	}
}

TEMPLATE_TEST_CASE("NLFT roundtrips every supported scalar precision",
                   "[unit][nlft][precision]",
                   float,
                   double,
                   long double) {
	using Real = TestType;
	using S = std::complex<Real>;
	auto const tolerance = Real{4096} * std::numeric_limits<Real>::epsilon();
	std::vector<S> const gamma{S{Real{0.15}, Real{-0.05}},
	                           S{Real{-0.2}, Real{0.1}},
	                           S{Real{0.05}, Real{0.25}}};

	auto const forward = nlft::forward_transform(gamma, -3);
	REQUIRE(forward.has_value());
	CHECK(forward->a.offset() == -2);
	CHECK(forward->b.offset() == -3);
	CHECK(forward->a.coeffs_dense().allFinite());
	CHECK(forward->b.coeffs_dense().allFinite());

	auto const inverse = nlft::inverse_transform(forward->a, forward->b);
	REQUIRE(inverse.has_value());
	REQUIRE(inverse->reflection_coefficients.size() == gamma.size());
	for (std::size_t idx = 0; idx < gamma.size(); ++idx) {
		INFO("index=" << idx);
		CHECK(std::abs(inverse->reflection_coefficients[idx] - gamma[idx]) <=
		      tolerance);
	}
}

TEST_CASE("Forward NLFT rejects empty input and overflowing support",
          "[unit][nlft][invalid][support]") {
	using S = std::complex<double>;

	auto const empty = nlft::forward_transform(std::vector<S>{});
	REQUIRE_FALSE(empty.has_value());
	CHECK(empty.error() == nlft::Error::InvalidInput);

	std::vector<S> const gamma{S{0.1, 0.0}, S{0.2, 0.0}};
	nlft::ForwardResult<S> overflow =
			std::unexpected(nlft::Error::MultiplyFailed);
	auto const invoke_overflowing_support = [&] {
		overflow = nlft::forward_transform(gamma, std::numeric_limits<int>::max());
	};
	REQUIRE_NOTHROW(invoke_overflowing_support());
	REQUIRE_FALSE(overflow.has_value());
	CHECK(overflow.error() == nlft::Error::InvalidInput);
}

TEST_CASE("NLFT rejects non-finite public input",
          "[unit][nlft][invalid][finite]") {
	using S = std::complex<double>;
	using Poly = Laurent<S>;

	std::array<S, 4> const invalid_values{
			S{std::numeric_limits<double>::quiet_NaN(), 0.0},
			S{0.0, std::numeric_limits<double>::quiet_NaN()},
			S{std::numeric_limits<double>::infinity(), 0.0},
			S{0.0, std::numeric_limits<double>::infinity()}};
	for (S const invalid : invalid_values) {
		INFO("invalid=" << invalid);
		auto const forward =
				nlft::forward_transform(std::vector<S>{S{0.1, 0.0}, invalid});
		REQUIRE_FALSE(forward.has_value());
		CHECK(forward.error() == nlft::Error::InvalidInput);

		Poly const valid{{S{0.9, 0.0}}, 0};
		Poly const non_finite{{invalid}, 0};
		auto const bad_a = nlft::inverse_transform(non_finite, valid);
		REQUIRE_FALSE(bad_a.has_value());
		CHECK(bad_a.error() == nlft::Error::InvalidInput);

		auto const bad_b = nlft::inverse_transform(valid, non_finite);
		REQUIRE_FALSE(bad_b.has_value());
		CHECK(bad_b.error() == nlft::Error::InvalidInput);
	}
}

TEST_CASE("NLFT never returns non-finite public outputs",
          "[unit][nlft][finite]") {
	using S = std::complex<double>;
	auto const largest = std::numeric_limits<double>::max();

	auto const forward = nlft::forward_transform(std::vector<S>{S{largest, 0.0}});
	REQUIRE(forward.has_value());
	CHECK(forward->a.coeffs_dense().allFinite());
	CHECK(forward->b.coeffs_dense().allFinite());

	using Poly = Laurent<S>;
	auto const above_zero_guard = 2.0 * polynomial::machine_threshold<S>();
	Poly const a{{S{above_zero_guard, 0.0}}, 0};
	Poly const b{{S{largest, 0.0}}, 0};
	auto const inverse = nlft::inverse_transform(a, b);
	REQUIRE_FALSE(inverse.has_value());
	CHECK(inverse.error() == nlft::Error::InvalidInput);
}

TEST_CASE("NLFT preserves a finite extreme complex base direction",
          "[unit][nlft][finite][extreme]") {
	using S = std::complex<double>;
	auto const largest = std::numeric_limits<double>::max();
	auto const expected_component = std::sqrt(0.5);

	auto const forward =
			nlft::forward_transform(std::vector<S>{S{largest, largest}});

	REQUIRE(forward);
	REQUIRE(forward->a.coeffs_dense().allFinite());
	REQUIRE(forward->b.coeffs_dense().allFinite());
	auto const response = forward->b.at(0);
	CHECK_THAT(response.real(), Catch::Matchers::WithinRel(expected_component));
	CHECK_THAT(response.imag(), Catch::Matchers::WithinRel(expected_component));
	CHECK_THAT(std::norm(forward->a.at(0)) + std::norm(response),
	           Catch::Matchers::WithinRel(1.0));

	auto const inverse = nlft::inverse_transform(forward->a, forward->b);
	REQUIRE(inverse);
	REQUIRE(inverse->reflection_coefficients.size() == 1U);
	CHECK(std::isfinite(inverse->reflection_coefficients.front().real()));
	CHECK(std::isfinite(inverse->reflection_coefficients.front().imag()));
	CHECK_THAT(inverse->reflection_coefficients.front().real() / largest,
	           Catch::Matchers::WithinRel(1.0));
	CHECK_THAT(inverse->reflection_coefficients.front().imag() / largest,
	           Catch::Matchers::WithinRel(1.0));
}
