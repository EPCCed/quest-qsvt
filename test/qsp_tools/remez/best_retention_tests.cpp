#include <qsp_approximation_search.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <hpx/modules/executors.hpp>

#include <variant>

using namespace qsp_tools;

TEST_CASE(
		"Best candidate retention admits distinct owners before the next degree",
		"[unit][remez][tolerance_search][search_best_retention]") {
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
			.limits = {.max_degree = 3},
			.retention = approximation::CandidateRetention::last_complete};
	auto run = [&](approximation::ToleranceOptions<double> selected) {
		evaluations = 0;
		auto request =
				approximation::ToleranceRequest<double>::create(std::move(selected));
		REQUIRE(request);
		return approximation::approximate_tolerance(
				hpx::execution::sequenced_executor{}, method, function, *request);
	};
	auto last_only = run(options);
	REQUIRE(last_only.attempts == 2);
	CHECK_FALSE(last_only.result);
	CHECK_FALSE(last_only.best);
	CHECK_FALSE(last_only.best_error);
	REQUIRE(last_only.last);
	CHECK(last_only.last->requested_degree() == 3);
	auto const two_attempt_evaluations = evaluations;

	// Before degree three, best and last still refer to the same degree-two
	// owner. The last-only peak is therefore sufficient for these two attempts.
	options.retention = approximation::CandidateRetention::last_and_best;
	options.limits.max_resident_bytes = last_only.planned_peak_bytes;
	auto two_owned = run(options);
	REQUIRE(two_owned.attempts == 2);
	CHECK_FALSE(two_owned.result);
	CHECK(two_owned.planned_peak_bytes == last_only.planned_peak_bytes);
	CHECK(evaluations == two_attempt_evaluations);
	REQUIRE(two_owned.last);
	REQUIRE(two_owned.best);
	CHECK(two_owned.last->requested_degree() == 3);
	CHECK(two_owned.best->requested_degree() == 2);
	CHECK(two_owned.last->coefficients().data() !=
	      two_owned.best->coefficients().data());
	CHECK(two_owned.criterion.evidence ==
	      approximation::AcceptanceEvidence::equispaced_samples);
	CHECK(two_owned.criterion.samples_per_interval == 4);
	REQUIRE(two_owned.last_error);
	REQUIRE(two_owned.best_error);
	auto const* last_error = std::get_if<approximation::SampledMaximum<double>>(
			&*two_owned.last_error);
	auto const* best_error = std::get_if<approximation::SampledMaximum<double>>(
			&*two_owned.best_error);
	REQUIRE(last_error != nullptr);
	REQUIRE(best_error != nullptr);
	CHECK(last_error->samples == 4);
	CHECK(best_error->samples == 4);
	CHECK_THAT(last_error->value, Catch::Matchers::WithinAbs(0.0546875, 1e-12));
	CHECK_THAT(best_error->value,
	           Catch::Matchers::WithinAbs(0.04517699283645781, 1e-12));
	CHECK(best_error->value < last_error->value);
	CHECK(two_owned.best->optimizer_termination() ==
	      remez::RemezTermination::StationaryIsolationIncomplete);
	CHECK_FALSE(two_owned.best->minimax_proof_kind());
	REQUIRE(two_owned.best->error().uniform_upper_bound);
	CHECK(two_owned.best->error().uniform_upper_bound->value >=
	      best_error->value);

	auto three_options = options;
	three_options.retention = approximation::CandidateRetention::last_complete;
	three_options.limits.max_degree = 4;
	three_options.limits.max_resident_bytes =
			approximation::SearchLimits{}.max_resident_bytes;
	auto three_last = run(three_options);
	REQUIRE(three_last.attempts == 3);
	REQUIRE(three_last.last);
	CHECK(three_last.last->requested_degree() == 4);
	// Degree four overlaps old last (degree three), old best (degree two),
	// and its newly admitted candidate/workspace. Only the extra owner is added.
	auto const required_peak =
			three_last.planned_peak_bytes + two_owned.best->modeled_storage_bytes();
	options.limits.max_degree = 4;

	SECTION(
			"one byte below the distinct-owner peak preserves earlier candidates") {
		options.limits.max_resident_bytes = required_peak - 1U;
		auto capped = run(options);
		CHECK_FALSE(capped.result);
		CHECK(capped.attempts == 2);
		CHECK(evaluations == two_attempt_evaluations);
		REQUIRE(capped.failure);
		CHECK(capped.failure->code == approximation::FailureCode::resource_limit);
		REQUIRE(capped.failure->exhausted);
		CHECK(capped.failure->exhausted->resource ==
		      approximation::Resource::modeled_bytes);
		CHECK(capped.failure->exhausted->requested == required_peak);
		CHECK(capped.failure->exhausted->available == required_peak - 1U);
		REQUIRE(capped.last);
		REQUIRE(capped.best);
		CHECK(capped.last->requested_degree() == 3);
		CHECK(capped.best->requested_degree() == 2);
		REQUIRE(capped.last_error);
		REQUIRE(capped.best_error);
		CHECK(std::get<approximation::SampledMaximum<double>>(*capped.last_error)
		          .value == last_error->value);
		CHECK(std::get<approximation::SampledMaximum<double>>(*capped.best_error)
		          .value == best_error->value);
	}
	SECTION("the exact peak admits the improved degree-four owner once") {
		options.limits.max_resident_bytes = required_peak;
		auto exact = run(options);
		CHECK_FALSE(exact.result);
		CHECK(exact.attempts == 3);
		CHECK(exact.planned_peak_bytes == required_peak);
		REQUIRE(exact.failure);
		REQUIRE(exact.failure->exhausted);
		CHECK(exact.failure->exhausted->resource ==
		      approximation::Resource::degree);
		REQUIRE(exact.last);
		REQUIRE(exact.best);
		CHECK(exact.last->requested_degree() == 4);
		CHECK(exact.best->requested_degree() == 4);
		CHECK(exact.last->coefficients().data() ==
		      exact.best->coefficients().data());
		REQUIRE(exact.best_error);
		auto const* improved =
				std::get_if<approximation::SampledMaximum<double>>(&*exact.best_error);
		REQUIRE(improved != nullptr);
		CHECK_THAT(improved->value,
		           Catch::Matchers::WithinAbs(0.00351032616979121, 1e-12));
	}
}
