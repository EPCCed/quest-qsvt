#include "interpolation_constructor.hpp"

#include <catch2/catch_test_macros.hpp>
#include <hpx/modules/executors.hpp>

namespace app = qsp_tools::approximation;
namespace interp = test::approximation_bench::interpolation;

TEST_CASE(
		"Shared doubling search retains candidates and reuses exact node indices",
		"[approximation][interpolation_schedule]") {
	auto check = []<interp::Grid grid>() {
		auto session = interp::Session<double>{};
		auto method = interp::Constructor<grid, double>{session};
		auto calls = std::size_t{};
		auto target = [&](double x) {
			++calls;
			return std::exp(x);
		};
		auto options = app::ToleranceOptions<double>{};
		options.construction.degree = 4;
		options.construction.normalization = 4;
		options.criterion = {
				.tolerance = 0,
				.evidence = app::AcceptanceEvidence::equispaced_samples,
				.samples_per_interval = 17};
		options.limits.max_degree = 16;
		options.degree_schedule = app::DegreeSchedule::doubling;
		options.retention = app::CandidateRetention::last_and_best;
		options.retain_history = true;
		auto request = app::ToleranceRequest<double>::create(options);
		REQUIRE(request);
		auto result =
				app::approximate_tolerance(hpx::execution::sequenced_executor{},
				                           std::tuple{method}, target, *request);
		REQUIRE(result.failure);
		REQUIRE(result.failure->exhausted);
		CHECK(result.failure->exhausted->resource == app::Resource::degree);
		CHECK(result.failure->exhausted->requested == 32);
		CHECK(result.attempts == 3);
		REQUIRE(result.history.size() == 3);
		CHECK(std::get<app::AttemptRecord<double>>(result.history[0]).degree == 4);
		CHECK(std::get<app::AttemptRecord<double>>(result.history[1]).degree == 8);
		CHECK(std::get<app::AttemptRecord<double>>(result.history[2]).degree == 16);
		CHECK(session.statistics.target_calls ==
		      (grid == interp::Grid::extrema ? 17 : 29));
		CHECK(calls == session.statistics.target_calls + 3U * 17U);
		CHECK(session.statistics.peak_sample_bytes == 26U * sizeof(double));
		REQUIRE(result.last);
		CHECK(std::get<app::ChebyshevApproximation<double>>(*result.last)
		          .requested_degree() == 16);
		CHECK_FALSE(std::get<app::ChebyshevApproximation<double>>(*result.last)
		                .error()
		                .uniform_upper_bound);
	};
	SECTION("extrema") {
		check.operator()<interp::Grid::extrema>();
	}
	SECTION("roots") {
		check.operator()<interp::Grid::roots>();
	}
}
