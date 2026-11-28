add_library(qsvt_driver OBJECT)
add_library(quest_qsvt::qsvt_driver ALIAS qsvt_driver)

target_sources(
	qsvt_driver
	PRIVATE src/build_specs.cpp
				src/controls.cpp
				src/controls_classic.cpp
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
				src/controls_impl.hpp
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
					spdlog::spdlog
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
				 Boost::headers
				 QuEST::QuEST
)

if(quest_qsvt_ENABLE_CALIPER_PROFILING)
	target_sources(
		qsvt_driver
		PRIVATE src/controls_profiled.cpp
				src/controls_classic_profiled.cpp)
	target_compile_definitions(
		qsvt_driver PRIVATE QUEST_QSVT_ENABLE_CALIPER_PROFILING=1)
	target_link_libraries(qsvt_driver PRIVATE qsp_caliper_profile)
endif()

if(CMAKE_GENERATOR MATCHES "Ninja")
	set_property(
		SOURCE src/controls.cpp src/controls_classic.cpp
		PROPERTY JOB_POOL_COMPILE quest_qsp_template_tests)
	if(quest_qsvt_ENABLE_CALIPER_PROFILING)
		set_property(
			SOURCE src/controls_profiled.cpp src/controls_classic_profiled.cpp
			PROPERTY JOB_POOL_COMPILE quest_qsp_template_tests)
	endif()
endif()

add_executable(qsvt_bin)
target_sources(qsvt_bin PRIVATE bin/qsvt_bin.cpp)
target_link_libraries(
	qsvt_bin
	PRIVATE quest_qsvt::quest_qsvt_options
					quest_qsvt::quest_qsvt_warnings
					quest_qsvt::qsvt_driver
					quest_qsvt::cli_driver
					CLI11::CLI11
					spdlog::spdlog
)

if(MPI_FOUND)
	target_link_libraries(qsvt_driver PUBLIC MPI::MPI_CXX)
	target_link_libraries(qsvt_bin PRIVATE MPI::MPI_CXX)
endif()
