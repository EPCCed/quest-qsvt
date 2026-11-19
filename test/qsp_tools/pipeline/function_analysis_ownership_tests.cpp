#include <catch2/catch_test_macros.hpp>
#include <variant>
#include "test_support.hpp"

namespace {
using namespace qsp_pipeline_test;
using namespace qsp_tools::solvers;
TEST_CASE(
		"Function numerical output does not require unselected source history",
		"[unit][qsp][pipeline][function-analysis-ownership][sequenced]") {
	auto options = Options{};
	options.retention.max_bytes = 0;
	auto ownership_limited = false;
	auto analysis_success = false;
	SECTION("No additional analysis") {}
	SECTION("Selected analysis ownership cap") {
		options.analysis.phase_certificate = true;
		options.analysis.max_owned_bytes = 1;
		ownership_limited = true;
	}
	SECTION("Phase-only target ownership does not retain the function source") {
		options.analysis.phase_certificate = true;
		options.analysis.max_owned_bytes =
				sizeof(PhaseResponseCertificate<Real>) +
				sizeof(qsp_tools::polynomial::Laurent<Scalar>) + sizeof(Scalar);
		analysis_success = true;
	}
	SECTION("Selected analysis work cap") {
		options.analysis.phase_certificate = true;
		options.analysis.direct_certificate.max_work = 1;
	}
	auto request = make_function_phase_request<Real>(
			CertifiedConstant{}, 0,
			qsp_tools::critical_point::interval_t<Real>{-1.0, 1.0}, options);
	REQUIRE(request);
	auto result =
			run_qsp(qsp_tools::execution::SequencedExecutor{}, std::move(*request));
	REQUIRE(result);
	REQUIRE(result->numerical);
	CHECK(result->numerical->phases.values().size() == 1);
	REQUIRE(result->retained);
	CHECK_FALSE(result->retained->source);
	CHECK_FALSE(result->retained->normalized_target);
	CHECK_FALSE(result->retained->completion);
	if (!options.analysis.phase_certificate) {
		CHECK_FALSE(result->analysis.phase_certificate);
	} else if (analysis_success) {
		REQUIRE(result->analysis.phase_certificate);
		REQUIRE(result->analysis.phase_certificate->has_value());
		CHECK(result->analysis.phase_certificate->value().numerical() ==
		      result->numerical);
		CHECK(require_certified(*result));
	} else {
		REQUIRE(result->analysis.phase_certificate);
		REQUIRE_FALSE(result->analysis.phase_certificate->has_value());
		auto const& failure = result->analysis.phase_certificate->error();
		CHECK(failure.location ==
		      PipelineFailureLocation{PipelineStage::lowering, 1});
		CHECK(failure.code == PipelineFailureCode::resource_limit);
		if (ownership_limited) {
			REQUIRE(
					std::holds_alternative<PipelineInfrastructureFailure>(failure.cause));
			auto const& resource =
					std::get<PipelineInfrastructureFailure>(failure.cause);
			CHECK(resource.requested > options.analysis.max_owned_bytes);
			CHECK(resource.available == options.analysis.max_owned_bytes);
		} else {
			REQUIRE(
					std::holds_alternative<direct_certificate::Failure>(failure.cause));
			CHECK(std::get<direct_certificate::Failure>(failure.cause) ==
			      direct_certificate::Failure::WorkLimit);
		}
		auto output = result->numerical;
		auto accepted = require_certified(std::move(*result));
		REQUIRE_FALSE(accepted);
		CHECK(accepted.error().result.numerical == output);
	}
}
}  // namespace
