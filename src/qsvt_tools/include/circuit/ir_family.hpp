#pragma once

#if defined(QSVT_CIRCUIT_IR_FAMILY_LEGACY) && \
		defined(QSVT_CIRCUIT_IR_FAMILY_TYPED)
#error "quest-qsvt circuit IR family isolation violation: legacy and typed circuit models cannot occur in one linked image"
#endif

#if !defined(QSVT_CIRCUIT_IR_FAMILY_LEGACY) && \
		!defined(QSVT_CIRCUIT_IR_FAMILY_TYPED)
#error "quest-qsvt circuit IR family admission violation: consume circuit headers through qsvt_legacy_tools or qsvt_transforms/circuit_core"
#endif
