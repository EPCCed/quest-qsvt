#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>

#include <hpx/modules/executors.hpp>

#include <algorithm>
#include <cfenv>
#include <complex>
#include <limits>

#include "weiss_task_test_access.hpp"
#include "weiss_task_test_helpers.hpp"

TEMPLATE_TEST_CASE(
		"Weiss executor-first nonconstant completion preserves every endpoint",
		"[unit][weiss][graph][completion][ownership][types]",
		long double) {
	using Real = TestType;
	using TestScalar = std::complex<Real>;
	using TestPolynomial = qsp_tools::polynomial::Laurent<TestScalar>;
	auto const tolerance =
			std::max(Real{4096} * std::numeric_limits<Real>::epsilon(),
			         Real{1} / Real{10'000'000'000});
	TestPolynomial b{{TestScalar{}, TestScalar{Real{0.25}, Real{}}}, 0};
	auto rounding = weiss_task_test_helpers::ScopedRoundingMode{FE_DOWNWARD};
	REQUIRE(rounding.active());
	auto const expected = qsp_tools::weiss::complete(b, tolerance);
	REQUIRE(expected.has_value());
	auto future = qsp_tools::weiss::complete(hpx::execution::sequenced_executor{},
	                                         TestPolynomial{b}, tolerance,
	                                         qsp_tools::weiss::Options{});
	b = TestPolynomial{{TestScalar{}}, 0};
	auto actual = future.get();
	REQUIRE(actual.has_value());
	weiss_task_test_helpers::check_report_exact(*actual, *expected);
	CHECK(std::fegetround() == FE_DOWNWARD);
}
