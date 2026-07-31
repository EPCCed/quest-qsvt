#pragma once

#include "preparation_transaction.hpp"
#include "prepared_stats.hpp"

namespace qsvt_tools::backend::quest::detail {

template <class Snapshot>
[[nodiscard]] constexpr auto storage_extent(Snapshot const& snapshot) noexcept
		-> PreparedStorageExtent
	requires requires {
		snapshot.capacity;
		snapshot.element_bytes;
	}
{
	return {.capacity_elements = snapshot.capacity,
	        .element_bytes = snapshot.element_bytes};
}

[[nodiscard]] constexpr auto prepared_storage_layout(
		PreparedStorageSnapshot const& snapshot) noexcept -> PreparedStorageLayout {
	return {
			.implementation_object = {.capacity_elements = 1U,
	                              .element_bytes =
	                                  snapshot.implementation_object_bytes},
			.lowered_program = {storage_extent(snapshot.lowered_instructions),
	                        storage_extent(snapshot.lowered_targets),
	                        storage_extent(snapshot.lowered_controls),
	                        storage_extent(snapshot.lowered_scalars),
	                        storage_extent(snapshot.lowered_payloads)},
			.native_bindings = storage_extent(snapshot.bindings),
			.application_metadata = storage_extent(snapshot.metadata),
			.execution_workspace = {storage_extent(snapshot.targets),
	                            storage_extent(snapshot.controls),
	                            storage_extent(snapshot.states),
	                            storage_extent(snapshot.structural_controls),
	                            storage_extent(snapshot.structural_states)},
			.native_cache_owners = {storage_extent(snapshot.cache.dense),
	                            storage_extent(snapshot.cache.diagonal)},
			.native_cache_lookup = storage_extent(snapshot.cache.lookup),
			.scratch_entries = storage_extent(snapshot.scratch.entries),
			.coordinate_workspace = {storage_extent(snapshot.coordinate.controls),
	                             storage_extent(snapshot.coordinate.states)},
			.coordinate_cover_cache =
					{storage_extent(snapshot.coordinate_covers.entries),
	         storage_extent(snapshot.coordinate_covers.cubes)},
	};
}

}  // namespace qsvt_tools::backend::quest::detail
