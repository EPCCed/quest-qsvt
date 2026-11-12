#pragma once

#include "detail/graph_execution.hpp"

#include <atomic>
#include <memory>
#include <utility>

/** @cond INTERNAL */
namespace qsp_tools::detail::graph_execution::publication {

class ConstructionGuard final {
 public:
	explicit ConstructionGuard(
			implementation::GraphActivityCounter::Lease lease) noexcept
			: lease_{std::move(lease)} {}
	ConstructionGuard(ConstructionGuard const&) = delete;
	auto operator=(ConstructionGuard const&) -> ConstructionGuard& = delete;

	auto complete() noexcept -> void {
		if (!completed_.exchange(true, std::memory_order_acq_rel)) {
			lease_.complete();
		}
	}

 private:
	implementation::GraphActivityCounter::Lease lease_;
	std::atomic_bool completed_{};
};

}  // namespace qsp_tools::detail::graph_execution::publication
/** @endcond */
