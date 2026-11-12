#include "solver_test_support.hpp"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <complex>
#include <variant>

using namespace qsp_tools;
using namespace qsp_tools::solvers;
using namespace test::qsp_solvers;

namespace {

template <typename Request>
auto check_explicit_admission(Request request) -> void {
	if constexpr (requires {
		admit_qsp(execution::SequencedExecutor{}, std::move(request));
	}) {
		auto admitted =
				admit_qsp(execution::SequencedExecutor{}, std::move(request));
		REQUIRE(admitted.has_value());
		CHECK(admitted->route() == PipelineRoute::controls);
		CHECK(admitted->polynomial().size() == 2);
		CHECK(admitted->polynomial().at(0) == Scalar{0.125, 0.0});
		CHECK(admitted->polynomial().at(1) == Scalar{0.125, 0.0});
		CHECK(admitted->gap_lower_bound() >= 0.75);
		CHECK(admitted->norm_enclosure().work().adaptive_work_units() == 0);
	} else {
		FAIL("The public admission operation is unavailable");
	}
}

}  // namespace

TEST_CASE("Explicit QSP admission accepts a coefficient bound without refinement",
          "[unit][qsp_solver][contractivity][explicit-admission]") {
	auto request = make_polynomial_control_request(
			Laurent{{Scalar{0.125, 0.0}, Scalar{0.125, 0.0}}, 0});
	REQUIRE(request.has_value());
	check_explicit_admission(std::move(*request));
}

TEST_CASE("QSP seals contractivity admission before completion resource rejection",
          "[unit][qsp_solver][contractivity][admitted-target]") {
	auto options = Options{};
	options.retention.normalized_target = true;
	options.completion.max_grid_size = 1;
	auto result = run_control(Laurent{{Scalar{}, Scalar{0.25, 0.0}}, 0},
	                          options);
	REQUIRE_FALSE(result.has_value());
	CHECK(result.error().location().stage == PipelineStage::completion);
	CHECK(result.error().code() == PipelineFailureCode::resource_limit);
	auto const* cause = std::get_if<weiss::Error>(&result.error().cause());
	REQUIRE(cause != nullptr);
	CHECK(*cause == weiss::Error::GridLimit);
	auto const& evidence = result.error().available_evidence();
	REQUIRE(evidence);
	REQUIRE(evidence->normalized_target);
	CHECK(evidence->normalized_target->coeffs_dense()(1) == Scalar{0.25, 0.0});
	REQUIRE(evidence->admitted_gap_lower_bound.has_value());
	CHECK(*evidence->admitted_gap_lower_bound >= 0.75);
	CHECK_FALSE(evidence->completion);
}

TEST_CASE("NLFT solver rejects polynomials with unit-disc sup norm >= 1",
          "[unit][qsp_solver][invalid]") {
	auto const non_contractive = Laurent{
			{Scalar{-0.5, 0.0}, Scalar{0.0, 0.0}, Scalar{1.0, 0.0}}, 0};
	auto result = run_control(non_contractive);

	REQUIRE_FALSE(result.has_value());
	CHECK(result.error().code() ==
	      PipelineFailureCode::non_contractive_target);
	auto const* cause = std::get_if<weiss::Error>(&result.error().cause());
	REQUIRE(cause != nullptr);
	CHECK((*cause == weiss::Error::InvalidPolynomial ||
	       *cause == weiss::Error::InsufficientContractivityMargin));
}

TEST_CASE("NLFT solver does not mislabel an uncertified contractivity margin",
          "[unit][qsp_solver][invalid][contractivity]") {
	auto const near_boundary = Laurent{{Scalar{0.9995, 0.0}}, 0};
	auto options = Options{};
	options.completion_tolerance = 1e-3;

	auto result = run_control(near_boundary, options);

	REQUIRE_FALSE(result.has_value());
	CHECK(result.error().code() == PipelineFailureCode::convergence_failure);
	auto const* cause = std::get_if<weiss::Error>(&result.error().cause());
	REQUIRE(cause != nullptr);
	CHECK(*cause == weiss::Error::InsufficientContractivityMargin);
}

TEST_CASE("Classic QSP admission is structurally real and definite parity",
          "[unit][qsp_solver][classic][invalid][structure]") {
	constexpr auto small_nonzero = 5.0e-10;
	auto const nonreal =
			Monomial{{Scalar{}, Scalar{0.25, small_nonzero}}, 0};
	auto const parity_mixed =
			Monomial{{Scalar{small_nonzero, 0.0}, Scalar{0.25, 0.0}}, 0};

	auto nonreal_result = run_phase(nonreal);
	auto parity_result = run_phase(parity_mixed);

	for (auto const* result :
	     std::array{&nonreal_result, &parity_result}) {
		REQUIRE_FALSE(result->has_value());
		CHECK(result->error().code() == PipelineFailureCode::invalid_polynomial);
		auto const* cause =
				std::get_if<PipelineToleranceFailure<Real>>(&result->error().cause());
		REQUIRE(cause != nullptr);
		CHECK(cause->kind == PipelineToleranceKind::projection);
		CHECK(cause->upper_bound > cause->tolerance);
	}
}
