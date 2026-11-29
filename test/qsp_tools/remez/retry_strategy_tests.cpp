#include <qsp_approximation_search.hpp>

#include <catch2/catch_test_macros.hpp>
#include <hpx/modules/executors.hpp>

#include <tuple>
#include <vector>

using namespace qsp_tools;

namespace {
// A small public constructor protocol fixture. Its seven work units and
// complete output are independent of the strategy implementation.
struct PlannedConstant final {
	using real_type = double;
	static constexpr std::string_view name = "planned_constant";
	struct Plan final {
		std::size_t work_units;
		std::size_t peak_bytes;
	};
	std::vector<int>* entered;
	int identifier;
	bool converges;

	static auto supports(approximation::FixedDegreeRequest<double> const& request)
			-> bool {
		return request.degree() == 0;
	}
	static auto resource_plan(approximation::FixedDegreeRequest<double> const&,
	                          int)
			-> std::expected<Plan, approximation::Failure> {
		return Plan{7, sizeof(approximation::NumericalConstruction<double>) +
		                   sizeof(double)};
	}
	template <typename Executor, typename Function>
	auto construct_candidate(
			Executor const&,
			Function const& function,
			approximation::FixedDegreeRequest<double> const&) const
			-> std::expected<approximation::NumericalConstruction<double>,
			                 approximation::Failure> {
		entered->push_back(identifier);
		if (!converges) {
			return std::unexpected(approximation::Failure{
					.code = approximation::FailureCode::nonconvergence});
		}
		return approximation::NumericalConstruction<double>{
				.coefficients = Eigen::VectorXd::Constant(1, function(0.0))};
	}
	template <typename Executor, typename Function>
	auto operator()(Executor const& executor,
	                Function const& function,
	                approximation::FixedDegreeRequest<double> const& request) const {
		return construct_candidate(executor, function, request);
	}
};

template <typename Strategy, typename Function>
void exercise_shared_work(Strategy const& strategy,
                          Function const& function,
                          std::vector<int>& entered) {
	auto options = approximation::ToleranceOptions<double>{
			.construction = {.degree = 0},
			.criterion = {.tolerance = 0.0,
			              .evidence = approximation::AcceptanceEvidence::equispaced_samples,
			              .samples_per_interval = 2},
			.limits = {.max_degree = 0, .max_work = 31}};
	auto request = approximation::ToleranceRequest<double>::create(options);
	REQUIRE(request);
	// The dependent probe keeps the test executable before the new overload
	// exists: RED is an explicit missing-capability assertion, not a compiler
	// failure. Once available, every assertion below exercises public behavior.
	if constexpr (requires {
		approximation::approximate_tolerance(
				hpx::execution::sequenced_executor{}, strategy, function, *request);
	}) {
		auto denied = approximation::approximate_tolerance(
				hpx::execution::sequenced_executor{}, strategy, function, *request);
		CHECK(entered == std::vector<int>{1});
		CHECK_FALSE(denied.result);
		CHECK(denied.attempts == 1);
		// Seven producer units + three coefficient/commit visits + six
		// validation units (two samples, three visits each) = sixteen per leg.
		CHECK(denied.charged_work == 16);
		REQUIRE(denied.failure);
		CHECK(denied.failure->code == approximation::FailureCode::resource_limit);
		REQUIRE(denied.failure->exhausted);
		CHECK(denied.failure->exhausted->resource ==
		      approximation::Resource::logical_work);
		CHECK(denied.failure->exhausted->requested == 32);
		CHECK(denied.failure->exhausted->available == 31);

		entered.clear();
		options.limits.max_work = 32;
		request = approximation::ToleranceRequest<double>::create(options);
		REQUIRE(request);
		auto accepted = approximation::approximate_tolerance(
				hpx::execution::sequenced_executor{}, strategy, function, *request);
		CHECK(entered == std::vector<int>{1, 2});
		CHECK_FALSE(accepted.failure);
		REQUIRE(accepted.result);
		CHECK(accepted.attempts == 2);
		CHECK(accepted.charged_work == 32);
		CHECK(std::visit([](auto const& candidate) {
			                 return static_cast<double>(candidate.evaluate(0));
		                 },
		                 *accepted.result) == 0.25);
	} else {
		FAIL("Explicit static approximation strategies are unavailable");
	}
}
}  // namespace

TEST_CASE("Explicit retries share prepaid work across typed numerical failures",
          "[unit][remez][approximation_strategy][strategy_work]") {
	auto entered = std::vector<int>{};
	auto strategy = std::tuple{PlannedConstant{&entered, 1, false},
	                           PlannedConstant{&entered, 2, true}};
	auto target = [](double) { return 0.25; };
	exercise_shared_work(strategy, target, entered);
}

TEST_CASE("A selected constructor has no implicit numerical retry",
          "[unit][remez][approximation_strategy][strategy_default]") {
	auto entered = std::vector<int>{};
	auto request = approximation::FixedDegreeRequest<double>::create({.degree = 0});
	REQUIRE(request);
	auto result = approximation::approximate(
			hpx::execution::sequenced_executor{}, PlannedConstant{&entered, 1, false},
			[](double) { return 0.25; }, *request);
	REQUIRE_FALSE(result);
	CHECK(result.error().code == approximation::FailureCode::nonconvergence);
	CHECK(entered == std::vector<int>{1});
}
