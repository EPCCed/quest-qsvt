#include <catch2/catch_test_macros.hpp>
#include "test_support.hpp"

namespace {
using namespace qsp_pipeline_test;
using namespace qsp_tools::solvers;
TEST_CASE("Explicit total acceptance retains phases and respects source scope",
          "[unit][qsp][pipeline][phase-total][phase][sequenced]") {
	auto options = Options{};
	options.analysis.phase_certificate = true;
	SECTION("A Chebyshev total can be accepted or rejected without synthesis") {
		auto request = make_polynomial_phase_request(
				Polynomial{{Scalar{0.25, 0.0}}, 0}, options);
		REQUIRE(request);
		auto result =
				run_qsp(qsp_tools::execution::SequencedExecutor{}, std::move(*request));
		REQUIRE(result);
		REQUIRE(result->analysis.phase_certificate);
		REQUIRE(result->analysis.phase_certificate->has_value());
		auto const& certificate = result->analysis.phase_certificate->value();
		REQUIRE(certificate.total_upper_bound());
		CHECK(*certificate.total_upper_bound() > 0.0);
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
		CHECK_FALSE(
				result->analysis.phase_certificate->value().total_upper_bound());
		CHECK(require_certified(
				*result, PhaseRequirements<Real>{.max_response_error = 1e-8}));
		auto rejected = require_certified(
				*result, PhaseRequirements<Real>{.max_response_error = 1e-8,
				                                 .max_total_error = 1e-8});
		REQUIRE_FALSE(rejected);
		CHECK(rejected.error().result.numerical == result->numerical);
	}
}
}  // namespace
