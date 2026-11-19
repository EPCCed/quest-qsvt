#include <qsp_approximation_search.hpp>

#include <catch2/catch_test_macros.hpp>
#include <hpx/modules/executors.hpp>

#include <cmath>
#include <limits>
#include <tuple>
#include <variant>

using namespace qsp_tools;

namespace {
struct OneThird final {
	template <typename Scalar>
	auto operator()(Scalar const&) const -> Scalar {
		return Scalar{1} / Scalar{3};
	}
};

template <typename Strategy>
void check_native_precision_retry(Strategy const& strategy) {
	auto options = approximation::ToleranceOptions<float>{
			.construction = {.degree = 0,
			                 .required_contractivity_margin = 0x1p-12F},
			.criterion = {.tolerance = 0x1p-40F},
			.limits = {.max_degree = 0},
			.retention = approximation::CandidateRetention::last_complete};
	auto request = approximation::ToleranceRequest<float>::create(options);
	REQUIRE(request);
	auto const target = OneThird{};
	auto const executor = hpx::execution::sequenced_executor{};
	auto low = approximation::approximate_tolerance(
			executor, approximation::CertifiedRemez<float>{}, target, *request);
	// No stored binary32 constant can represent one third to absolute 2^-40.
	// The actual typed constructor/search outcome is captured before choosing
	// the retry path; a construction failure need not contain a completed owner.
	REQUIRE_FALSE(low.result);
	REQUIRE(low.failure);
	INFO("float failure code=" << static_cast<int>(low.failure->code));
	INFO("float Remez cause="
	     << (low.failure->remez_cause
	             ? static_cast<int>(*low.failure->remez_cause)
	             : -1));
	INFO("float exhausted resource="
	     << (low.failure->exhausted
	             ? static_cast<int>(low.failure->exhausted->resource)
	             : -1));
	INFO("float completed candidate=" << low.last.has_value());
	if (low.last) {
		REQUIRE(low.last->error().uniform_upper_bound);
		CHECK(low.last->error().uniform_upper_bound->value > 0x1p-40F);
	}

	auto high_request = approximation::ToleranceRequest<double>::create(
			{.construction = {.degree = 0,
			                  .required_contractivity_margin = 0x1p-12},
			 .criterion = {.tolerance = 0x1p-40},
			 .limits = {.max_degree = 0},
			 .retention = approximation::CandidateRetention::last_complete});
	REQUIRE(high_request);
	auto high = approximation::approximate_tolerance(
			executor, approximation::CertifiedRemez<double>{}, target, *high_request);
	INFO("double failure code="
	     << (high.failure ? static_cast<int>(high.failure->code) : -1));
	INFO("double Remez cause="
	     << (high.failure && high.failure->remez_cause
	             ? static_cast<int>(*high.failure->remez_cause)
	             : -1));
	REQUIRE(high.result);
	REQUIRE_FALSE(high.failure);
	REQUIRE(high.result->error().uniform_upper_bound);
	CHECK(high.result->error().uniform_upper_bound->value <= 0x1p-40);

	if constexpr (requires {
		approximation::approximate_tolerance(executor, strategy, target, *request);
	}) {
		auto result = approximation::approximate_tolerance(executor, strategy,
		                                                  target, *request);
		REQUIRE(result.result);
		CHECK_FALSE(result.failure);
		REQUIRE(result.stage_count == 2);
		CHECK(result.outcomes[0].method == "certified_remez");
		CHECK(result.outcomes[0].precision_digits ==
		      std::numeric_limits<float>::digits);
		REQUIRE(result.outcomes[0].failure);
		CHECK(result.outcomes[0].failure->code == low.failure->code);
		CHECK(result.outcomes[1].accepted);
		CHECK(result.outcomes[1].precision_digits ==
		      std::numeric_limits<double>::digits);
		auto const* stored =
				std::get_if<approximation::ChebyshevApproximation<double>>(
						&*result.result);
		REQUIRE(stored != nullptr);
		CHECK(stored->method() == "certified_remez");
		CHECK(std::abs(stored->coefficients()[0] - 1.0 / 3.0) <= 0x1p-40);
		CHECK(stored->producing_precision().digits ==
		      std::numeric_limits<double>::digits);
		CHECK(stored->stored_precision() == stored->producing_precision());
		CHECK(stored->stored_precision().radix ==
		      std::numeric_limits<double>::radix);
		CHECK(stored->stored_precision().min_exponent ==
		      std::numeric_limits<double>::min_exponent);
		CHECK(stored->stored_precision().max_exponent ==
		      std::numeric_limits<double>::max_exponent);
		CHECK(stored->output_scale() ==
		      static_cast<double>(request->construction().output_scale()));
		CHECK(stored->domain_map().center() ==
		      static_cast<double>(request->construction().domain_map().center()));
		CHECK(stored->domain_map().scale() ==
		      static_cast<double>(request->construction().domain_map().scale()));
		CHECK(stored->request().options().required_contractivity_margin ==
		      0x1p-12);
		CHECK(result.criterion.tolerance == 0x1p-40F);
		REQUIRE(stored->error().uniform_upper_bound);
		CHECK(stored->error().uniform_upper_bound->value <= 0x1p-40);
		CHECK(result.charged_work >= low.charged_work + high.charged_work);

		options.limits.max_work = result.charged_work - 1U;
		auto capped_request =
				approximation::ToleranceRequest<float>::create(options);
		REQUIRE(capped_request);
		auto capped = approximation::approximate_tolerance(
				executor, strategy, target, *capped_request);
		CHECK_FALSE(capped.result);
		REQUIRE(capped.failure);
		CHECK(capped.failure->code == approximation::FailureCode::resource_limit);
		REQUIRE(capped.failure->exhausted);
		CHECK(capped.failure->exhausted->resource ==
		      approximation::Resource::logical_work);
		CHECK(capped.failure->exhausted->requested == result.charged_work);
		CHECK(capped.failure->exhausted->available == result.charged_work - 1U);
		CHECK(capped.attempts == low.attempts);
		CHECK(capped.charged_work <= options.limits.max_work);
		if (low.last) {
			REQUIRE(capped.last);
			auto const* retained =
					std::get_if<approximation::ChebyshevApproximation<float>>(
							&*capped.last);
			REQUIRE(retained != nullptr);
			CHECK(retained->coefficients()[0] == low.last->coefficients()[0]);
			CHECK(retained->error().uniform_upper_bound->value ==
			      low.last->error().uniform_upper_bound->value);
		}
	} else {
		FAIL("Explicit native-precision approximation retries are unavailable");
	}
}
}  // namespace

TEST_CASE("Real Remez retries preserve accuracy across native precisions",
          "[unit][remez][approximation_strategy][strategy_precision]") {
	auto strategy = std::tuple{approximation::CertifiedRemez<float>{},
	                           approximation::CertifiedRemez<double>{}};
	check_native_precision_retry(strategy);
}
