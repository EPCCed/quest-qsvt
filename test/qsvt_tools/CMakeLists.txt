add_executable(unit_tests_matrix_sqrt)
target_sources(unit_tests_matrix_sqrt PRIVATE unit_tests_matrix_sqrt.cpp)
target_link_libraries(
	unit_tests_matrix_sqrt
	PRIVATE quest_qsvt::quest_qsvt_warnings
					quest_qsvt::quest_qsvt_options
					Catch2::Catch2WithMain
					quest_qsvt::quest_test_support
					range-v3::range-v3
					Eigen3::Eigen
					fmt::fmt-header-only
					spdlog::spdlog_header_only
					quest_qsvt::qsvt_tools
					quest_qsvt::qsvt_config
					quest_qsvt::utilities
)

# automatically discover tests that are defined in catch based test files you can modify the unittests. Set TEST_PREFIX
# to whatever you want, or use different for different binaries
catch_discover_tests(
	unit_tests_matrix_sqrt
	TEST_PREFIX
	"unittests.matrix_sqrt."
	REPORTER
	XML
	OUTPUT_DIR
	.
	OUTPUT_PREFIX
	"unittests.matrix_sqrt."
	OUTPUT_SUFFIX
	.xml
)

# ######################################################################################################################

add_executable(unit_tests_encoding)
target_sources(unit_tests_encoding PRIVATE unit_tests_encoding.cpp)
target_link_libraries(
	unit_tests_encoding
	PRIVATE quest_qsvt::quest_qsvt_warnings
					quest_qsvt::quest_qsvt_options
					Catch2::Catch2WithMain
					range-v3::range-v3
					Eigen3::Eigen
					fmt::fmt-header-only
					spdlog::spdlog_header_only
					quest_qsvt::qsvt_tools
					quest_qsvt::utilities
					quest_qsvt::qsvt_config
					quest_qsvt::quest
)

# automatically discover tests that are defined in catch based test files you can modify the unittests. Set TEST_PREFIX
# to whatever you want, or use different for different binaries
catch_discover_tests(
	unit_tests_encoding
	TEST_PREFIX
	"unittests."
	REPORTER
	XML
	OUTPUT_DIR
	.
	OUTPUT_PREFIX
	"unittests."
	OUTPUT_SUFFIX
	.xml
)

# ######################################################################################################################

add_library(qsvt_tools_test_support)
target_sources(
	qsvt_tools_test_support
	PUBLIC
		FILE_SET qsvt_tools_test_modules
		TYPE CXX_MODULES
		BASE_DIRS .
		FILES qsvt_test_helpers.ixx
)
target_link_libraries(
	qsvt_tools_test_support
	PRIVATE quest_qsvt::quest_qsvt_warnings
					quest_qsvt::quest_qsvt_options
	PUBLIC Catch2::Catch2
				 quest_qsvt::quest_test_support
				 Eigen3::Eigen
				 range-v3::range-v3
				 fmt::fmt-header-only
				 spdlog::spdlog_header_only
				 glaze::glaze
				 quest_qsvt::qsvt_tools
				 quest_qsvt::qsp_tools
				 json_reader
				 quest_qsvt::utilities
				 quest_qsvt::qsvt_config
				 quest_qsvt::quest
)

add_executable(unit_tests_qsvt)
target_sources(
	unit_tests_qsvt
	PRIVATE qsvt_gqsvt_tests.cpp
					qsvt_inverse_tests.cpp
					qsvt_route_tests.cpp
					qsvt_standard_tests.cpp
)
target_link_libraries(
		unit_tests_qsvt
		PRIVATE quest_qsvt::quest_qsvt_warnings
		        quest_qsvt::quest_qsvt_options
		        quest_test_runner
		        quest_qsvt::quest_test_support
		        Eigen3::Eigen
		        range-v3::range-v3
		        fmt::fmt-header-only
		        glaze::glaze
		        spdlog::spdlog_header_only
	        quest_qsvt::qsvt_tools
		        quest_qsvt::qsp_tools
		        json_reader
		        quest_qsvt::utilities
		        quest_qsvt::qsvt_config
		        quest_qsvt::quest
		        qsvt_tools_test_support)

# automatically discover tests that are defined in catch based test files you can modify the unittests. Set TEST_PREFIX
# to whatever you want, or use different for different binaries
catch_discover_tests(
	unit_tests_qsvt
	TEST_PREFIX
	"unittests."
	REPORTER
	XML
	OUTPUT_DIR
	.
	OUTPUT_PREFIX
	"unittests."
	OUTPUT_SUFFIX
	.xml
)

add_executable(unit_tests_pauli)
target_sources(unit_tests_pauli PRIVATE unit_tests_pauli.cpp)
target_link_libraries(
	unit_tests_pauli
	PRIVATE quest_qsvt::quest_qsvt_warnings
					quest_qsvt::quest_qsvt_options
					Catch2::Catch2WithMain
					quest_qsvt::quest_test_support
					Eigen3::Eigen
					range-v3::range-v3
					fmt::fmt-header-only
					spdlog::spdlog_header_only
					quest_qsvt::qsvt_tools
					quest_qsvt::utilities
					quest_qsvt::qsvt_config
					quest_qsvt::quest
)

# automatically discover tests that are defined in catch based test files you can modify the unittests. Set TEST_PREFIX
# to whatever you want, or use different for different binaries
catch_discover_tests(
	unit_tests_pauli
	TEST_PREFIX
	"unittests."
	REPORTER
	XML
	OUTPUT_DIR
	.
	OUTPUT_PREFIX
	"unittests."
	OUTPUT_SUFFIX
	.xml
)

add_executable(unit_tests_compat)
target_sources(unit_tests_compat PRIVATE unit_tests_standard_qsvt.cpp)
target_link_libraries(
	unit_tests_compat
	PRIVATE quest_qsvt::quest_qsvt_warnings
					quest_qsvt::quest_qsvt_options
					quest_test_runner
					quest_qsvt::quest_test_support
					Eigen3::Eigen
					range-v3::range-v3
					fmt::fmt-header-only
					spdlog::spdlog_header_only
					quest_qsvt::qsvt_tools
					quest_qsvt::utilities
					quest_qsvt::qsvt_config
					quest_qsvt::quest
)

# automatically discover tests that are defined in catch based test files you can modify the unittests. Set TEST_PREFIX
# to whatever you want, or use different for different binaries
catch_discover_tests(
	unit_tests_compat
	TEST_PREFIX
	"unittests."
	REPORTER
	XML
	OUTPUT_DIR
	.
	OUTPUT_PREFIX
	"unittests."
	OUTPUT_SUFFIX
	.xml
)

add_executable(unit_tests_gates)
target_sources(unit_tests_gates PRIVATE unit_tests_gates.cpp)
target_link_libraries(
	unit_tests_gates
	PRIVATE quest_qsvt::quest_qsvt_warnings
					quest_qsvt::quest_qsvt_options
					quest_test_runner
					quest_qsvt::quest_test_support
					Eigen3::Eigen
					range-v3::range-v3
					fmt::fmt-header-only
					spdlog::spdlog_header_only
					quest_qsvt::qsvt_tools
					quest_qsvt::utilities
					quest_qsvt::qsvt_config
					quest_qsvt::quest
)

catch_discover_tests(
	unit_tests_gates
	TEST_PREFIX
	"unittests.gates."
	REPORTER
	XML
	OUTPUT_DIR
	.
	OUTPUT_PREFIX
	"unittests.gates."
	OUTPUT_SUFFIX
	.xml
)

add_executable(unit_tests_hadamard)
target_sources(unit_tests_hadamard PRIVATE unit_tests_hadamard.cpp)
target_link_libraries(
	unit_tests_hadamard
	PRIVATE quest_qsvt::quest_qsvt_warnings
					quest_qsvt::quest_qsvt_options
					quest_test_runner
					quest_qsvt::quest_test_support
					Eigen3::Eigen
					range-v3::range-v3
					fmt::fmt-header-only
					spdlog::spdlog_header_only
					quest_qsvt::qsvt_tools
					quest_qsvt::utilities
					quest_qsvt::qsvt_config
					quest_qsvt::quest
)

catch_discover_tests(
	unit_tests_hadamard
	TEST_PREFIX
	"unittests.hadamard."
	REPORTER
	XML
	OUTPUT_DIR
	.
	OUTPUT_PREFIX
	"unittests.hadamard."
	OUTPUT_SUFFIX
	.xml
)

if(MPI_FOUND)
	target_link_libraries(unit_tests_encoding PRIVATE MPI::MPI_CXX)
	target_link_libraries(unit_tests_qsvt PRIVATE MPI::MPI_CXX)
	target_link_libraries(unit_tests_pauli PRIVATE MPI::MPI_CXX)
	target_link_libraries(unit_tests_compat PRIVATE MPI::MPI_CXX)
	target_link_libraries(unit_tests_gates PRIVATE MPI::MPI_CXX)
	target_link_libraries(unit_tests_hadamard PRIVATE MPI::MPI_CXX)
endif()
