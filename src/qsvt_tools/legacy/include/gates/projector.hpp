#pragma once

#include <circuit/ir_family.hpp>

#include "gates/base.hpp"
#include "matrix_payload.hpp"

namespace qsvt_tools::gates {

class BasisProjectorOperation : public GateOperation {
 public:
	BasisProjectorOperation(std::vector<int> target_qubits,
	                        std::vector<int> outcomes)
			: GateOperation{.type_ = GateType::BasisProjector,
	                    .target_qubits_ = std::move(target_qubits)},
				outcomes_(std::move(outcomes)) {}

	void apply_impl(Qureg& qureg) const;
	[[nodiscard]] auto to_string_impl() const -> std::string;

	[[nodiscard]] auto outcomes() const -> std::vector<int> const& {
		return outcomes_;
	}

 private:
	std::vector<int> outcomes_;
};

class LogicalSubspaceProjectorOperation : public GateOperation {
 public:
	LogicalSubspaceProjectorOperation(std::vector<int> ancilla_qubits,
	                                  std::vector<int> ancilla_state,
	                                  std::vector<int> query_qubits,
	                                  Eigen::MatrixXcd isometry)
			: GateOperation{
						.type_ = GateType::LogicalSubspaceProjector,
						.target_qubits_ = combine_targets(ancilla_qubits, query_qubits)},
				ancilla_qubits_(std::move(ancilla_qubits)),
				ancilla_state_(std::move(ancilla_state)),
				query_qubits_(std::move(query_qubits)),
				isometry_(std::move(isometry)) {}

	void apply_impl(Qureg& qureg) const;
	[[nodiscard]] auto to_string_impl() const -> std::string;

	[[nodiscard]] auto ancilla_qubits() const -> std::vector<int> {
		return ancilla_qubits_;
	}
	[[nodiscard]] auto ancilla_state() const -> std::vector<int> {
		return ancilla_state_;
	}
	[[nodiscard]] auto query_qubits() const -> std::vector<int> {
		return query_qubits_;
	}
	[[nodiscard]] auto isometry() const -> Eigen::MatrixXcd { return isometry_; }

 private:
	static auto combine_targets(std::vector<int> const& ancilla_qubits,
	                            std::vector<int> const& query_qubits)
			-> std::vector<int> {
		auto combined = ancilla_qubits;
		combined.insert(combined.end(), query_qubits.begin(), query_qubits.end());
		return combined;
	}

	std::vector<int> ancilla_qubits_;
	std::vector<int> ancilla_state_;
	std::vector<int> query_qubits_;
	Eigen::MatrixXcd isometry_;
};

/** Structural e^{i phi (2P-I)} operation sharing a projector descriptor. */
class ProjectorPhaseOperation : public ControlledGateOperation {
 public:
	ProjectorPhaseOperation(std::vector<int> target_qubits,
	                        circuit::ProjectorDescriptorHandle projector,
	                        double phase)
			: ProjectorPhaseOperation({},
	                              {},
	                              std::move(target_qubits),
	                              std::move(projector),
	                              phase) {}

	ProjectorPhaseOperation(std::vector<int> control_qubits,
	                        std::vector<int> control_states,
	                        std::vector<int> target_qubits,
	                        circuit::ProjectorDescriptorHandle projector,
	                        double phase)
			: ControlledGateOperation{
						GateOperation{.type_ = GateType::ProjectorPhase,
	                        .target_qubits_ = std::move(target_qubits)},
						std::move(control_qubits)},
				control_states_(std::move(control_states)),
				projector_(std::move(projector)),
				phase_(phase) {}

	void apply_impl(Qureg& qureg) const;
	[[nodiscard]] auto to_string_impl() const -> std::string;
	[[nodiscard]] auto control_states() const -> std::vector<int> const& {
		return control_states_;
	}
	[[nodiscard]] auto projector() const
			-> circuit::ProjectorDescriptorHandle const& {
		return projector_;
	}
	[[nodiscard]] auto phase() const -> double { return phase_; }

 private:
	std::vector<int> control_states_;
	circuit::ProjectorDescriptorHandle projector_;
	double phase_ = 0.0;
};

/** Structural 2P-I reflection sharing a projector descriptor. */
class ProjectorReflectionOperation : public ControlledGateOperation {
 public:
	ProjectorReflectionOperation(std::vector<int> target_qubits,
	                             circuit::ProjectorDescriptorHandle projector)
			: ProjectorReflectionOperation({},
	                                   {},
	                                   std::move(target_qubits),
	                                   std::move(projector)) {}

	ProjectorReflectionOperation(std::vector<int> control_qubits,
	                             std::vector<int> control_states,
	                             std::vector<int> target_qubits,
	                             circuit::ProjectorDescriptorHandle projector)
			: ControlledGateOperation{
						GateOperation{.type_ = GateType::ProjectorReflection,
	                        .target_qubits_ = std::move(target_qubits)},
						std::move(control_qubits)},
				control_states_(std::move(control_states)),
				projector_(std::move(projector)) {}

	void apply_impl(Qureg& qureg) const;
	[[nodiscard]] auto to_string_impl() const -> std::string;
	[[nodiscard]] auto control_states() const -> std::vector<int> const& {
		return control_states_;
	}
	[[nodiscard]] auto projector() const
			-> circuit::ProjectorDescriptorHandle const& {
		return projector_;
	}

 private:
	std::vector<int> control_states_;
	circuit::ProjectorDescriptorHandle projector_;
};
}  // namespace qsvt_tools::gates
