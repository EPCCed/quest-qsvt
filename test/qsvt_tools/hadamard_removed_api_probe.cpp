#include <hadamard.hpp>

#if QSVT_REMOVED_HADAMARD_API == 1
[[maybe_unused]] auto removed_hadamard_api =
		&qsvt_tools::hadamard::run_overlap_test;
#elif QSVT_REMOVED_HADAMARD_API == 2
[[maybe_unused]] auto removed_hadamard_api = &hadamard_unitary;
#elif QSVT_REMOVED_HADAMARD_API == 3
[[maybe_unused]] auto removed_hadamard_api = &hadamard_circuit;
#else
#error "unknown removed Hadamard API probe"
#endif
