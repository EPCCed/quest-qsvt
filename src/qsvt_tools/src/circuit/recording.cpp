#include "execution_walk_v1.hpp"
#include "stats_test_fixture.hpp"

#include <circuit/recording.hpp>

#include <fmt/format.h>
#include <boost/mp11/algorithm.hpp>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <iterator>
#include <limits>
#include <memory>
#include <span>
#include <unordered_map>
#include <utility>
#include <vector>

namespace qsvt_tools::circuit {

auto Recording::instructions() const noexcept
		-> std::span<RecordedInstruction const> {
	return instructions_;
}

auto Recording::format() const -> std::string {
	auto output = std::string{"(recording"};
	for (std::size_t index = 0; index < instructions_.size(); ++index) {
		auto const& instruction = instructions_[index];
		fmt::format_to(std::back_inserter(output),
		               " (instruction index={} gate={} orientation={} targets=[",
		               index, instruction.gate,
		               instruction.orientation == gates::Orientation::forward
		                   ? "forward"
		                   : "adjoint");
		for (std::size_t operand = 0; operand < instruction.targets.size();
		     ++operand) {
			if (operand != 0U) {
				output.push_back(',');
			}
			fmt::format_to(std::back_inserter(output), "{}",
			               instruction.targets[operand].value);
		}
		output.append("] controls=[");
		for (std::size_t operand = 0; operand < instruction.controls.size();
		     ++operand) {
			if (operand != 0U) {
				output.push_back(',');
			}
			fmt::format_to(std::back_inserter(output), "{}={}",
			               instruction.controls[operand].qubit.value,
			               instruction.controls[operand].on ? 1 : 0);
		}
		output.append("] scalars=[");
		for (std::size_t operand = 0; operand < instruction.scalars.size();
		     ++operand) {
			if (operand != 0U) {
				output.push_back(',');
			}
			fmt::format_to(std::back_inserter(output), "{:.17g}",
			               instruction.scalars[operand]);
		}
		output.append("] payloads=[");
		for (std::size_t operand = 0; operand < instruction.payload_keys.size();
		     ++operand) {
			if (operand != 0U) {
				output.push_back(',');
			}
			fmt::format_to(std::back_inserter(output), "payload#{}",
			               instruction.payload_keys[operand].value);
		}
		output.append("])");
	}
	output.push_back(')');
	return output;
}

auto RecordingBackend::finish() && -> Recording {
	return Recording{std::move(instructions_)};
}

namespace detail {
namespace testing {
namespace {

thread_local auto active_recording_limits = RecordingCheckedLimits{};

constexpr auto pauli_x_ordinal = static_cast<std::uint16_t>(
		boost::mp11::mp_find<gates::gate_registry, gates::PauliX>::value);

auto make_fixture_circuit(RegisterShape shape,
                          SegmentHandle segment,
                          NodeId root) -> UnitaryCircuit {
	auto graph = std::make_shared<FrozenGraph const>(
			shape, std::move(segment), root, SemanticSummary{}, false);
	return CircuitAccess::make<unitary_capabilities>(std::move(graph));
}

auto gate_record() -> NodeRecord {
	return NodeRecord{
			.kind = NodeKind::gate,
			.gate_ordinal = pauli_x_ordinal,
	};
}

}  // namespace

void set_recording_checked_limits(RecordingCheckedLimits limits) noexcept {
	active_recording_limits = std::move(limits);
}

void reset_recording_checked_limits() noexcept {
	active_recording_limits = RecordingCheckedLimits{};
}

auto recording_checked_limits() noexcept -> RecordingCheckedLimits const& {
	return active_recording_limits;
}

auto make_recording_malformed_circuit(RecordingMalformedGraph malformed)
		-> UnitaryCircuit {
	auto shape = RegisterShape{4U};
	auto segment = SegmentHandle{new ArenaSegment{}};
	auto root = NodeId{0U};
	switch (malformed) {
		case RecordingMalformedGraph::null_segment:
			segment = SegmentHandle{};
			break;
		case RecordingMalformedGraph::invalid_root:
			segment->nodes.push_back(NodeRecord{});
			root = NodeId{1U};
			break;
		case RecordingMalformedGraph::invalid_node:
			segment->edges.push_back(NodeRef{SegmentSlot{0U}, NodeId{1U}});
			segment->nodes.push_back(NodeRecord{
					.kind = NodeKind::sequence,
					.edges = Slice32{.offset = 0U, .count = 1U},
			});
			break;
		case RecordingMalformedGraph::invalid_import_slot:
			segment->edges.push_back(NodeRef{SegmentSlot{2U}, NodeId{0U}});
			segment->nodes.push_back(NodeRecord{
					.kind = NodeKind::sequence,
					.edges = Slice32{.offset = 0U, .count = 1U},
			});
			break;
		case RecordingMalformedGraph::null_import:
			segment->imports.emplace_back();
			segment->edges.push_back(NodeRef{SegmentSlot{1U}, NodeId{0U}});
			segment->nodes.push_back(NodeRecord{
					.kind = NodeKind::sequence,
					.edges = Slice32{.offset = 0U, .count = 1U},
			});
			break;
		case RecordingMalformedGraph::invalid_node_kind:
			segment->nodes.push_back(NodeRecord{
					.kind = static_cast<NodeKind>(std::uint8_t{255U}),
			});
			break;
		case RecordingMalformedGraph::invalid_targets_slice: {
			auto record = gate_record();
			record.targets = Slice32{.offset = 1U, .count = 1U};
			segment->nodes.push_back(record);
			break;
		}
		case RecordingMalformedGraph::invalid_scalars_slice: {
			auto record = gate_record();
			record.scalars = Slice32{.offset = 1U, .count = 1U};
			segment->nodes.push_back(record);
			break;
		}
		case RecordingMalformedGraph::invalid_payload_indices_slice: {
			auto record = gate_record();
			record.payload_indices = Slice32{.offset = 1U, .count = 1U};
			segment->nodes.push_back(record);
			break;
		}
		case RecordingMalformedGraph::invalid_edges_slice: {
			auto record = gate_record();
			record.edges = Slice32{.offset = 1U, .count = 1U};
			segment->nodes.push_back(record);
			break;
		}
		case RecordingMalformedGraph::invalid_controls_slice: {
			auto record = gate_record();
			record.controls = Slice32{.offset = 1U, .count = 1U};
			segment->nodes.push_back(record);
			break;
		}
		case RecordingMalformedGraph::invalid_gate_ordinal: {
			auto record = gate_record();
			record.gate_ordinal =
					static_cast<std::uint16_t>(runtime_gate_names.size());
			segment->nodes.push_back(record);
			break;
		}
		case RecordingMalformedGraph::invalid_payload_index: {
			shape = RegisterShape{2U};
			segment->qubits.push_back(Qubit{3U});
			segment->payload_indices.push_back(7U);
			auto record = gate_record();
			record.targets = Slice32{.offset = 0U, .count = 1U};
			record.payload_indices = Slice32{.offset = 0U, .count = 1U};
			segment->nodes.push_back(record);
			break;
		}
		case RecordingMalformedGraph::local_cycle:
			segment->edges.push_back(NodeRef{SegmentSlot{0U}, NodeId{0U}});
			segment->nodes.push_back(NodeRecord{
					.kind = NodeKind::sequence,
					.edges = Slice32{.offset = 0U, .count = 1U},
			});
			break;
		case RecordingMalformedGraph::shift_overflow:
			shape = RegisterShape{1U};
			segment->nodes.push_back(gate_record());
			segment->nodes.push_back(NodeRecord{
					.kind = NodeKind::shift,
					.child = NodeRef{SegmentSlot{0U}, NodeId{0U}},
					.offset = 1,
			});
			segment->nodes.push_back(NodeRecord{
					.kind = NodeKind::shift,
					.child = NodeRef{SegmentSlot{0U}, NodeId{1U}},
					.offset = std::numeric_limits<std::int64_t>::max(),
			});
			root = NodeId{2U};
			break;
		case RecordingMalformedGraph::target_out_of_range: {
			shape = RegisterShape{3U};
			segment->qubits.push_back(Qubit{1U});
			auto record = gate_record();
			record.targets = Slice32{.offset = 0U, .count = 1U};
			segment->nodes.push_back(record);
			segment->nodes.push_back(NodeRecord{
					.kind = NodeKind::shift,
					.child = NodeRef{SegmentSlot{0U}, NodeId{0U}},
					.offset = 2,
			});
			root = NodeId{1U};
			break;
		}
		case RecordingMalformedGraph::control_out_of_range:
			shape = RegisterShape{3U};
			segment->qubits.push_back(Qubit{1U});
			{
				auto record = gate_record();
				record.targets = Slice32{.offset = 0U, .count = 1U};
				segment->nodes.push_back(record);
			}
			segment->controls.push_back(Control{Qubit{1U}, true});
			segment->nodes.push_back(NodeRecord{
					.kind = NodeKind::control,
					.controls = Slice32{.offset = 0U, .count = 1U},
					.child = NodeRef{SegmentSlot{0U}, NodeId{0U}},
			});
			segment->nodes.push_back(NodeRecord{
					.kind = NodeKind::shift,
					.child = NodeRef{SegmentSlot{0U}, NodeId{1U}},
					.offset = 2,
			});
			root = NodeId{2U};
			break;
		case RecordingMalformedGraph::control_conflict:
			shape = RegisterShape{4U};
			segment->nodes.push_back(gate_record());
			segment->controls.push_back(Control{Qubit{1U}, true});
			segment->controls.push_back(Control{Qubit{1U}, false});
			segment->nodes.push_back(NodeRecord{
					.kind = NodeKind::control,
					.controls = Slice32{.offset = 1U, .count = 1U},
					.child = NodeRef{SegmentSlot{0U}, NodeId{0U}},
			});
			segment->nodes.push_back(NodeRecord{
					.kind = NodeKind::control,
					.controls = Slice32{.offset = 0U, .count = 1U},
					.child = NodeRef{SegmentSlot{0U}, NodeId{1U}},
			});
			segment->nodes.push_back(NodeRecord{
					.kind = NodeKind::shift,
					.child = NodeRef{SegmentSlot{0U}, NodeId{2U}},
					.offset = 2,
			});
			root = NodeId{3U};
			break;
		case RecordingMalformedGraph::control_target_overlap: {
			shape = RegisterShape{3U};
			segment->qubits.push_back(Qubit{0U});
			auto record = gate_record();
			record.targets = Slice32{.offset = 0U, .count = 1U};
			segment->nodes.push_back(record);
			segment->controls.push_back(Control{Qubit{0U}, true});
			segment->nodes.push_back(NodeRecord{
					.kind = NodeKind::control,
					.controls = Slice32{.offset = 0U, .count = 1U},
					.child = NodeRef{SegmentSlot{0U}, NodeId{0U}},
			});
			segment->nodes.push_back(NodeRecord{
					.kind = NodeKind::shift,
					.child = NodeRef{SegmentSlot{0U}, NodeId{1U}},
					.offset = 2,
			});
			root = NodeId{2U};
			break;
		}
	}
	return make_fixture_circuit(shape, std::move(segment), root);
}

}  // namespace testing
namespace {

struct PayloadIdentityHash {
	auto operator()(TypedPayloadIdentityV1 identity) const noexcept
			-> std::size_t {
		auto const first = std::hash<std::size_t>{}(identity.category);
		auto const second = std::hash<void const*>{}(identity.address);
		return first ^ (second + 0x9e3779b9U + (first << 6U) + (first >> 2U));
	}
};

class RecordingPolicy final {
 public:
	using error_type = RecordingError;

	explicit RecordingPolicy(RecordingBackend& backend) noexcept
			: backend_(backend) {}

	[[nodiscard]] auto map_failure(ExecutionFailureV1 const& failure) const
			-> RecordingError {
		auto error = RecordingError{
				.logical_instruction = failure.logical_instruction,
				.gate = failure.gate,
				.context = failure.context,
				.context_size = failure.context_size,
		};
		switch (failure.code) {
			case ExecutionFailureCodeV1::semantic:
				switch (failure.semantic.code) {
					case SemanticFailureCode::null_segment:
					case SemanticFailureCode::invalid_root:
					case SemanticFailureCode::invalid_node:
					case SemanticFailureCode::invalid_import_slot:
					case SemanticFailureCode::invalid_child_index:
					case SemanticFailureCode::invalid_node_kind:
						error.code = RecordingErrorCode::invalid_node_ref;
						error.context = {static_cast<std::int64_t>(failure.semantic.value)};
						error.context_size = 1U;
						break;
					case SemanticFailureCode::invalid_slice: {
						auto field = std::int64_t{};
						switch (failure.semantic.field) {
							case SemanticField::none:
								field = 0;
								break;
							case SemanticField::targets:
								field = 0;
								break;
							case SemanticField::scalars:
								field = 1;
								break;
							case SemanticField::payload_indices:
								field = 2;
								break;
							case SemanticField::edges:
								field = 3;
								break;
							case SemanticField::controls:
								field = 4;
								break;
						}
						error.code = RecordingErrorCode::invalid_slice;
						error.context = {field,
						                 static_cast<std::int64_t>(failure.semantic.value)};
						error.context_size = 2U;
						break;
					}
					case SemanticFailureCode::invalid_gate_ordinal:
						error.code = RecordingErrorCode::invalid_gate_ordinal;
						error.context = {static_cast<std::int64_t>(failure.semantic.value)};
						error.context_size = 1U;
						break;
					case SemanticFailureCode::invalid_payload_index:
						error.code = RecordingErrorCode::invalid_payload_index;
						error.context = {static_cast<std::int64_t>(failure.semantic.value)};
						error.context_size = 1U;
						break;
				}
				break;
			case ExecutionFailureCodeV1::cycle:
				error.code = RecordingErrorCode::cycle;
				break;
			case ExecutionFailureCodeV1::shift_overflow:
				error.code = RecordingErrorCode::shift_overflow;
				break;
			case ExecutionFailureCodeV1::qubit_out_of_range:
				error.code = RecordingErrorCode::qubit_out_of_range;
				break;
			case ExecutionFailureCodeV1::control_conflict:
				error.code = RecordingErrorCode::control_conflict;
				break;
			case ExecutionFailureCodeV1::control_target_overlap:
				error.code = RecordingErrorCode::control_target_overlap;
				break;
			case ExecutionFailureCodeV1::instruction_overflow:
				error.code = RecordingErrorCode::instruction_overflow;
				break;
		}
		return error;
	}

	template <gates::UnitaryGate G>
	auto lower(ExecutionEmissionV1 const& emission)
			-> std::expected<void, RecordingError> {
		payload_keys_.clear();
		payload_keys_.reserve(emission.node.payload_indices.size());
		for (std::size_t index = 0; index < emission.node.payload_indices.size();
		     ++index) {
			auto payload = emission.view->payload(emission.cursor, index);
			if (!payload) {
				return std::unexpected(map_failure(ExecutionFailureV1{
						.code = ExecutionFailureCodeV1::semantic,
						.semantic = payload.error(),
						.logical_instruction = emission.instruction,
						.gate = gates::gate_traits<G>::name,
				}));
			}
			auto const identity = typed_payload_identity(payload->get());
			auto const next =
					PayloadKey{static_cast<std::uint64_t>(payloads_.size())};
			auto const [position, inserted] = payloads_.try_emplace(identity, next);
			static_cast<void>(inserted);
			payload_keys_.push_back(position->second);
		}
		return backend_.lower<G>(
				OrientedGateView<G>{
						.orientation = emission.orientation,
						.scalars = emission.node.scalars,
						.payload_keys = payload_keys_,
				},
				emission.targets, emission.controls);
	}

 private:
	RecordingBackend& backend_;
	std::unordered_map<TypedPayloadIdentityV1, PayloadKey, PayloadIdentityHash>
			payloads_;
	std::vector<PayloadKey> payload_keys_;
};

}  // namespace

namespace testing {

auto probe_invalid_child_recording_error() -> RecordingError {
	auto backend = RecordingBackend{};
	auto policy = RecordingPolicy{backend};
	return policy.map_failure(ExecutionFailureV1{
			.code = ExecutionFailureCodeV1::semantic,
			.semantic =
					SemanticFailure{
							.code = SemanticFailureCode::invalid_child_index,
							.value = 1U,
					},
	});
}

}  // namespace testing

auto record_semantic_v1(void const* graph)
		-> std::expected<Recording, RecordingError> {
	if (graph == nullptr) {
		return std::unexpected(RecordingError{
				.code = RecordingErrorCode::invalid_node_ref,
				.context = {0},
				.context_size = 1U,
		});
	}
	auto backend = RecordingBackend{};
	auto policy = RecordingPolicy{backend};
	auto walked = execution_walk_v1(
			*static_cast<FrozenGraph const*>(graph), policy,
			ExecutionWalkOptionsV1{
					.instruction_limit =
							testing::recording_checked_limits().instruction_limit,
			});
	if (!walked) {
		return std::unexpected(walked.error());
	}
	return std::move(backend).finish();
}

}  // namespace detail
}  // namespace qsvt_tools::circuit
