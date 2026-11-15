#include "test_support.hpp"

#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <memory>

namespace {
namespace graph = qsp_tools::detail::graph_execution;
using namespace qsp_pipeline_test;

struct Counts final {
	std::atomic_size_t norm{}, completion{}, inverse{}, lowering{}, analysis{};
};

struct ObserveNumericalDefault final {
	std::shared_ptr<Counts> counts;
	auto operator()(graph::GraphEvent event) const noexcept -> void {
		if (event.kind != graph::GraphEventKind::task_start) return;
		if (event.subject.stage == graph::StageId::norm) ++counts->norm;
		if (event.semantic == graph::SemanticNode::weiss_residual)
			++counts->completion;
		if (event.subject.stage == graph::StageId::inverse_nlft)
			++counts->inverse;
		if (event.semantic == graph::SemanticNode::phase_lowering)
			++counts->lowering;
		// Inverse release/attachment also has reconstruction identities; only
		// count the existing analysis-producing nodes, not those ownership steps.
		if (event.semantic == graph::SemanticNode::reconstruction_fast ||
		    (event.semantic == graph::SemanticNode::reconstruction_certified &&
		     ((event.subject.stage == graph::StageId::reconstruction &&
		       event.subject.index == 3) ||
		      event.subject.stage == graph::StageId::lowering)))
			++counts->analysis;
	}
};

TEST_CASE("Default phase synthesis omits additional response analysis",
          "[unit][qsp][pipeline][numerical-default][phase][sequenced]") {
	using namespace qsp_tools::solvers;
	auto request = make_polynomial_phase_request(
			Polynomial{{Scalar{}, Scalar{0.25, 0.0}}, 0});
	REQUIRE(request);
	auto counts = std::make_shared<Counts>();
	auto result = detail::submit_qsp_observed(
			qsp_tools::execution::SequencedExecutor{}, std::move(*request),
			graph::RootDescriptor{.domain = 8}, 1, 1,
			ObserveNumericalDefault{counts}).get();
	REQUIRE(result);
	CHECK(counts->norm.load() > 0);
	CHECK(counts->completion.load() > 0);
	CHECK(counts->inverse.load() > 0);
	CHECK(counts->lowering.load() == 1);
	CHECK(counts->analysis.load() == 0);
}
}  // namespace
