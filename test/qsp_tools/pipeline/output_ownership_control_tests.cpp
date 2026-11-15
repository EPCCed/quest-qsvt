#include <atomic>
#include <catch2/catch_test_macros.hpp>
#include <memory>
#include "test_support.hpp"

namespace {
using namespace qsp_pipeline_test;
using namespace qsp_tools::solvers;
namespace graph = qsp_tools::detail::graph_execution;
struct ObserveLowering final {
	std::shared_ptr<std::atomic_size_t> starts;
	auto operator()(graph::GraphEvent event) const noexcept -> void {
		if (event.kind == graph::GraphEventKind::task_start &&
		    event.semantic == graph::SemanticNode::control_lowering)
			++*starts;
	}
};
TEST_CASE(
		"Control output ownership rejects before lowering and preserves completion",
		"[unit][qsp][pipeline][output-ownership][controls][sequenced]") {
	auto options = Options{};
	options.retention.source = true;
	options.retention.normalized_target = true;
	options.retention.completion = true;
	options.lowering.max_output_bytes = 1;
	auto request = make_polynomial_control_request(
			Polynomial{{Scalar{0.125, 0.0}, Scalar{0.0625, 0.0}}, 0}, options);
	REQUIRE(request);
	auto starts = std::make_shared<std::atomic_size_t>();
	auto result =
			detail::submit_qsp_observed(
					qsp_tools::execution::SequencedExecutor{}, std::move(*request),
					graph::RootDescriptor{.domain = 8}, 1, 1, ObserveLowering{starts})
					.get();
	REQUIRE_FALSE(result);
	CHECK(starts->load() == 0);
	CHECK(result.error().location().stage == PipelineStage::lowering);
	REQUIRE(std::holds_alternative<PipelineInfrastructureFailure>(
			result.error().cause()));
	auto const& failure =
			std::get<PipelineInfrastructureFailure>(result.error().cause());
	CHECK(failure.requested > options.lowering.max_output_bytes);
	CHECK(failure.available == options.lowering.max_output_bytes);
	auto const& retained = result.error().available_evidence();
	REQUIRE(retained);
	CHECK(retained->source);
	CHECK(retained->normalized_target);
	REQUIRE(retained->completion);
	CHECK(retained->completion->residual().upper_bound() <=
	      options.completion_tolerance);
	REQUIRE(retained->nlft);
	REQUIRE(retained->nlft->final_telemetry);
	CHECK_FALSE(retained->numerical_controls);
	CHECK_FALSE(retained->lowered_controls);
}
}  // namespace
