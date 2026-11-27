#include <qsp_approximation_hamiltonian.hpp>

#include <catch2/catch_test_macros.hpp>
#include <hpx/modules/executors.hpp>

#include <cfenv>
#include <tuple>

using namespace qsp_tools::approximation;

TEST_CASE("Jacobi-Anger participates in explicit tuple tolerance strategies",
          "[unit][approximation][jacobi_anger][jacobi_anger_strategy]") {
	auto options = ToleranceOptions<double>{};
	options.construction.normalization = 2;
	options.construction.parity = ParityRequirement::even;
	options.criterion = {.tolerance = 1e-8,
	                     .evidence = AcceptanceEvidence::equispaced_samples,
	                     .samples_per_interval = 17};
	options.limits.max_degree = 12;
	options.degree_step = 2;
	options.retention = CandidateRetention::last_and_best;
	options.retain_history = true;
	auto request = ToleranceRequest<double>::create(options);
	REQUIRE(request);
	auto result = approximate_tolerance(hpx::execution::sequenced_executor{},
	                                    std::tuple{JacobiAnger<double>{}},
	                                    HamiltonianCosine<double>{1.0}, *request);
	REQUIRE(result.result);
	CHECK_FALSE(result.failure);
	CHECK(result.stage_count == 1);
	CHECK(result.attempts > 1);
	CHECK(result.history.size() == result.attempts);
	auto const& actual = std::get<ChebyshevApproximation<double>>(*result.result);
	CHECK(actual.requested_degree() <= 12);
	CHECK_FALSE(actual.error().uniform_upper_bound);
	REQUIRE(result.accepted_error);
	CHECK(std::holds_alternative<SampledMaximum<double>>(*result.accepted_error));

	SECTION("uniform proof is not inferred from the mathematical expansion") {
		options.criterion.evidence = AcceptanceEvidence::uniform_bound;
		auto proved_request = ToleranceRequest<double>::create(options);
		REQUIRE(proved_request);
		auto unresolved = approximate_tolerance(
				hpx::execution::sequenced_executor{}, std::tuple{JacobiAnger<double>{}},
				HamiltonianCosine<double>{1.0}, *proved_request);
		CHECK_FALSE(unresolved.result);
		REQUIRE(unresolved.failure);
	}
}

TEST_CASE(
		"Jacobi-Anger retries coefficient precision only through an explicit "
		"strategy",
		"[unit][approximation][jacobi_anger][jacobi_anger_strategy]") {
	if constexpr (std::numeric_limits<long double>::min_exponent <
	              std::numeric_limits<double>::min_exponent) {
		auto request = ToleranceRequest<double>::create(
				{.construction = {.degree = 200,
				                  .normalization = 2,
				                  .parity = ParityRequirement::even},
				 .criterion = {.tolerance = 1e-10,
				               .evidence = AcceptanceEvidence::equispaced_samples,
				               .samples_per_interval = 17},
				 .limits = {.max_degree = 200}});
		REQUIRE(request);
		auto result = approximate_tolerance(
				hpx::execution::sequenced_executor{},
				std::tuple{JacobiAnger<double>{}, JacobiAnger<long double>{}},
				HamiltonianCosine<double>{1.0}, *request);
		REQUIRE(result.result);
		CHECK_FALSE(result.failure);
		REQUIRE(result.stage_count == 2);
		REQUIRE(result.outcomes[0].failure);
		CHECK(result.outcomes[0].failure->code == FailureCode::nonconvergence);
		CHECK(result.outcomes[1].accepted);
		auto const& actual =
				std::get<ChebyshevApproximation<long double>>(*result.result);
		CHECK(actual.producing_precision() == ScalarPrecision::of<long double>());
		CHECK(actual.stored_precision() == ScalarPrecision::of<long double>());
		CHECK(actual.output_scale() == 0.5L);
		CHECK_FALSE(actual.error().uniform_upper_bound);
	}
}

TEST_CASE(
		"Jacobi-Anger preflights work workspace and immutable ownership "
		"independently",
		"[unit][approximation][jacobi_anger][jacobi_anger_resources]") {
	auto request = FixedDegreeRequest<double>::create({.degree = 12});
	REQUIRE(request);
	auto method = JacobiAnger<double>{};
	auto plan = method.resource_plan(*request, request->degree());
	REQUIRE(plan);
	auto executor = hpx::execution::sequenced_executor{};
	auto target = HamiltonianCosine<double>{1.0};
	method.options = {.max_work = plan->work_units,
	                  .max_workspace_bytes = plan->peak_bytes};
	REQUIRE(approximate(executor, method, target, *request));
	SECTION("producer work") {
		--method.options.max_work;
		auto failed = approximate(executor, method, target, *request);
		REQUIRE_FALSE(failed);
		REQUIRE(failed.error().exhausted);
		CHECK(failed.error().exhausted->resource == Resource::logical_work);
		CHECK(failed.error().exhausted->requested == plan->work_units);
	}
	SECTION("producer workspace") {
		--method.options.max_workspace_bytes;
		auto failed = approximate(executor, method, target, *request);
		REQUIRE_FALSE(failed);
		REQUIRE(failed.error().exhausted);
		CHECK(failed.error().exhausted->resource == Resource::modeled_bytes);
		CHECK(failed.error().exhausted->requested == plan->peak_bytes);
	}
	SECTION("immutable output") {
		auto options = request->options();
		options.max_result_bytes = 1;
		auto capped = FixedDegreeRequest<double>::create(options);
		REQUIRE(capped);
		auto failed = approximate(executor, method, target, *capped);
		REQUIRE_FALSE(failed);
		CHECK(failed.error().code == FailureCode::resource_limit);
		CHECK(failed.error().available_bytes == 1);
	}
}

TEST_CASE(
		"Jacobi-Anger preserves caller rounding and rejects unsupported "
		"interpretation",
		"[unit][approximation][jacobi_anger][jacobi_anger_resources]") {
	auto request = FixedDegreeRequest<double>::create({.degree = 12});
	REQUIRE(request);
	auto executor = hpx::execution::sequenced_executor{};
	auto target = HamiltonianSine<double>{-1};
	auto baseline =
			approximate(executor, JacobiAnger<double>{}, target, *request);
	REQUIRE(baseline);
	struct RestoreRounding final {
		int original = std::fegetround();
		~RestoreRounding() { static_cast<void>(std::fesetround(original)); }
	} restore;
	for (auto mode : {FE_UPWARD, FE_DOWNWARD}) {
		REQUIRE(std::fesetround(mode) == 0);
		auto actual =
				approximate(executor, JacobiAnger<double>{}, target, *request);
		REQUIRE(actual);
		CHECK(std::fegetround() == mode);
		CHECK(actual->coefficients() == baseline->coefficients());
		auto selected =
				select_jacobi_anger_degree<JacobiAngerTail::kapteyn>(target, *request);
		REQUIRE(selected);
		CHECK(std::fegetround() == mode);
		CHECK(selected->request.degree() == 8);
	}
	REQUIRE(std::fesetround(restore.original) == 0);
	for (auto time : {std::numeric_limits<double>::infinity(),
	                  std::numeric_limits<double>::quiet_NaN()}) {
		auto invalid = approximate(executor, JacobiAnger<double>{},
		                           HamiltonianSine<double>{time}, *request);
		REQUIRE_FALSE(invalid);
		CHECK(invalid.error().code == FailureCode::invalid_request);
	}
	auto options = request->options();
	options.physical_domain = {0, 2};
	// The validated prototype already contains its original full fitting set.
	options.fitting_set = {options.physical_domain};
	auto shifted = FixedDegreeRequest<double>::create(options);
	REQUIRE(shifted);
	auto unsupported =
			approximate(executor, JacobiAnger<double>{}, target, *shifted);
	REQUIRE_FALSE(unsupported);
	CHECK(unsupported.error().code == FailureCode::unsupported_request);
	options = request->options();
	options.parity = ParityRequirement::even;
	auto wrong_parity = FixedDegreeRequest<double>::create(options);
	REQUIRE(wrong_parity);
	unsupported =
			approximate(executor, JacobiAnger<double>{}, target, *wrong_parity);
	REQUIRE_FALSE(unsupported);
	CHECK(unsupported.error().code == FailureCode::unsupported_request);
}

TEST_CASE(
		"Hamiltonian target precision conversions preserve time and sample points",
		"[unit][approximation][jacobi_anger][jacobi_anger_strategy]") {
	auto target = HamiltonianSine<double>{1.0};
	STATIC_REQUIRE(std::same_as<decltype(target(1.0L)), long double>);
	if constexpr (std::numeric_limits<long double>::digits >
	              std::numeric_limits<double>::digits) {
		auto const energy = 1.0L + std::ldexp(1.0L, -54);
		CHECK(target(energy) !=
		      static_cast<long double>(target(static_cast<double>(energy))));
		auto request = FixedDegreeRequest<double>::create({.degree = 12});
		REQUIRE(request);
		auto executor = hpx::execution::sequenced_executor{};
		auto exact = approximate(executor, JacobiAnger<double>{},
		                         HamiltonianSine<long double>{0.5L}, *request);
		REQUIRE(exact);
		for (auto time : {std::nextafter(0.5L, 1.0L),
		                  std::numeric_limits<long double>::max()}) {
			auto changed = approximate(executor, JacobiAnger<double>{},
			                           HamiltonianSine<long double>{time}, *request);
			REQUIRE_FALSE(changed);
			CHECK(changed.error().code == FailureCode::unsupported_request);
		}
	}
}
