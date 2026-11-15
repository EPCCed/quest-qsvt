#include <qsp_approximation_search.hpp>

#include <catch2/catch_test_macros.hpp>
#include <hpx/modules/executors.hpp>

#include <limits>

using namespace qsp_tools;

namespace {
struct CountedResourceLine final {
	std::size_t* evaluations;
	template <typename Scalar>
	auto operator()(Scalar const& x) const -> Scalar {
		++*evaluations;
		return x / Scalar{4};
	}
};
}  // namespace

TEST_CASE("Search work remains cumulative across degree attempts",
          "[unit][remez][tolerance_search][search_resources]") {
	auto evaluations = std::size_t{};
	auto options = approximation::ToleranceOptions<double>{
			.construction = {.degree = 0},
			.criterion = {.tolerance = 1e-10},
			.limits = {.max_degree = 1},
			.retention = approximation::CandidateRetention::last_complete};
	auto run = [&] {
		evaluations = 0;
		auto request = approximation::ToleranceRequest<double>::create(options);
		REQUIRE(request);
		return approximation::approximate_tolerance(
				hpx::execution::sequenced_executor{},
				approximation::CertifiedRemez<double>{},
				CountedResourceLine{&evaluations}, *request);
	};
	auto complete = run();
	REQUIRE(complete.result);
	REQUIRE(complete.attempts == 2);
	auto const full_evaluations = evaluations;
	options.limits.max_degree = 0;
	auto first = run();
	REQUIRE(first.attempts == 1);
	REQUIRE(first.last);
	auto const first_evaluations = evaluations;
	REQUIRE(complete.charged_work > first.charged_work);

	options.limits.max_degree = 1;
	options.limits.max_work = complete.charged_work - 1U;
	auto denied = run();
	CHECK_FALSE(denied.result);
	CHECK(denied.attempts == 1);
	CHECK(evaluations == first_evaluations);
	CHECK(denied.charged_work == first.charged_work);
	REQUIRE(denied.last);
	CHECK(denied.last->requested_degree() == 0);
	REQUIRE(denied.failure);
	CHECK(denied.failure->code == approximation::FailureCode::resource_limit);
	REQUIRE(denied.failure->exhausted);
	CHECK(denied.failure->exhausted->resource ==
	      approximation::Resource::logical_work);
	CHECK(denied.failure->exhausted->requested == complete.charged_work);
	CHECK(denied.failure->exhausted->available == complete.charged_work - 1U);
	CHECK_FALSE(denied.failure->requested_bytes);
	CHECK_FALSE(denied.failure->available_bytes);

	options.limits.max_work = complete.charged_work;
	auto exact = run();
	REQUIRE(exact.result);
	CHECK(exact.attempts == 2);
	CHECK(exact.charged_work == complete.charged_work);
	CHECK(evaluations == full_evaluations);
}

TEST_CASE("Bounded search rejects full-work overflow before production",
          "[unit][remez][tolerance_search][search_resources]") {
	auto remez_options = remez::RemezOptions<double>{};
	remez_options.max_iterations = std::numeric_limits<std::size_t>::max();
	auto config = remez::RemezConfig<double>::create(remez_options);
	REQUIRE(config);
	auto request = approximation::ToleranceRequest<double>::create(
			{.construction = {.degree = 1},
			 .criterion = {.tolerance = 1e-10},
			 .limits = {.max_degree = 1,
			            .max_work = std::numeric_limits<std::size_t>::max()},
			 .retention = approximation::CandidateRetention::last_complete});
	REQUIRE(request);
	auto evaluations = std::size_t{};
	auto result = approximation::approximate_tolerance(
			hpx::execution::sequenced_executor{},
			approximation::CertifiedRemez<double>{*config},
			CountedResourceLine{&evaluations}, *request);
	CHECK(evaluations == 0);
	CHECK(result.attempts == 0);
	CHECK(result.charged_work == 0);
	CHECK(result.planned_peak_bytes == 0);
	CHECK_FALSE(result.result);
	CHECK_FALSE(result.last);
	REQUIRE(result.failure);
	CHECK(result.failure->code == approximation::FailureCode::resource_overflow);
	CHECK(result.failure->remez_cause == remez::RemezFailure::ResourceOverflow);
	CHECK_FALSE(result.failure->exhausted);
}
