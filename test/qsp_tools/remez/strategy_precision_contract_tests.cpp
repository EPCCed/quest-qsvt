#include "strategy_test_support.hpp"

#include <catch2/catch_test_macros.hpp>
#include <hpx/modules/executors.hpp>

#include <limits>
#include <tuple>
#include <variant>

using namespace qsp_tools;
using strategy_test::Constant;
using strategy_test::Quarter;

namespace {
template <typename Real>
void check_precision(approximation::ScalarPrecision precision) {
	CHECK(precision.radix == std::numeric_limits<Real>::radix);
	CHECK(precision.digits == std::numeric_limits<Real>::digits);
	CHECK(precision.min_exponent == std::numeric_limits<Real>::min_exponent);
	CHECK(precision.max_exponent == std::numeric_limits<Real>::max_exponent);
	CHECK(precision.has_subnormals ==
	      (std::numeric_limits<Real>::denorm_min() > Real{}));
}
}  // namespace

TEST_CASE(
		"Native retry metadata identifies each stored precision and interpretation",
		"[unit][remez][approximation_strategy][strategy_precision_contract]") {
	auto calls = std::array<std::size_t, 3>{};
	auto options = strategy_test::options<float>();
	options.construction.physical_domain = {2.0F, 6.0F};
	options.construction.fitting_set = {{2.0F, 3.0F}, {5.0F, 6.0F}};
	options.construction.normalization = 2.0F;
	options.construction.strict_slack = 0.5F;
	options.construction.parity = approximation::ParityRequirement::even;
	options.retain_history = true;
	auto request = approximation::ToleranceRequest<float>::create(options);
	REQUIRE(request);
	auto strategy =
			std::tuple{Constant<float, 0>{.calls = &calls, .offset = 0.125F},
			           Constant<double, 1>{.calls = &calls, .offset = 0.0625},
			           Constant<long double, 2>{.calls = &calls}};
	auto result = approximation::approximate_tolerance(
			hpx::execution::sequenced_executor{}, strategy, Quarter{}, *request);
	REQUIRE(result.result);
	CHECK_FALSE(result.failure);
	CHECK(calls == std::array<std::size_t, 3>{1, 1, 1});
	REQUIRE(result.stage_count == 3);
	check_precision<float>(result.outcomes[0].precision);
	check_precision<double>(result.outcomes[1].precision);
	check_precision<long double>(result.outcomes[2].precision);
	CHECK(result.outcomes[0].method == "constant_first");
	CHECK(result.outcomes[1].method == "constant_second");
	CHECK(result.outcomes[2].method == "constant_third");
	CHECK(result.outcomes[2].accepted);
	auto const& candidate =
			std::get<approximation::ChebyshevApproximation<long double>>(
					*result.result);
	CHECK(candidate.method() == "constant_third");
	check_precision<long double>(candidate.producing_precision());
	check_precision<long double>(candidate.stored_precision());
	CHECK(candidate.coefficients()[0] == 0.0625L);
	CHECK(candidate.output_scale() == 0.25L);
	CHECK(candidate.domain_map().center() == 4.0L);
	CHECK(candidate.domain_map().scale() == 2.0L);
	REQUIRE(candidate.fitting_set().size() == 2);
	CHECK(candidate.fitting_set()[0].lower_unchecked() == 2.0L);
	CHECK(candidate.fitting_set()[0].upper_unchecked() == 3.0L);
	CHECK(candidate.fitting_set()[1].lower_unchecked() == 5.0L);
	CHECK(candidate.fitting_set()[1].upper_unchecked() == 6.0L);
	CHECK(candidate.request().options().normalization == 2.0L);
	CHECK(candidate.request().options().strict_slack == 0.5L);
	CHECK(candidate.request().options().required_contractivity_margin == 0.0625L);
	CHECK(candidate.request().options().parity ==
	      approximation::ParityRequirement::even);
	CHECK_FALSE(candidate.error().uniform_upper_bound);
	REQUIRE(result.accepted_error);
	auto const& accepted = std::get<approximation::SampledMaximum<long double>>(
			*result.accepted_error);
	CHECK(accepted.value == 0.0L);
	CHECK(accepted.samples == 4);
	CHECK(result.criterion.tolerance == 0.0F);
	CHECK(result.criterion.evidence ==
	      approximation::AcceptanceEvidence::equispaced_samples);
	REQUIRE(result.history.size() == 3);
	auto const& first =
			std::get<approximation::AttemptRecord<float>>(result.history[0]);
	auto const& second =
			std::get<approximation::AttemptRecord<double>>(result.history[1]);
	auto const& third =
			std::get<approximation::AttemptRecord<long double>>(result.history[2]);
	REQUIRE(first.error);
	REQUIRE(second.error);
	REQUIRE(third.error);
	CHECK(std::get<approximation::SampledMaximum<float>>(*first.error).value ==
	      0.125F);
	CHECK(std::get<approximation::SampledMaximum<double>>(*second.error).value ==
	      0.0625);
	CHECK(std::get<approximation::SampledMaximum<long double>>(*third.error)
	          .value == 0.0L);
	CHECK(third.status == approximation::AttemptStatus::accepted);
}

TEST_CASE(
		"A strategy rejects precision below the original request before callbacks",
		"[unit][remez][approximation_strategy][strategy_precision_contract]") {
	auto calls = std::array<std::size_t, 3>{};
	auto target_calls = std::array<std::size_t, 3>{};
	auto request = approximation::ToleranceRequest<double>::create(
			strategy_test::options<double>());
	REQUIRE(request);
	auto result = approximation::approximate_tolerance(
			hpx::execution::sequenced_executor{},
			std::tuple{Constant<float, 0>{.calls = &calls},
			           Constant<double, 1>{.calls = &calls}},
			Quarter{&target_calls}, *request);
	CHECK_FALSE(result.result);
	REQUIRE(result.failure);
	CHECK(result.failure->code ==
	      approximation::FailureCode::unsupported_request);
	CHECK(result.stage_count == 1);
	CHECK(result.attempts == 0);
	CHECK(result.charged_work == 0);
	CHECK(calls == std::array<std::size_t, 3>{});
	CHECK(target_calls == std::array<std::size_t, 3>{});
	CHECK_FALSE(result.last);
	CHECK_FALSE(result.best);
}

TEST_CASE(
		"A later retry cannot reduce a precision already used by the strategy",
		"[unit][remez][approximation_strategy][strategy_precision_contract]") {
	auto calls = std::array<std::size_t, 3>{};
	auto target_calls = std::array<std::size_t, 3>{};
	auto request = approximation::ToleranceRequest<float>::create(
			strategy_test::options<float>());
	REQUIRE(request);
	auto result = approximation::approximate_tolerance(
			hpx::execution::sequenced_executor{},
			std::tuple{Constant<double, 0>{.calls = &calls, .offset = 0.125},
			           Constant<float, 1>{.calls = &calls},
			           Constant<long double, 2>{.calls = &calls}},
			Quarter{&target_calls}, *request);
	CHECK_FALSE(result.result);
	REQUIRE(result.failure);
	CHECK(result.failure->code ==
	      approximation::FailureCode::unsupported_request);
	CHECK(result.stage_count == 2);
	CHECK(result.attempts == 1);
	CHECK(calls == std::array<std::size_t, 3>{1, 0, 0});
	CHECK(target_calls[0] == 0);
	CHECK(target_calls[1] > 0);
	CHECK(target_calls[2] == 0);
	CHECK(result.outcomes[1].producer_attempts == 0);
	REQUIRE(result.last);
	REQUIRE(result.best);
	auto const& last =
			std::get<approximation::ChebyshevApproximation<double>>(*result.last);
	auto const& best =
			std::get<approximation::ChebyshevApproximation<double>>(*result.best);
	CHECK(&last.polynomial() == &best.polynomial());
	CHECK(last.method() == "constant_first");
	CHECK(last.coefficients()[0] == 0.375);
	check_precision<double>(last.stored_precision());
}
