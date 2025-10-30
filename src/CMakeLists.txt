add_subdirectory(quest)
add_subdirectory(utils)
add_subdirectory(io)
add_subdirectory(qsp_tools)
add_subdirectory(qsvt_tools)

# ---------------------------------------------------------- #

# Find CLI11 package
find_package(CLI11 CONFIG REQUIRED)

add_library(qsvt_driver)
add_library(quest_qsvt::qsvt_driver ALIAS qsvt_driver)
target_sources(
		qsvt_driver
		PRIVATE
		qsvt_driver.cpp
		PUBLIC
		FILE_SET cxx_modules TYPE CXX_MODULES
		FILES
		qsvt_driver.ixx
)
target_link_libraries(qsvt_driver PRIVATE quest_qsvt::quest_qsvt_options quest_qsvt::quest_qsvt_warnings)
target_link_libraries(qsvt_driver PUBLIC Eigen3::Eigen)
target_link_libraries(qsvt_driver PUBLIC fmt::fmt-header-only)
target_link_libraries(qsvt_driver PUBLIC spdlog::spdlog_header_only)
target_link_libraries(qsvt_driver PUBLIC range-v3::range-v3)
target_link_libraries(qsvt_driver PUBLIC qsvt_config)
target_link_libraries(qsvt_driver PUBLIC glaze::glaze)
target_link_libraries(qsvt_driver PUBLIC
		qsp_tools
		qsvt_tools
		utilities
		convert
		io_manager
		quest
)
target_link_libraries(qsvt_driver PUBLIC QuEST::QuEST)

add_executable(qsvt_bin)
target_sources(
		qsvt_bin
		PRIVATE
		main.cpp
)

target_link_libraries(qsvt_bin PRIVATE quest_qsvt::quest_qsvt_options quest_qsvt::quest_qsvt_warnings)
target_link_libraries(qsvt_bin PRIVATE
		qsvt_driver
)
target_link_libraries(qsvt_bin PRIVATE CLI11::CLI11)

if (OpenMP_FOUND)
	target_link_libraries(qsvt_bin PRIVATE OpenMP::OpenMP_CXX)
elseif (MPI_FOUND)
	target_link_libraries(qsvt_bin PRIVATE MPI::MPI_CXX)
endif ()
