#include <catch2/catch_test_macros.hpp>
#include "test_support.hpp"

namespace {
using namespace qsp_pipeline_test;
using namespace qsp_tools::solvers;
TEST_CASE("Explicit total acceptance retains phases and respects source scope",
          "[unit][qsp][pipeline][phase-total][phase][sequenced]") {
	auto options = Options{};
	options.analysis.phase_certificate = true;
	options.analysis.phase_total_certificate = true;
	SECTION("A Chebyshev total can be accepted or rejected without synthesis") {
		auto request = make_polynomial_phase_request(
				Polynomial{{Scalar{0.25, 0.0}}, 0}, options);
		REQUIRE(request);
		auto result =
				run_qsp(qsp_tools::execution::SequencedExecutor{}, std::move(*request));
		REQUIRE(result);
		REQUIRE(result->analysis.phase_certificate);
		REQUIRE(result->analysis.phase_certificate->has_value());
		REQUIRE(result->analysis.total_certificate);
		REQUIRE(result->analysis.total_certificate->has_value());
		auto const& certificate = result->analysis.total_certificate->value();
		CHECK(certificate.upper_bound() > 0.0);
		CHECK(certificate.numerical() == result->numerical);
		auto accepted = require_certified(
				*result, PhaseRequirements<Real>{.max_response_error = 1e-8,
				                                 .max_total_error = 1e-8});
		REQUIRE(accepted);
		CHECK(accepted->result.numerical == result->numerical);
		auto rejected = require_certified(
				*result, PhaseRequirements<Real>{.max_response_error = 1e-8,
				                                 .max_total_error = 0.0});
		REQUIRE_FALSE(rejected);
		CHECK(rejected.error().reason ==
		      CertifiedAcceptanceFailure::bound_exceeded);
		CHECK(rejected.error().result.numerical == result->numerical);
	}
	SECTION("A converted Monomial source has no certified total") {
		auto request = make_polynomial_phase_request(
				qsp_tools::polynomial::Monomial<Scalar>{{Scalar{}, Scalar{0.25, 0.0}},
				                                        0},
				options);
		REQUIRE(request);
		auto result =
				run_qsp(qsp_tools::execution::SequencedExecutor{}, std::move(*request));
		REQUIRE(result);
		REQUIRE(result->analysis.phase_certificate);
		REQUIRE(result->analysis.phase_certificate->has_value());
		REQUIRE(result->analysis.total_certificate);
		REQUIRE_FALSE(result->analysis.total_certificate->has_value());
		CHECK(require_certified(
				*result, PhaseRequirements<Real>{.max_response_error = 1e-8}));
		auto rejected = require_certified(
				*result, PhaseRequirements<Real>{.max_response_error = 1e-8,
				                                 .max_total_error = 1e-8});
		REQUIRE_FALSE(rejected);
		CHECK(rejected.error().result.numerical == result->numerical);
	}
}
TEST_CASE("A total-source ownership cap preserves the target phase certificate",
          "[unit][qsp][pipeline][phase-total][function][sequenced]") {
	auto options = Options{};
	options.retention.max_bytes = 0;
	options.analysis.phase_certificate = true;
	options.analysis.phase_total_certificate = true;
	options.analysis.max_owned_bytes =
			sizeof(PhaseResponseCertificate<Real>) +
			sizeof(qsp_tools::polynomial::Laurent<Scalar>) + sizeof(Scalar);
	auto request = make_function_phase_request<Real>(
			CertifiedConstant{}, 0,
			qsp_tools::critical_point::interval_t<Real>{-1.0, 1.0}, options);
	REQUIRE(request);
	auto result =
			run_qsp(qsp_tools::execution::SequencedExecutor{}, std::move(*request));
	REQUIRE(result);
	REQUIRE(result->numerical);
	REQUIRE(result->analysis.phase_certificate);
	REQUIRE(result->analysis.phase_certificate->has_value());
	CHECK(require_certified(*result));
	REQUIRE(result->analysis.total_certificate);
	REQUIRE_FALSE(result->analysis.total_certificate->has_value());
	auto const& failure = result->analysis.total_certificate->error();
	CHECK(failure.code == PipelineFailureCode::resource_limit);
	REQUIRE(std::holds_alternative<PipelineInfrastructureFailure>(failure.cause));
	auto const& resource = std::get<PipelineInfrastructureFailure>(failure.cause);
	CHECK(resource.requested > options.analysis.max_owned_bytes);
	CHECK(resource.available == options.analysis.max_owned_bytes);
	REQUIRE(result->retained);
	CHECK_FALSE(result->retained->source);
	auto output = result->numerical;
	auto accepted = require_certified(
			std::move(*result), PhaseRequirements<Real>{.max_response_error = 1e-8,
			                                            .max_total_error = 1e-8});
	REQUIRE_FALSE(accepted);
	CHECK(accepted.error().result.numerical == output);
	CHECK(accepted.error().result.analysis.phase_certificate->has_value());
}

TEST_CASE("Total acceptance rejects another output's certificate",
          "[unit][qsp][pipeline][phase-total-binding][phase][sequenced]") {
	auto options = Options{};
	options.analysis.phase_total_certificate = true;
	auto run = [&](Real coefficient) {
		auto request = make_polynomial_phase_request(
				Polynomial{{Scalar{coefficient, 0.0}}, 0}, options);
		REQUIRE(request);
		return run_qsp(qsp_tools::execution::SequencedExecutor{},
		               std::move(*request));
	};
	auto first = run(0.25);
	auto second = run(0.125);
	REQUIRE(first);
	REQUIRE(second);
	auto const requirements = PhaseRequirements<Real>{.max_response_error = 1e-8,
	                                                 .max_total_error = 1e-8};
	REQUIRE(require_certified(*first, requirements));
	REQUIRE(require_certified(*second, requirements));
	auto const output = first->numerical;
	REQUIRE(output != second->numerical);
	// Preserve A's numerical value and phase proof; replace only its total.
	first->analysis.total_certificate = second->analysis.total_certificate;
	REQUIRE(first->analysis.phase_certificate->value().numerical() == output);
	REQUIRE(first->analysis.total_certificate->value().numerical() ==
	        second->numerical);
	auto rejected = require_certified(std::move(*first), requirements);
	REQUIRE_FALSE(rejected);
	CHECK(rejected.error().reason == CertifiedAcceptanceFailure::output_mismatch);
	CHECK(rejected.error().result.numerical == output);
	CHECK(rejected.error().result.analysis.phase_certificate->value().numerical() ==
	      output);
	CHECK(rejected.error().result.analysis.total_certificate->value().numerical() ==
	      second->numerical);
}

}  // namespace
