#include <cmath>
#include <complex>
#include <cstddef>
#include <limits>
#include <vector>

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>

#include "nlft.hpp"
#include "polynomial.hpp"

using namespace qsp_tools;

TEMPLATE_TEST_CASE("NLFT roundtrips every supported scalar precision",
                   "[unit][nlft][precision]",
                   float) {
	using Real = TestType;
	using S = std::complex<Real>;
	auto const tolerance = Real{4096} * std::numeric_limits<Real>::epsilon();
	std::vector<S> const gamma{
			S{static_cast<Real>(0.15), static_cast<Real>(-0.05)},
			S{static_cast<Real>(-0.2), static_cast<Real>(0.1)},
			S{static_cast<Real>(0.05), Real{0.25}}};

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
