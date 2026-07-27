#pragma once

#include <circuit/ir_family.hpp>
#include <circuit/backend.hpp>
#include <circuit/circuit.hpp>
#include <circuit/values.hpp>
#include <gates/registry.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace qsvt_tools::circuit {

enum class RecordingErrorCode : std::uint8_t {
	invalid_node_ref,
	invalid_slice,
	invalid_gate_ordinal,
	invalid_payload_index,
	cycle,
	shift_overflow,
	qubit_out_of_range,
	control_conflict,
	control_target_overlap,
	instruction_overflow,
};

struct RecordingError {
	RecordingErrorCode code{};
	std::optional<std::size_t> logical_instruction{};
	std::string_view gate{};
	std::array<std::int64_t, 4> context{};
	std::uint8_t context_size{};
};

struct RecordedInstruction {
	std::string_view gate;
	gates::Orientation orientation;
	std::vector<Qubit> targets;
	std::vector<Control> controls;
	std::vector<double> scalars;
	std::vector<PayloadKey> payload_keys;
};

class RecordingBackend;

class Recording final {
 public:
	[[nodiscard]] auto instructions() const noexcept
			-> std::span<RecordedInstruction const>;
	[[nodiscard]] auto format() const -> std::string;

 private:
	explicit Recording(std::vector<RecordedInstruction> instructions) noexcept
			: instructions_(std::move(instructions)) {}

	std::vector<RecordedInstruction> instructions_;

	friend class RecordingBackend;
};

class RecordingBackend final {
 public:
	using error_type = RecordingError;
	using supported_gates = gates::gate_registry;

	template <gates::UnitaryGate G>
	[[nodiscard]] auto lower(OrientedGateView<G>,
	                         std::span<Qubit const>,
	                         std::span<Control const>)
			-> std::expected<void, RecordingError>;

	[[nodiscard]] auto finish() && -> Recording;

 private:
	std::vector<RecordedInstruction> instructions_;
};

template <gates::UnitaryGate G>
auto RecordingBackend::lower(OrientedGateView<G> gate,
                             std::span<Qubit const> targets,
                             std::span<Control const> controls)
		-> std::expected<void, RecordingError> {
	instructions_.push_back(RecordedInstruction{
			.gate = gates::gate_traits<G>::name,
			.orientation = gate.orientation,
			.targets = {targets.begin(), targets.end()},
			.controls = {controls.begin(), controls.end()},
			.scalars = {gate.scalars.begin(), gate.scalars.end()},
			.payload_keys = {gate.payload_keys.begin(), gate.payload_keys.end()},
	});
	return {};
}

static_assert(backend_covers_registry_v<RecordingBackend>);

namespace detail {

[[nodiscard]] auto record_semantic_v1(void const* graph)
		-> std::expected<Recording, RecordingError>;

}  // namespace detail

template <CircuitCapabilities Caps>
auto record(Circuit<Caps> const& circuit)
		-> std::expected<Recording, RecordingError> {
	auto graph = circuit.graph_;
	return detail::record_semantic_v1(graph.get());
}

}  // namespace qsvt_tools::circuit
