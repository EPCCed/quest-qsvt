#include "detail/native_cache.hpp"

#include <algorithm>
#include <cstddef>
#include <type_traits>
#include <variant>

namespace qsvt_tools::backend::quest::detail {

auto plan_native_cache(LoweredProgram const& program) noexcept
		-> std::expected<NativeCachePlan, NativeCacheIssue> {
	auto plan = NativeCachePlan{};
	std::ranges::for_each(program.payloads, [&](PreparedPayloadHandle const&
	                                                payload) {
		std::visit(
				[&](auto const& handle) {
					using Handle = std::remove_cvref_t<decltype(handle)>;
					if constexpr (std::same_as<Handle, circuit::UnitaryHandle>) {
						++plan.dense_entries;
					} else if constexpr (std::same_as<Handle, circuit::DiagonalHandle>) {
						++plan.diagonal_entries;
					}
				},
				payload);
	});
	return native_cache_detail::validate_plan(plan, testing::NativeCacheLimits{});
}

template class NativeMatrixCache<QuestNativeApi>;

}  // namespace qsvt_tools::backend::quest::detail
