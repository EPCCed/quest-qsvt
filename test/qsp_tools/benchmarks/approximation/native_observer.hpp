#pragma once
#include <fmt/format.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <detail/graph_execution.hpp>
#include <memory>
#include "native_contract.hpp"

namespace test::approximation_bench {
namespace observed_graph = qsp_tools::detail::graph_execution;
struct ProfileSlot final {
	observed_graph::StageId stage{};
	std::uint64_t graph{}, correlation{};
	std::size_t index{};
	bool start{};
	std::int64_t ns{};
};
struct ProfileStore final {
	static constexpr std::size_t capacity = 262144;
	std::vector<ProfileSlot> slots = std::vector<ProfileSlot>(capacity);
	std::chrono::steady_clock::time_point origin =
			std::chrono::steady_clock::now();
	std::atomic_size_t next{};
};
/** Concrete build-tree observer. A full buffer is reported after graph
 * drainage; the noexcept callback neither allocates nor changes numerical
 * decisions. */
struct ProfileObserver final {
	std::shared_ptr<ProfileStore> store;
	auto operator()(observed_graph::GraphEvent event) const noexcept -> void {
		using Kind = observed_graph::GraphEventKind;
		if (event.kind != Kind::task_start && event.kind != Kind::task_finish)
			return;
		auto const now = std::chrono::steady_clock::now();
		auto const index = store->next.fetch_add(1, std::memory_order_relaxed);
		if (index >= store->slots.size())
			return;
		store->slots[index] = {event.subject.stage,
		                       event.graph_id.value,
		                       event.correlation_id,
		                       event.subject.index,
		                       event.kind == Kind::task_start,
		                       std::chrono::duration_cast<std::chrono::nanoseconds>(
															 now - store->origin)
		                           .count()};
	}
};
inline auto profile_stage_name(observed_graph::StageId stage) -> std::string {
	using enum observed_graph::StageId;
	switch (stage) {
		case validation:
			return "validation";
		case approximation:
			return "approximation";
		case materialization:
			return "materialization";
		case preparation:
			return "preparation";
		case normalization:
			return "normalization";
		case norm:
			return "admission";
		case completion:
			return "completion";
		case inverse_nlft:
			return "inverse_nlft";
		case reconstruction:
			return "reconstruction";
		case lowering:
			return "lowering";
		case report_seal:
			return "report";
	}
	return "unknown";
}
inline auto export_profile(ProfileStore const& store, Row& row) -> void {
	auto const requested = store.next.load(std::memory_order_relaxed);
	auto const count = std::min(requested, store.slots.size());
	row.profile_buffer_payload_bytes = store.slots.size() * sizeof(ProfileSlot);
	row.profile_dropped_events = requested - count;
	row.profile_status = requested > count ? "buffer_exhausted" : "completed";
	row.profile_events.reserve(count);
	for (std::size_t i = 0; i < count; ++i) {
		auto const& event = store.slots[i];
		row.profile_events.push_back(
				{profile_stage_name(event.stage),
				 fmt::format("{}:{}:{}", event.graph, event.correlation, event.index),
				 event.start ? "start" : "finish", event.ns});
	}
}
}  // namespace test::approximation_bench
