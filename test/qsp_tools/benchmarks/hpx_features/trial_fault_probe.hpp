#pragma once

#include "trial.hpp"

#include <memory>

// Compiled only into the fault-regression executable. The ordinary support
// library and the benchmark have no probe calls, state or fault branch.
namespace hpx_feature_trial::fault_probe {
auto take_ownership() -> std::shared_ptr<void>;
void enter_block();
void leave_block() noexcept;
void after_bulk_launch();
void after_sender_launch(hpx::future<Result> const& future);
void before_sender_drain(hpx::shared_future<void> const& idle);
struct BodyScope final {
	BodyScope() { enter_block(); }
	~BodyScope() { leave_block(); }
};
}  // namespace hpx_feature_trial::fault_probe
