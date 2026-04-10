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
#include <numbers>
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

auto wx_to_reflection_phases(std::vector<double> const& phases, double lambda)
		-> std::vector<double> {
	std::vector<double> shifted = phases;
	if (shifted.empty()) {
		return shifted;
	}

	shifted.front() += lambda - std::numbers::pi / 4.0;
	if (shifted.size() == 1U) {
		shifted.front() += -std::numbers::pi / 4.0;
		return shifted;
	}

	for (std::size_t idx = 1; idx + 1 < shifted.size(); ++idx) {
		shifted[idx] -= std::numbers::pi / 2.0;
	}
	shifted.back() -= std::numbers::pi / 4.0;
	return shifted;
}

auto projector_phase_unitary(Eigen::MatrixXcd const& projector, double phase)
		-> Eigen::MatrixXcd {
	std::complex<double> const plus = std::exp(std::complex<double>{0.0, phase});
	std::complex<double> const minus =
			std::exp(std::complex<double>{0.0, -phase});
	return (minus * Eigen::MatrixXcd::Identity(projector.rows(), projector.cols()) +
	        (plus - minus) * projector)
			.eval();
}

auto gqsvt_control_gates_from_angles(
		std::vector<std::pair<double, double>> const& angles,
		double lambda) -> std::vector<Eigen::Matrix2cd> {
	std::vector<Eigen::Matrix2cd> controls;
	controls.reserve(angles.size());
	for (std::size_t idx = 0; idx < angles.size(); ++idx) {
		double const gate_lambda = (idx == 0U) ? lambda : 0.0;
		controls.push_back(gates::qubit_r_gate_matrix(angles[idx].first,
		                                              angles[idx].second,
		                                              gate_lambda));
	}
	return controls;
}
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

void Circuit::add_state_controlled_reflection(
		std::vector<int> const& control_qubits,
		std::vector<int> const& control_states,
		std::vector<int> const& target_qubits,
		Eigen::MatrixXcd const& isometry) {
	operations_.emplace_back(gates::StateControlledReflectionOp(
			control_qubits, control_states, target_qubits, isometry));
}

void Circuit::add_state_controlled_unitary(
		std::vector<int> const& control_qubits,
		std::vector<int> const& control_states,
		std::vector<int> const& target_qubits,
		Eigen::MatrixXcd const& unitary,
		bool conjugate_transpose) {
	operations_.emplace_back(gates::StateControlledUnitaryOp(
			control_qubits, control_states, target_qubits, unitary,
			conjugate_transpose));
}

void Circuit::add_unitary(std::vector<int> const& target_qubits,
                          Eigen::MatrixXcd const& unitary,
                          bool conjugate_transpose) {
	add_state_controlled_unitary({}, {}, target_qubits, unitary,
	                             conjugate_transpose);
}

std::optional<Circuit> Circuit::build_gqsvt_circuit(
		int gqsp_ancilla,
		int herm_ancilla,
		block_encoding::BlockEncoding<Eigen::MatrixXcd> const& original_encoding,
		std::vector<std::pair<double, double>> const& angles,
		double lambda) {
	if (angles.empty()) {
		spdlog::error("No angles provided for GQSVT circuit");
		return std::nullopt;
	}
	return build_gqsvt_circuit(gqsp_ancilla, herm_ancilla, original_encoding,
	                           gqsvt_control_gates_from_angles(angles, lambda));
}

std::optional<Circuit> Circuit::build_gqsvt_circuit(
		int gqsp_ancilla,
		int herm_ancilla,
		block_encoding::BlockEncoding<Eigen::MatrixXcd> const& original_encoding,
		std::vector<Eigen::Matrix2cd> const& control_gates) {
	if (control_gates.empty()) {
		spdlog::error("No control gates provided for GQSVT circuit");
		return std::nullopt;
	}

	auto hermitianised_opt =
			hermitianise::hermitianise_block_encoding(original_encoding);
	if (!hermitianised_opt) {
		spdlog::error("Failed to hermitianise block encoding.");
		return std::nullopt;
	}
	auto const& hermitianised = *hermitianised_opt;

	int const query_dim = static_cast<int>(hermitianised.Ubar.rows());
	int const num_query_qubits =
			(query_dim == 0) ? 0 : static_cast<int>(std::log2(query_dim));
	if (query_dim == 0 || (1 << num_query_qubits) != query_dim) {
		spdlog::error("Dimension of qubitised operator ({}) is not a power of 2.",
		              query_dim);
		return std::nullopt;
	}

	// Query register is the block-encoding target register plus the
	// hermitianisation ancilla.
	//
	// The generated Ubar/PiBar matrices are built with the hermitianisation qubit
	// as the most-significant tensor factor; QuEST interprets target-qubit lists
	// in little-endian order. Placing herm_ancilla last aligns the matrix basis
	// ordering with QuEST's target ordering.
	std::vector<int> query_qubits(static_cast<std::size_t>(num_query_qubits));
	int first_data_qubit = std::max(gqsp_ancilla, herm_ancilla) + 1;
	for (int i = 0; i + 1 < num_query_qubits; ++i) {
		query_qubits[static_cast<std::size_t>(i)] = first_data_qubit + i;
	}
	query_qubits.back() = herm_ancilla;

	auto reflection =
			gates::reflection_matrix<Eigen::MatrixXcd,
			                         gates::reflection_convention::Negative>(
					hermitianised.PiBar);
	Eigen::MatrixXcd const qubitised_operator =
			(reflection * hermitianised.Ubar).eval();

	Circuit circuit;
	circuit.add_unitary({gqsp_ancilla}, control_gates.front());

	std::vector<int> const gqsp_control = {gqsp_ancilla};
	std::vector<int> const anti_control_state = {0};
	for (std::size_t i = 1; i < control_gates.size(); ++i) {
		circuit.add_state_controlled_unitary(
				gqsp_control, anti_control_state, query_qubits, qubitised_operator);
		circuit.add_unitary({gqsp_ancilla}, control_gates[i]);
	}

	return circuit;
}

std::optional<Circuit> Circuit::build_qsvt_circuit(
		block_encoding::BlockEncoding<Eigen::MatrixXcd> const& original_encoding,
		std::vector<double> const& phases,
		double lambda) {
	if (phases.empty()) {
		spdlog::error("No phases provided for QSVT circuit");
		return std::nullopt;
	}

	int const query_dim = static_cast<int>(original_encoding.U.rows());
	int const num_query_qubits =
			(query_dim == 0) ? 0 : static_cast<int>(std::log2(query_dim));
	if (query_dim == 0 || (1 << num_query_qubits) != query_dim) {
		spdlog::error("Dimension of qubitised operator ({}) is not a power of 2.",
		              query_dim);
		return std::nullopt;
	}

	Eigen::MatrixXcd const left_projector =
			(original_encoding.PiL * original_encoding.PiL.adjoint()).eval();
	Eigen::MatrixXcd const right_projector =
			(original_encoding.PiR * original_encoding.PiR.adjoint()).eval();

	std::vector<int> query_qubits(static_cast<std::size_t>(num_query_qubits));
	for (int i = 0; i < num_query_qubits; ++i) {
		query_qubits[static_cast<std::size_t>(i)] = i;
	}

	auto const reflection_phases = wx_to_reflection_phases(phases, lambda);
	auto const degree = reflection_phases.size() - 1;

	Circuit circuit;
	auto add_left_phase = [&](double phase) {
		circuit.add_unitary(query_qubits,
		                    projector_phase_unitary(left_projector, phase));
	};
	auto add_right_phase = [&](double phase) {
		circuit.add_unitary(query_qubits,
		                    projector_phase_unitary(right_projector, phase));
	};

	add_left_phase(reflection_phases.front());
	if (degree == 0U) {
		return circuit;
	}

	// Definition 7 of arXiv:2302.14324 alternates the left/right projector
	// phases with U/U† on the canonical block encoding. For Hermitian 2x2
	// reductions this collapses to the familiar
	// Z(phi_0) R(x) Z(phi_1) ... R(x) Z(phi_n) sequence.
	if ((degree & 1U) == 1U) {
		circuit.add_unitary(query_qubits, original_encoding.U);
		add_right_phase(reflection_phases[1]);
		for (std::size_t j = 1; j <= (degree - 1U) / 2U; ++j) {
			circuit.add_unitary(query_qubits, original_encoding.U, true);
			add_left_phase(reflection_phases[2U * j]);
			circuit.add_unitary(query_qubits, original_encoding.U);
			add_right_phase(reflection_phases[2U * j + 1U]);
		}
	} else {
		for (std::size_t j = 1; j <= degree / 2U; ++j) {
			circuit.add_unitary(query_qubits, original_encoding.U, true);
			add_left_phase(reflection_phases[2U * j - 1U]);
			circuit.add_unitary(query_qubits, original_encoding.U);
			add_right_phase(reflection_phases[2U * j]);
		}
	}

	return circuit;
}

std::optional<Circuit> Circuit::build_qubitized_qsp_circuit(
		int qsp_ancilla,
		block_encoding::BlockEncoding<Eigen::MatrixXcd> const& original_encoding,
		std::vector<std::pair<double, double>> const& angles,
		double lambda) {
	if (angles.empty()) {
		spdlog::error("No angles provided for qubitized QSP circuit");
		return std::nullopt;
	}

	int const query_dim = static_cast<int>(original_encoding.U.rows());
	int const num_query_qubits =
			(query_dim == 0) ? 0 : static_cast<int>(std::log2(query_dim));
	if (query_dim == 0 || (1 << num_query_qubits) != query_dim) {
		spdlog::error("Dimension of qubitised operator ({}) is not a power of 2.",
		              query_dim);
		return std::nullopt;
	}

	std::vector<int> query_qubits(static_cast<std::size_t>(num_query_qubits));
	for (int i = 0; i < num_query_qubits; ++i) {
		query_qubits[static_cast<std::size_t>(i)] = qsp_ancilla + 1 + i;
	}

	Eigen::MatrixXcd const reflection =
			gates::reflection_matrix<Eigen::MatrixXcd,
			                         gates::reflection_convention::Negative>(
						original_encoding.PiL);
	Eigen::MatrixXcd const qubitised_operator =
			(reflection * original_encoding.U).eval();

	Circuit circuit;
	circuit.add_r_gate(qsp_ancilla, angles[0].first, angles[0].second, lambda);

	std::vector<int> const qsp_control = {qsp_ancilla};
	std::vector<int> const anti_control_state = {0};
	for (std::size_t i = 1; i < angles.size(); ++i) {
		circuit.add_state_controlled_unitary(
				qsp_control, anti_control_state, query_qubits, qubitised_operator);
		circuit.add_r_gate(qsp_ancilla, angles[i].first, angles[i].second);
	}

	return circuit;
}

std::optional<Circuit> Circuit::build_qubitized_qsp_circuit(
		int qsp_ancilla,
		block_encoding::BlockEncoding<Eigen::MatrixXcd> const& original_encoding,
		std::vector<Eigen::Matrix2cd> const& control_gates) {
	if (control_gates.empty()) {
		spdlog::error("No control gates provided for qubitized QSP circuit");
		return std::nullopt;
	}

	int const query_dim = static_cast<int>(original_encoding.U.rows());
	int const num_query_qubits =
			(query_dim == 0) ? 0 : static_cast<int>(std::log2(query_dim));
	if (query_dim == 0 || (1 << num_query_qubits) != query_dim) {
		spdlog::error("Dimension of qubitised operator ({}) is not a power of 2.",
		              query_dim);
		return std::nullopt;
	}

	std::vector<int> query_qubits(static_cast<std::size_t>(num_query_qubits));
	for (int i = 0; i < num_query_qubits; ++i) {
		query_qubits[static_cast<std::size_t>(i)] = qsp_ancilla + 1 + i;
	}

	Eigen::MatrixXcd const reflection =
			gates::reflection_matrix<Eigen::MatrixXcd,
			                         gates::reflection_convention::Negative>(
						original_encoding.PiL);
	Eigen::MatrixXcd const qubitised_operator =
			(reflection * original_encoding.U).eval();

	Circuit circuit;
	circuit.add_unitary({qsp_ancilla}, control_gates.front());

	std::vector<int> const qsp_control = {qsp_ancilla};
	std::vector<int> const anti_control_state = {0};
	for (std::size_t i = 1; i < control_gates.size(); ++i) {
		circuit.add_state_controlled_unitary(
				qsp_control, anti_control_state, query_qubits, qubitised_operator);
		circuit.add_unitary({qsp_ancilla}, control_gates[i]);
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
	     control_index](gates::StateControlledReflectionOp const& op)
					-> gates::QuantumGate {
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
				auto updated_states = op.control_states();
				updated_controls.insert(updated_controls.begin(), control_index);
				updated_states.insert(updated_states.begin(), 1);
				return gates::StateControlledReflectionOp(
						updated_controls, updated_states, updated_targets, op.isometry());
			},
			[index_shift,
	     control_index](gates::StateControlledUnitaryOp const& op)
					-> gates::QuantumGate {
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
				auto updated_states = op.control_states();
				updated_controls.insert(updated_controls.begin(), control_index);
				updated_states.insert(updated_states.begin(), 1);
				return gates::StateControlledUnitaryOp(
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

	(void)hermiticity_tolerance;

	// Define ancilla qubit indices
	int gqsp_ancilla = 0;  // Controls R-gates and the overall sequence
	int herm_ancilla =
			1;  // Controls components within the hermitianised structure

	spdlog::info("Building GQSVT circuit via Hermitianisation");
	return Circuit::build_gqsvt_circuit(gqsp_ancilla, herm_ancilla,
	                                    original_encoding, angles, lambda);
}

std::optional<Circuit> create_gqsvt_circuit(
		Eigen::MatrixXcd const& matrix,
		std::vector<Eigen::Matrix2cd> const& control_gates,
		double hermiticity_tolerance,
		std::function<
				std::optional<block_encoding::BlockEncoding<Eigen::MatrixXcd>>(
						Eigen::MatrixXcd const&)> block_encoding_factory) {
	auto block_encoding_opt = block_encoding_factory
	                              ? block_encoding_factory(matrix)
	                              : block_encoding::create_block_encoding(matrix);
	if (!block_encoding_opt) {
		spdlog::error("Failed to create block encoding of the input matrix");
		return std::nullopt;
	}
	auto const& original_encoding = *block_encoding_opt;

	(void)hermiticity_tolerance;

	int gqsp_ancilla = 0;
	int herm_ancilla = 1;

	spdlog::info("Building GQSVT circuit via Hermitianisation");
	return Circuit::build_gqsvt_circuit(gqsp_ancilla, herm_ancilla,
	                                    original_encoding, control_gates);
}

std::optional<Circuit> create_qsvt_circuit(
		Eigen::MatrixXcd const& matrix,
		std::vector<double> const& phases,
		double lambda,
		std::function<
				std::optional<block_encoding::BlockEncoding<Eigen::MatrixXcd>>(
						Eigen::MatrixXcd const&)> block_encoding_factory) {
	auto block_encoding_opt = block_encoding_factory
	                              ? block_encoding_factory(matrix)
	                              : block_encoding::create_block_encoding(matrix);
	if (!block_encoding_opt) {
		spdlog::error("Failed to create block encoding of the input matrix");
		return std::nullopt;
	}
	auto const& original_encoding = *block_encoding_opt;

	spdlog::info("Building standard QSVT circuit on canonical block encoding");
	return Circuit::build_qsvt_circuit(original_encoding, phases, lambda);
}

std::optional<Circuit> create_qsvt_circuit(
		Eigen::MatrixXcd const& matrix,
		std::vector<std::pair<double, double>> const& angles,
		double lambda,
		std::function<
				std::optional<block_encoding::BlockEncoding<Eigen::MatrixXcd>>(
						Eigen::MatrixXcd const&)> block_encoding_factory) {
	auto block_encoding_opt = block_encoding_factory
	                              ? block_encoding_factory(matrix)
	                              : block_encoding::create_block_encoding(matrix);
	if (!block_encoding_opt) {
		spdlog::error("Failed to create block encoding of the input matrix");
		return std::nullopt;
	}
	auto const& original_encoding = *block_encoding_opt;

	spdlog::info("Building qubitized standard-QSVT circuit on canonical block encoding");
	return Circuit::build_qubitized_qsp_circuit(0, original_encoding, angles, lambda);
}

}  // namespace qsvt_tools::circuit
