#pragma once

#include "detail/graph_execution.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <ranges>
#include <utility>
#include <vector>

namespace qsp_graph_test {

namespace graph = qsp_tools::detail::graph_execution;

enum class TestFailure : std::uint8_t { low, high };

struct ObserverState final {
	std::mutex mutex;
	std::vector<graph::GraphEvent> events;
};

class RecordingObserver final {
 public:
	explicit RecordingObserver(std::shared_ptr<ObserverState> state) noexcept
			: state_{std::move(state)} {}

	auto operator()(graph::GraphEvent event) noexcept -> void {
		auto lock = std::scoped_lock{state_->mutex};
		state_->events.push_back(event);
	}

 private:
	std::shared_ptr<ObserverState> state_;
};

[[nodiscard]] inline auto snapshot(
		std::shared_ptr<ObserverState> const& state)
		-> std::vector<graph::GraphEvent> {
	auto lock = std::scoped_lock{state->mutex};
	return state->events;
}

[[nodiscard]] constexpr auto node(graph::StageId stage, std::size_t index)
		-> graph::NodeId {
	return {.stage = stage, .index = index};
}

static_assert(graph::GraphExecutor<hpx::execution::sequenced_executor>);
static_assert(graph::GraphObserver<graph::NoopObserver>);
static_assert(graph::GraphObserver<RecordingObserver>);
static_assert(graph::derive_graph_id({1, 2, 3, 4}) ==
              graph::derive_graph_id({1, 2, 3, 4}));
static_assert(graph::derive_graph_id({1, 2, 3, 4}) !=
              graph::derive_graph_id({1, 2, 3, 5}));

}  // namespace qsp_graph_test
