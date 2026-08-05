add_library(qsvt_tools_test_support INTERFACE)
target_sources(
	qsvt_tools_test_support
	INTERFACE
		FILE_SET qsvt_tools_test_support_headers
		TYPE HEADERS
		BASE_DIRS "${QSVT_TOOLS_TEST_SOURCE_DIR}"
		FILES
			"${CMAKE_CURRENT_SOURCE_DIR}/dense_circuit_reference.hpp"
			"${CMAKE_CURRENT_SOURCE_DIR}/failing_native_api.hpp"
			"${CMAKE_CURRENT_SOURCE_DIR}/gate_samples.hpp"
			"${CMAKE_CURRENT_SOURCE_DIR}/gqsvt_direct_reference.hpp"
			"${CMAKE_CURRENT_SOURCE_DIR}/gqsvt_hermitianized_reference.hpp"
			"${CMAKE_CURRENT_SOURCE_DIR}/standard_qsvt_reference.hpp"
)
