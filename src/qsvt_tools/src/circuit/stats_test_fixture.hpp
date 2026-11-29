#pragma once

// Builders of deliberately malformed graphs, used by the recording tests to
// exercise the defensive checks that well-formed frozen circuits never reach.

#include <circuit/circuit.hpp>

#include <cstdint>

namespace qsvt_tools::circuit {

struct RecordingError;

}  // namespace qsvt_tools::circuit

namespace qsvt_tools::circuit::detail::testing {

enum class RecordingMalformedGraph : std::uint8_t {
	null_segment,
	invalid_root,
	invalid_node,
	invalid_import_slot,
	null_import,
	invalid_node_kind,
	invalid_targets_slice,
	invalid_scalars_slice,
	invalid_payload_indices_slice,
	invalid_edges_slice,
	invalid_controls_slice,
	invalid_gate_ordinal,
	invalid_payload_index,
	local_cycle,
	shift_overflow,
	target_out_of_range,
	control_out_of_range,
	control_conflict,
	control_target_overlap,
};

[[nodiscard]] auto make_recording_malformed_circuit(
		RecordingMalformedGraph malformed) -> UnitaryCircuit;
[[nodiscard]] auto probe_invalid_child_recording_error() -> RecordingError;

}  // namespace qsvt_tools::circuit::detail::testing
