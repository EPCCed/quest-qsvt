#pragma once

#include <backend/quest_executor.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <limits>
#include <optional>
#include <ranges>

namespace qsvt_tools::backend::quest::detail {

struct PreparedStorageExtent final {
	std::size_t capacity_elements{};
	std::size_t element_bytes{};
	auto operator==(PreparedStorageExtent const&) const -> bool = default;
};

struct PreparedStorageLayout final {
	PreparedStorageExtent implementation_object{};
	std::array<PreparedStorageExtent, 5> lowered_program{};
	PreparedStorageExtent native_bindings{};
	PreparedStorageExtent application_metadata{};
	std::array<PreparedStorageExtent, 5> execution_workspace{};
	std::array<PreparedStorageExtent, 2> native_cache_owners{};
	PreparedStorageExtent native_cache_lookup{};
	PreparedStorageExtent scratch_entries{};
	std::array<PreparedStorageExtent, 2> coordinate_workspace{};
	std::array<PreparedStorageExtent, 2> coordinate_cover_cache{};
	auto operator==(PreparedStorageLayout const&) const -> bool = default;
};

struct PreparedStorageAccounting final {
	PreparedHostCapacityBytes host_capacity_bytes{};
	std::size_t preparation_storage_blocks{};
	bool host_model_arithmetic_complete{true};
	bool overflow{false};
};

namespace prepared_stats_detail {

struct CapacityCategory final {
	std::size_t bytes{};
	std::size_t blocks{};
	bool overflow{};
};

struct SaturatingBytes final {
	std::size_t value{};
	bool overflow{};
};

[[nodiscard]] constexpr auto add_bytes(SaturatingBytes accumulated,
                                       std::size_t amount) noexcept
		-> SaturatingBytes {
	auto const maximum = std::numeric_limits<std::size_t>::max();
	auto const overflow = amount > maximum - accumulated.value;
	return {
			.value = overflow ? maximum : accumulated.value + amount,
			.overflow = accumulated.overflow || overflow,
	};
}

[[nodiscard]] constexpr auto account_extent(
		PreparedStorageExtent extent) noexcept -> CapacityCategory {
	auto const maximum = std::numeric_limits<std::size_t>::max();
	auto const overflows =
			extent.capacity_elements != 0U &&
			extent.element_bytes > maximum / extent.capacity_elements;
	return {
			.bytes =
					overflows ? maximum : extent.capacity_elements * extent.element_bytes,
			.blocks = extent.capacity_elements == 0U ? 0U : 1U,
			.overflow = overflows,
	};
}

template <std::size_t Size>
[[nodiscard]] constexpr auto account_category(
		std::array<PreparedStorageExtent, Size> const& extents) noexcept
		-> CapacityCategory {
	return std::ranges::fold_left(
			extents, CapacityCategory{},
			[](CapacityCategory accumulated,
	       PreparedStorageExtent extent) noexcept -> CapacityCategory {
				auto const next = account_extent(extent);
				auto const sum =
						add_bytes({.value = accumulated.bytes,
		                   .overflow = accumulated.overflow || next.overflow},
		                  next.bytes);
				return {
						.bytes = sum.value,
						.blocks = accumulated.blocks + next.blocks,
						.overflow = sum.overflow,
				};
			});
}

[[nodiscard]] constexpr auto account_category(
		PreparedStorageExtent extent) noexcept -> CapacityCategory {
	return account_extent(extent);
}

}  // namespace prepared_stats_detail

[[nodiscard]] constexpr auto account_prepared_storage(
		PreparedStorageLayout const& layout) noexcept -> PreparedStorageAccounting {
	using prepared_stats_detail::account_category;
	auto const implementation = account_category(layout.implementation_object);
	auto const lowered = account_category(layout.lowered_program);
	auto const bindings = account_category(layout.native_bindings);
	auto const metadata = account_category(layout.application_metadata);
	auto const execution = account_category(layout.execution_workspace);
	auto const cache_owners = account_category(layout.native_cache_owners);
	auto const cache_lookup = account_category(layout.native_cache_lookup);
	auto const scratch = account_category(layout.scratch_entries);
	auto const coordinate = account_category(layout.coordinate_workspace);
	auto const coordinate_covers =
			account_category(layout.coordinate_cover_cache);
	auto const categories = std::array{
			implementation, lowered,      bindings, metadata,   execution,
			cache_owners,   cache_lookup, scratch,  coordinate,
			coordinate_covers,
	};
	auto const overflow = std::ranges::any_of(
			categories, [](auto const& category) { return category.overflow; });
	auto const blocks = std::ranges::fold_left(
			categories, std::size_t{}, [](std::size_t count, auto const& category) {
				return count + category.blocks;
			});
	return {
			.host_capacity_bytes =
					{
							.implementation_object_bytes = implementation.bytes,
							.lowered_program_capacity_bytes = lowered.bytes,
							.native_binding_capacity_bytes = bindings.bytes,
							.application_metadata_capacity_bytes = metadata.bytes,
							.execution_workspace_capacity_bytes = execution.bytes,
							.native_cache_owner_capacity_bytes = cache_owners.bytes,
							.native_cache_lookup_capacity_bytes = cache_lookup.bytes,
							.scratch_entry_capacity_bytes = scratch.bytes,
							.coordinate_workspace_capacity_bytes = coordinate.bytes,
							.coordinate_cover_capacity_bytes = coordinate_covers.bytes,
					},
			.preparation_storage_blocks = blocks,
			.host_model_arithmetic_complete = !overflow,
			.overflow = overflow,
	};
}

struct PreparedStatsInput final {
	PreparedCircuitStats partial{};
	bool cache_host_arithmetic_overflow{};
};

[[nodiscard]] constexpr auto complete_prepared_stats(
		PreparedStatsInput input) noexcept -> PreparedCircuitStats {
	auto result = input.partial;
	auto const& host = result.host_capacity_bytes;
	auto const categories = std::array{
			host.implementation_object_bytes,
			host.lowered_program_capacity_bytes,
			host.native_binding_capacity_bytes,
			host.application_metadata_capacity_bytes,
			host.execution_workspace_capacity_bytes,
			host.native_cache_owner_capacity_bytes,
			host.native_cache_lookup_capacity_bytes,
			host.scratch_entry_capacity_bytes,
			host.coordinate_workspace_capacity_bytes,
			host.coordinate_cover_capacity_bytes,
			result.native_host_element_bytes,
			result.resident_scratch_element_bytes,
	};
	auto const total = std::ranges::fold_left(
			categories,
			prepared_stats_detail::SaturatingBytes{
					.overflow = input.cache_host_arithmetic_overflow},
			prepared_stats_detail::add_bytes);
	result.total_modeled_prepared_host_bytes = total.value;
	result.host_model_arithmetic_complete =
			result.host_model_arithmetic_complete && !total.overflow;
	result.overflow = result.overflow || total.overflow;
	result.modeled_native_device_element_bytes = std::nullopt;
	result.peak_modeled_native_device_element_bytes = std::nullopt;
	result.device_model_available = false;
	return result;
}

}  // namespace qsvt_tools::backend::quest::detail
