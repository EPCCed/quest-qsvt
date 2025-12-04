#include "circuit.hpp"
#include "conversion.hpp"
#include "encoding/block_encoding.hpp"
#include "encoding/hermitianisation.hpp"
#include "gates.hpp"

#include "config/eigen.hpp"

#include <spdlog/spdlog.h>
#include <cmath>
#include <complex>
#include <Eigen/Eigen>
#include <format>
#include <memory>
#include <range/v3/view/transform.hpp>
#include <sstream>
#include <string>
#include <variant>
#include <vector>

namespace qsvt_tools::circuit {

namespace {
template <typename... Callable>
struct gate_vistor : Callable... {
	using Callable::operator()...;
};
}  // namespace

// Implement Circuit methods
void Circuit::add_r_gate(int qubit, double theta, double phi, double lambda) {
	operations_.emplace_back(gates::RGateOperation(qubit, theta, phi, lambda));
}

void Circuit::add_pauli_x(int qubit) {
	operations_.emplace_back(gates::PauliXOperation(qubit));
}

void Circuit::add_hadamard(int qubit) {
	operations_.emplace_back(gates::HadamardOperation(qubit));
}

void Circuit::add_multi_state_controlled_reflection(
		std::vector<int> const& control_qubits,
		std::vector<int> const& control_states,
		std::vector<int> const& target_qubits,
		Eigen::MatrixXcd const& isometry) {
	operations_.emplace_back(gates::MultiStateControlledReflectionOperation(
			control_qubits, control_states, target_qubits, isometry));
}

void Circuit::add_multi_state_controlled_unitary(
		std::vector<int> const& control_qubits,
		std::vector<int> const& control_states,
		std::vector<int> const& target_qubits,
		Eigen::MatrixXcd const& unitary,
		bool conjugate_transpose) {
	operations_.emplace_back(gates::MultiStateControlledUnitaryOperation(
			control_qubits, control_states, target_qubits, unitary,
			conjugate_transpose));
}

Circuit Circuit::build_gqsvt_circuit(
		int gqsp_ancilla,
		int herm_ancilla,
		block_encoding::BlockEncoding<Eigen::MatrixXcd> const& original_encoding,
		std::vector<std::pair<double, double>> const& angles,
		double lambda) {
	if (angles.empty()) {
		spdlog::error("No angles provided for GQSVT circuit");
		return {};
	}

	Circuit circuit;

	// Extract original components
	auto const& U = original_encoding.U;
	auto const& PiL = original_encoding.PiL;
	auto const& PiR = original_encoding.PiR;

	// Determine target qubits for U/Reflections
	// U has dimension (m+n)x(m+n). PiL/PiR have (m+n) rows.
	// The number of qubits U acts on is log2(m+n).
	// These targets start *after* the two ancillas.
	int const u_dim = static_cast<int>(U.rows());
	int const num_target_qubits =
			(u_dim == 0) ? 0 : static_cast<int>(std::log2(u_dim));
	if (u_dim == 0 || (1 << num_target_qubits) != u_dim) {
		spdlog::error("Dimension of U ({}) is not a power of 2.", u_dim);
		return {};
	}
	std::vector<int> target_qubits(static_cast<std::size_t>(num_target_qubits));
	int first_target_qubit = std::max(gqsp_ancilla, herm_ancilla) + 1;
	for (int i = 0; i < num_target_qubits; ++i) {
		target_qubits[static_cast<std::size_t>(i)] = first_target_qubit + i;
	}

	// Check if we can simplify to GQET for Hermitian matrices
	bool is_hermitian_encoding =
			utils::matrix::is_hermitian(U) && (PiL.rows() == PiR.rows()) &&
			(PiL.cols() == PiR.cols()) && ((PiL - PiR).norm() < 1e-10);

	// For Hermitian matrices, we could directly use a simplified circuit
	// However, for consistency, we'll use the same structure but with simplified
	// controls

	// Apply first R gate (on GQSP ancilla) with lambda parameter
	circuit.add_r_gate(gqsp_ancilla, angles[0].first, angles[0].second, lambda);

	// Prepare control arrays for qubit and state
	std::vector<int> controls = {gqsp_ancilla, herm_ancilla};

	// Apply the rest of the circuit structure based on Eq. C19
	for (size_t i = 1; i < angles.size(); ++i) {
		if (is_hermitian_encoding) {
			// Simplified version for Hermitian matrices (equivalent to GQET)
			// For Hermitian matrices with PiL=PiR, we only need to apply the
			// qubitised operator once, controlled by the GQSP ancilla

			// Control state for gqsp_ancilla=0
			std::vector<int> gqsp_state = {0};

			// Apply controlled reflection (R_Pi)
			circuit.add_multi_state_controlled_reflection({gqsp_ancilla}, gqsp_state,
			                                              target_qubits, PiL);

			// Apply controlled unitary (U)
			circuit.add_multi_state_controlled_unitary({gqsp_ancilla}, gqsp_state,
			                                           target_qubits, U, false);

		} else {
			// Full implementation for non-Hermitian matrices

			// --- Control States ---
			// Control is always on gqsp_ancilla = 0
			// herm_ancilla = 0 for Reflection_L and U_dagger
			// herm_ancilla = 1 for Reflection_R and U

			std::vector<int> state_controls_herm0 = {0, 0};  // gqsp=0, herm=0
			std::vector<int> state_controls_herm1 = {0, 1};  // gqsp=0, herm=1

			// --- Implement Sequence from Eq. C19 ---

			// Apply controlled reflection based on PiL (Control: herm=0)
			circuit.add_multi_state_controlled_reflection(
					controls, state_controls_herm0, target_qubits, PiL);

			// Apply controlled U (Control: herm=1)
			circuit.add_multi_state_controlled_unitary(
					controls, state_controls_herm1, target_qubits, U,
					false);  // Use state_controls_herm1

			// --- Apply X gate on hermitianisation ancilla ---
			circuit.add_pauli_x(herm_ancilla);

			// Apply controlled reflection based on PiR (Control: herm=1)
			// Note: Eq C19 diagram shows control |1> for R_PiR, matching herm=1 state
			circuit.add_multi_state_controlled_reflection(
					controls, state_controls_herm1, target_qubits,
					PiR);  // Use state_controls_herm1

			// Apply controlled U† (Control: herm=0)
			circuit.add_multi_state_controlled_unitary(
					controls, state_controls_herm0, target_qubits, U,
					true);  // Use state_controls_herm0

			// --- Apply X gate on hermitianisation ancilla ---
			circuit.add_pauli_x(herm_ancilla);
		}

		// Apply intermediate R gate (on GQSP ancilla)
		circuit.add_r_gate(gqsp_ancilla, angles[i].first, angles[i].second);
	}

	return circuit;
}

// Helper visitor for applying gate operations
struct ApplyVisitor {
	Qureg& qureg;

	template <typename T>
	void operator()(T const& op) const {
		op.apply(qureg);
	}
};

// Helper visitor for converting gate operations to strings
struct ToStringVisitor {
	template <typename T>
	std::string operator()(T const& op) const {
		return op.to_string();
	}
};

void Circuit::apply(Qureg& qureg) const {
	for (auto const& op : operations_) {
		std::visit(ApplyVisitor{qureg}, op);
	}
}

std::string Circuit::to_string() const {
	std::string result =
			fmt::format("Circuit with {} operations:\n", operations_.size());

	for (size_t i = 0; i < operations_.size(); ++i) {
		result += fmt::format("{}: {}\n", i,
		                      std::visit(ToStringVisitor{}, operations_[i]));
	}

	return result;
}
auto Circuit::make_controlled() const -> Circuit {
	int control_index = 0;
	int index_shift = 1;
	auto make_controlled_vistor = gate_vistor{
			[index_shift,
	     control_index](gates::RGateOperation const& op) -> gates::QuantumGate {
				auto updated_target = op.target_qubits().front() + index_shift;
				return gates::ControlledRGateOperation(
						updated_target, {control_index}, op.theta(), op.phi(), op.lambda());
			},
			[index_shift,
	     control_index](gates::PauliXOperation const& op) -> gates::QuantumGate {
				auto updated_target = op.target_qubits().front() + index_shift;
				return gates::ControlledPauliXOperation(updated_target,
		                                            {control_index});
			},
			[index_shift](gates::HadamardOperation const& op) -> gates::QuantumGate {
			auto updated_target = op.target_qubits().front() + index_shift;
			return gates::HadamardOperation(updated_target);
			},
			[index_shift,
	     control_index](gates::MultiStateControlledReflectionOperation const& op)
					-> gates::QuantumGate {
				auto control_states = op.control_states();
				auto updated_targets = op.target_qubits_ |
		                           ranges::views::transform([index_shift](int i) {
																 return i + index_shift;
															 }) |
		                           ranges::to<std::vector>();
				auto updated_states = control_states |
		                          ranges::views::transform([index_shift](int i) {
																return i + index_shift;
															}) |
		                          ranges::to<std::vector>();
				auto updated_controls = op.control_qubits_ |
		                            ranges::views::transform([index_shift](int i) {
																	return i + index_shift;
																}) |
		                            ranges::to<std::vector>();
				updated_controls.insert(updated_controls.begin(), control_index);
				return gates::MultiStateControlledReflectionOperation(
						updated_controls, updated_states, updated_targets, op.isometry());
			},
			[index_shift,
	     control_index](gates::MultiStateControlledUnitaryOperation const& op)
					-> gates::QuantumGate {
				auto control_states = op.control_states();
				auto updated_targets = op.target_qubits_ |
		                           ranges::views::transform([index_shift](int i) {
																 return i + index_shift;
															 }) |
		                           ranges::to<std::vector>();
				auto updated_states = control_states |
		                          ranges::views::transform([index_shift](int i) {
																return i + index_shift;
															}) |
		                          ranges::to<std::vector>();
				auto updated_controls = op.control_qubits_ |
		                            ranges::views::transform([index_shift](int i) {
																	return i + index_shift;
																}) |
		                            ranges::to<std::vector>();
				updated_controls.insert(updated_controls.begin(), control_index);
				return gates::MultiStateControlledUnitaryOperation(
						updated_controls, updated_states, updated_targets, op.unitary(),
						op.conjugate_transpose());
			},
			[index_shift, control_index](
					gates::ControlledRGateOperation const& op) -> gates::QuantumGate {
				auto updated_targets = op.target_qubits_ |
		                           ranges::views::transform([index_shift](int i) {
																 return i + index_shift;
															 }) |
		                           ranges::to<std::vector>();
				auto updated_controls = op.control_qubits_ |
		                            ranges::views::transform([index_shift](int i) {
																	return i + index_shift;
																}) |
		                            ranges::to<std::vector>();
				updated_controls.insert(updated_controls.begin(), control_index);
				return gates::ControlledRGateOperation(updated_targets.front(),
		                                           updated_controls, op.theta(),
		                                           op.phi(), op.lambda());
			},
			[index_shift, control_index](
					gates::ControlledPauliXOperation const op) -> gates::QuantumGate {
				auto updated_targets = op.target_qubits_ |
		                           ranges::views::transform([index_shift](int i) {
																 return i + index_shift;
															 }) |
		                           ranges::to<std::vector>();
				auto updated_controls = op.control_qubits_ |
		                            ranges::views::transform([index_shift](int i) {
																	return i + index_shift;
																}) |
		                            ranges::to<std::vector>();
				updated_controls.insert(updated_controls.begin(), control_index);
				return gates::ControlledPauliXOperation(updated_targets.front(),
		                                            updated_controls);
			}};

	auto const& ops = operations_;

	auto contolled_ops =
			ops |
			ranges::views::transform(
					[&make_controlled_vistor](gates::QuantumGate const& op) {
						return std::visit(make_controlled_vistor, op);
					}) |
			ranges::to<std::vector>();

	return Circuit{contolled_ops};
}

// Convenience function to handle the full GQSVT pipeline: encode, hermitianize,
// build circuit
std::optional<Circuit> create_gqsvt_circuit(
		Eigen::MatrixXcd const& matrix,
		std::vector<std::pair<double, double>> const& angles,
		double lambda,
		double hermiticity_tolerance,
		std::function<
				std::optional<block_encoding::BlockEncoding<Eigen::MatrixXcd>>(
						Eigen::MatrixXcd const&)> block_encoding_factory) {
	// 1. Create block encoding of the matrix
	auto block_encoding_opt = block_encoding_factory
	                              ? block_encoding_factory(matrix)
	                              : block_encoding::create_block_encoding(matrix);
	if (!block_encoding_opt) {
		spdlog::error("Failed to create block encoding of the input matrix");
		return std::nullopt;
	}
	auto const& original_encoding = *block_encoding_opt;

	// 2. Check if matrix is Hermitian
	bool const is_hermitian =
			utils::matrix::is_hermitian(matrix, hermiticity_tolerance);

	// Define ancilla qubit indices
	int gqsp_ancilla = 0;  // Controls R-gates and the overall sequence
	int herm_ancilla =
			1;  // Controls components within the hermitianised structure

	if (is_hermitian) {
		spdlog::info("Matrix is Hermitian, using simplified circuit structure");
		// Even for Hermitian matrices, we'll use the same builder function
		// which will simplify the circuit internally
		return Circuit::build_gqsvt_circuit(gqsp_ancilla, herm_ancilla,
		                                    original_encoding, angles, lambda);
	} else {
		spdlog::info(
				"Matrix is not Hermitian, using full GQSVT via Hermitianisation");
		// For non-Hermitian matrices, we use the full implementation
		return Circuit::build_gqsvt_circuit(gqsp_ancilla, herm_ancilla,
		                                    original_encoding, angles, lambda);
	}
}

}  // namespace qsvt_tools::circuit
