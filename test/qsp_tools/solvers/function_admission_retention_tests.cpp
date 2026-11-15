#include <qsp_solver.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <hpx/modules/executors.hpp>

#include <variant>

using namespace qsp_tools;
using namespace qsp_tools::solvers;

namespace {
struct CountedAdmissionFunction final {
	std::size_t* evaluations;
	bool quadratic{};
	template <typename Scalar>
	auto operator()(Scalar const& x) const -> Scalar {
		++*evaluations;
		return quadratic ? Scalar{x * x / Scalar{4}} : Scalar{x / Scalar{4}};
	}
};
}  // namespace

TEST_CASE("Function norm retention owns its target without unrelated artifacts",
          "[unit][qsp_solver][remez][function_admission_retention]") {
	auto evaluations = std::size_t{};
	auto options = PipelineOptions<double>{};
	options.collect_fast_diagnostic = false;
	options.nlft.max_resident_bytes = 1;
	options.retention.norm_bound = true;
	auto expected_stage = PipelineStage::inverse_nlft;
	SECTION("completed admission survives inverse rejection") {}
	SECTION("completed bound survives an insufficient admission gap") {
		options.required_contractivity_margin = 0.9;
		expected_stage = PipelineStage::norm;
	}
	auto request = make_function_phase_request<double>(
			CountedAdmissionFunction{&evaluations}, 1,
			critical_point::interval_t<double>{-1.0, 1.0}, options);
	REQUIRE(request);
	auto result =
			run_qsp(hpx::execution::sequenced_executor{}, std::move(*request));
	REQUIRE_FALSE(result);
	CHECK(evaluations > 0);
	CHECK(result.error().location().stage == expected_stage);
	if (expected_stage == PipelineStage::norm) {
		CHECK(result.error().code() == PipelineFailureCode::convergence_failure);
		CHECK(std::get<weiss::Error>(result.error().cause()) ==
		      weiss::Error::InsufficientContractivityMargin);
	}
	auto const& evidence = result.error().available_evidence();
	REQUIRE(evidence);
	CHECK_FALSE(evidence->source);
	REQUIRE(evidence->normalized_target);
	REQUIRE(evidence->norm_bound);
	CHECK(evidence->norm_bound->center() == std::complex<double>{});
	CHECK(evidence->norm_bound->radius() == 1.0);
	CHECK_THAT(evidence->norm_bound->upper_bound(),
	           Catch::Matchers::WithinAbs(0.25, 1e-12));
	CHECK_FALSE(evidence->admitted_target);
	CHECK_FALSE(evidence->completion);
	CHECK_FALSE(evidence->nlft);
}

TEST_CASE("Failed function admission retains no admitted claim",
          "[unit][qsp_solver][remez][function_admission_retention]") {
	auto evaluations = std::size_t{};
	auto options = PipelineOptions<double>{};
	options.collect_fast_diagnostic = false;
	options.retention.admitted_target = true;
	options.required_contractivity_margin = 0.9;
	// Bounded function retention is supported at request construction; admission
	// must still reject a polynomial whose established gap misses the margin.
	auto request = make_function_phase_request<double>(
			CountedAdmissionFunction{&evaluations}, 1,
			critical_point::interval_t<double>{-1.0, 1.0}, options);
	REQUIRE(request);
	auto result =
			run_qsp(hpx::execution::sequenced_executor{}, std::move(*request));
	REQUIRE_FALSE(result);
	CHECK(evaluations > 0);
	CHECK(result.error().location().stage == PipelineStage::norm);
	CHECK(result.error().code() == PipelineFailureCode::convergence_failure);
	CHECK(std::get<weiss::Error>(result.error().cause()) ==
	      weiss::Error::InsufficientContractivityMargin);
	auto const& evidence = result.error().available_evidence();
	REQUIRE(evidence);
	REQUIRE(evidence->source);
	REQUIRE(evidence->normalized_target);
	REQUIRE(evidence->norm_bound);
	CHECK_THAT(evidence->norm_bound->upper_bound(),
	           Catch::Matchers::WithinAbs(0.25, 1e-12));
	CHECK_FALSE(evidence->admitted_target);
	CHECK_FALSE(evidence->admitted_gap_lower_bound);
	CHECK_FALSE(evidence->completion);
	CHECK_FALSE(evidence->nlft);
}

TEST_CASE("Function admission retention prepays and preserves its full source",
          "[unit][qsp_solver][remez][function_admission_retention]") {
	auto evaluations = std::size_t{};
	auto options = PipelineOptions<double>{};
	options.collect_fast_diagnostic = false;
	options.nlft.max_resident_bytes = 1;
	options.retention = {.admitted_target = true, .max_bytes = 0};
	SECTION("admitted target alone selects its source") {}
	SECTION("an explicit target selection still selects the admitted source") {
		options.retention.normalized_target = true;
	}
	auto run = [&] {
		evaluations = 0;
		auto request = make_function_phase_request<double>(
				CountedAdmissionFunction{&evaluations}, 1,
				critical_point::interval_t<double>{-1.0, 1.0}, options);
		REQUIRE(request);
		return run_qsp(hpx::execution::sequenced_executor{}, std::move(*request));
	};
	// The source report, target, norm owner and admitted owner share one cap.
	for (auto const stage :
	     {PipelineStage::approximation, PipelineStage::preparation,
	      PipelineStage::norm, PipelineStage::norm}) {
		auto result = run();
		REQUIRE_FALSE(result);
		CHECK(result.error().location().stage == stage);
		CHECK(result.error().code() == PipelineFailureCode::resource_limit);
		auto const* cause =
				std::get_if<PipelineInfrastructureFailure>(&result.error().cause());
		REQUIRE(cause);
		CHECK(cause->kind == PipelineInfrastructureFailureKind::retention_limit);
		CHECK(cause->available == options.retention.max_bytes);
		REQUIRE(cause->requested > cause->available);
		auto const& evidence = result.error().available_evidence();
		if (stage == PipelineStage::approximation) {
			CHECK(evaluations == 0);
			CHECK_FALSE(evidence);
		} else {
			CHECK(evaluations > 0);
			REQUIRE(evidence);
			REQUIRE(evidence->source);
			auto const* source =
					std::get_if<FunctionSourceEvidence<double>>(&*evidence->source);
			REQUIRE(source);
			CHECK(source->approximation.termination() ==
			      remez::RemezTermination::Certified);
			CHECK_THAT(source->approximation.polynomial().evaluate(0.5),
			           Catch::Matchers::WithinAbs(0.125, 1e-12));
			CHECK(static_cast<bool>(evidence->normalized_target) ==
			      (stage == PipelineStage::norm));
			CHECK_FALSE(evidence->norm_bound);
			CHECK_FALSE(evidence->admitted_target);
			CHECK_FALSE(evidence->completion);
		}
		auto const exact = cause->requested;
		options.retention.max_bytes = exact - 1U;
		auto below = run();
		REQUIRE_FALSE(below);
		CHECK(below.error().location().stage == stage);
		auto const* below_cause =
				std::get_if<PipelineInfrastructureFailure>(&below.error().cause());
		REQUIRE(below_cause);
		CHECK(below_cause->kind ==
		      PipelineInfrastructureFailureKind::retention_limit);
		CHECK(below_cause->requested == exact);
		CHECK(below_cause->available == exact - 1U);
		options.retention.max_bytes = exact;
	}
	auto inverse_rejection = run();
	REQUIRE_FALSE(inverse_rejection);
	CHECK(inverse_rejection.error().location().stage ==
	      PipelineStage::inverse_nlft);
	auto const& evidence = inverse_rejection.error().available_evidence();
	REQUIRE(evidence);
	REQUIRE(evidence->source);
	REQUIRE(evidence->normalized_target);
	REQUIRE(evidence->norm_bound);
	REQUIRE(evidence->admitted_target);
	CHECK(&evidence->admitted_target->source() == evidence->source.get());
	CHECK(&evidence->admitted_target->polynomial() ==
	      evidence->normalized_target.get());
	CHECK(evidence->admitted_target->route() == PipelineRoute::phases);
	CHECK(evidence->admitted_target->covers_margin(
			options.required_contractivity_margin));
	CHECK_FALSE(evidence->completion);
	CHECK_FALSE(evidence->nlft);
}

TEST_CASE("Failed function construction respects admission source selection",
          "[unit][qsp_solver][remez][function_admission_retention]") {
	auto isolation = critical_point::RootIsolationConfig<double>::create(
			{.max_work_items = 0});
	REQUIRE(isolation);
	auto evaluations = std::size_t{};
	auto options = PipelineOptions<double>{};
	options.remez.max_iterations = 1;
	options.remez.root_isolation = *isolation;
	SECTION("a norm request keeps compact termination without the source") {
		options.retention.norm_bound = true;
	}
	SECTION("an admitted-target request keeps the same completed source report") {
		options.retention.admitted_target = true;
	}
	auto request = make_function_phase_request<double>(
			CountedAdmissionFunction{&evaluations, true}, 0,
			critical_point::interval_t<double>{-1.0, 1.0}, options);
	REQUIRE(request);
	auto result =
			run_qsp(hpx::execution::sequenced_executor{}, std::move(*request));
	REQUIRE_FALSE(result);
	CHECK(evaluations > 0);
	CHECK(result.error().location().stage == PipelineStage::approximation);
	CHECK(result.error().code() == PipelineFailureCode::approximation_failure);
	auto const* cause = std::get_if<PipelineApproximationFailure<double>>(
			&result.error().cause());
	REQUIRE(cause);
	CHECK_FALSE(cause->cause);
	CHECK(cause->termination ==
	      remez::RemezTermination::StationaryIsolationIncomplete);
	auto const& evidence = result.error().available_evidence();
	if (options.retention.admitted_target) {
		REQUIRE(cause->report);
		REQUIRE(evidence);
		REQUIRE(evidence->source);
		auto const* source =
				std::get_if<FunctionSourceEvidence<double>>(&*evidence->source);
		REQUIRE(source);
		CHECK(&source->approximation == cause->report.get());
		CHECK_FALSE(evidence->normalized_target);
		CHECK_FALSE(evidence->norm_bound);
		CHECK_FALSE(evidence->admitted_target);
	} else {
		CHECK_FALSE(cause->report);
		CHECK_FALSE(evidence);
	}
}
