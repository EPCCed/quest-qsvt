#pragma once

#if defined(QSVT_CIRCUIT_IR_FAMILY_LEGACY)
#error "quest-qsvt legacy circuit IR family is retired: consume circuit headers through circuit_core, transforms, analysis, or qsvt_tools"
#endif

#if !defined(QSVT_CIRCUIT_IR_FAMILY_TYPED)
#error "quest-qsvt circuit IR family admission violation: consume circuit headers through circuit_core, transforms, analysis, or qsvt_tools"
#endif
