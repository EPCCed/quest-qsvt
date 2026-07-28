add_library(qsvt_driver OBJECT)
add_library(quest_qsvt::qsvt_driver ALIAS qsvt_driver)
target_compile_definitions(
	qsvt_driver
	PUBLIC QSVT_CIRCUIT_IR_FAMILY_TYPED=1
)
set_target_properties(
	qsvt_driver
	PROPERTIES
		QSVT_CIRCUIT_IR_FAMILY typed
		INTERFACE_QSVT_CIRCUIT_IR_FAMILY typed
)

target_sources(
	qsvt_driver
	PRIVATE src/build_specs.cpp
				src/controls.cpp
				src/polynomial.cpp
				src/run.cpp
				src/setup.cpp
	PRIVATE FILE_SET
				qsvt_driver_private_headers
				TYPE
				HEADERS
				BASE_DIRS
				src
				FILES
				src/detail.hpp
	PUBLIC FILE_SET
				 headers
				 TYPE
				 HEADERS
				 BASE_DIRS
				 include
				 FILES
				 include/qsvt_driver.hpp
)

target_link_libraries(
	qsvt_driver
	PRIVATE quest_qsvt::quest_qsvt_options
					quest_qsvt::quest_qsvt_warnings
					quest_qsvt::cli_driver
					fmt::fmt-header-only
					spdlog::spdlog_header_only
					glaze::glaze
)
target_link_libraries(
	qsvt_driver
	PUBLIC Eigen3::Eigen
				 range-v3::range-v3
				 qsvt_config
				 qsp_tools
				 quest_qsvt::transforms
				 quest_qsvt::quest_executor
				 utilities
				 convert
				 io_manager
				 Boost::boost
				 QuEST::QuEST
)

add_executable(qsvt_bin)
target_sources(qsvt_bin PRIVATE bin/qsvt_bin.cpp)
target_link_libraries(
	qsvt_bin
	PRIVATE quest_qsvt::quest_qsvt_options
					quest_qsvt::quest_qsvt_warnings
					quest_qsvt::qsvt_driver
					quest_qsvt::cli_driver
					CLI11::CLI11
)

if(MPI_FOUND)
	target_link_libraries(qsvt_driver PUBLIC MPI::MPI_CXX)
	target_link_libraries(qsvt_bin PRIVATE MPI::MPI_CXX)
endif()
if(OpenMP_FOUND)
	target_link_libraries(qsvt_bin PRIVATE OpenMP::OpenMP_CXX)
endif()
