#include <catch2/catch_test_macros.hpp>
#include <ranges>
#include <type_traits>
#include "graph_observer_test_support.hpp"
namespace {
using namespace qsp_pipeline_test;
TEST_CASE("Control lowering publishes its exact logical-work evidence",
          "[unit][qsp][pipeline][graph][observer][work][controls]") {
	auto request = qsp_tools::solvers::make_polynomial_control_request(
			Polynomial{{Scalar{0.25, 0.0}}, 0}, Options{});
	REQUIRE(request.has_value());
	auto events = std::make_shared<EventState>();
	auto result =
			qsp_tools::solvers::detail::submit_qsp_observed(
					hpx::execution::sequenced_executor{}, std::move(*request),
					graph::RootDescriptor{.domain = std::uint64_t{0x515350434f4e54ULL}},
					1, 1, RecordingObserver{events})
					.get();
	REQUIRE(result.has_value());
	auto const* outcome = result->numerical.get();
	REQUIRE(outcome != nullptr);

	auto observed = std::vector<graph::GraphEvent>{};
	{
		auto lock = std::scoped_lock{events->mutex};
		observed = events->events;
	}
	auto const lowering = std::ranges::find_if(observed, [](auto const& event) {
		return event.kind == graph::GraphEventKind::task_finish &&
		       event.outcome == graph::GraphEventOutcome::success &&
		       event.subject ==
		           graph::NodeId{.stage = graph::StageId::lowering, .index = 0};
	});
	REQUIRE(lowering != observed.end());
	REQUIRE(lowering->has_logical_work);
	CHECK(lowering->logical_work == outcome->controls.gates.size() * 5U);
}

}  // namespace
