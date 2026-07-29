#include <circuit.hpp>
#include <gates.hpp>

#if QSVT_REMOVED_LEGACY_TYPE == 1
using RemovedLegacyType = qsvt_tools::circuit::CircuitNode;
#elif QSVT_REMOVED_LEGACY_TYPE == 2
using RemovedLegacyType = qsvt_tools::circuit::CircuitNodeHandle;
#elif QSVT_REMOVED_LEGACY_TYPE == 3
using RemovedLegacyType = qsvt_tools::gates::GateOperation;
#elif QSVT_REMOVED_LEGACY_TYPE == 4
using RemovedLegacyType = qsvt_tools::gates::QuantumGate;
#else
#error "unknown removed legacy type probe"
#endif

static_assert(sizeof(RemovedLegacyType) > 0U);
