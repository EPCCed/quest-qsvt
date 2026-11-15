#include <qsp_approximation_search.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <hpx/modules/executors.hpp>

#include <array>
#include <limits>
#include <variant>

using namespace qsp_tools;

TEST_CASE("Search history is optional and admitted before its producers",
          "[unit][remez][tolerance_search][search_history]") {
	auto isolation = critical_point::RootIsolationConfig<double>::create(
			{.max_work_items = 0});
	REQUIRE(isolation);
	auto remez_options = remez::RemezOptions<double>{};
	remez_options.max_iterations = 1;
	remez_options.root_isolation = *isolation;
	auto config = remez::RemezConfig<double>::create(remez_options);
	REQUIRE(config);
	auto method = approximation::CertifiedRemez<double>{*config};
	auto evaluations = std::size_t{};
	auto function = [&evaluations]<typename Scalar>(Scalar const& x) -> Scalar {
		++evaluations;
		auto const square = Scalar{x * x};
		auto const fourth = Scalar{square * square};
		return Scalar{fourth * fourth / Scalar{4}};
	};
	auto options = approximation::ToleranceOptions<double>{
			.construction = {.degree = 2},
			.criterion = {.tolerance = 1e-6,
			              .evidence =
			                  approximation::AcceptanceEvidence::equispaced_samples,
			              .samples_per_interval = 4},
			.limits = {.max_degree = 4},
			.retention = approximation::CandidateRetention::last_and_best};
	auto run = [&](approximation::ToleranceOptions<double> selected) {
		evaluations = 0;
		auto request =
				approximation::ToleranceRequest<double>::create(std::move(selected));
		REQUIRE(request);
		return approximation::approximate_tolerance(
				hpx::execution::sequenced_executor{}, method, function, *request);
	};
	auto without_history = run(options);
	REQUIRE(without_history.attempts == 3);
	CHECK(without_history.history.empty());
	CHECK(without_history.history.capacity() == 0);
	auto const full_evaluations = evaluations;
	options.retain_history = true;
	auto complete = run(options);
	REQUIRE(complete.attempts == 3);
	REQUIRE(complete.history.size() == 3);
	CHECK(evaluations == full_evaluations);
	CHECK_FALSE(complete.result);
	REQUIRE(complete.failure);
	REQUIRE(complete.failure->exhausted);
	CHECK(complete.failure->exhausted->resource ==
	      approximation::Resource::degree);
	CHECK(complete.planned_peak_bytes > without_history.planned_peak_bytes);
	CHECK(complete.charged_work > without_history.charged_work);
	auto const history_bytes =
			complete.planned_peak_bytes - without_history.planned_peak_bytes;
	auto const expected_errors =
			std::array{0.04517699283645781, 0.0546875, 0.00351032616979121};
	for (std::size_t index = 0; index < complete.history.size(); ++index) {
		auto const& record = complete.history[index];
		CHECK(record.degree == static_cast<int>(index) + 2);
		CHECK(record.method == approximation::CertifiedRemez<double>::name);
		CHECK(record.precision_digits == std::numeric_limits<double>::digits);
		CHECK(record.optimizer_termination ==
		      remez::RemezTermination::StationaryIsolationIncomplete);
		CHECK(record.status == approximation::AttemptStatus::criterion_not_met);
		REQUIRE(record.error);
		auto const* observation =
				std::get_if<approximation::SampledMaximum<double>>(&*record.error);
		REQUIRE(observation != nullptr);
		CHECK(observation->samples == 4);
		CHECK_THAT(observation->value,
		           Catch::Matchers::WithinAbs(expected_errors[index], 1e-12));
	}

	SECTION("the whole finite history capacity is admitted before production") {
		auto first_options = options;
		first_options.retain_history = false;
		first_options.limits.max_degree = 2;
		auto first_only = run(first_options);
		REQUIRE(first_only.attempts == 1);
		auto const first_evaluations = evaluations;
		auto const first_peak = first_only.planned_peak_bytes + history_bytes;
		options.limits.max_resident_bytes = first_peak - 1U;
		auto denied = run(options);
		CHECK(denied.attempts == 0);
		CHECK(evaluations == 0);
		CHECK(denied.history.empty());
		CHECK(denied.history.capacity() == 0);
		CHECK_FALSE(denied.last);
		CHECK_FALSE(denied.best);
		REQUIRE(denied.failure);
		CHECK(denied.failure->code == approximation::FailureCode::resource_limit);
		REQUIRE(denied.failure->exhausted);
		CHECK(denied.failure->exhausted->resource ==
		      approximation::Resource::modeled_bytes);
		CHECK(denied.failure->exhausted->requested == first_peak);
		CHECK(denied.failure->exhausted->available == first_peak - 1U);

		options.limits.max_resident_bytes = first_peak;
		auto admitted = run(options);
		CHECK(admitted.attempts == 1);
		CHECK(evaluations == first_evaluations);
		REQUIRE(admitted.history.size() == 1);
		CHECK(admitted.history.front().degree == 2);
		CHECK(admitted.history.front().status ==
		      approximation::AttemptStatus::criterion_not_met);
		REQUIRE(admitted.failure);
		REQUIRE(admitted.failure->exhausted);
		CHECK(admitted.failure->exhausted->resource ==
		      approximation::Resource::modeled_bytes);
	}
	SECTION("later admission failure preserves completed records and owners") {
		options.limits.max_resident_bytes = complete.planned_peak_bytes - 1U;
		auto denied = run(options);
		CHECK(denied.attempts == 2);
		REQUIRE(denied.history.size() == 2);
		CHECK(denied.history[0].degree == 2);
		CHECK(denied.history[1].degree == 3);
		REQUIRE(denied.last);
		REQUIRE(denied.best);
		CHECK(denied.last->requested_degree() == 3);
		CHECK(denied.best->requested_degree() == 2);
		REQUIRE(denied.history[0].error);
		REQUIRE(denied.history[1].error);
		REQUIRE(denied.best_error);
		REQUIRE(denied.last_error);
		CHECK(std::get<approximation::SampledMaximum<double>>(
							*denied.history[0].error)
		          .value ==
		      std::get<approximation::SampledMaximum<double>>(*denied.best_error)
		          .value);
		CHECK(std::get<approximation::SampledMaximum<double>>(
							*denied.history[1].error)
		          .value ==
		      std::get<approximation::SampledMaximum<double>>(*denied.last_error)
		          .value);
		REQUIRE(denied.failure);
		CHECK(denied.failure->code == approximation::FailureCode::resource_limit);
		REQUIRE(denied.failure->exhausted);
		CHECK(denied.failure->exhausted->requested == complete.planned_peak_bytes);
	}
	SECTION("a large finite schedule is rejected without reserving history") {
		options.limits.max_degree = std::numeric_limits<int>::max() - 1;
		options.limits.max_resident_bytes = 1;
		auto denied = run(options);
		CHECK(denied.attempts == 0);
		CHECK(evaluations == 0);
		CHECK(denied.history.empty());
		CHECK(denied.history.capacity() == 0);
		REQUIRE(denied.failure);
		// Byte sizing may overflow on a narrow size_t, but never allocates first.
		CHECK((denied.failure->code == approximation::FailureCode::resource_limit ||
		       denied.failure->code ==
		           approximation::FailureCode::resource_overflow));
	}
	SECTION("success records only the accepted attempt") {
		options.criterion.tolerance = 0.05;
		auto accepted = run(options);
		CHECK(accepted.attempts == 1);
		REQUIRE(accepted.result);
		CHECK_FALSE(accepted.failure);
		REQUIRE(accepted.history.size() == 1);
		CHECK(accepted.history.front().degree == 2);
		CHECK(accepted.history.front().status ==
		      approximation::AttemptStatus::accepted);
	}
	SECTION("an empty degree schedule allocates no history") {
		options.limits.max_degree = 1;
		auto denied = run(options);
		CHECK(denied.attempts == 0);
		CHECK(evaluations == 0);
		CHECK(denied.history.empty());
		CHECK(denied.history.capacity() == 0);
		REQUIRE(denied.failure);
		REQUIRE(denied.failure->exhausted);
		CHECK(denied.failure->exhausted->resource ==
		      approximation::Resource::degree);
	}
}
