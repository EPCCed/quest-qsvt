#include <qsp_approximation_search.hpp>

#include <catch2/catch_test_macros.hpp>
#include <hpx/modules/executors.hpp>

using namespace qsp_tools;

namespace {
struct CountedLinear final {
	std::size_t* evaluations;
	template <typename Scalar>
	auto operator()(Scalar const& x) const -> Scalar {
		++*evaluations;
		return x / Scalar{4};
	}
};
}  // namespace

TEST_CASE(
		"Tolerance search advances past a converged but inaccurate fixed degree",
		"[unit][remez][tolerance_search]") {
	auto function = []<typename Scalar>(Scalar const& x) -> Scalar {
		return x / Scalar{4};
	};
	auto fixed = approximation::FixedDegreeRequest<double>::create({.degree = 0});
	REQUIRE(fixed);
	auto executor = hpx::execution::sequenced_executor{};
	auto method = approximation::CertifiedRemez<double>{};
	auto constant =
			approximation::approximate(executor, method, function, *fixed);
	REQUIRE(constant);
	REQUIRE(constant->error().uniform_upper_bound);
	CHECK(constant->error().uniform_upper_bound->value > 0.2);

	auto request = approximation::ToleranceRequest<double>::create(
			{.construction = fixed->options(),
			 .criterion = {.tolerance = 1e-10,
			               .evidence =
			                   approximation::AcceptanceEvidence::uniform_bound},
			 .limits = {.max_degree = 2}});
	REQUIRE(request);
	auto result = approximation::approximate_tolerance(executor, method, function,
	                                                   *request);
	REQUIRE(result.result);
	CHECK(result.result->requested_degree() == 1);
	CHECK(result.attempts == 2);
	CHECK_FALSE(result.failure);
	REQUIRE(result.result->error().uniform_upper_bound);
	CHECK(result.result->error().uniform_upper_bound->value <= 1e-10);
}

TEST_CASE(
		"Unsupported Remez fitting sets stop before search resource admission",
		"[unit][remez][tolerance_search][search_preadmission]") {
	auto options = approximation::ToleranceOptions<double>{};
	options.construction.degree = 0;
	options.construction.fitting_set =
			std::views::iota(0, 1024) | std::views::transform([](int index) {
				auto const lower = -1.0 + static_cast<double>(index) / 512.0;
				return critical_point::interval_t<double>{lower, lower + 1.0 / 1024.0};
			}) |
			std::ranges::to<std::vector<critical_point::interval_t<double>>>();
	options.limits.max_work = 0;
	auto request =
			approximation::ToleranceRequest<double>::create(std::move(options));
	REQUIRE(request);
	auto evaluations = std::size_t{};
	auto result = approximation::approximate_tolerance(
			hpx::execution::sequenced_executor{},
			approximation::CertifiedRemez<double>{}, CountedLinear{&evaluations},
			*request);
	CHECK_FALSE(result.result);
	CHECK(result.attempts == 0);
	CHECK(evaluations == 0);
	CHECK(result.charged_work == 0);
	CHECK(result.planned_peak_bytes == 0);
	REQUIRE(result.failure);
	CHECK(result.failure->code ==
	      approximation::FailureCode::unsupported_request);
	CHECK_FALSE(result.failure->exhausted);
}

TEST_CASE(
		"Search preserves the constructor workspace cap and its byte quantities",
		"[unit][remez][tolerance_search][search_preadmission]") {
	auto request = approximation::ToleranceRequest<double>::create(
			{.construction = {.degree = 0},
			 .criterion = {.tolerance = 1.0},
			 .limits = {.max_degree = 0}});
	REQUIRE(request);
	auto evaluations = std::size_t{};
	auto options = remez::RemezOptions<double>{};

	SECTION(
			"one byte rejects the degree-zero two-by-two system before production") {
		options.max_workspace_bytes = 1;
		auto config = remez::RemezConfig<double>::create(options);
		REQUIRE(config);
		auto result = approximation::approximate_tolerance(
				hpx::execution::sequenced_executor{},
				approximation::CertifiedRemez<double>{*config},
				CountedLinear{&evaluations}, *request);
		CHECK_FALSE(result.result);
		CHECK(result.attempts == 0);
		CHECK(evaluations == 0);
		CHECK(result.charged_work == 0);
		CHECK(result.planned_peak_bytes == 0);
		REQUIRE(result.failure);
		CHECK(result.failure->code == approximation::FailureCode::resource_limit);
		CHECK(result.failure->remez_cause == remez::RemezFailure::ResourceLimit);
		// Four matrix entries, two references, and two right-hand-side entries.
		CHECK(result.failure->requested_bytes == 8U * sizeof(double));
		CHECK(result.failure->available_bytes == 1);
		REQUIRE(result.failure->exhausted);
		CHECK(result.failure->exhausted->resource ==
		      approximation::Resource::modeled_bytes);
		CHECK(result.failure->exhausted->requested == 8U * sizeof(double));
		CHECK(result.failure->exhausted->available == 1);
	}
	SECTION("the exact legacy pre-solve cap still permits construction") {
		options.max_workspace_bytes = 8U * sizeof(double);
		auto config = remez::RemezConfig<double>::create(options);
		REQUIRE(config);
		auto result = approximation::approximate_tolerance(
				hpx::execution::sequenced_executor{},
				approximation::CertifiedRemez<double>{*config},
				CountedLinear{&evaluations}, *request);
		REQUIRE(result.result);
		CHECK_FALSE(result.failure);
		CHECK(result.attempts == 1);
		CHECK(evaluations > 0);
		CHECK(result.planned_peak_bytes > options.max_workspace_bytes);
	}
}
