#pragma once
#include <memory>
#include <mutex>
#include <utility>
#include <vector>
#include "detail/graph_execution.hpp"
#include "test_support.hpp"
namespace qsp_pipeline_test {
namespace graph = qsp_tools::detail::graph_execution;
struct EventState final {
	std::mutex mutex;
	std::vector<graph::GraphEvent> events;
};

class RecordingObserver final {
 public:
	explicit RecordingObserver(std::shared_ptr<EventState> state) noexcept
			: state_{std::move(state)} {}

	auto operator()(graph::GraphEvent event) const noexcept -> void {
		auto lock = std::scoped_lock{state_->mutex};
		state_->events.push_back(event);
	}

 private:
	std::shared_ptr<EventState> state_;
};

}  // namespace qsp_pipeline_test
