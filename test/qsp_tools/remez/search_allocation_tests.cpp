#include <qsp_approximation_search.hpp>

#include <catch2/catch_test_macros.hpp>
#include <hpx/modules/executors.hpp>

#include <memory>
#include <variant>

using namespace qsp_tools;

TEST_CASE("Search owner allocation failure preserves completed candidates",
          "[unit][remez][tolerance_search][search_allocation]") {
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
			.retention = approximation::CandidateRetention::last_and_best,
			.retain_history = true};
	auto baseline_request =
			approximation::ToleranceRequest<double>::create(options);
	REQUIRE(baseline_request);
	auto baseline =
			approximation::approximate_tolerance(hpx::execution::sequenced_executor{},
			                                     method, function, *baseline_request);
	REQUIRE(baseline.attempts == 2);
	REQUIRE(baseline.last);
	REQUIRE(baseline.best);
	REQUIRE(baseline.last_error);
	REQUIRE(baseline.best_error);
	REQUIRE(baseline.history.size() == 2);
	auto const completed_evaluations = evaluations;
	CHECK(baseline.last->requested_degree() == 3);
	CHECK(baseline.best->requested_degree() == 2);

	// The approved private seam changes only shared-owner allocation. Public
	// request/result semantics, the audited constructor and its target stay real.
	auto owner_allocations = std::size_t{};
	auto failure_at = std::size_t{3};
	SECTION("the first owner fails before any producer work") {
		failure_at = 1;
	}
	SECTION("the next owner fails after distinct last and best are committed") {}
	auto allocate =
			[&]<typename Value, typename... Arguments>(Arguments&&... arguments) {
				if (++owner_allocations >= failure_at) {
					throw std::bad_alloc{};
				}
				return std::make_shared<Value>(std::forward<Arguments>(arguments)...);
			};
	options.limits.max_degree = 4;
	auto request = approximation::ToleranceRequest<double>::create(options);
	REQUIRE(request);
	evaluations = 0;
	auto failed = approximation::detail::approximate_tolerance(
			hpx::execution::sequenced_executor{}, method, function, *request,
			allocate);
	CHECK_FALSE(failed.result);
	CHECK_FALSE(failed.accepted_error);
	REQUIRE(failed.failure);
	CHECK(failed.failure->code == approximation::FailureCode::allocation_failure);
	CHECK_FALSE(failed.failure->exhausted);
	// Publishing the failure cannot reserve another shared owner, including an
	// evidence snapshot: every subsequent allocator invocation would also fail.
	CHECK(owner_allocations == failure_at);
	CHECK(failed.attempts == failure_at);
	if (failure_at == 1) {
		CHECK(evaluations == 0);
		CHECK_FALSE(failed.last);
		CHECK_FALSE(failed.best);
		CHECK_FALSE(failed.last_error);
		CHECK_FALSE(failed.best_error);
		CHECK(failed.history.empty());
		return;
	}
	CHECK(evaluations == completed_evaluations);
	REQUIRE(failed.last);
	REQUIRE(failed.best);
	CHECK(failed.last->requested_degree() == 3);
	CHECK(failed.best->requested_degree() == 2);
	CHECK(failed.last->coefficients().data() !=
	      failed.best->coefficients().data());
	CHECK(failed.last->evaluate(0.25) == baseline.last->evaluate(0.25));
	CHECK(failed.best->evaluate(0.25) == baseline.best->evaluate(0.25));
	CHECK(failed.last->optimizer_termination() ==
	      baseline.last->optimizer_termination());
	CHECK(failed.best->optimizer_termination() ==
	      baseline.best->optimizer_termination());
	REQUIRE(failed.last_error);
	REQUIRE(failed.best_error);
	CHECK(std::get<approximation::SampledMaximum<double>>(*failed.last_error)
	          .value ==
	      std::get<approximation::SampledMaximum<double>>(*baseline.last_error)
	          .value);
	CHECK(std::get<approximation::SampledMaximum<double>>(*failed.best_error)
	          .value ==
	      std::get<approximation::SampledMaximum<double>>(*baseline.best_error)
	          .value);
	REQUIRE(failed.history.size() == 2);
	CHECK(failed.history[0].degree == 2);
	CHECK(failed.history[1].degree == 3);
	CHECK(failed.history[0].status ==
	      approximation::AttemptStatus::criterion_not_met);
	CHECK(failed.history[1].status ==
	      approximation::AttemptStatus::criterion_not_met);
	CHECK(failed.criterion.evidence == options.criterion.evidence);
	CHECK(failed.criterion.samples_per_interval == 4);
}
