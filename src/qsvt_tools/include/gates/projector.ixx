module;
#include <Eigen/Dense>
#include <vector>

export module qsvt.tools.gates:projector;
import :base;
import quest;

export namespace qsvt_tools::gates {

class BasisProjectorOperation : public GateOperation {
 public:
	BasisProjectorOperation(std::vector<int> target_qubits,
	                        std::vector<int> outcomes)
			: GateOperation{.type_ = GateType::BasisProjector,
			                .target_qubits_ = std::move(target_qubits)},
				outcomes_(std::move(outcomes)) {}

	void apply_impl(quest::Qureg& qureg) const;
	[[nodiscard]] auto to_string_impl() const -> std::string;

	[[nodiscard]] auto outcomes() const -> std::vector<int> const& {
		return outcomes_;
	}

 private:
	std::vector<int> outcomes_;
};

class LogicalSubspaceProjectorOp : public GateOperation {
 public:
	LogicalSubspaceProjectorOp(std::vector<int> ancilla_qubits,
	                           std::vector<int> ancilla_state,
	                           std::vector<int> query_qubits,
	                           Eigen::MatrixXcd isometry)
			: GateOperation{.type_ = GateType::LogicalSubspaceProjector,
			                .target_qubits_ =
			                        combine_targets(ancilla_qubits, query_qubits)},
				ancilla_qubits_(std::move(ancilla_qubits)),
				ancilla_state_(std::move(ancilla_state)),
				query_qubits_(std::move(query_qubits)),
				isometry_(std::move(isometry)) {}

	void apply_impl(quest::Qureg& qureg) const;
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
	[[nodiscard]] auto isometry() const -> Eigen::MatrixXcd {
		return isometry_;
	}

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
}  // namespace qsvt_tools::gates
