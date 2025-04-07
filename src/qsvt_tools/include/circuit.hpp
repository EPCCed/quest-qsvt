//
// Created by Erich Essmann on 06/03/2025.
//
#pragma once
#include "config/eigen.hpp"

#include <cmath>
#include <complex>
#include <vector>
#include <memory>
#include <variant>
#include <functional>
#include <optional>
#include <string>
#include <Eigen/Eigen>
#include <quest.h>
#include "encoding.hpp"

namespace qsvt_tools::circuit {

// Forward declarations
template<typename Derived>
class GateOperation;

/**
 * @brief Base class for gate operations using CRTP
 */
template<typename Derived>
class GateOperation {
public:
    /**
     * @brief Apply this gate operation to the given quantum register
     */
    void apply(Qureg& qureg) const {
        // Static dispatch to the derived class's apply_impl
        static_cast<const Derived*>(this)->apply_impl(qureg);
    }

    /**
     * @brief Create a textual description of this gate operation
     */
    std::string to_string() const {
        // Static dispatch to the derived class's to_string_impl
        return static_cast<const Derived*>(this)->to_string_impl();
    }
};

/**
 * @brief R-gate operation on a single qubit
 */
class RGateOperation : public GateOperation<RGateOperation> {
public:
    RGateOperation(int qubit, double theta, double phi, double lambda = 0.0)
        : qubit_(qubit), theta_(theta), phi_(phi), lambda_(lambda) {}

    void apply_impl(Qureg& qureg) const;
    std::string to_string_impl() const;

private:
    int qubit_;
    double theta_;
    double phi_;
    double lambda_ = 0.0;
};

/**
 * @brief Pauli X gate operation on a single qubit
 */
class PauliXOperation : public GateOperation<PauliXOperation> {
public:
    explicit PauliXOperation(int qubit) : qubit_(qubit) {}

    void apply_impl(Qureg& qureg) const;
    std::string to_string_impl() const;

private:
    int qubit_;
};

/**
 * @brief Multi-state controlled reflection operation
 */
class MultiStateControlledReflectionOperation :
    public GateOperation<MultiStateControlledReflectionOperation> {
public:
    MultiStateControlledReflectionOperation(
        const std::vector<int>& control_qubits,
        const std::vector<int>& control_states,
        const std::vector<int>& target_qubits,
        const Eigen::MatrixXcd& isometry)
        : control_qubits_(control_qubits),
          control_states_(control_states),
          target_qubits_(target_qubits),
          isometry_(isometry) {}

    void apply_impl(Qureg& qureg) const;
    std::string to_string_impl() const;

private:
    std::vector<int> control_qubits_;
    std::vector<int> control_states_;
    std::vector<int> target_qubits_;
    Eigen::MatrixXcd isometry_;
};

/**
 * @brief Multi-state controlled unitary operation
 */
class MultiStateControlledUnitaryOperation :
    public GateOperation<MultiStateControlledUnitaryOperation> {
public:
    MultiStateControlledUnitaryOperation(
        const std::vector<int>& control_qubits,
        const std::vector<int>& control_states,
        const std::vector<int>& target_qubits,
        const Eigen::MatrixXcd& unitary,
        bool conjugate_transpose = false)
        : control_qubits_(control_qubits),
          control_states_(control_states),
          target_qubits_(target_qubits),
          unitary_(unitary),
          conjugate_transpose_(conjugate_transpose) {}

    void apply_impl(Qureg& qureg) const;
    std::string to_string_impl() const;

private:
    std::vector<int> control_qubits_;
    std::vector<int> control_states_;
    std::vector<int> target_qubits_;
    Eigen::MatrixXcd unitary_;
    bool conjugate_transpose_;
};

// Type-erased container for gate operations
using GateOperationVariant = std::variant<
    RGateOperation,
    PauliXOperation,
    MultiStateControlledReflectionOperation,
    MultiStateControlledUnitaryOperation
>;

/**
 * @brief A quantum circuit represented as a sequence of gate operations
 */
class Circuit {
public:
    Circuit() = default;

    /**
     * @brief Add an R-gate operation to the circuit
     */
    void add_r_gate(int qubit, double theta, double phi, double lambda = 0.0);

    /**
     * @brief Add a Pauli X gate operation to the circuit
     */
    void add_pauli_x(int qubit);

    /**
     * @brief Add a multi-state controlled reflection gate operation
     */
    void add_multi_state_controlled_reflection(
        const std::vector<int>& control_qubits,
        const std::vector<int>& control_states,
        const std::vector<int>& target_qubits,
        const Eigen::MatrixXcd& isometry);

    /**
     * @brief Add a multi-state controlled unitary operation
     */
    void add_multi_state_controlled_unitary(
        const std::vector<int>& control_qubits,
        const std::vector<int>& control_states,
        const std::vector<int>& target_qubits,
        const Eigen::MatrixXcd& unitary,
        bool conjugate_transpose = false);

    /**
     * @brief Build a GQSVT circuit via Hermitianisation
     *
     * @param gqsp_ancilla The main GQSP control ancilla qubit
     * @param herm_ancilla The hermitianisation ancilla qubit
     * @param original_encoding The original block encoding of the matrix
     * @param angles Vector of {theta, phi} angle pairs
     * @param lambda Optional lambda shift for the first angle (default 0)
     * @return A circuit representing the GQSVT sequence
     */
    static Circuit build_gqsvt_circuit(
        int gqsp_ancilla,
        int herm_ancilla,
        const encoding::BlockEncoding<Eigen::MatrixXcd>& original_encoding,
        const std::vector<std::pair<double, double>>& angles,
        double lambda = 0.0);

    /**
     * @brief Apply the circuit to a quantum register
     */
    void apply(Qureg& qureg) const;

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

// Convenience factory function for creating GQSVT circuit from matrix and angles
std::optional<Circuit> create_gqsvt_circuit(
    const Eigen::MatrixXcd& matrix,
    const std::vector<std::pair<double, double>>& angles,
    double lambda = 0.0,
    double hermiticity_tolerance = 1e-12);

} // namespace qsvt_tools::circuit