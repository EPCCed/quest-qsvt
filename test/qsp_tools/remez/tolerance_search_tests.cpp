#include <qsp_approximation_search.hpp>

#include <catch2/catch_test_macros.hpp>
#include <hpx/modules/executors.hpp>

#include <variant>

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

TEST_CASE(
		"Degree exhaustion can retain a complete nonconverged Remez candidate",
		"[unit][remez][tolerance_search][search_retention]") {
	auto remez_options = remez::RemezOptions<double>{};
	remez_options.max_iterations = 1;
	auto config = remez::RemezConfig<double>::create(remez_options);
	REQUIRE(config);
	auto method = approximation::CertifiedRemez<double>{*config};
	auto evaluations = std::size_t{};
	auto function = [&evaluations]<typename Scalar>(Scalar const& x) -> Scalar {
		++evaluations;
		return x * x / Scalar{4};
	};
	auto options =
			approximation::ToleranceOptions<double>{.construction = {.degree = 0},
			                                        .criterion = {.tolerance = 1e-10},
			                                        .limits = {.max_degree = 0}};

	SECTION("retention is disabled unless selected") {
		auto request = approximation::ToleranceRequest<double>::create(options);
		REQUIRE(request);
		auto result = approximation::approximate_tolerance(
				hpx::execution::sequenced_executor{}, method, function, *request);
		CHECK_FALSE(result.result);
		CHECK_FALSE(result.last);
		CHECK(result.attempts == 1);
		REQUIRE(result.failure);
		REQUIRE(result.failure->exhausted);
		CHECK(result.failure->exhausted->resource ==
		      approximation::Resource::degree);
	}
	SECTION(
			"the last complete candidate retains its scoped error and optimizer "
			"stop") {
		options.retention = approximation::CandidateRetention::last_complete;
		auto request = approximation::ToleranceRequest<double>::create(options);
		REQUIRE(request);
		auto result = approximation::approximate_tolerance(
				hpx::execution::sequenced_executor{}, method, function, *request);
		CHECK_FALSE(result.result);
		CHECK(result.attempts == 1);
		REQUIRE(result.failure);
		CHECK(result.failure->code == approximation::FailureCode::resource_limit);
		REQUIRE(result.failure->exhausted);
		CHECK(result.failure->exhausted->resource ==
		      approximation::Resource::degree);
		CHECK(result.failure->exhausted->requested == 1);
		CHECK(result.failure->exhausted->available == 0);
		REQUIRE(result.last);
		CHECK(result.last->requested_degree() == 0);
		CHECK(result.last->method() == "certified_remez");
		CHECK(result.last->optimizer_termination() ==
		      remez::RemezTermination::IterationLimit);
		REQUIRE(result.last->error().uniform_upper_bound);
		CHECK(result.last->error().uniform_upper_bound->value > 0.2);
		REQUIRE(result.last->error().minimax_gap);
		CHECK(result.last->error().minimax_gap->upper_bound > 0.2);
		CHECK_FALSE(result.last->error().sampled_maximum);
		REQUIRE(result.last->optimizer_stopping());
		CHECK(result.last->optimizer_stopping()->absolute ==
		      remez_options.absolute_tolerance);
		REQUIRE(result.last->coefficients().size() == 1);
		CHECK(std::abs(result.last->evaluate(0.0) - 0.25) < 1e-12);
		auto shared = *result.last;
		CHECK(shared.coefficients().data() == result.last->coefficients().data());
		result = {};
		CHECK(std::abs(shared.evaluate(0.0) - 0.25) < 1e-12);
	}
	SECTION("failure before production has no completed candidate to retain") {
		options.retention = approximation::CandidateRetention::last_complete;
		options.limits.max_work = 0;
		auto request = approximation::ToleranceRequest<double>::create(options);
		REQUIRE(request);
		auto result = approximation::approximate_tolerance(
				hpx::execution::sequenced_executor{}, method, function, *request);
		CHECK_FALSE(result.result);
		CHECK_FALSE(result.last);
		CHECK(result.attempts == 0);
		CHECK(evaluations == 0);
		REQUIRE(result.failure);
		REQUIRE(result.failure->exhausted);
		CHECK(result.failure->exhausted->resource ==
		      approximation::Resource::logical_work);
	}
}

TEST_CASE(
		"Numerical endpoint acceptance does not claim uniform fitting accuracy",
		"[unit][remez][tolerance_search][search_numerical_criterion]") {
	auto remez_options = remez::RemezOptions<double>{};
	remez_options.max_iterations = 1;
	auto config = remez::RemezConfig<double>::create(remez_options);
	REQUIRE(config);
	auto method = approximation::CertifiedRemez<double>{*config};
	auto evaluations = std::size_t{};
	auto function = [&evaluations]<typename Scalar>(Scalar const& x) -> Scalar {
		++evaluations;
		return x * x / Scalar{4};
	};
	auto options = approximation::ToleranceOptions<double>{
			.construction = {.degree = 0},
			.criterion = {.tolerance = 1e-10},
			.limits = {.max_degree = 0},
			.retention = approximation::CandidateRetention::last_complete};
	auto uniform_request =
			approximation::ToleranceRequest<double>::create(options);
	REQUIRE(uniform_request);
	auto uniform = approximation::approximate_tolerance(
			hpx::execution::sequenced_executor{}, method, function, *uniform_request);
	CHECK_FALSE(uniform.result);
	CHECK_FALSE(uniform.accepted_error);
	REQUIRE(uniform.last);
	REQUIRE(uniform.last->error().uniform_upper_bound);
	CHECK(uniform.last->error().uniform_upper_bound->value > 0.2);

	options.criterion.evidence =
			approximation::AcceptanceEvidence::equispaced_samples;
	options.criterion.samples_per_interval = 2;
	evaluations = 0;
	SECTION(
			"the two endpoint observations accept only the declared numerical grid") {
		auto request = approximation::ToleranceRequest<double>::create(options);
		REQUIRE(request);
		auto result = approximation::approximate_tolerance(
				hpx::execution::sequenced_executor{}, method, function, *request);
		REQUIRE(result.result);
		CHECK_FALSE(result.failure);
		CHECK(result.attempts == 1);
		CHECK(result.criterion.evidence ==
		      approximation::AcceptanceEvidence::equispaced_samples);
		CHECK(result.criterion.norm ==
		      approximation::FittingNorm::scaled_absolute_maximum);
		CHECK(result.criterion.samples_per_interval == 2);
		REQUIRE(result.accepted_error);
		auto const* sampled = std::get_if<approximation::SampledMaximum<double>>(
				&*result.accepted_error);
		REQUIRE(sampled != nullptr);
		CHECK(sampled->samples == 2);
		CHECK(sampled->value <= options.criterion.tolerance);
		REQUIRE(result.result->error().uniform_upper_bound);
		CHECK(result.result->error().uniform_upper_bound->value > 0.2);
		CHECK(std::abs(result.result->evaluate(0.0) - 0.25) < 1e-12);
		CHECK(result.result->optimizer_termination() ==
		      remez::RemezTermination::IterationLimit);
		CHECK_FALSE(result.result->minimax_proof_kind());
		REQUIRE(result.last);
		CHECK(result.last->coefficients().data() ==
		      result.result->coefficients().data());
		CHECK(result.charged_work > uniform.charged_work);
	}
	SECTION("the sampling work is admitted before producing the candidate") {
		options.limits.max_work = uniform.charged_work;
		auto request = approximation::ToleranceRequest<double>::create(options);
		REQUIRE(request);
		auto result = approximation::approximate_tolerance(
				hpx::execution::sequenced_executor{}, method, function, *request);
		CHECK_FALSE(result.result);
		CHECK_FALSE(result.last);
		CHECK_FALSE(result.accepted_error);
		CHECK(result.attempts == 0);
		CHECK(evaluations == 0);
		CHECK(result.charged_work == 0);
		REQUIRE(result.failure);
		REQUIRE(result.failure->exhausted);
		CHECK(result.failure->exhausted->resource ==
		      approximation::Resource::logical_work);
		CHECK(result.failure->exhausted->requested > uniform.charged_work);
		CHECK(result.failure->exhausted->available == uniform.charged_work);
	}
}
