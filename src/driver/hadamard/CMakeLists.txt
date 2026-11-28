add_library(hadamard_driver OBJECT)
add_library(quest_qsvt::hadamard_driver ALIAS hadamard_driver)

target_sources(
	hadamard_driver
	PRIVATE src/hadamard_driver.cpp
	PUBLIC FILE_SET
				 headers
				 TYPE
				 HEADERS
				 BASE_DIRS
				 include
				 FILES
				 include/hadamard_driver.hpp
)

target_link_libraries(
	hadamard_driver
	PRIVATE quest_qsvt::quest_qsvt_options
					quest_qsvt::quest_qsvt_warnings
					fmt::fmt-header-only
					spdlog::spdlog
					glaze::glaze
					HPX::hpx
)
target_link_libraries(
	hadamard_driver
	PUBLIC Eigen3::Eigen
				 quest_qsvt::cli_driver
				 range-v3::range-v3
				 qsvt_config
				 qsp_tools
				 quest_qsvt::hadamard
				 quest_qsvt::transforms
				 io_manager
				 utilities
				 convert
				 Boost::headers
				 QuEST::QuEST
)

add_executable(hadamard_test_bin)
target_sources(hadamard_test_bin PRIVATE bin/hadamard_bin.cpp)
target_link_libraries(
	hadamard_test_bin
	PRIVATE quest_qsvt::quest_qsvt_options
					quest_qsvt::quest_qsvt_warnings
					quest_qsvt::hadamard_driver
					quest_qsvt::cli_driver
					CLI11::CLI11
					spdlog::spdlog
)

if(CMAKE_GENERATOR MATCHES "Ninja")
	set_property(
		SOURCE src/hadamard_driver.cpp
		PROPERTY JOB_POOL_COMPILE quest_qsp_template_tests)
endif()

if(MPI_FOUND)
	target_link_libraries(hadamard_driver PUBLIC MPI::MPI_CXX)
	target_link_libraries(hadamard_test_bin PRIVATE MPI::MPI_CXX)
endif()
