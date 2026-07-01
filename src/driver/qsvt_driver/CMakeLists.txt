add_library(qsvt_driver)
add_library(quest_qsvt::qsvt_driver ALIAS qsvt_driver)
target_sources(
	qsvt_driver
	PRIVATE build_specs.cpp
					controls.cpp
					polynomial.cpp
					run.cpp
					setup.cpp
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

if(MPI_FOUND)
	target_link_libraries(qsvt_driver PUBLIC MPI::MPI_CXX)
endif()
