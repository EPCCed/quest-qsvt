#include "test_support.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace qsp_tools;
using namespace qsp_tools::solvers;
using qsp_pipeline_test::Options;
using qsp_pipeline_test::Scalar;

TEST_CASE("Phase reuse retains the source scope required by outward-total caps",
          "[unit][qsp][pipeline][reuse-policy]") {
	auto monomial = make_polynomial_phase_request(
			polynomial::Monomial<Scalar>{{Scalar{}, Scalar{0.25, 0.0}}, 0});
	REQUIRE(monomial);
	auto admitted =
			admit_qsp(execution::SequencedExecutor{}, std::move(*monomial));
	REQUIRE(admitted);
	for (auto const cap : {0.0, 0x1p-10}) {
		DYNAMIC_SECTION("unsupported source cap " << cap) {
			auto options = Options{};
			options.max_outward_response_error = cap;
			auto reuse = make_admitted_phase_request(*admitted, options);
			REQUIRE_FALSE(reuse);
			CHECK(reuse.error().code() == PipelineFailureCode::invalid_configuration);
			auto const* cause =
					std::get_if<PipelineRequestFailure>(&reuse.error().cause());
			REQUIRE(cause);
			CHECK(*cause == PipelineRequestFailure::invalid_stage_policy);
		}
	}
	SECTION("Chebyshev source scope remains supported") {
		auto chebyshev = make_polynomial_phase_request(
				polynomial::Chebyshev<Scalar>{{Scalar{}, Scalar{0.25, 0.0}}, 0});
		REQUIRE(chebyshev);
		auto supported =
				admit_qsp(execution::SequencedExecutor{}, std::move(*chebyshev));
		REQUIRE(supported);
		auto options = Options{};
		options.max_outward_response_error = 0x1p-10;
		CHECK(make_admitted_phase_request(*supported, options).has_value());
	}
}

TEST_CASE("Phase reuse enforces its selected projection acceptance bound",
          "[unit][qsp][pipeline][reuse-policy]") {
	auto request = make_polynomial_phase_request(polynomial::Chebyshev<Scalar>{
			{Scalar{0x1p-40, 0.0}, Scalar{0.25, 0.0}}, 0});
	REQUIRE(request);
	auto admitted =
			admit_qsp(execution::SequencedExecutor{}, std::move(*request));
	REQUIRE(admitted);
	REQUIRE(admitted->projection_upper_bound() >= 0x1p-40);
	auto const* coefficients = admitted->polynomial().coeffs_dense().data();
	auto options = Options{};
	options.projection_tolerance = 0x1p-42;
	auto reuse = make_admitted_phase_request(*admitted, options);
	REQUIRE_FALSE(reuse);
	CHECK(reuse.error().code() == PipelineFailureCode::invalid_polynomial);
	auto const* cause =
			std::get_if<PipelineToleranceFailure<double>>(&reuse.error().cause());
	REQUIRE(cause);
	CHECK(cause->kind == PipelineToleranceKind::projection);
	CHECK(cause->upper_bound == admitted->projection_upper_bound());
	CHECK(cause->tolerance == options.projection_tolerance);
	CHECK(admitted->polynomial().coeffs_dense().data() == coefficients);
	options.projection_tolerance = admitted->projection_upper_bound();
	CHECK(make_admitted_phase_request(*admitted, options).has_value());
}
