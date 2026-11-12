#include "test_support.hpp"

#include <expected>
#include <memory>
#include <stdexcept>

namespace graph = qsp_tools::detail::graph_execution;
namespace nlft = qsp_tools::nlft;
namespace nlft_graph = qsp_tools::nlft::details::nlft_graph_implementation;

TEST_CASE("NLFT publication preserves move-only and void roots after drainage",
          "[unit][nlft][graph][root][publication]") {
	using namespace nlft_executor_root_test;
	auto observations = std::make_shared<ObserverState>();
	auto context = graph::make_graph_context(
			hpx::execution::sequenced_executor{},
			graph::RootDescriptor{.domain = 0x505542U, .instance = 1}, 1, 1,
			graph::GraphOptions{}, RecordingObserver{observations});
	REQUIRE(context.has_value());
	auto const root = graph::NodeId{.stage = graph::StageId::inverse_nlft,
	                                .index = 19};
	auto sibling = context->begin_activity();

	SECTION("move-only success") {
		using Value = std::unique_ptr<int>;
		auto value = std::make_unique<int>(37);
		auto const* identity = value.get();
		auto source = hpx::promise<graph::NodeResult<Value, nlft::Error>>{};
		auto result = nlft_graph::project_graph_root(
				*context, graph::IndexedNodeTask<Value, nlft::Error>{
				                  root, source.get_future()});
		source.set_value(graph::NodeResult<Value, nlft::Error>{std::move(value)});
		CHECK_FALSE(result.is_ready());
		sibling.complete();
		auto ready = result.get();
		REQUIRE(ready.has_value());
		CHECK(ready->get() == identity);
		CHECK(**ready == 37);
	}

	SECTION("void success") {
		auto source = hpx::promise<graph::NodeResult<void, nlft::Error>>{};
		auto result = nlft_graph::project_graph_root(
				*context, graph::IndexedNodeTask<void, nlft::Error>{
				                  root, source.get_future()});
		source.set_value(graph::NodeResult<void, nlft::Error>{});
		CHECK_FALSE(result.is_ready());
		sibling.complete();
		CHECK(result.get().has_value());
	}

	SECTION("exceptional root maps its component error") {
		auto source = hpx::promise<graph::NodeResult<int, nlft::Error>>{};
		auto result = nlft_graph::project_graph_root(
				*context, graph::IndexedNodeTask<int, nlft::Error>{
				                  root, source.get_future()});
		source.set_exception(std::make_exception_ptr(std::bad_alloc{}));
		CHECK_FALSE(result.is_ready());
		sibling.complete();
		auto ready = result.get();
		REQUIRE_FALSE(ready.has_value());
		CHECK(ready.error() == nlft::Error::ResourceLimit);
	}

	auto const events = snapshot(observations);
	CHECK(std::ranges::count_if(events, [root](auto const& event) {
		return event.kind == graph::GraphEventKind::graph_finish &&
		       event.subject == root;
	}) == 1);
}

TEST_CASE("NLFT registration failure is recorded before construction release",
          "[unit][nlft][graph][root][publication][registration]") {
	using namespace nlft_executor_root_test;
	using Result = std::expected<int, nlft::Error>;
	auto observations = std::make_shared<ObserverState>();
	auto context = graph::make_graph_context(
			hpx::execution::sequenced_executor{},
			graph::RootDescriptor{.domain = 0x524547U, .instance = 1}, 1, 1,
			graph::GraphOptions{.transient_workspace_capacity = 1},
			RecordingObserver{observations});
	REQUIRE(context.has_value());
	auto held = context->gate().acquire(1).get();
	REQUIRE(held.has_value());
	auto const root = graph::NodeId{.stage = graph::StageId::inverse_nlft,
	                                .index = 23};
	auto const child = graph::NodeId{.stage = graph::StageId::inverse_nlft,
	                                 .index = 24};
	auto seal = nlft_graph::make_root_seal<Result>(*context, root);
	auto child_ran = false;
	auto child_task = graph::submit_leaf(
			*context, child, graph::SemanticNode::nlft_forward, 1,
			[&child_ran]() noexcept -> Result {
				child_ran = true;
				return 7;
			});
	auto reject_registration = [&](auto const&, auto continuation,
	                               auto) -> hpx::future<void> {
		// A rejected registration destroys its owned callable before the caller's
		// catch can record the failure. Finish the already submitted sibling in
		// this interval; the root's construction guard must still prevent idle.
		auto rejected = std::optional{std::move(continuation)};
		rejected.reset();
		held->release();
		throw std::bad_alloc{};
	};
	auto rejected = false;
	try {
		nlft_graph::bind_graph_root(
				*context,
				nlft_graph::body_failure_task<int>(root, nlft::Error::InvalidInput),
				seal.state, std::move(seal.construction), reject_registration);
	} catch (std::bad_alloc const&) {
		rejected = true;
		CHECK_FALSE(seal.public_result.is_ready());
		seal.record_failure(root, nlft::Error::ResourceLimit,
		                    graph::GraphEventOutcome::infrastructure_failure);
	}
	REQUIRE(rejected);
	auto ready = seal.public_result.get();
	REQUIRE_FALSE(ready.has_value());
	CHECK(ready.error() == nlft::Error::ResourceLimit);
	CHECK(child_ran);
	CHECK(child_task.get().has_value());
	auto const events = snapshot(observations);
	auto const child_finish = event_position(events, graph::GraphEventKind::task_finish,
	                                         child, graph::SemanticNode::nlft_forward);
	auto const graph_finish = event_position(events, graph::GraphEventKind::graph_finish,
	                                         root, graph::SemanticNode::report_seal);
	REQUIRE(child_finish.has_value());
	REQUIRE(graph_finish.has_value());
	CHECK(*child_finish < *graph_finish);
}
