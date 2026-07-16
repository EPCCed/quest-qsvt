#include "semantic_view_v1.hpp"

#include <circuit/inspection.hpp>

#include <fmt/format.h>

#include <cstddef>
#include <cstdint>
#include <exception>
#include <expected>
#include <iterator>
#include <limits>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace qsvt_tools::circuit::detail {
namespace {

struct PhysicalNodeIdentity {
	ArenaSegment const* segment{};
	std::uint32_t node{};
	auto operator==(PhysicalNodeIdentity const&) const -> bool = default;
};

struct PhysicalNodeHash {
	auto operator()(PhysicalNodeIdentity identity) const noexcept -> std::size_t {
		auto const first = std::hash<ArenaSegment const*>{}(identity.segment);
		auto const second = std::hash<std::uint32_t>{}(identity.node);
		return first ^ (second + 0x9e3779b9U + (first << 6U) + (first >> 2U));
	}
};

struct PayloadIdentityHash {
	auto operator()(TypedPayloadIdentityV1 identity) const noexcept
			-> std::size_t {
		auto const first = std::hash<std::size_t>{}(identity.category);
		auto const second = std::hash<void const*>{}(identity.address);
		return first ^ (second + 0x9e3779b9U + (first << 6U) + (first >> 2U));
	}
};

[[noreturn]] void invariant_failure(SemanticFailure const&) noexcept {
	std::terminate();
}

template <class T>
auto value_or_terminate(std::expected<T, SemanticFailure> value) -> T {
	if (!value) {
		invariant_failure(value.error());
	}
	return std::move(*value);
}

auto graph_from(void const* graph) noexcept -> FrozenGraph const& {
	if (graph == nullptr) {
		std::terminate();
	}
	return *static_cast<FrozenGraph const*>(graph);
}

auto next_ordinal(std::size_t size) -> std::uint64_t {
	if (size > std::numeric_limits<std::uint64_t>::max()) {
		std::terminate();
	}
	return static_cast<std::uint64_t>(size);
}

void append_qubits(std::string& output, std::span<Qubit const> qubits) {
	for (std::size_t index = 0; index < qubits.size(); ++index) {
		if (index != 0U) {
			output.push_back(',');
		}
		fmt::format_to(std::back_inserter(output), "{}", qubits[index].value);
	}
}

void append_controls(std::string& output, std::span<Control const> controls) {
	for (std::size_t index = 0; index < controls.size(); ++index) {
		if (index != 0U) {
			output.push_back(',');
		}
		fmt::format_to(std::back_inserter(output), "{}={}",
		               controls[index].qubit.value, controls[index].on ? 1 : 0);
	}
}

void append_scalars(std::string& output, std::span<double const> scalars) {
	for (std::size_t index = 0; index < scalars.size(); ++index) {
		if (index != 0U) {
			output.push_back(',');
		}
		fmt::format_to(std::back_inserter(output), "{:.17g}", scalars[index]);
	}
}

void append_payload_categories(std::string& output,
                               SemanticViewV1 const& view,
                               SemanticCursorV1 cursor,
                               std::size_t count) {
	for (std::size_t index = 0; index < count; ++index) {
		if (index != 0U) {
			output.push_back(',');
		}
		auto payload = value_or_terminate(view.payload(cursor, index));
		output.append(payload_category_name(payload.get()));
	}
}

}  // namespace

void walk_semantic_v1(void const* graph, InspectionCallback callback) {
	if (callback.invoke == nullptr) {
		std::terminate();
	}
	auto const& frozen = graph_from(graph);
	auto const view = SemanticViewV1{frozen};
	auto pending = std::vector<SemanticCursorV1>{};
	pending.push_back(value_or_terminate(view.root()));
	auto node_keys = std::unordered_map<PhysicalNodeIdentity, std::uint64_t,
	                                    PhysicalNodeHash>{};
	auto payload_keys = std::unordered_map<TypedPayloadIdentityV1, std::uint64_t,
	                                       PayloadIdentityHash>{};
	auto callback_payload_keys = std::vector<PayloadKey>{};

	while (!pending.empty()) {
		auto const cursor = pending.back();
		pending.pop_back();
		auto const node = value_or_terminate(view.node(cursor));
		auto const physical =
				PhysicalNodeIdentity{cursor.segment, cursor.node.value};
		auto const [node_key, inserted] =
				node_keys.try_emplace(physical, next_ordinal(node_keys.size()));
		static_cast<void>(inserted);

		callback_payload_keys.clear();
		callback_payload_keys.reserve(node.payload_indices.size());
		for (std::size_t index = 0; index < node.payload_indices.size(); ++index) {
			auto payload = value_or_terminate(view.payload(cursor, index));
			auto const identity = typed_payload_identity(payload.get());
			auto const [payload_key, payload_inserted] =
					payload_keys.try_emplace(identity, next_ordinal(payload_keys.size()));
			static_cast<void>(payload_inserted);
			callback_payload_keys.push_back(PayloadKey{payload_key->second});
		}

		callback.invoke(callback.context,
		                NodeView{
												.id = NodeKey{node_key->second},
												.category = static_cast<NodeCategory>(node.kind),
												.child_count = node.child_count(),
												.gate_name = node.kind == NodeKind::gate
		                                     ? runtime_gate_name(node.gate_ordinal)
		                                     : std::string_view{},
												.targets = node.targets,
												.controls = node.controls,
												.scalars = node.scalars,
												.payload_keys = callback_payload_keys,
												.shift_offset = node.offset,
										});

		for (auto index = node.child_count(); index > 0U; --index) {
			pending.push_back(value_or_terminate(view.child(cursor, index - 1U)));
		}
	}
}

auto required_qubits_semantic_v1(void const* graph) noexcept -> std::uint32_t {
	if (graph == nullptr) {
		std::terminate();
	}
	auto const& frozen = *static_cast<FrozenGraph const*>(graph);
	auto const& used = frozen.summary().used_qubits;
	if (frozen.empty() || used.empty()) {
		return 0U;
	}
	auto const maximum = used.back().value;
	if (maximum == std::numeric_limits<std::uint32_t>::max()) {
		std::terminate();
	}
	return maximum + 1U;
}

auto logical_gate_count_semantic_v1(void const* graph) -> std::size_t {
	return logical_gate_count_checked_v1(graph_from(graph)).value;
}

auto format_semantic_v1(void const* graph) -> std::string {
	auto const& frozen = graph_from(graph);
	auto const view = SemanticViewV1{frozen};
	enum class EventKind : std::uint8_t { enter, close };
	struct Event {
		EventKind kind{};
		SemanticCursorV1 cursor{};
		bool leading_space{};
	};

	auto pending = std::vector<Event>{};
	pending.push_back(Event{.kind = EventKind::enter,
	                        .cursor = value_or_terminate(view.root())});
	auto output = std::string{};
	while (!pending.empty()) {
		auto const event = pending.back();
		pending.pop_back();
		if (event.kind == EventKind::close) {
			output.push_back(')');
			continue;
		}
		if (event.leading_space) {
			output.push_back(' ');
		}
		auto const node = value_or_terminate(view.node(event.cursor));
		switch (node.kind) {
			case NodeKind::empty:
				output.append("(empty)");
				break;
			case NodeKind::gate:
				output.append("(gate ");
				output.append(runtime_gate_name(node.gate_ordinal));
				output.append(" targets=[");
				append_qubits(output, node.targets);
				output.append("] scalars=[");
				append_scalars(output, node.scalars);
				output.append("] payloads=[");
				append_payload_categories(output, view, event.cursor,
				                          node.payload_indices.size());
				output.append("])");
				break;
			case NodeKind::sequence:
				output.append("(sequence");
				pending.push_back(Event{.kind = EventKind::close});
				for (auto index = node.child_count(); index > 0U; --index) {
					pending.push_back(Event{
							.kind = EventKind::enter,
							.cursor =
									value_or_terminate(view.child(event.cursor, index - 1U)),
							.leading_space = true,
					});
				}
				break;
			case NodeKind::adjoint:
				output.append("(adjoint ");
				pending.push_back(Event{.kind = EventKind::close});
				pending.push_back(Event{
						.kind = EventKind::enter,
						.cursor = value_or_terminate(view.child(event.cursor, 0U)),
				});
				break;
			case NodeKind::control:
				output.append("(control controls=[");
				append_controls(output, node.controls);
				output.append("] ");
				pending.push_back(Event{.kind = EventKind::close});
				pending.push_back(Event{
						.kind = EventKind::enter,
						.cursor = value_or_terminate(view.child(event.cursor, 0U)),
				});
				break;
			case NodeKind::shift:
				fmt::format_to(std::back_inserter(output), "(shift offset={} ",
				               node.offset);
				pending.push_back(Event{.kind = EventKind::close});
				pending.push_back(Event{
						.kind = EventKind::enter,
						.cursor = value_or_terminate(view.child(event.cursor, 0U)),
				});
				break;
		}
	}
	return output;
}

}  // namespace qsvt_tools::circuit::detail
