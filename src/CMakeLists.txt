add_subdirectory(utils)
add_subdirectory(io)
add_subdirectory(qsp_tools)
add_subdirectory(qsvt_tools)
add_subdirectory(c_api)

# ---------------------------------------------------------- #

# Find CLI11 package
find_package(CLI11 CONFIG REQUIRED)

add_library(qsvt_driver)
add_library(quest_qsvt::qsvt_driver ALIAS qsvt_driver)
target_sources(
	qsvt_driver
	PRIVATE qsvt_driver.cpp
	PUBLIC FILE_SET
				 headers
				 TYPE
				 HEADERS
				 FILES
				 qsvt_driver.hpp
)
target_link_libraries(qsvt_driver PRIVATE quest_qsvt::quest_qsvt_options quest_qsvt::quest_qsvt_warnings)
target_link_libraries(
	qsvt_driver
	PUBLIC Eigen3::Eigen
				 fmt::fmt-header-only
				 spdlog::spdlog_header_only
				 range-v3::range-v3
				 qsvt_config
				 glaze::glaze
				 qsp_tools
				 qsvt_tools
				 utilities
				 convert
				 io_manager
		 		 Boost::boost
				 QuEST::QuEST
)

add_executable(qsvt_bin)
target_sources(qsvt_bin PRIVATE main.cpp)

target_link_libraries(
	qsvt_bin
	PRIVATE quest_qsvt::quest_qsvt_options
					quest_qsvt::quest_qsvt_warnings
					qsvt_driver
					CLI11::CLI11
)

if(OpenMP_FOUND)
	target_link_libraries(qsvt_bin PRIVATE OpenMP::OpenMP_CXX)
elseif(MPI_FOUND)
	target_link_libraries(qsvt_bin PRIVATE MPI::MPI_CXX)
endif()
