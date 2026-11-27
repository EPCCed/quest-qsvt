#include "interpolation_constructor.hpp"

#include <catch2/catch_test_macros.hpp>
#include <hpx/modules/executors.hpp>

#include <stdexcept>

namespace app = qsp_tools::approximation;
namespace interp = test::approximation_bench::interpolation;

TEST_CASE(
		"Point interpolation honors affine mapping normalization and projected "
		"parity",
		"[approximation][interpolation_boundaries]") {
	auto session = interp::Session<double>{};
	auto method = interp::Constructor<interp::Grid::extrema, double>{session};
	auto points = std::vector<double>{};
	auto target = [&](double x) {
		points.push_back(x);
		auto const y = (x - 4.0) / 2.0;
		return 1.0 + y + y * y;
	};
	auto request = app::FixedDegreeRequest<double>::create(
			{.degree = 2,
			 .physical_domain = {2.0, 6.0},
			 .normalization = 2.0,
			 .strict_slack = 0.25,
			 .parity = app::ParityRequirement::even});
	REQUIRE(request);
	auto result = app::approximate(hpx::execution::sequenced_executor{}, method,
	                               target, *request);
	REQUIRE(result);
	CHECK(points == std::vector<double>{6.0, 4.0, 2.0});
	CHECK(result->coefficients()[0] == 0.5625);
	CHECK(result->coefficients()[1] == 0);
	CHECK(result->coefficients()[2] == 0.1875);
	CHECK(result->evaluate(6.0) == 0.75);
	// Projecting coefficients changes the original target; no sampled or
	// uniform error claim is invented by successful fixed-degree construction.
	CHECK(result->output_scale() * target(6.0) - result->evaluate(6.0) == 0.375);
	CHECK_FALSE(result->error().sampled_maximum);
	CHECK_FALSE(result->error().uniform_upper_bound);
}

TEST_CASE("Unsupported callable domains reject before interpolation calls",
          "[approximation][interpolation_boundaries]") {
	auto options = app::FixedDegreeOptions<double>{.degree = 4};
	SECTION("excluded fitting gap has no declared callable extension") {
		options.fitting_set = {{-1.0, -0.5}, {0.5, 1.0}};
	}
	SECTION("adjacent endpoints do not cover mapped extrema") {
		options.physical_domain = {1.0, std::nextafter(1.0, 2.0)};
	}
	auto request = app::FixedDegreeRequest<double>::create(options);
	REQUIRE(request);
	auto calls = std::size_t{};
	auto target = [&](double) {
		++calls;
		return 1.0;
	};
	auto session = interp::Session<double>{};
	auto result = app::approximate(
			hpx::execution::sequenced_executor{},
			interp::Constructor<interp::Grid::extrema, double>{session}, target,
			*request);
	REQUIRE_FALSE(result);
	CHECK(result.error().code == app::FailureCode::unsupported_request);
	CHECK(calls == 0);
}

TEST_CASE(
		"Interpolation failures preserve committed samples without publishing "
		"partial candidates",
		"[approximation][interpolation_boundaries]") {
	auto session = interp::Session<double>{};
	auto method = interp::Constructor<interp::Grid::extrema, double>{session};
	auto request = app::FixedDegreeRequest<double>::create({.degree = 4});
	REQUIRE(request);
	auto calls = std::size_t{};
	auto fails = false;
	auto target = [&](double x) -> double {
		++calls;
		if (fails)
			throw std::runtime_error{"point failure"};
		return x * x;
	};
	auto first = app::approximate(hpx::execution::sequenced_executor{}, method,
	                              target, *request);
	REQUIRE(first);
	auto original = session.samples;
	fails = true;
	auto bigger = app::FixedDegreeRequest<double>::create({.degree = 8});
	REQUIRE(bigger);
	auto second = app::approximate(hpx::execution::sequenced_executor{}, method,
	                               target, *bigger);
	REQUIRE_FALSE(second);
	CHECK(second.error().code == app::FailureCode::construction_failure);
	CHECK(session.degree == 4);
	CHECK(session.samples == original);
	CHECK(session.statistics.target_calls == 6);
	CHECK(calls == 6);
}

TEST_CASE(
		"Coefficient resolution cannot establish sampled acceptance or a uniform "
		"proof",
		"[approximation][interpolation_boundaries]") {
	auto session = interp::Session<double>{};
	auto method = interp::Constructor<interp::Grid::extrema, double>{session};
	auto target = [](double x) {
		auto a = 1.0;
		auto b = x;
		for (int k = 2; k <= 16; ++k) {
			auto c = 2.0 * x * b - a;
			a = b;
			b = c;
		}
		return b;
	};
	auto options = app::ToleranceOptions<double>{};
	options.construction.degree = 4;
	options.criterion = {.tolerance = 1e-6,
	                     .evidence = app::AcceptanceEvidence::equispaced_samples,
	                     .samples_per_interval = 129};
	options.limits.max_degree = 4;
	options.retention = app::CandidateRetention::last_complete;
	SECTION("independent samples expose an aliased constant") {}
	SECTION("a requested uniform proof is unsupported") {
		options.criterion.evidence = app::AcceptanceEvidence::uniform_bound;
	}
	auto request = app::ToleranceRequest<double>::create(options);
	REQUIRE(request);
	auto result =
			app::approximate_tolerance(hpx::execution::sequenced_executor{},
			                           std::tuple{method}, target, *request);
	CHECK_FALSE(result.result);
	REQUIRE(result.failure);
	REQUIRE(result.last);
	CHECK(session.statistics.coefficient_resolution);
	auto const& last =
			std::get<app::ChebyshevApproximation<double>>(*result.last);
	CHECK(last.coefficients().size() == 5);
	CHECK(std::abs(last.evaluate(0.5) - target(0.5)) > 1.4);
	CHECK_FALSE(last.error().uniform_upper_bound);
}

TEST_CASE("Nonfinite interpolation samples fail without committing a grid",
          "[approximation][interpolation_boundaries]") {
	auto request = app::FixedDegreeRequest<double>::create({.degree = 8});
	REQUIRE(request);
	auto session = interp::Session<double>{};
	auto result = app::approximate(
			hpx::execution::sequenced_executor{},
			interp::Constructor<interp::Grid::roots, double>{session},
			[](double) { return std::numeric_limits<double>::quiet_NaN(); },
			*request);
	REQUIRE_FALSE(result);
	CHECK(result.error().code == app::FailureCode::construction_failure);
	CHECK(session.degree == -1);
	CHECK(session.samples.size() == 0);
	CHECK(session.statistics.target_calls == 1);
}

TEST_CASE(
		"Interpolation FFT integer length overflow rejects before target calls",
		"[approximation][interpolation_boundaries]") {
	auto options = app::ToleranceOptions<double>{};
	options.construction.degree = std::numeric_limits<int>::max() - 1;
	options.limits.max_degree = options.construction.degree;
	options.criterion.evidence = app::AcceptanceEvidence::equispaced_samples;
	auto request = app::ToleranceRequest<double>::create(options);
	REQUIRE(request);
	auto calls = std::size_t{};
	auto session = interp::Session<double>{};
	auto result = app::approximate_tolerance(
			hpx::execution::sequenced_executor{},
			std::tuple{interp::Constructor<interp::Grid::extrema, double>{session}},
			[&](double) {
				++calls;
				return 0.0;
			},
			*request);
	REQUIRE(result.failure);
	CHECK(result.failure->code == app::FailureCode::resource_overflow);
	CHECK(calls == 0);
	CHECK(session.samples.size() == 0);
}

TEST_CASE(
		"Root sample-count doubling uses disjoint grids and counts transactional "
		"overlap",
		"[approximation][interpolation_boundaries]") {
	auto session = interp::Session<double>{};
	auto method = interp::Constructor<interp::Grid::roots, double>{session};
	auto calls = std::size_t{};
	auto target = [&](double x) {
		++calls;
		return x;
	};
	for (int degree : {3, 7, 15}) {
		auto request = app::FixedDegreeRequest<double>::create({.degree = degree});
		REQUIRE(request);
		auto result = app::approximate(hpx::execution::sequenced_executor{}, method,
		                               target, *request);
		REQUIRE(result);
		CHECK(result->coefficients().size() == degree + 1);
	}
	CHECK(calls == 28);
	CHECK(session.statistics.target_calls == 28);
	CHECK(session.statistics.reused_samples == 0);
	CHECK(session.statistics.peak_sample_bytes == 24U * sizeof(double));
}
