//
// Created by Erich Essmann on 06/03/2025.
//
module;
#include "config/eigen.hpp"

#include <spdlog/spdlog.h>
#include <cmath>
#include <complex>
#include <Eigen/Eigen>
#include <format>
#include <functional>
#include <memory>
#include <sstream>
#include <string>
#include <variant>
#include <vector>

export module qsvt_tools:circuit;
import :base;
import :gates;
import quest;
import utils;
import conversion;

export namespace qsvt_tools::circuit {

// Forward declarations
template <typename Derived>
class GateOperation;

/**
 * @brief Base class for gate operations using CRTP
 */
template <typename Derived>
class GateOperation {
 public:
  /**
   * @brief Apply this gate operation to the given quantum register
   */
  void apply(quest::Qureg& qureg) const {
	// Static dispatch to the derived class's apply_impl
	static_cast<Derived const*>(this)->apply_impl(qureg);
  }

  /**
   * @brief Create a textual description of this gate operation
   */
  std::string to_string() const {
	// Static dispatch to the derived class's to_string_impl
	return static_cast<Derived const*>(this)->to_string_impl();
  }
};

/**
 * @brief R-gate operation on a single qubit
 */
class RGateOperation : public GateOperation<RGateOperation> {
 public:
  RGateOperation(int qubit, double theta, double phi)
	  : qubit_(qubit), theta_(theta), phi_(phi) {}

  void apply_impl(quest::Qureg& qureg) const;
  std::string to_string_impl() const;

 private:
  int qubit_;
  double theta_;
  double phi_;
};

/**
 * @brief Reflection gate operation
 */
class ReflectionGateOperation : public GateOperation<ReflectionGateOperation> {
 public:
  ReflectionGateOperation(int ancilla_qubit,
						  Eigen::MatrixXcd isometry,
						  bool control_on_zero = true)
	  : ancilla_qubit_(ancilla_qubit),
		isometry_(std::move(isometry)),
		control_on_zero_(control_on_zero) {}

  void apply_impl(quest::Qureg& qureg) const;
  std::string to_string_impl() const;

 private:
  int ancilla_qubit_;
  Eigen::MatrixXcd isometry_;
  bool control_on_zero_;
};

/**
 * @brief Controlled unitary operation
 */
class ControlledUnitaryOperation
	: public GateOperation<ControlledUnitaryOperation> {
 public:
  ControlledUnitaryOperation(int ancilla_qubit,
							 Eigen::MatrixXcd unitary,
							 bool control_on_zero = true)
	  : ancilla_qubit_(ancilla_qubit),
		unitary_(std::move(unitary)),
		control_on_zero_(control_on_zero) {}

  void apply_impl(quest::Qureg& qureg) const;
  std::string to_string_impl() const;

 private:
  int ancilla_qubit_;
  Eigen::MatrixXcd unitary_;
  bool control_on_zero_;
};

// Type-erased container for gate operations
using GateOperationVariant = std::variant<RGateOperation,
										  ReflectionGateOperation,
										  ControlledUnitaryOperation>;

/**
 * @brief A quantum circuit represented as a sequence of gate operations
 */
class Circuit {
 public:
  Circuit() = default;

  /**
   * @brief Add an R-gate operation to the circuit
   */
  void add_r_gate(int qubit, double theta, double phi);

  /**
   * @brief Add a reflection gate operation to the circuit
   */
  void add_reflection_gate(int ancilla_qubit,
						   Eigen::MatrixXcd const& isometry,
						   bool control_on_zero = true);

  /**
   * @brief Add a controlled unitary operation to the circuit
   */
  void add_controlled_unitary(int ancilla_qubit,
							  Eigen::MatrixXcd const& unitary,
							  bool control_on_zero = true);

  /**
   * @brief Build a GQSVT circuit
   *
   * @param ancilla_qubit The ancilla qubit
   * @param hermitian_unitary The Hermitianised unitary matrix
   * @param hermitian_isometry The Hermitianised isometry
   * @param angles Vector of {theta, phi} angle pairs
   * @param lambda Optional lambda shift for the first angle (default 0)
   * @return A circuit representing the GQSVT sequence
   */
  static Circuit build_gqsvt_circuit(
	  int ancilla_qubit,
	  Eigen::MatrixXcd const& hermitian_unitary,
	  Eigen::MatrixXcd const& hermitian_isometry,
	  std::vector<std::pair<double, double>> const& angles,
	  double lambda = 0.0);

  /**
   * @brief Apply the circuit to a quantum register
   */
  void apply(quest::Qureg& qureg) const;

  /**
   * @brief Get the number of operations in this circuit
   */
  size_t size() const { return operations_.size(); }

  /**
   * @brief Generate a textual representation of the circuit
   */
  std::string to_string() const;

 private:
  std::vector<GateOperationVariant> operations_;
};

}  // namespace qsvt_tools::circuit

// Implementation of exported classes and functions
namespace qsvt_tools::circuit {

// Implement RGateOperation
void RGateOperation::apply_impl(quest::Qureg& qureg) const {
  auto r_matrix = gates::qubit_r_gate_matrix(theta_, phi_);
  auto quest_matrix = conversion::eigen_to_compmatr1(r_matrix);
  quest::applyCompMatr1(qureg, qubit_, quest_matrix);
}

std::string RGateOperation::to_string_impl() const {
  return std::format("R(θ={:.4f}, φ={:.4f}) @ q{}", theta_, phi_, qubit_);
}

// Implement ReflectionGateOperation
void ReflectionGateOperation::apply_impl(quest::Qureg& qureg) const {
  // Compute the reflection matrix
  auto reflection = gates::reflection_matrix<
	  Eigen::MatrixXcd, gates::reflection_convention::Negative>(isometry_);

  int const dim = static_cast<int>(reflection.rows());
  int const num_target_qubits = static_cast<int>(std::log2(dim));
  int const first_target = ancilla_qubit_ + 1;

  // Create an array of target qubits
  std::vector<int> targets(static_cast<size_t>(num_target_qubits));
  for (int i = 0; i < num_target_qubits; ++i) {
	targets[static_cast<size_t>(i)] = first_target + i;
  }

  // Convert Eigen matrix to QuEST matrix
  auto quest_matrix = conversion::eigen_to_compmatr(reflection);

  // Apply the matrix with control
  if (control_on_zero_) {
	// Create mutable copies for control and state
	int control = ancilla_qubit_;
	int state = 0;
	quest::applyMultiStateControlledCompMatr(qureg, &control, &state, 1,
											 targets.data(), num_target_qubits,
											 quest_matrix);
  } else {
	// Create a mutable copy for control
	int control = ancilla_qubit_;
	quest::applyMultiControlledCompMatr(qureg, &control, 1, targets.data(),
										num_target_qubits, quest_matrix);
  }

  // Clean up
  quest::destroyCompMatr(quest_matrix);
}

std::string ReflectionGateOperation::to_string_impl() const {
  return std::format("Reflection({} x {}) {} @ q{}", isometry_.rows(),
					 isometry_.cols(), control_on_zero_ ? "if q=0" : "if q=1",
					 ancilla_qubit_);
}

// Implement ControlledUnitaryOperation
void ControlledUnitaryOperation::apply_impl(quest::Qureg& qureg) const {
  int const dim = static_cast<int>(unitary_.rows());
  int const num_target_qubits = static_cast<int>(std::log2(dim));
  int const first_target = ancilla_qubit_ + 1;

  // Create an array of target qubits
  std::vector<int> targets(static_cast<size_t>(num_target_qubits));
  for (int i = 0; i < num_target_qubits; ++i) {
	targets[static_cast<size_t>(i)] = first_target + i;
  }

  // Convert Eigen matrix to QuEST matrix
  auto quest_matrix = conversion::eigen_to_compmatr(unitary_);

  // Apply the matrix with control
  if (control_on_zero_) {
	// Create mutable copies for control and state
	int control = ancilla_qubit_;
	int state = 0;
	quest::applyMultiStateControlledCompMatr(qureg, &control, &state, 1,
											 targets.data(), num_target_qubits,
											 quest_matrix);
  } else {
	// Create a mutable copy for control
	int control = ancilla_qubit_;
	quest::applyMultiControlledCompMatr(qureg, &control, 1, targets.data(),
										num_target_qubits, quest_matrix);
  }

  // Clean up
  quest::destroyCompMatr(quest_matrix);
}

std::string ControlledUnitaryOperation::to_string_impl() const {
  return std::format("ControlledU({} x {}) {} @ q{}", unitary_.rows(),
					 unitary_.cols(), control_on_zero_ ? "if q=0" : "if q=1",
					 ancilla_qubit_);
}

// Implement Circuit methods
void Circuit::add_r_gate(int qubit, double theta, double phi) {
  operations_.emplace_back(RGateOperation(qubit, theta, phi));
}

void Circuit::add_reflection_gate(int ancilla_qubit,
								  Eigen::MatrixXcd const& isometry,
								  bool control_on_zero) {
  operations_.emplace_back(
	  ReflectionGateOperation(ancilla_qubit, isometry, control_on_zero));
}

void Circuit::add_controlled_unitary(int ancilla_qubit,
									 Eigen::MatrixXcd const& unitary,
									 bool control_on_zero) {
  operations_.emplace_back(
	  ControlledUnitaryOperation(ancilla_qubit, unitary, control_on_zero));
}

Circuit Circuit::build_gqsvt_circuit(
	int ancilla_qubit,
	Eigen::MatrixXcd const& hermitian_unitary,
	Eigen::MatrixXcd const& hermitian_isometry,
	std::vector<std::pair<double, double>> const& angles,
	double lambda) {
  if (angles.empty()) {
	spdlog::error("No angles provided for GQSVT circuit");
	return {};
  }

  Circuit circuit;

  // Apply first R gate with lambda shift
  circuit.add_r_gate(ancilla_qubit, angles[0].first, angles[0].second + lambda);

  // Calculate hermitian adjoint of the unitary
  Eigen::MatrixXcd hermitian_unitary_adj = hermitian_unitary.adjoint();

  // Apply the rest of the circuit
  for (size_t i = 1; i < angles.size(); ++i) {
	// Apply reflection
	circuit.add_reflection_gate(ancilla_qubit, hermitian_isometry);

	// Apply controlled-U
	circuit.add_controlled_unitary(ancilla_qubit, hermitian_unitary);

	// Apply reflection again
	circuit.add_reflection_gate(ancilla_qubit, hermitian_isometry);

	// Apply controlled-U†
	circuit.add_controlled_unitary(ancilla_qubit, hermitian_unitary_adj);

	// Apply R gate for this angle pair
	circuit.add_r_gate(ancilla_qubit, angles[i].first, angles[i].second);
  }

  return circuit;
}

// Helper visitor for applying gate operations
struct ApplyVisitor {
  quest::Qureg& qureg;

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

void Circuit::apply(quest::Qureg& qureg) const {
  for (auto const& op : operations_) {
	std::visit(ApplyVisitor{qureg}, op);
  }
}

std::string Circuit::to_string() const {
  std::ostringstream oss;
  oss << "Circuit with " << operations_.size() << " operations:\n";

  for (size_t i = 0; i < operations_.size(); ++i) {
	oss << i << ": " << std::visit(ToStringVisitor{}, operations_[i]) << "\n";
  }

  return oss.str();
}

}  // namespace qsvt_tools::circuit