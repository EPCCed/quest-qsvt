#pragma once

#include "admission_work_test_support.hpp"

#include <catch2/catch_test_macros.hpp>

#include <utility>
#include <variant>

namespace qsp_pipeline_test::admission_work {

template <typename Executor>
auto check_synthesis(Executor executor, bool limit_completion) -> void {
	using namespace qsp_tools;
	using namespace qsp_tools::solvers;
	auto options = Options{};
	options.required_contractivity_margin = 0x1p-5;
	options.norm.max_work = 65536;
	options.retention.admitted_target = true;
	options.retention.completion = true;
	if (limit_completion)
		options.completion.max_grid_size = 1;
	auto request = make_polynomial_phase_request(sign_source(), options);
	REQUIRE(request);
	auto result = run_qsp(executor, std::move(*request));
	REQUIRE(result.has_value() == !limit_completion);
	if (result) {
		REQUIRE(result->numerical);
	} else {
		CHECK(result.error().location().stage == PipelineStage::completion);
		CHECK(result.error().code() == PipelineFailureCode::resource_limit);
		CHECK(std::get<PipelineCompletionFailure<double>>(result.error().cause())
		          .cause == weiss::Error::GridLimit);
	}
	auto const& evidence = result ? result->retained
	                              : result.error().available_evidence();
	REQUIRE(evidence);
	REQUIRE(evidence->source);
	REQUIRE(evidence->normalized_target);
	REQUIRE(evidence->admitted_target);
	REQUIRE(evidence->norm_bound);
	CHECK(evidence->normalized_target->coeffs_dense() ==
	      sign_target().coeffs_dense());
	CHECK(&evidence->admitted_target->polynomial() ==
	      evidence->normalized_target.get());
	CHECK(evidence->admitted_target->covers_margin(
			options.required_contractivity_margin));
	CHECK(evidence->admitted_gap_lower_bound ==
	      evidence->admitted_target->gap_lower_bound());
	CHECK(evidence->norm_bound->work().adaptive_work_units() <= 16384);
	CHECK(static_cast<bool>(evidence->completion) == !limit_completion);
	CHECK_FALSE(evidence->direct_certificate);
	CHECK_FALSE(evidence->fast_diagnostic);
}

}  // namespace qsp_pipeline_test::admission_work
