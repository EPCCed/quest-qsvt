#include "interpolation_constructor.hpp"

#include <catch2/catch_test_macros.hpp>
#include <hpx/modules/executors.hpp>

#include <cfenv>
#include <stdexcept>

TEST_CASE(
		"Interpolation scopes nearest rounding and restores the caller after "
		"callback failure",
		"[approximation][interpolation_environment]") {
	namespace app = qsp_tools::approximation;
	namespace interp = test::approximation_bench::interpolation;
	auto const original = std::fegetround();
	struct Restore final {
		int mode;
		~Restore() { std::fesetround(mode); }
	} restore{original};
	auto request = app::FixedDegreeRequest<double>::create({.degree = 4});
	REQUIRE(request);
	REQUIRE(std::fesetround(FE_UPWARD) == 0);
	auto calls = std::size_t{};
	auto target = [&](double x) {
		++calls;
		if (std::fegetround() != FE_TONEAREST)
			throw std::runtime_error{"target evaluated outside nearest scope"};
		return x * x;
	};
	auto session = interp::Session<double>{};
	auto result = app::approximate(
			hpx::execution::sequenced_executor{},
			interp::Constructor<interp::Grid::extrema, double>{session}, target,
			*request);
	REQUIRE(result);
	CHECK(calls == 5);
	CHECK(std::fegetround() == FE_UPWARD);
	CHECK(result->coefficients()[0] == 0.5);
	auto other = interp::Session<double>{};
	auto failing = app::approximate(
			hpx::execution::sequenced_executor{},
			interp::Constructor<interp::Grid::roots, double>{other},
			[](double) -> double { throw std::runtime_error{"declared failure"}; },
			*request);
	CHECK_FALSE(failing);
	CHECK(std::fegetround() == FE_UPWARD);
}
