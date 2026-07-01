add_library(cli_driver)
add_library(quest_qsvt::cli_driver ALIAS cli_driver)
target_sources(
	cli_driver
	PRIVATE cli_driver.cpp
	PUBLIC FILE_SET
				 cxx_modules
				 TYPE
				 CXX_MODULES
				 FILES
				 cli_driver.ixx
				 cli_driver_types.ixx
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
		io_manager
)

if(OpenMP_FOUND)
	target_link_libraries(cli_driver PUBLIC OpenMP::OpenMP_CXX)
endif()
if(MPI_FOUND)
	target_link_libraries(cli_driver PRIVATE MPI::MPI_CXX)
endif()

