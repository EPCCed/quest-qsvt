#include "strategy_test_support.hpp"

#include <catch2/catch_test_macros.hpp>
#include <hpx/modules/executors.hpp>

#include <algorithm>
#include <cfenv>
#include <memory>
#include <tuple>
#include <utility>
#include <variant>

using namespace qsp_tools;
using strategy_test::Constant;
using strategy_test::Quarter;

TEST_CASE("Precision promotion rejects a changed stored interpretation",
          "[unit][remez][approximation_strategy][strategy_contract]") {
	auto calls = std::array<std::size_t, 3>{};
	auto target_calls = std::array<std::size_t, 3>{};
	auto options = strategy_test::options<float>();
	SECTION("normalization three does not recompute the rounded output scale") {
		options.construction.normalization = 3.0F;
		options.construction.fitting_set = {{-1.0F, -0.5F}, {0.5F, 1.0F}};
	}
	SECTION("adjacent endpoints do not recompute the rounded affine map") {
		options.construction.physical_domain = {1.0F, 0x1.000002p0F};
	}
	auto request = approximation::ToleranceRequest<float>::create(options);
	REQUIRE(request);
	auto strategy = std::tuple{Constant<float, 0>{.calls = &calls, .offset = 0.125F},
	                           Constant<double, 1>{.calls = &calls}};
	auto result = approximation::approximate_tolerance(
			hpx::execution::sequenced_executor{}, strategy, Quarter{&target_calls},
			*request);
	CHECK_FALSE(result.result);
	REQUIRE(result.failure);
	CHECK(result.failure->code == approximation::FailureCode::unsupported_request);
	CHECK(calls == std::array<std::size_t, 3>{1, 0, 0});
	CHECK(target_calls[0] > 0);
	CHECK(target_calls[1] == 0);
	CHECK(result.stage_count == 2);
	CHECK(result.outcomes[1].producer_attempts == 0);
	REQUIRE(result.last);
	REQUIRE(result.best);
	auto const& retained =
			std::get<approximation::ChebyshevApproximation<float>>(*result.last);
	auto const& best =
			std::get<approximation::ChebyshevApproximation<float>>(*result.best);
	CHECK(&retained.polynomial() == &best.polynomial());
	CHECK(retained.output_scale() == request->construction().output_scale());
	CHECK(retained.domain_map().center() ==
	      request->construction().domain_map().center());
	CHECK(retained.domain_map().scale() ==
	      request->construction().domain_map().scale());
	CHECK(std::ranges::equal(
			retained.fitting_set(), request->construction().fitting_set(),
			[](auto const& retained_interval, auto const& requested_interval) {
				return retained_interval.lower_unchecked() ==
				               requested_interval.lower_unchecked() &&
				       retained_interval.upper_unchecked() ==
				               requested_interval.upper_unchecked();
			}));
	CHECK(retained.request().options().normalization ==
	      options.construction.normalization);
	CHECK(retained.request().options().required_contractivity_margin == 0.0625F);
	CHECK(result.criterion.tolerance == 0.0F);
	CHECK(result.criterion.norm == approximation::FittingNorm::scaled_absolute_maximum);
}

TEST_CASE("Later strategy failures preserve native best and last candidates",
          "[unit][remez][approximation_strategy][strategy_contract]") {
	auto calls = std::array<std::size_t, 3>{};
	auto first = Constant<float, 0>{.calls = &calls, .offset = 0.125F};
	auto second = Constant<double, 1>{.calls = &calls, .offset = 0.0625};
	auto third = Constant<double, 2>{.calls = &calls};
	auto options = strategy_test::options<float>();
	options.retain_history = true;
	auto target = Quarter{};
	auto expected = approximation::FailureCode::unsupported_request;
	auto second_called = false;
	auto second_complete = false;
	SECTION("unsupported constructor preflight retains the earlier owner") {
		second.supported = false;
	}
	SECTION("planner overflow retains the earlier owner") {
		expected = approximation::FailureCode::resource_overflow;
		second.plan_failure = approximation::Failure{.code = expected};
	}
	SECTION("producer callback failure is ineligible for another retry") {
		expected = approximation::FailureCode::construction_failure;
		second_called = true;
		second.producer_failure = approximation::Failure{
				.code = expected,
				.remez_cause = remez::RemezFailure::TargetEvaluationFailure};
	}
	SECTION("invalid producer output is not a complete candidate") {
		expected = approximation::FailureCode::invalid_output;
		second_called = true;
		second.invalid_output = true;
	}
	SECTION("incomplete observation keeps a complete new last and earlier best") {
		expected = approximation::FailureCode::construction_failure;
		second_called = true;
		second_complete = true;
		target.fail_double_observation = true;
	}
	auto request = approximation::ToleranceRequest<float>::create(options);
	REQUIRE(request);
	auto result = approximation::approximate_tolerance(
			hpx::execution::sequenced_executor{}, std::tuple{first, second, third},
			target, *request);
	CHECK_FALSE(result.result);
	REQUIRE(result.failure);
	CHECK(result.failure->code == expected);
	CHECK(result.stage_count == 2);
	CHECK(calls[0] == 1);
	CHECK(calls[1] == (second_called ? 1 : 0));
	CHECK(calls[2] == 0);
	REQUIRE(result.best);
	auto const& best =
			std::get<approximation::ChebyshevApproximation<float>>(*result.best);
	CHECK(best.coefficients()[0] == 0.375F);
	CHECK(best.method() == "constant_first");
	CHECK(best.producing_precision().digits == std::numeric_limits<float>::digits);
	REQUIRE(result.best_error);
	CHECK(std::get<approximation::SampledMaximum<float>>(*result.best_error).value ==
	      0.125F);
	CHECK_FALSE(best.error().uniform_upper_bound);
	REQUIRE(result.last);
	if (second_complete) {
		auto const& last =
				std::get<approximation::ChebyshevApproximation<double>>(*result.last);
		CHECK(last.coefficients()[0] == 0.3125);
		CHECK(last.method() == "constant_second");
		CHECK_FALSE(result.last_error);
	} else {
		auto const& last =
				std::get<approximation::ChebyshevApproximation<float>>(*result.last);
		CHECK(&last.polynomial() == &best.polynomial());
		REQUIRE(result.last_error);
	}
	REQUIRE(result.history.size() == 1);
	auto const& record = std::get<approximation::AttemptRecord<float>>(result.history[0]);
	CHECK(record.method == "constant_first");
	CHECK(record.status == approximation::AttemptStatus::criterion_not_met);
}

TEST_CASE("Cross-precision live-owner caps count distinct last and best once",
          "[unit][remez][approximation_strategy][strategy_contract]") {
	auto calls = std::array<std::size_t, 3>{};
	auto strategy = std::tuple{
			Constant<float, 0>{.calls = &calls, .offset = 0.125F},
			Constant<double, 1>{.calls = &calls, .offset = 0.25},
			Constant<double, 2>{.calls = &calls}};
	auto options = strategy_test::options<float>();
	auto run = [&] {
		calls.fill(0);
		auto request = approximation::ToleranceRequest<float>::create(options);
		REQUIRE(request);
		return approximation::approximate_tolerance(
				hpx::execution::sequenced_executor{}, strategy, Quarter{}, *request);
	};
	auto complete = run();
	REQUIRE(complete.result);
	CHECK(calls == std::array<std::size_t, 3>{1, 1, 1});
	options.limits.max_resident_bytes = complete.planned_peak_bytes - 1U;
	auto denied = run();
	CHECK_FALSE(denied.result);
	CHECK(calls == std::array<std::size_t, 3>{1, 1, 0});
	REQUIRE(denied.failure);
	REQUIRE(denied.failure->exhausted);
	CHECK(denied.failure->exhausted->resource == approximation::Resource::modeled_bytes);
	CHECK(denied.failure->exhausted->requested == complete.planned_peak_bytes);
	CHECK(denied.failure->exhausted->available == complete.planned_peak_bytes - 1U);
	REQUIRE(denied.last);
	REQUIRE(denied.best);
	auto const& last =
			std::get<approximation::ChebyshevApproximation<double>>(*denied.last);
	auto const& best =
			std::get<approximation::ChebyshevApproximation<float>>(*denied.best);
	CHECK(last.coefficients()[0] == 0.5);
	CHECK(best.coefficients()[0] == 0.375F);
	options.limits.max_resident_bytes = complete.planned_peak_bytes;
	auto exact = run();
	REQUIRE(exact.result);
	CHECK(calls == std::array<std::size_t, 3>{1, 1, 1});
	options.retention = approximation::CandidateRetention::last_complete;
	auto last_only = run();
	REQUIRE(last_only.result);
	CHECK(complete.planned_peak_bytes ==
	      last_only.planned_peak_bytes + best.modeled_storage_bytes());
	// Improving the second candidate makes last and best share its native
	// owner. Their budget is then identical to retaining last alone.
	std::get<1>(strategy).offset = 0.0625;
	options.retention = approximation::CandidateRetention::last_and_best;
	auto shared = run();
	REQUIRE(shared.result);
	CHECK(shared.planned_peak_bytes == last_only.planned_peak_bytes);
}

namespace {
template <typename Strategy, typename Allocator>
void check_owner_failure(Strategy const& strategy, Allocator const& allocate,
                         std::array<std::size_t, 3>& calls,
                         std::size_t& allocations) {
	auto options = strategy_test::options<float>();
	options.retain_history = true;
	auto request = approximation::ToleranceRequest<float>::create(options);
	REQUIRE(request);
	if constexpr (requires {
		approximation::detail::approximate_tolerance(
				hpx::execution::sequenced_executor{}, strategy, Quarter{}, *request,
				allocate);
	}) {
		auto result = approximation::detail::approximate_tolerance(
				hpx::execution::sequenced_executor{}, strategy, Quarter{}, *request,
				allocate);
		CHECK_FALSE(result.result);
		CHECK_FALSE(result.accepted_error);
		REQUIRE(result.failure);
		CHECK(result.failure->code == approximation::FailureCode::allocation_failure);
		CHECK_FALSE(result.failure->exhausted);
		CHECK(allocations == 3);
		CHECK(calls == std::array<std::size_t, 3>{1, 1, 0});
		CHECK(result.stage_count == 3);
		REQUIRE(result.last);
		REQUIRE(result.best);
		CHECK(std::get<approximation::ChebyshevApproximation<double>>(*result.last)
		          .coefficients()[0] == 0.5);
		CHECK(std::get<approximation::ChebyshevApproximation<float>>(*result.best)
		          .coefficients()[0] == 0.375F);
		REQUIRE(result.last_error);
		REQUIRE(result.best_error);
		CHECK(std::get<approximation::SampledMaximum<double>>(*result.last_error)
		          .value == 0.25);
		CHECK(std::get<approximation::SampledMaximum<float>>(*result.best_error)
		          .value == 0.125F);
		REQUIRE(result.history.size() == 2);
		CHECK(std::get<approximation::AttemptRecord<float>>(result.history[0]).method ==
		      "constant_first");
		CHECK(std::get<approximation::AttemptRecord<double>>(result.history[1]).method ==
		      "constant_second");
	} else {
		FAIL("Static strategy does not expose the existing owner-allocation seam");
	}
}
}  // namespace

TEST_CASE("Strategy owner allocation failure publishes committed native owners",
          "[unit][remez][approximation_strategy][strategy_allocation]") {
	auto calls = std::array<std::size_t, 3>{};
	auto allocations = std::size_t{};
	auto allocate = [&]<typename Value, typename... Arguments>(Arguments&&... args) {
		if (++allocations >= 3) {
			throw std::bad_alloc{};
		}
		return std::make_shared<Value>(std::forward<Arguments>(args)...);
	};
	auto strategy = std::tuple{
			Constant<float, 0>{.calls = &calls, .offset = 0.125F},
			Constant<double, 1>{.calls = &calls, .offset = 0.25},
			Constant<double, 2>{.calls = &calls}};
	check_owner_failure(strategy, allocate, calls, allocations);
}

TEST_CASE(
		"Public request normalization and searched candidate keep the same canonical scale",
		"[unit][remez][approximation_strategy][public_normalization]") {
	namespace app = qsp_tools::approximation;
	struct Restore final {
		int mode{std::fegetround()};
		~Restore() { static_cast<void>(std::fesetround(mode)); }
	} restore;
	REQUIRE(restore.mode != -1);
	REQUIRE(std::fesetround(FE_UPWARD) == 0);
	auto options = app::ToleranceOptions<double>{};
	options.construction.normalization = 3;
	options.construction.strict_slack = 0x1.5555555555555p-1;
	options.criterion = {.tolerance = 0,
	                     .evidence = app::AcceptanceEvidence::equispaced_samples,
	                     .samples_per_interval = 3};
	options.limits.max_degree = 0;
	auto request = app::ToleranceRequest<double>::create(options);
	REQUIRE(request);
	CHECK(request->construction().output_scale() == 0x1.c71c71c71c71dp-4);
	CHECK(std::fegetround() == FE_UPWARD);
	auto calls = std::array<std::size_t, 3>{};
	auto result = app::approximate_tolerance(
			hpx::execution::sequenced_executor{},
			std::tuple{Constant<double, 0>{.calls = &calls}},
			[](double) { return 1.0; }, *request);
	REQUIRE_FALSE(result.failure);
	REQUIRE(result.result);
	auto const& candidate =
			std::get<app::ChebyshevApproximation<double>>(*result.result);
	CHECK(candidate.output_scale() == request->construction().output_scale());
	REQUIRE(candidate.coefficients().size() == 1);
	CHECK(candidate.coefficients()[0] == request->construction().output_scale());
	CHECK(std::fegetround() == FE_UPWARD);
}
