#include "interpolation_constructor.hpp"

#include <catch2/catch_test_macros.hpp>
#include <hpx/modules/executors.hpp>

#include <cfenv>
#include <stdexcept>

TEST_CASE(
		"Public normalization remains canonical at each interpolation boundary",
		"[approximation][interpolation_rounding_diagnostic]") {
	namespace app = qsp_tools::approximation;
	namespace interp = test::approximation_bench::interpolation;
	struct Restore final {
		int mode{std::fegetround()};
		~Restore() { static_cast<void>(std::fesetround(mode)); }
	} restore;
	REQUIRE(restore.mode != -1);
	REQUIRE(std::fesetround(FE_UPWARD) == 0);
	auto options = app::FixedDegreeOptions<double>{};
	options.normalization = 3;
	options.strict_slack = 0x1.5555555555555p-1;
	auto fixed = app::FixedDegreeRequest<double>::create(options);
	REQUIRE(fixed);
	INFO("direct fixed request");
	CHECK(fixed->output_scale() == 0x1.c71c71c71c71dp-4);
	CHECK(std::fegetround() == FE_UPWARD);
	auto first_session = interp::Session<double>{};
	auto direct = app::approximate(hpx::execution::sequenced_executor{},
			interp::Constructor<interp::Grid::extrema, double>{first_session},
			[](double) { return 1.0; }, *fixed);
	REQUIRE(direct);
	CHECK(direct->output_scale() == fixed->output_scale());
	CHECK(direct->coefficients()[0] == fixed->output_scale());
	CHECK(std::fegetround() == FE_UPWARD);
	auto search_options = app::ToleranceOptions<double>{};
	search_options.construction = fixed->options();
	search_options.criterion = {.tolerance = 0,
	                           .evidence = app::AcceptanceEvidence::equispaced_samples,
	                           .samples_per_interval = 3};
	search_options.limits.max_degree = 0;
	auto search = app::ToleranceRequest<double>::create(search_options);
	REQUIRE(search);
	INFO("tolerance request");
	CHECK(search->construction().output_scale() == fixed->output_scale());
	CHECK(search->construction().output_scale() == 0x1.c71c71c71c71dp-4);
	CHECK(std::fegetround() == FE_UPWARD);
	auto second_session = interp::Session<double>{};
	auto result = app::approximate_tolerance(hpx::execution::sequenced_executor{},
			std::tuple{interp::Constructor<interp::Grid::extrema, double>{second_session}},
			[](double) { return 1.0; }, *search);
	REQUIRE_FALSE(result.failure);
	REQUIRE(result.result);
	auto const& candidate = std::get<app::ChebyshevApproximation<double>>(*result.result);
	INFO("searched candidate");
	CHECK(candidate.output_scale() == search->construction().output_scale());
	CHECK(candidate.output_scale() == 0x1.c71c71c71c71dp-4);
	CHECK(candidate.coefficients()[0] == candidate.output_scale());
	CHECK(std::fegetround() == FE_UPWARD);
}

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
