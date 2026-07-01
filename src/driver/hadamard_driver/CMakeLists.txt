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

if(MPI_FOUND)
	target_link_libraries(hadamard_driver PUBLIC MPI::MPI_CXX)
endif()
