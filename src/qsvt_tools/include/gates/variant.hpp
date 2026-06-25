#pragma once

#include "gates/controlled.hpp"
#include "gates/multi_qubit.hpp"
#include "gates/projector.hpp"
#include "gates/single_qubit.hpp"

namespace qsvt_tools::gates {

/**
 * @brief Type-erased container for supported gate operations.
 */
using QuantumGate = std::variant<RGateOperation,
                                 PauliXOperation,
                                 PauliYOperation,
                                 PauliZOperation,
                                 HadamardOperation,
                                 PhaseOperation,
                                 TGateOperation,
                                 CNOTOperation,
                                 StateControlledReflectionOp,
                                 StateControlledUnitaryOp,
                                 ControlledRGateOperation,
                                 ControlledPauliXOperation,
                                 ControlledPauliYOperation,
                                 ControlledPauliZOperation,
                                 ControlledHadamardOperation,
                                 ControlledPhaseOperation,
                                 ControlledTGateOperation,
                                 RotateXOperation,
                                 RotateYOperation,
                                 RotateZOperation,
                                 RotateAroundAxisOperation,
                                 ControlledRotateXOperation,
                                 ControlledRotateYOperation,
                                 ControlledRotateZOperation,
                                 ControlledAxisRotation,
                                 SwapOperation,
                                 SqrtSwapOperation,
                                 ControlledSwapOperation,
                                 ControlledSqrtSwapOperation,
                                 MultiQubitPhaseFlipOperation,
                                 MultiQubitPhaseShiftOperation,
                                 PhaseGadgetOperation,
                                 ControlledPhaseGadgetOperation,
                                 PauliStringOperation,
                                 ControlledPauliStringOperation,
                                 PauliGadgetOperation,
                                 ControlledPauliGadgetOperation,
                                 DiagonalMatrixOperation,
                                 ControlledDiagonalMatrixOperation,
                                 BasisProjectorOperation,
                                 LogicalSubspaceProjectorOp>;
}  // namespace qsvt_tools::gates
