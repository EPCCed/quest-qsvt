#pragma once

#include <concepts>
#include <functional>
#include <memory>
#include <mutex>
#include <type_traits>
#include <utility>

#include "detail/graph_execution.hpp"

namespace qsp_test_observer {

namespace graph = qsp_tools::detail::graph_execution;

class CallbackObserver final {
 public:
	using Callback = std::function<void(graph::GraphEvent)>;

	explicit CallbackObserver(std::shared_ptr<Callback> callback) noexcept
			: callback_{std::move(callback)} {}

	template <typename State>
		requires requires(State& state, graph::GraphEvent event) {
			state.mutex;
			state.events.push_back(event);
		}
	explicit CallbackObserver(std::shared_ptr<State> state)
			: callback_{std::make_shared<Callback>(
						[state = std::move(state)](graph::GraphEvent event) {
							auto lock = std::scoped_lock{state->mutex};
							state->events.push_back(event);
						})} {}

	template <typename Fn>
		requires std::invocable<std::decay_t<Fn>&, graph::GraphEvent>
	[[nodiscard]] static auto make(Fn&& fn) -> CallbackObserver {
		return CallbackObserver{std::make_shared<Callback>(std::forward<Fn>(fn))};
	}

	auto operator()(graph::GraphEvent event) const noexcept -> void {
		if (callback_ && *callback_) {
			(*callback_)(event);
		}
	}

 private:
	std::shared_ptr<Callback> callback_;
};

static_assert(graph::GraphObserver<CallbackObserver>);

}  // namespace qsp_test_observer
