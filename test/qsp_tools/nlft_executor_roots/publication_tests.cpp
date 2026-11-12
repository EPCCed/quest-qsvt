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
