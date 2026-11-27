#include <catch2/catch_test_macros.hpp>
#include <hpx/modules/executors.hpp>
#include <new>
#include <stdexcept>
#include "interpolation_constructor.hpp"

namespace app = qsp_tools::approximation;
namespace interp = test::approximation_bench::interpolation;

TEST_CASE(
		"Interpolation search retains complete candidates before later failures",
		"[approximation][interpolation_search_contract]") {
	auto session = interp::Session<double>{};
	auto method = interp::Constructor<interp::Grid::extrema, double>{session};
	auto options = app::ToleranceOptions<double>{};
	options.construction.degree = 4;
	options.criterion = {.tolerance = 0,
	                     .evidence = app::AcceptanceEvidence::equispaced_samples,
	                     .samples_per_interval = 17};
	options.limits.max_degree = 16;
	options.degree_schedule = app::DegreeSchedule::doubling;
	options.retention = app::CandidateRetention::last_and_best;
	auto fail_at = std::size_t{23};
	auto allocation = false;
	SECTION("the next producer throws") {}
	SECTION("the next producer reports allocation failure") {
		allocation = true;
	}
	SECTION("the next completed candidate's observation throws") {
		fail_at = 27;
	}
	auto calls = std::size_t{};
	auto target = [&](double x) {
		if (++calls == fail_at) {
			if (allocation)
				throw std::bad_alloc{};
			throw std::runtime_error{"declared target failure"};
		}
		return std::exp(x);
	};
	auto request = app::ToleranceRequest<double>::create(options);
	REQUIRE(request);
	auto result =
			app::approximate_tolerance(hpx::execution::sequenced_executor{},
			                           std::tuple{method}, target, *request);
	REQUIRE(result.failure);
	CHECK(result.failure->code == (allocation
																		 ? app::FailureCode::allocation_failure
																		 : app::FailureCode::construction_failure));
	REQUIRE(result.last);
	REQUIRE(result.best);
	auto const& last =
			std::get<app::ChebyshevApproximation<double>>(*result.last);
	auto const& best =
			std::get<app::ChebyshevApproximation<double>>(*result.best);
	CHECK(best.requested_degree() == 4);
	CHECK(last.requested_degree() == (fail_at == 27 ? 8 : 4));
	CHECK(result.last_error.has_value() == (fail_at != 27));
	CHECK(session.degree == (fail_at == 27 ? 8 : 4));
	CHECK(calls == fail_at);
	if (fail_at != 27)
		CHECK(&last.polynomial() == &best.polynomial());
}

TEST_CASE(
		"Interpolation search admits exact shared caps and rejects one less before "
		"production",
		"[approximation][interpolation_search_contract]") {
	auto run = [](app::SearchLimits limits) {
		auto session = interp::Session<double>{};
		auto options = app::ToleranceOptions<double>{};
		options.construction.degree = 4;
		options.criterion = {
				.tolerance = 0,
				.evidence = app::AcceptanceEvidence::equispaced_samples,
				.samples_per_interval = 17};
		options.limits = limits;
		options.degree_schedule = app::DegreeSchedule::doubling;
		options.retention = app::CandidateRetention::last_and_best;
		options.retain_history = true;
		auto request = app::ToleranceRequest<double>::create(options);
		REQUIRE(request);
		return app::approximate_tolerance(
				hpx::execution::sequenced_executor{},
				std::tuple{interp::Constructor<interp::Grid::extrema, double>{session}},
				[](double x) { return std::exp(x); }, *request);
	};
	auto baseline = run({.max_degree = 16});
	REQUIRE(baseline.failure);
	REQUIRE(baseline.attempts == 3);
	auto limits =
			app::SearchLimits{.max_degree = 16,
			                  .max_work = baseline.charged_work,
			                  .max_resident_bytes = baseline.planned_peak_bytes};
	auto exact = run(limits);
	CHECK(exact.attempts == 3);
	CHECK(exact.charged_work == baseline.charged_work);
	CHECK(exact.planned_peak_bytes == baseline.planned_peak_bytes);
	SECTION("one work unit") {
		--limits.max_work;
	}
	SECTION("one modeled byte") {
		--limits.max_resident_bytes;
	}
	auto shortfall = run(limits);
	REQUIRE(shortfall.failure);
	REQUIRE(shortfall.failure->exhausted);
	CHECK(shortfall.failure->exhausted->requested ==
	      shortfall.failure->exhausted->available + 1U);
	CHECK(shortfall.attempts == 2);
	REQUIRE(shortfall.last);
	CHECK(std::get<app::ChebyshevApproximation<double>>(*shortfall.last)
	          .requested_degree() == 8);
}

TEST_CASE("Doubling advances zero without inserting an off-schedule degree cap",
          "[approximation][interpolation_search_contract]") {
	auto session = interp::Session<double>{};
	auto options = app::ToleranceOptions<double>{};
	options.criterion = {.tolerance = 0,
	                     .evidence = app::AcceptanceEvidence::equispaced_samples,
	                     .samples_per_interval = 17};
	options.limits.max_degree = 3;
	options.degree_schedule = app::DegreeSchedule::doubling;
	options.retain_history = true;
	auto request = app::ToleranceRequest<double>::create(options);
	REQUIRE(request);
	auto result = app::approximate_tolerance(
			hpx::execution::sequenced_executor{},
			std::tuple{interp::Constructor<interp::Grid::extrema, double>{session}},
			[](double x) { return std::exp(x); }, *request);
	REQUIRE(result.failure);
	REQUIRE(result.failure->exhausted);
	CHECK(result.failure->exhausted->requested == 4);
	REQUIRE(result.history.size() == 3);
	CHECK(std::get<app::AttemptRecord<double>>(result.history[0]).degree == 0);
	CHECK(std::get<app::AttemptRecord<double>>(result.history[1]).degree == 1);
	CHECK(std::get<app::AttemptRecord<double>>(result.history[2]).degree == 2);
	CHECK(session.statistics.target_calls == 4);
}
