#include <qsp_approximation_search.hpp>

#include <catch2/catch_test_macros.hpp>
#include <hpx/modules/executors.hpp>

using namespace qsp_tools;

TEST_CASE(
		"Tolerance search advances past a converged but inaccurate fixed degree",
		"[unit][remez][tolerance_search]") {
	auto function = []<typename Scalar>(Scalar const& x) -> Scalar {
		return x / Scalar{4};
	};
	auto fixed = approximation::FixedDegreeRequest<double>::create({.degree = 0});
	REQUIRE(fixed);
	auto executor = hpx::execution::sequenced_executor{};
	auto method = approximation::CertifiedRemez<double>{};
	auto constant =
			approximation::approximate(executor, method, function, *fixed);
	REQUIRE(constant);
	REQUIRE(constant->error().uniform_upper_bound);
	CHECK(constant->error().uniform_upper_bound->value > 0.2);

	auto request = approximation::ToleranceRequest<double>::create(
			{.construction = fixed->options(),
			 .criterion = {.tolerance = 1e-10,
			               .evidence =
			                   approximation::AcceptanceEvidence::uniform_bound},
			 .limits = {.max_degree = 2}});
	REQUIRE(request);
	auto result = approximation::approximate_tolerance(executor, method, function,
	                                                   *request);
	REQUIRE(result.result);
	CHECK(result.result->requested_degree() == 1);
	CHECK(result.attempts == 2);
	CHECK_FALSE(result.failure);
	REQUIRE(result.result->error().uniform_upper_bound);
	CHECK(result.result->error().uniform_upper_bound->value <= 1e-10);
}
