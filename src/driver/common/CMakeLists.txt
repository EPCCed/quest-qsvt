add_library(cli_driver OBJECT)
add_library(quest_qsvt::cli_driver ALIAS cli_driver)

target_sources(
	cli_driver
	PRIVATE src/cli_driver.cpp
				src/qsp_execution.cpp
	PUBLIC FILE_SET
				 headers
				 TYPE
				 HEADERS
				 BASE_DIRS
				 include
				 FILES
				 include/cli_driver.hpp
				 include/cli_driver_types.hpp
				 include/qsp_observed_execution.hpp
				 include/qsp_execution.hpp
)

target_link_libraries(
	cli_driver
	PRIVATE quest_qsvt::quest_qsvt_options
					quest_qsvt::quest_qsvt_warnings
					fmt::fmt-header-only
					spdlog::spdlog
					QuEST::QuEST
)
target_link_libraries(
	cli_driver
	PUBLIC Eigen3::Eigen
				 HPX::hpx
				 qsp_tools
				 json_reader
				 matrix_reader
)

if(MPI_FOUND)
	target_link_libraries(cli_driver PRIVATE MPI::MPI_CXX)
endif()
