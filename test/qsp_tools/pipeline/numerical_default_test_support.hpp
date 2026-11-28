#pragma once
#include <atomic>
#include <catch2/catch_test_macros.hpp>
#include <memory>
#include "graph_observer_test_support.hpp"
#include "test_support.hpp"
namespace qsp_pipeline_test::numerical_default {
namespace graph = qsp_tools::detail::graph_execution;
struct Counts final {
	std::atomic_size_t norm{}, completion{}, inverse{}, lowering{}, analysis{};
};

struct ObserveNumericalDefault final {
	std::shared_ptr<Counts> counts;
	auto operator()(graph::GraphEvent event) const noexcept -> void {
		if (event.kind != graph::GraphEventKind::task_start)
			return;
		if (event.subject.stage == graph::StageId::norm)
			++counts->norm;
		if (event.semantic == graph::SemanticNode::weiss_residual)
			++counts->completion;
		if (event.subject.stage == graph::StageId::inverse_nlft)
			++counts->inverse;
		if (event.semantic == graph::SemanticNode::phase_lowering ||
		    event.semantic == graph::SemanticNode::control_lowering)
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

template <qsp_tools::solvers::PipelineRoute Route, typename Executor>
auto check(Executor executor) -> void {
	using namespace qsp_tools::solvers;
	auto request = [&] {
		if constexpr (Route == PipelineRoute::phases)
			return make_polynomial_phase_request(
					Polynomial{{Scalar{}, Scalar{0.25, 0.0}}, 0});
		else
			return make_polynomial_control_request(
					Polynomial{{Scalar{0.125, 0.0}, Scalar{0.0625, 0.0}}, 0});
	}();
	REQUIRE(request);
	auto counts = std::make_shared<Counts>();
	auto result =
			detail::submit_qsp_observed(std::move(executor), std::move(*request),
			                            graph::RootDescriptor{.domain = 8}, 1, 1,
			                            CallbackObserver::make(
			                                ObserveNumericalDefault{counts}))
					.get();
	REQUIRE(result);
	REQUIRE(result->numerical);
	CHECK(counts->norm.load() > 0);
	CHECK(counts->completion.load() > 0);
	CHECK(counts->inverse.load() > 0);
	CHECK(counts->lowering.load() == 1);
	CHECK(counts->analysis.load() == 0);
}
}  // namespace qsp_pipeline_test::numerical_default
