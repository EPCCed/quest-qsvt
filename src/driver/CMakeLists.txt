# Find CLI11 package
find_package(CLI11 CONFIG REQUIRED)

add_library(cli_driver)
add_library(quest_qsvt::cli_driver ALIAS cli_driver)
target_sources(
	cli_driver
	PRIVATE cli_driver.cpp
	PUBLIC FILE_SET
				 headers
				 TYPE
				 HEADERS
				 BASE_DIRS
				 ${CMAKE_CURRENT_SOURCE_DIR}
				 FILES
				 cli_driver.hpp
				 cli_driver_types.hpp
)
target_include_directories(
	cli_driver PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
	                  $<INSTALL_INTERFACE:include>
)
target_link_libraries(
	cli_driver
	PRIVATE quest_qsvt::quest_qsvt_options
					quest_qsvt::quest_qsvt_warnings
					fmt::fmt-header-only
					spdlog::spdlog_header_only
					quest_qsvt::quest
)
target_link_libraries(
	cli_driver
	PUBLIC Eigen3::Eigen
				 qsp_tools
				 json_reader
				 matrix_reader
)

add_library(qsvt_driver)
add_library(quest_qsvt::qsvt_driver ALIAS qsvt_driver)
target_sources(
	qsvt_driver
	PRIVATE qsvt_driver/build_specs.cpp
					qsvt_driver/controls.cpp
					qsvt_driver/polynomial.cpp
					qsvt_driver/run.cpp
					qsvt_driver/setup.cpp
	PUBLIC FILE_SET
				 headers
				 TYPE
				 HEADERS
				 BASE_DIRS
				 ${CMAKE_CURRENT_SOURCE_DIR}
				 FILES
				 qsvt_driver.hpp
)
target_include_directories(
	qsvt_driver PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
	                   $<INSTALL_INTERFACE:include>
)
target_link_libraries(
	qsvt_driver
	PRIVATE quest_qsvt::quest_qsvt_options
					quest_qsvt::quest_qsvt_warnings
					fmt::fmt-header-only
					spdlog::spdlog_header_only
					glaze::glaze
)
target_link_libraries(
	qsvt_driver
	PUBLIC Eigen3::Eigen
				 quest_qsvt::cli_driver
				 range-v3::range-v3
				 qsvt_config
				 qsp_tools
				 qsvt_tools
				 utilities
				 convert
				 io_manager
				 Boost::boost
				 quest_qsvt::quest
)

add_library(hadamard_driver)
add_library(quest_qsvt::hadamard_driver ALIAS hadamard_driver)
target_sources(
	hadamard_driver
	PRIVATE hadamard_driver.cpp
	PUBLIC FILE_SET
				 headers
				 TYPE
				 HEADERS
				 BASE_DIRS
				 ${CMAKE_CURRENT_SOURCE_DIR}
				 FILES
				 hadamard_driver.hpp
)
target_include_directories(
	hadamard_driver PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
	                       $<INSTALL_INTERFACE:include>
)
target_link_libraries(
	hadamard_driver
	PRIVATE quest_qsvt::quest_qsvt_options
					quest_qsvt::quest_qsvt_warnings
					fmt::fmt-header-only
					spdlog::spdlog_header_only
					glaze::glaze
)
target_link_libraries(
	hadamard_driver
	PUBLIC Eigen3::Eigen
				 quest_qsvt::cli_driver
				 range-v3::range-v3
				 qsvt_config
				 qsp_tools
				 qsvt_tools
				 io_manager
				 utilities
				 convert
				 Boost::boost
				 quest_qsvt::quest
)

add_executable(qsvt_bin)
target_sources(qsvt_bin PRIVATE qsvt_bin.cpp)
target_link_libraries(
	qsvt_bin
	PRIVATE quest_qsvt::quest_qsvt_options
					quest_qsvt::quest_qsvt_warnings
					qsvt_driver
					CLI11::CLI11
)

add_executable(hadamard_test_bin)
target_sources(hadamard_test_bin PRIVATE hadamard_bin.cpp)
target_link_libraries(
	hadamard_test_bin
		PRIVATE quest_qsvt::quest_qsvt_options
						quest_qsvt::quest_qsvt_warnings
						hadamard_driver
						CLI11::CLI11
	)

if(MPI_FOUND)
	target_link_libraries(cli_driver PRIVATE MPI::MPI_CXX)
	target_link_libraries(qsvt_driver PUBLIC MPI::MPI_CXX)
	target_link_libraries(hadamard_driver PUBLIC MPI::MPI_CXX)
endif()
if(OpenMP_FOUND)
	target_link_libraries(qsvt_bin PRIVATE OpenMP::OpenMP_CXX)
	target_link_libraries(hadamard_test_bin PRIVATE OpenMP::OpenMP_CXX)
endif()
if(MPI_FOUND)
	target_link_libraries(qsvt_bin PRIVATE MPI::MPI_CXX)
	target_link_libraries(hadamard_test_bin PRIVATE MPI::MPI_CXX)
endif()
