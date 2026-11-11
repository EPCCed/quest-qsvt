add_library(hadamard_driver OBJECT)
add_library(quest_qsvt::hadamard_driver ALIAS hadamard_driver)

if(quest_qsvt_REDUCE_GCC_DRIVER_MEMORY)
	set_property(SOURCE src/hadamard_driver.cpp APPEND PROPERTY COMPILE_OPTIONS
		--param=ggc-min-expand=5 --param=ggc-min-heapsize=32768)
endif()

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

if(MPI_FOUND)
	target_link_libraries(hadamard_driver PUBLIC MPI::MPI_CXX)
	target_link_libraries(hadamard_test_bin PRIVATE MPI::MPI_CXX)
endif()
