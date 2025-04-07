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

    void apply_impl(Qureg& qureg) const;
    std::string to_string_impl() const;

private:
    int ancilla_qubit_;
    Eigen::MatrixXcd isometry_;
    bool control_on_zero_;
};

/**
 * @brief Controlled unitary operation
 */
class ControlledUnitaryOperation : public GateOperation<ControlledUnitaryOperation> {
public:
    ControlledUnitaryOperation(int ancilla_qubit,
                              Eigen::MatrixXcd unitary,
                              bool control_on_zero = true)
        : ancilla_qubit_(ancilla_qubit),
          unitary_(std::move(unitary)),
          control_on_zero_(control_on_zero) {}

    void apply_impl(Qureg& qureg) const;
    std::string to_string_impl() const;

private:
    int ancilla_qubit_;
    Eigen::MatrixXcd unitary_;
    bool control_on_zero_;
};

// Type-erased container for gate operations
using GateOperationVariant = std::variant<
    RGateOperation,
    ReflectionGateOperation,
    ControlledUnitaryOperation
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
     * @brief Add a reflection gate operation to the circuit
     */
    void add_reflection_gate(int ancilla_qubit,
                            const Eigen::MatrixXcd& isometry,
                            bool control_on_zero = true);

    /**
     * @brief Add a controlled unitary operation to the circuit
     */
    void add_controlled_unitary(int ancilla_qubit,
                               const Eigen::MatrixXcd& unitary,
                               bool control_on_zero = true);

    /**
     * @brief Build a GQSVT circuit
     *
     * @param ancilla_qubit The ancilla qubit to use for control operations
     * @param hermitian_unitary The Hermitianised unitary matrix
     * @param hermitian_isometry The Hermitianised isometry
     * @param angles Vector of {theta, phi} angle pairs
     * @param lambda Optional lambda shift for the first angle (default 0)
     * @return A circuit representing the GQSVT sequence
     */
    static Circuit build_gqsvt_circuit(
        int ancilla_qubit,
        const Eigen::MatrixXcd& hermitian_unitary,
        const Eigen::MatrixXcd& hermitian_isometry,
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