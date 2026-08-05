#include "detail/native_cache.hpp"

#include <cstddef>
#include <ranges>

namespace qsvt_tools::backend::quest::detail {

auto plan_native_cache(ValidatedLoweredProgram const& validated) noexcept
		-> std::expected<NativeCachePlan, NativeCachePlanError> {
	auto plan = NativeCachePlan{};
	auto const& program = validated.program();
	for (auto const payload_index :
	     std::views::iota(std::size_t{}, program.payloads.size())) {
		auto request =
				classify_native_request(program.payloads[payload_index], payload_index);
		if (!request) {
			return std::unexpected(NativeCachePlanError{request.error()});
		}
		if (!*request) {
			continue;
		}
		switch ((*request)->representation) {
			case NativeRepresentation::dense:
				++plan.dense_entries;
				break;
			case NativeRepresentation::diagonal:
				++plan.diagonal_entries;
				break;
		}
	}
	return native_cache_detail::validate_plan(plan, testing::NativeCacheLimits{});
}

template class NativeMatrixCache<QuestNativeApi>;

}  // namespace qsvt_tools::backend::quest::detail
