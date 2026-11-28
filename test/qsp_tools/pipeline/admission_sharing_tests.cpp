#include "graph_observer_test_support.hpp"
#include "late_inverse_test_support.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <atomic>
#include <memory>

namespace {
using namespace qsp_tools;
using namespace qsp_tools::solvers;
using qsp_pipeline_test::Options;
using qsp_pipeline_test::Result;
using qsp_pipeline_test::Scalar;
namespace graph = qsp_tools::detail::graph_execution;
namespace pipeline = qsp_tools::solvers::detail;

struct NormCounts final {
	std::atomic_size_t starts{};
	std::atomic_size_t work{};
};

struct ObserveNorm final {
	std::shared_ptr<NormCounts> counts;
	auto operator()(graph::GraphEvent event) const noexcept -> void {
		if (event.subject.stage != graph::StageId::norm ||
		    event.semantic != graph::SemanticNode::norm_batch)
			return;
		if (event.kind == graph::GraphEventKind::task_start)
			counts->starts.fetch_add(1, std::memory_order_relaxed);
		if (event.kind == graph::GraphEventKind::task_finish &&
		    event.has_logical_work)
			counts->work.fetch_add(event.logical_work, std::memory_order_relaxed);
	}
};

auto target_polynomial() -> polynomial::Laurent<Scalar> {
	return polynomial::Laurent<Scalar>{
			{Scalar{0.1875, 0.0}, Scalar{0.1875, 0.0}, Scalar{-0.1875, 0.0}}, 0};
}

auto check_completion_rejection(auto const& result) -> void {
	REQUIRE_FALSE(result);
	CHECK(result.error().location().stage == PipelineStage::completion);
	CHECK(result.error().code() == PipelineFailureCode::resource_limit);
	CHECK(std::get<PipelineCompletionFailure<double>>(result.error().cause())
	          .cause == weiss::Error::GridLimit);
	auto const& evidence = result.error().available_evidence();
	REQUIRE(evidence);
	REQUIRE(evidence->normalized_target);
	CHECK(evidence->normalized_target->offset() == 0);
	CHECK(evidence->normalized_target->coeffs_dense() ==
	      target_polynomial().coeffs_dense());
	CHECK(evidence->admitted_gap_lower_bound == 0.4375);
	REQUIRE(evidence->norm_bound);
	CHECK(evidence->norm_bound->upper_bound() == 0.5625);
	CHECK(evidence->norm_bound->work().adaptive_work_units() == 0);
	CHECK_FALSE(evidence->source);
	CHECK_FALSE(evidence->completion);
	CHECK_FALSE(evidence->nlft);
	CHECK_FALSE(evidence->direct_certificate);
}
}  // namespace

TEST_CASE("Ordinary synthesis shares cheap admission before completion",
          "[unit][qsp][pipeline][admission-sharing]") {
	auto const scheduled = GENERATE(false, true);
	CAPTURE(scheduled);
	qsp_pipeline_test::with_executor(scheduled, [&](auto executor) {
		auto options = Options{};
		options.required_contractivity_margin = 0.25;
		auto source = target_polynomial();
		auto admission_request = make_polynomial_control_request(source, options);
		REQUIRE(admission_request);
		auto admitted = admit_qsp(executor, std::move(*admission_request));
		REQUIRE(admitted);
		REQUIRE(admitted->gap_lower_bound() == 0.4375);
		REQUIRE(admitted->norm_enclosure().work().adaptive_work_units() == 0);
		options.retention.norm_bound = true;
		options.completion.max_grid_size = 1;
		auto request = make_polynomial_control_request(source, options);
		REQUIRE(request);
		auto counts = std::make_shared<NormCounts>();
		// Existing instrumentation exercises the same polynomial builder as
		// public run_qsp; no alternate numerical path or fault executor is used.
		auto result =
				pipeline::submit_qsp_observed(
						executor, std::move(*request),
						graph::RootDescriptor{.domain = 7, .attempt = 0, .route = 1}, 1, 1,
						qsp_pipeline_test::CallbackObserver::make(ObserveNorm{counts}))
						.get();
		CHECK(counts->starts.load() == 1);
		CHECK(counts->work.load() ==
		      admitted->norm_enclosure().work().total_work_units());
		check_completion_rejection(result);
	});
}

TEST_CASE("Reused admission propagates selected bounds without norm work",
          "[unit][qsp][pipeline][admission-sharing]") {
	auto const scheduled = GENERATE(false, true);
	CAPTURE(scheduled);
	qsp_pipeline_test::with_executor(scheduled, [&](auto executor) {
		auto options = Options{};
		options.required_contractivity_margin = 0.25;
		auto admission_request =
				make_polynomial_control_request(target_polynomial(), options);
		REQUIRE(admission_request);
		auto admitted = admit_qsp(executor, std::move(*admission_request));
		REQUIRE(admitted);
		REQUIRE(admitted->gap_lower_bound() == 0.4375);
		options.retention.norm_bound = true;
		options.completion.max_grid_size = 1;
		auto request = make_admitted_control_request(*admitted, options);
		REQUIRE(request);
		auto counts = std::make_shared<NormCounts>();
		auto result =
				pipeline::submit_qsp_observed(
						executor, std::move(*request),
						graph::RootDescriptor{.domain = 7, .attempt = 0, .route = 1}, 1, 1,
						qsp_pipeline_test::CallbackObserver::make(ObserveNorm{counts}))
						.get();
		CHECK(counts->starts.load() == 0);
		CHECK(counts->work.load() == 0);
		check_completion_rejection(result);
		REQUIRE(result.error().available_evidence());
		CHECK(result.error().available_evidence()->normalized_target.get() ==
		      &admitted->polynomial());
	});
}
