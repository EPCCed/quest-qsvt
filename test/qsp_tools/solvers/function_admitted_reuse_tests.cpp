#include <qsp_solver.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <hpx/modules/executors.hpp>

#include <memory>
#include <optional>
#include <variant>

using namespace qsp_tools;
using namespace qsp_tools::solvers;

TEST_CASE("Reusing function admission charges the complete retained source",
          "[unit][qsp_solver][remez][function_admitted_reuse]") {
	using Source = PipelineSourceEvidence<double>;
	auto evaluations = std::size_t{};
	auto admitted = [&] {
		auto square = [&evaluations]<typename Scalar>(Scalar const& x) -> Scalar {
			++evaluations;
			return Scalar{x * x};
		};
		auto options = PipelineOptions<double>{};
		options.collect_fast_diagnostic = false;
		options.nlft.max_resident_bytes = 1;
		options.retention.admitted_target = true;
		auto request = make_function_phase_request<double>(
				square, 0, critical_point::interval_t<double>{-1.0, 1.0}, options);
		REQUIRE(request);
		auto result =
				run_qsp(hpx::execution::sequenced_executor{}, std::move(*request));
		REQUIRE_FALSE(result);
		REQUIRE(result.error().location().stage == PipelineStage::inverse_nlft);
		REQUIRE(result.error().available_evidence());
		REQUIRE(result.error().available_evidence()->admitted_target);
		return result.error().available_evidence()->admitted_target;
	}();
	// The original failure and request are gone; this handle owns the report.
	auto const* source =
			std::get_if<FunctionSourceEvidence<double>>(&admitted->source());
	REQUIRE(source);
	REQUIRE(source->approximation.termination() ==
	        remez::RemezTermination::Certified);
	REQUIRE(source->approximation.polynomial().coefficients().size() == 1);
	REQUIRE(source->approximation.alternation().size() == 2);
	REQUIRE(source->approximation.root_isolation());
	REQUIRE(source->approximation.root_isolation()->termination() ==
	        critical_point::IsolationTermination::Complete);
	CHECK_THAT(source->approximation.polynomial().evaluate(0.25),
	           Catch::Matchers::WithinAbs(0.5, 1e-12));
	auto const construction_evaluations = evaluations;
	// Independent lower bound: one real coefficient and two owned alternation
	// witnesses plus source/retention owners. Roots and provenance add more.
	constexpr auto source_floor =
			sizeof(std::optional<Source>) + sizeof(double) +
			2U * sizeof(remez::AlternationWitness<double>) +
			sizeof(std::optional<std::shared_ptr<Source const>>) +
			sizeof(PipelinePartialEvidence<double>);
	auto options = PipelineOptions<double>{};
	options.collect_fast_diagnostic = false;
	options.nlft.max_resident_bytes = 1;
	SECTION("source-only reuse retains the full function report") {
		options.retention.source = true;
	}
	SECTION("admitted-target reuse includes its full source prerequisite") {
		options.retention.admitted_target = true;
	}
	auto run = [&] {
		auto request = make_admitted_phase_request(*admitted, options);
		REQUIRE(request);
		auto result =
				run_qsp(hpx::execution::sequenced_executor{}, std::move(*request));
		CHECK(evaluations == construction_evaluations);
		return result;
	};
	options.retention.max_bytes = source_floor - 1U;
	auto undercharged = run();
	REQUIRE_FALSE(undercharged);
	CHECK(undercharged.error().location().stage == PipelineStage::preparation);
	CHECK(undercharged.error().code() == PipelineFailureCode::resource_limit);
	auto const* cause =
			std::get_if<PipelineInfrastructureFailure>(&undercharged.error().cause());
	REQUIRE(cause);
	CHECK(cause->kind == PipelineInfrastructureFailureKind::retention_limit);
	CHECK(cause->requested >= source_floor);
	CHECK(cause->available == source_floor - 1U);
	CHECK_FALSE(undercharged.error().available_evidence());

	options.retention.max_bytes = 0;
	auto const owner_count = options.retention.admitted_target ? 4 : 1;
	for (auto owner = 0; owner < owner_count; ++owner) {
		auto result = run();
		REQUIRE_FALSE(result);
		auto const stage =
				owner < 2 ? PipelineStage::preparation : PipelineStage::norm;
		CHECK(result.error().location().stage == stage);
		auto const* boundary =
				std::get_if<PipelineInfrastructureFailure>(&result.error().cause());
		REQUIRE(boundary);
		REQUIRE(boundary->kind ==
		        PipelineInfrastructureFailureKind::retention_limit);
		CHECK(boundary->requested >= source_floor);
		CHECK(boundary->available == options.retention.max_bytes);
		REQUIRE(boundary->requested > boundary->available);
		if (owner == 0) {
			CHECK_FALSE(result.error().available_evidence());
		} else {
			REQUIRE(result.error().available_evidence());
			CHECK(result.error().available_evidence()->source.get() ==
			      &admitted->source());
		}
		auto const exact = boundary->requested;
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
	auto final = run();
	REQUIRE_FALSE(final);
	CHECK(final.error().location().stage == PipelineStage::inverse_nlft);
	auto const& evidence = final.error().available_evidence();
	REQUIRE(evidence);
	CHECK(evidence->source.get() == &admitted->source());
	auto const* retained =
			std::get_if<FunctionSourceEvidence<double>>(evidence->source.get());
	REQUIRE(retained);
	CHECK(&retained->approximation == &source->approximation);
	CHECK(retained->approximation.alternation().data() ==
	      source->approximation.alternation().data());
	CHECK_FALSE(evidence->completion);
	if (options.retention.admitted_target) {
		REQUIRE(evidence->admitted_target);
		CHECK(&evidence->admitted_target->source() == &admitted->source());
		CHECK(&evidence->admitted_target->polynomial() == &admitted->polynomial());
	}
}
