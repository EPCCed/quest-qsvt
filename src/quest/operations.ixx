//
// Created by Erich Essmann on 13/02/2025.
//
module;
#include <quest/include/operations.h>

export module quest:operations;
export namespace quest {
/*
 * CompMatr1
 */

using ::applyCompMatr1;
using ::applyControlledCompMatr1;
using ::applyMultiControlledCompMatr1;
using ::applyMultiStateControlledCompMatr1;
using ::multiplyCompMatr1;

/*
 * CompMatr2
 */

using ::applyCompMatr2;
using ::applyControlledCompMatr2;
using ::applyMultiControlledCompMatr2;
using ::applyMultiStateControlledCompMatr2;
using ::multiplyCompMatr2;

/*
 * CompMatr
 */

using ::applyCompMatr;
using ::applyControlledCompMatr;
using ::applyMultiControlledCompMatr;
using ::applyMultiStateControlledCompMatr;
using ::multiplyCompMatr;

/*
 * DiagMatr1
 */

using ::applyControlledDiagMatr1;
using ::applyDiagMatr1;
using ::applyMultiControlledDiagMatr1;
using ::applyMultiStateControlledDiagMatr1;
using ::multiplyDiagMatr1;

/*
 * DiagMatr2
 */

using ::applyControlledDiagMatr2;
using ::applyDiagMatr2;
using ::applyMultiControlledDiagMatr2;
using ::applyMultiStateControlledDiagMatr2;
using ::multiplyDiagMatr2;

/*
 * DiagMatr
 */

using ::applyControlledDiagMatr;
using ::applyDiagMatr;
using ::applyMultiControlledDiagMatr;
using ::applyMultiStateControlledDiagMatr;
using ::multiplyDiagMatr;

/*
 * DiagMatrPower
 */

using ::applyControlledDiagMatrPower;
using ::applyDiagMatrPower;
using ::applyMultiControlledDiagMatrPower;
using ::applyMultiStateControlledDiagMatrPower;
using ::multiplyDiagMatrPower;

/*
 * FullStateDiagMatr
 */

using ::applyFullStateDiagMatr;
using ::applyFullStateDiagMatrPower;
using ::multiplyFullStateDiagMatr;
using ::multiplyFullStateDiagMatrPower;

/*
 * S gate
 */

using ::applyControlledS;
using ::applyMultiControlledS;
using ::applyMultiStateControlledS;
using ::applyS;

/*
 * T gate
 */

using ::applyControlledT;
using ::applyMultiControlledT;
using ::applyMultiStateControlledT;
using ::applyT;

/*
 * Hadamard
 */

using ::applyControlledHadamard;
using ::applyHadamard;
using ::applyMultiControlledHadamard;
using ::applyMultiStateControlledHadamard;

/*
 * swaps
 */

using ::applyControlledSwap;
using ::applyMultiControlledSwap;
using ::applyMultiStateControlledSwap;
using ::applySwap;
using ::multiplySwap;

/*
 * sqrt-swap
 */

using ::applyControlledSqrtSwap;
using ::applyMultiControlledSqrtSwap;
using ::applyMultiStateControlledSqrtSwap;
using ::applySqrtSwap;

/*
 * individual Paulis
 */

using ::multiplyPauliX;
using ::multiplyPauliY;
using ::multiplyPauliZ;

using ::applyPauliX;
using ::applyPauliY;
using ::applyPauliZ;

using ::applyControlledPauliX;
using ::applyControlledPauliY;
using ::applyControlledPauliZ;

using ::applyMultiControlledPauliX;
using ::applyMultiControlledPauliY;
using ::applyMultiControlledPauliZ;

using ::applyMultiStateControlledPauliX;
using ::applyMultiStateControlledPauliY;
using ::applyMultiStateControlledPauliZ;

/*
 * Pauli strings
 */

using ::applyControlledPauliStr;
using ::applyMultiControlledPauliStr;
using ::applyMultiStateControlledPauliStr;
using ::applyPauliStr;
using ::multiplyPauliStr;

/*
 * Pauli string sums
 */

using ::applyTrotterizedPauliStrSumGadget;
using ::multiplyPauliStrSum;

/*
 * individual axis rotations
 */

// don't think users will ever want to left-multiply only

using ::applyRotateX;
using ::applyRotateY;
using ::applyRotateZ;

using ::applyControlledRotateX;
using ::applyControlledRotateY;
using ::applyControlledRotateZ;

using ::applyMultiControlledRotateX;
using ::applyMultiControlledRotateY;
using ::applyMultiControlledRotateZ;

using ::applyMultiStateControlledRotateX;
using ::applyMultiStateControlledRotateY;
using ::applyMultiStateControlledRotateZ;

/*
 * arbitrary axis rotation
 */

using ::applyControlledRotateAroundAxis;
using ::applyMultiControlledRotateAroundAxis;
using ::applyMultiStateControlledRotateAroundAxis;
using ::applyRotateAroundAxis;

/*
 * Pauli gadgets
 */

using ::applyControlledPauliGadget;
using ::applyMultiControlledPauliGadget;
using ::applyMultiStateControlledPauliGadget;
using ::applyPauliGadget;
using ::multiplyPauliGadget;

/*
 * phase gadgets
 */

using ::applyControlledPhaseGadget;
using ::applyMultiControlledPhaseGadget;
using ::applyMultiStateControlledPhaseGadget;
using ::applyPhaseGadget;
using ::multiplyPhaseGadget;

/*
 * phase shifts and flips (aliases for Z)
 */

using ::applyPhaseFlip;
using ::applyPhaseShift;

using ::applyTwoQubitPhaseFlip;
using ::applyTwoQubitPhaseShift;

using ::applyMultiQubitPhaseFlip;
using ::applyMultiQubitPhaseShift;

/*
 * many-qubit CNOTs (aliases for X)
 */

using ::applyControlledMultiQubitNot;
using ::applyMultiControlledMultiQubitNot;
using ::applyMultiQubitNot;
using ::applyMultiStateControlledMultiQubitNot;

/*
 * superoperator
 */

using ::applySuperOp;

/*
 * measurement
 */

using ::applyForcedMultiQubitMeasurement;
using ::applyForcedQubitMeasurement;
using ::applyMultiQubitMeasurement;
using ::applyMultiQubitMeasurementAndGetProb;
using ::applyMultiQubitProjector;
using ::applyQubitMeasurement;
using ::applyQubitMeasurementAndGetProb;
using ::applyQubitProjector;

/*
 * QFT
 */

using ::applyFullQuantumFourierTransform;
using ::applyQuantumFourierTransform;

}  // namespace quest