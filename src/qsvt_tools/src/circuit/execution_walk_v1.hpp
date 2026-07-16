#pragma once

#include "semantic_view_v1.hpp"

#include <circuit/values.hpp>
#include <gates/registry.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <limits>
#include <optional>
#include <span>
#include <string_view>
#include <type_traits>
#include <unordered_set>
#include <utility>
#include <vector>

namespace qsvt_tools::circuit::detail {

enum class ExecutionFailureCodeV1 : std::uint8_t {
	semantic,
	cycle,
	shift_overflow,
	qubit_out_of_range,
	control_conflict,
	control_target_overlap,
	instruction_overflow,
};

struct ExecutionFailureV1 {
	ExecutionFailureCodeV1 code{};
	SemanticFailure semantic{};
	std::optional<std::size_t> logical_instruction{};
	std::string_view gate{};
	std::array<std::int64_t, 4> context{};
	std::uint8_t context_size{};
};

struct ExecutionEmissionV1 {
	SemanticViewV1 const* view{};
	SemanticCursorV1 cursor{};
	SemanticNodeV1 node{};
	std::span<Qubit const> targets{};
	std::span<Control const> controls{};
	gates::Orientation orientation{};
	std::size_t instruction{};
};

struct ExecutionWalkOptionsV1 {
	std::size_t instruction_limit{std::numeric_limits<std::size_t>::max()};
};

struct ExecutionNodeIdentityV1 {
	ArenaSegment const* segment{};
	std::uint32_t node{};
	auto operator==(ExecutionNodeIdentityV1 const&) const -> bool = default;
};

struct ExecutionNodeIdentityHashV1 {
	auto operator()(ExecutionNodeIdentityV1 const& identity) const noexcept
			-> std::size_t {
		auto const first = std::hash<ArenaSegment const*>{}(identity.segment);
		auto const second = std::hash<std::uint32_t>{}(identity.node);
		return first ^ (second + 0x9e3779b9U + (first << 6U) + (first >> 2U));
	}
};

[[nodiscard]] inline auto checked_shift_add_v1(std::int64_t accumulated,
                                               std::int64_t local)
		-> std::optional<std::int64_t> {
	if ((local > 0 &&
	     accumulated > std::numeric_limits<std::int64_t>::max() - local) ||
	    (local < 0 &&
	     accumulated < std::numeric_limits<std::int64_t>::min() - local)) {
		return std::nullopt;
	}
	return accumulated + local;
}

[[nodiscard]] inline auto resolve_qubit_v1(Qubit original,
                                           std::int64_t shift,
                                           RegisterShape shape)
		-> std::optional<Qubit> {
	auto resolved = std::uint64_t{};
	if (shift < 0) {
		auto const magnitude =
				static_cast<std::uint64_t>(-(shift + 1)) + std::uint64_t{1};
		if (magnitude > original.value) {
			return std::nullopt;
		}
		resolved = static_cast<std::uint64_t>(original.value) - magnitude;
	} else {
		auto const magnitude = static_cast<std::uint64_t>(shift);
		if (magnitude >
		    std::numeric_limits<std::uint32_t>::max() - original.value) {
			return std::nullopt;
		}
		resolved = static_cast<std::uint64_t>(original.value) + magnitude;
	}
	if (resolved >= shape.qubits) {
		return std::nullopt;
	}
	return Qubit{static_cast<std::uint32_t>(resolved)};
}

template <class Policy, gates::UnitaryGate G>
auto dispatch_gate_v1(Policy& policy,
                      ExecutionEmissionV1 emission,
                      bool adjointed)
		-> std::expected<void, typename Policy::error_type> {
	emission.orientation = adjointed ? gates::gate_traits<G>::adjoint_orientation(
																				 gates::Orientation::forward)
	                                 : gates::Orientation::forward;
	return policy.template lower<G>(emission);
}

template <class Policy, class... G>
consteval auto make_execution_dispatch_table_v1(boost::mp11::mp_list<G...>) {
	using Function = auto (*)(Policy&, ExecutionEmissionV1, bool)
	                     ->std::expected<void, typename Policy::error_type>;
	return std::array<Function, sizeof...(G)>{&dispatch_gate_v1<Policy, G>...};
}

template <class Policy>
inline constexpr auto execution_dispatch_table_v1 =
		make_execution_dispatch_table_v1<Policy>(gates::gate_registry{});

template <class Policy>
auto execution_walk_v1(FrozenGraph const& graph,
                       Policy& policy,
                       ExecutionWalkOptionsV1 options = {})
		-> std::expected<void, typename Policy::error_type> {
	auto const view = SemanticViewV1{graph};
	auto root = view.root();
	if (!root) {
		return std::unexpected(policy.map_failure(ExecutionFailureV1{
				.code = ExecutionFailureCodeV1::semantic,
				.semantic = root.error(),
		}));
	}

	enum class FrameKind : std::uint8_t { enter, leave };
	struct Frame {
		SemanticCursorV1 cursor{};
		FrameKind kind{FrameKind::enter};
		std::int64_t shift{};
		bool adjointed{};
		std::size_t restore_controls{};
	};

	auto active = std::unordered_set<ExecutionNodeIdentityV1,
	                                 ExecutionNodeIdentityHashV1>{};
	auto active_controls = std::vector<Control>{};
	auto pending = std::vector<Frame>{Frame{.cursor = *root}};
	auto resolved_targets = std::vector<Qubit>{};
	auto normalized_controls = std::vector<Control>{};
	auto instruction = std::size_t{};
	while (!pending.empty()) {
		auto const frame = pending.back();
		pending.pop_back();
		auto const identity = ExecutionNodeIdentityV1{
				.segment = frame.cursor.segment,
				.node = frame.cursor.node.value,
		};
		if (frame.kind == FrameKind::leave) {
			active_controls.resize(frame.restore_controls);
			active.erase(identity);
			continue;
		}

		if (!active.insert(identity).second) {
			return std::unexpected(policy.map_failure(ExecutionFailureV1{
					.code = ExecutionFailureCodeV1::cycle,
			}));
		}
		auto node = view.node(frame.cursor);
		if (!node) {
			return std::unexpected(policy.map_failure(ExecutionFailureV1{
					.code = ExecutionFailureCodeV1::semantic,
					.semantic = node.error(),
			}));
		}
		pending.push_back(Frame{
				.cursor = frame.cursor,
				.kind = FrameKind::leave,
				.restore_controls = active_controls.size(),
		});

		auto push_child =
				[&](std::size_t index, std::int64_t shift,
		        bool adjointed) -> std::optional<typename Policy::error_type> {
			auto child = view.child(frame.cursor, index);
			if (!child) {
				return policy.map_failure(ExecutionFailureV1{
						.code = ExecutionFailureCodeV1::semantic,
						.semantic = child.error(),
				});
			}
			pending.push_back(Frame{
					.cursor = *child,
					.shift = shift,
					.adjointed = adjointed,
			});
			return std::nullopt;
		};

		switch (node->kind) {
			case NodeKind::empty:
				break;
			case NodeKind::sequence:
				if (frame.adjointed) {
					for (std::size_t index = 0; index < node->child_count(); ++index) {
						if (auto error = push_child(index, frame.shift, true)) {
							return std::unexpected(*error);
						}
					}
				} else {
					for (auto index = node->child_count(); index > 0U; --index) {
						if (auto error = push_child(index - 1U, frame.shift, false)) {
							return std::unexpected(*error);
						}
					}
				}
				break;
			case NodeKind::adjoint:
				if (auto error = push_child(0U, frame.shift, !frame.adjointed)) {
					return std::unexpected(*error);
				}
				break;
			case NodeKind::shift: {
				auto shifted = checked_shift_add_v1(frame.shift, node->offset);
				if (!shifted) {
					return std::unexpected(policy.map_failure(ExecutionFailureV1{
							.code = ExecutionFailureCodeV1::shift_overflow,
							.context = {frame.shift, node->offset},
							.context_size = 2U,
					}));
				}
				if (auto error = push_child(0U, *shifted, frame.adjointed)) {
					return std::unexpected(*error);
				}
				break;
			}
			case NodeKind::control:
				for (auto const local : node->controls) {
					auto resolved =
							resolve_qubit_v1(local.qubit, frame.shift, graph.shape());
					if (!resolved) {
						return std::unexpected(policy.map_failure(ExecutionFailureV1{
								.code = ExecutionFailureCodeV1::qubit_out_of_range,
								.context = {local.qubit.value, frame.shift,
						                graph.shape().qubits},
								.context_size = 3U,
						}));
					}
					for (auto const earlier : active_controls) {
						if (earlier.qubit != *resolved) {
							continue;
						}
						if (earlier.on != local.on) {
							return std::unexpected(policy.map_failure(ExecutionFailureV1{
									.code = ExecutionFailureCodeV1::control_conflict,
									.context = {resolved->value, earlier.on, local.on},
									.context_size = 3U,
							}));
						}
						break;
					}
					active_controls.push_back(Control{*resolved, local.on});
				}
				if (auto error = push_child(0U, frame.shift, frame.adjointed)) {
					return std::unexpected(*error);
				}
				break;
			case NodeKind::gate: {
				auto const gate_name = runtime_gate_name(node->gate_ordinal);
				resolved_targets.clear();
				resolved_targets.reserve(node->targets.size());
				for (auto const local : node->targets) {
					auto resolved = resolve_qubit_v1(local, frame.shift, graph.shape());
					if (!resolved) {
						return std::unexpected(policy.map_failure(ExecutionFailureV1{
								.code = ExecutionFailureCodeV1::qubit_out_of_range,
								.logical_instruction = instruction,
								.gate = gate_name,
								.context = {local.value, frame.shift, graph.shape().qubits},
								.context_size = 3U,
						}));
					}
					resolved_targets.push_back(*resolved);
				}

				normalized_controls.clear();
				normalized_controls.insert(normalized_controls.end(),
				                           active_controls.begin(),
				                           active_controls.end());
				std::sort(normalized_controls.begin(), normalized_controls.end(),
				          [](Control first, Control second) {
										return first.qubit < second.qubit;
									});
				normalized_controls.erase(
						std::unique(normalized_controls.begin(), normalized_controls.end(),
				                [](Control first, Control second) {
													return first.qubit == second.qubit;
												}),
						normalized_controls.end());
				for (auto const control : normalized_controls) {
					if (std::find(resolved_targets.begin(), resolved_targets.end(),
					              control.qubit) != resolved_targets.end()) {
						return std::unexpected(policy.map_failure(ExecutionFailureV1{
								.code = ExecutionFailureCodeV1::control_target_overlap,
								.logical_instruction = instruction,
								.gate = gate_name,
								.context = {control.qubit.value},
								.context_size = 1U,
						}));
					}
				}
				if (instruction >= options.instruction_limit) {
					return std::unexpected(policy.map_failure(ExecutionFailureV1{
							.code = ExecutionFailureCodeV1::instruction_overflow,
							.logical_instruction = instruction,
							.gate = gate_name,
					}));
				}
				auto emission = ExecutionEmissionV1{
						.view = &view,
						.cursor = frame.cursor,
						.node = *node,
						.targets = resolved_targets,
						.controls = normalized_controls,
						.orientation = gates::Orientation::forward,
						.instruction = instruction,
				};
				auto lowered = execution_dispatch_table_v1<Policy>[node->gate_ordinal](
						policy, emission, frame.adjointed);
				if (!lowered) {
					return std::unexpected(lowered.error());
				}
				++instruction;
				break;
			}
		}
	}
	return {};
}

}  // namespace qsvt_tools::circuit::detail
