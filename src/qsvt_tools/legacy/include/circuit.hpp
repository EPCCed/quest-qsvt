//
// Created by Erich Essmann on 06/03/2025.
//
#pragma once

#include <circuit/ir_family.hpp>

#include "config/eigen.hpp"
#include "encoding/block_encoding.hpp"
#include "gates.hpp"
#include "matrix_payload.hpp"
#include "qsp_phase_convention.hpp"

#include <quest.h>
#include <algorithm>
#include <complex>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <Eigen/Eigen>
#include <expected>
#include <functional>
#include <iterator>
#include <memory>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace qsvt_tools {

enum class GQSVTPostselection : std::uint8_t { None, Odd, Even };

enum class GQSVTStrategy : std::uint8_t {
	Auto,
	DirectHermitian,
	Hermitianized,
	/// Applies GQET to A†A. Controls encode the route-specific reduced q.
	Multiplication
};

enum class GQSVTParity : std::uint8_t { None, Odd, Even };
enum class GQSVTControlKind : std::uint8_t { Direct, Reduced };

/** Route-aware generalized control sequence. */
struct GQSVTControls {
	std::vector<Eigen::Matrix2cd> gates{};
	GQSVTControlKind kind = GQSVTControlKind::Direct;
	GQSVTParity parity = GQSVTParity::None;

	[[nodiscard]] static auto direct(std::vector<Eigen::Matrix2cd> gates)
			-> GQSVTControls {
		return {.gates = std::move(gates),
		        .kind = GQSVTControlKind::Direct,
		        .parity = GQSVTParity::None};
	}

	[[nodiscard]] static auto reduced_odd(std::vector<Eigen::Matrix2cd> gates)
			-> GQSVTControls {
		return {.gates = std::move(gates),
		        .kind = GQSVTControlKind::Reduced,
		        .parity = GQSVTParity::Odd};
	}

	[[nodiscard]] static auto reduced_even(std::vector<Eigen::Matrix2cd> gates)
			-> GQSVTControls {
		return {.gates = std::move(gates),
		        .kind = GQSVTControlKind::Reduced,
		        .parity = GQSVTParity::Even};
	}
};

}  // namespace qsvt_tools

namespace qsvt_tools::encoding {
struct ProjectedUnitaryEncodingCircuit;
}

namespace qsvt_tools::circuit {

namespace detail {
struct CircuitBuilderAccess;
}

struct LogicalSubspaceLayout {
	std::vector<int> ancilla_qubits{};
	std::vector<int> ancilla_state{};
	std::vector<int> query_qubits{};
	Eigen::MatrixXcd isometry{};

	[[nodiscard]] auto shifted(int offset) const -> LogicalSubspaceLayout;
};

struct GQSVTLayout {
	qsvt_tools::GQSVTStrategy strategy = GQSVTStrategy::Hermitianized;
	qsvt_tools::GQSVTParity parity = GQSVTParity::None;
	std::vector<int> query_qubits{};
	LogicalSubspaceLayout input{};
	std::optional<LogicalSubspaceLayout> output{};

	[[nodiscard]] auto shifted(int offset) const -> GQSVTLayout;
	[[nodiscard]] auto total_qubits() const -> int;
};

[[nodiscard]] auto embed_logical_state(LogicalSubspaceLayout const& layout,
                                       Eigen::VectorXcd const& logical_state,
                                       int total_qubits)
		-> std::optional<Eigen::VectorXcd>;
[[nodiscard]] auto extract_logical_state(Eigen::VectorXcd const& state,
                                         LogicalSubspaceLayout const& layout)
		-> std::optional<Eigen::VectorXcd>;
[[nodiscard]] auto postselect_logical_subspace(
		Qureg& qureg,
		LogicalSubspaceLayout const& layout,
		bool renormalize = false,
		double probability_tolerance = 1e-15) -> bool;

enum class CircuitBuildError : std::uint8_t {
	EmptyPhaseSequence,
	EmptyControlSequence,
	MismatchedControlState,
	InvalidControlState,
	DuplicateQubit,
	OverlappingControlsAndTargets,
	InvalidMatrix,
	InvalidMatrixDimension,
	NonUnitaryMatrix,
	InvalidIsometry,
	InvalidProjector,
	InvalidEncoding,
	UnsupportedRoute,
	InvalidRouteContract,
};

[[nodiscard]] constexpr auto circuit_build_error_label(CircuitBuildError error)
		-> std::string_view {
	switch (error) {
		case CircuitBuildError::EmptyPhaseSequence:
			return "empty-phase-sequence";
		case CircuitBuildError::EmptyControlSequence:
			return "empty-control-sequence";
		case CircuitBuildError::MismatchedControlState:
			return "mismatched-control-state";
		case CircuitBuildError::InvalidControlState:
			return "invalid-control-state";
		case CircuitBuildError::DuplicateQubit:
			return "duplicate-qubit";
		case CircuitBuildError::OverlappingControlsAndTargets:
			return "overlapping-controls-targets";
		case CircuitBuildError::InvalidMatrix:
			return "invalid-matrix";
		case CircuitBuildError::InvalidMatrixDimension:
			return "invalid-matrix-dimension";
		case CircuitBuildError::NonUnitaryMatrix:
			return "non-unitary-matrix";
		case CircuitBuildError::InvalidIsometry:
			return "invalid-isometry";
		case CircuitBuildError::InvalidProjector:
			return "invalid-projector";
		case CircuitBuildError::InvalidEncoding:
			return "invalid-encoding";
		case CircuitBuildError::UnsupportedRoute:
			return "unsupported-route";
		case CircuitBuildError::InvalidRouteContract:
			return "invalid-route-contract";
	}
	return "unknown-circuit-build-error";
}

/** Identity-aware host storage and logical-operation instrumentation. */
struct CircuitStorageStats {
	std::size_t graph_node_count = 0;
	std::size_t logical_operation_count = 0;
	std::size_t unique_dense_payload_count = 0;
	std::size_t unique_dense_payload_bytes = 0;
	std::size_t graph_metadata_bytes = 0;
};

/** Per-application native-resource instrumentation. */
struct CircuitExecutionStats {
	std::size_t native_matrix_compilations = 0;
	std::size_t native_matrix_cache_hits = 0;
	std::size_t scratch_allocations = 0;
	std::size_t peak_scratch_bytes = 0;
};

struct CircuitNode;
using CircuitNodeHandle = std::shared_ptr<CircuitNode const>;

/** Empty immutable circuit node. */
struct EmptyNode {};
/** Immutable leaf containing one validated logical gate. */
struct GateNode {
	gates::QuantumGate gate;
};
/** Ordered immutable child sequence. */
struct SequenceNode {
	std::vector<CircuitNodeHandle> children;
};
/** Lazy adjoint wrapper. */
struct AdjointNode {
	CircuitNodeHandle child;
};
/** Lazy control wrapper. */
struct ControlledNode {
	CircuitNodeHandle child;
	std::vector<int> control_qubits;
	std::vector<int> control_states;
};
/** Lazy qubit-index shift wrapper. */
struct ShiftedNode {
	CircuitNodeHandle child;
	int offset = 0;
};

using CircuitNodeValue = std::variant<EmptyNode,
                                      GateNode,
                                      SequenceNode,
                                      AdjointNode,
                                      ControlledNode,
                                      ShiftedNode>;

struct CircuitNode {
	CircuitNodeValue value;
};

[[nodiscard]] auto make_matrix_payload(Eigen::MatrixXcd matrix)
		-> std::expected<MatrixPayloadHandle, CircuitBuildError>;

/** Public immutable circuit DAG handle. */
class Circuit {
 public:
	Circuit();

	[[nodiscard]] static auto from_gate(gates::QuantumGate gate)
			-> std::expected<Circuit, CircuitBuildError>;

	template <std::ranges::input_range Range>
		requires std::
				same_as<std::remove_cvref_t<std::ranges::range_value_t<Range>>, Circuit>
			[[nodiscard]] static auto from_sequence(Range&& circuits)
					-> std::expected<Circuit, CircuitBuildError> {
		std::vector<CircuitNodeHandle> children;
		if constexpr (std::ranges::sized_range<Range>) {
			children.reserve(static_cast<std::size_t>(std::ranges::size(circuits)));
		}
		std::ranges::transform(
				circuits, std::back_inserter(children),
				[](Circuit const& circuit) { return circuit.root_; });
		return from_children(std::move(children));
	}

	[[nodiscard]] auto node() const -> CircuitNode const& { return *root_; }
	[[nodiscard]] auto root_handle() const -> CircuitNodeHandle const& {
		return root_;
	}

	template <typename Visitor>
	decltype(auto) visit(Visitor&& visitor) const {
		return std::visit(std::forward<Visitor>(visitor), root_->value);
	}

	[[nodiscard]] auto adjoint() const -> Circuit;
	[[nodiscard]] auto shifted(int offset) const -> Circuit;
	[[nodiscard]] auto controlled(std::vector<int> control_qubits,
	                              std::vector<int> control_states) const
			-> std::expected<Circuit, CircuitBuildError>;

	void apply(Qureg& qureg) const;
	[[nodiscard]] auto apply_with_stats(Qureg& qureg) const
			-> CircuitExecutionStats;
	[[nodiscard]] auto size() const -> std::size_t;
	[[nodiscard]] auto storage_stats() const -> CircuitStorageStats;
	[[nodiscard]] auto to_string() const -> std::string;

	[[nodiscard]] auto with_gqsvt_layout(GQSVTLayout layout) const -> Circuit;
	[[nodiscard]] auto gqsvt_layout() const -> std::optional<GQSVTLayout> const& {
		return gqsvt_layout_;
	}

 private:
	friend struct detail::CircuitBuilderAccess;
	static auto build_gqsvt_circuit(
			int gqsp_ancilla,
			int herm_ancilla,
			encoding::ProjectedUnitaryEncodingCircuit const& encoding,
			std::vector<Eigen::Matrix2cd> const& control_gates)
			-> std::expected<Circuit, CircuitBuildError>;
	static auto build_qubitized_qsp_circuit(
			int qsp_ancilla,
			encoding::ProjectedUnitaryEncodingCircuit const& encoding,
			std::vector<Eigen::Matrix2cd> const& control_gates)
			-> std::expected<Circuit, CircuitBuildError>;
	static auto build_qsvt_circuit(
			encoding::ProjectedUnitaryEncodingCircuit const& encoding,
			qsp_tools::solvers::CanonicalWxImagU00Phases<double> const& phases)
			-> std::expected<Circuit, CircuitBuildError>;

	Circuit(CircuitNodeHandle root,
	        std::optional<GQSVTLayout> layout = std::nullopt)
			: root_(std::move(root)), gqsvt_layout_(std::move(layout)) {}
	[[nodiscard]] static auto from_children(
			std::vector<CircuitNodeHandle> children)
			-> std::expected<Circuit, CircuitBuildError>;

	CircuitNodeHandle root_;
	std::optional<GQSVTLayout> gqsvt_layout_{};
};

using CircuitBuildResult = std::expected<Circuit, CircuitBuildError>;

CircuitBuildResult create_gqsvt_circuit(
		Eigen::MatrixXcd const& matrix,
		GQSVTControls const& controls,
		GQSVTPostselection requested_postselection = GQSVTPostselection::None,
		GQSVTStrategy strategy = GQSVTStrategy::Auto,
		double hermiticity_tolerance = 1e-12,
		std::function<
				std::optional<block_encoding::BlockEncoding<Eigen::MatrixXcd>>(
						Eigen::MatrixXcd const&)> block_encoding_factory = {});
CircuitBuildResult create_gqsvt_circuit(
		encoding::ProjectedUnitaryEncodingCircuit const& encoding,
		GQSVTControls const& controls,
		GQSVTPostselection requested_postselection = GQSVTPostselection::None,
		GQSVTStrategy strategy = GQSVTStrategy::Auto);
CircuitBuildResult create_qsvt_circuit(
		Eigen::MatrixXcd const& matrix,
		qsp_tools::solvers::CanonicalWxImagU00Phases<double> const& phases,
		std::function<
				std::optional<block_encoding::BlockEncoding<Eigen::MatrixXcd>>(
						Eigen::MatrixXcd const&)> block_encoding_factory = {});
CircuitBuildResult create_qsvt_circuit(
		encoding::ProjectedUnitaryEncodingCircuit const& encoding,
		qsp_tools::solvers::CanonicalWxImagU00Phases<double> const& phases);
}  // namespace qsvt_tools::circuit
