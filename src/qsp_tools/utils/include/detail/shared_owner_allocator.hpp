#pragma once

#include <memory>
#include <utility>

/** @cond INTERNAL */
namespace qsp_tools::detail {

struct SharedOwnerAllocator final {
	template <typename Value, typename... Arguments>
	[[nodiscard]] auto operator()(Arguments&&... arguments) const {
		return std::make_shared<Value>(std::forward<Arguments>(arguments)...);
	}
};

}  // namespace qsp_tools::detail
/** @endcond */
