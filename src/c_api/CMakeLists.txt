add_library(qsvt_c_api)
add_library(quest_qsvt::qsvt_c_api ALIAS qsvt_c_api)

target_sources(
	qsvt_c_api
	PUBLIC FILE_SET
				 c_headers
				 TYPE
				 HEADERS
				 BASE_DIRS
				 "${CMAKE_CURRENT_SOURCE_DIR}"
				 FILES
				 qsvt_c_api.h
	PRIVATE qsvt_c_api.cpp
)

target_link_libraries(
	qsvt_c_api
		PRIVATE quest_qsvt_options quest_qsvt_warnings
		PRIVATE qsvt_tools qsvt_config qsp_tools qsp_solver Eigen3::Eigen QuEST::QuEST
)

set_target_properties(
	qsvt_c_api
	PROPERTIES
		C_STANDARD 17
		C_STANDARD_REQUIRED YES
)

if(CMAKE_Fortran_COMPILER_LOADED)
	add_library(qsvt_fortran_api)
	add_library(quest_qsvt::qsvt_fortran_api ALIAS qsvt_fortran_api)

	target_sources(qsvt_fortran_api PRIVATE qsvt_fortran_api.f90)

	target_link_libraries(qsvt_fortran_api PUBLIC qsvt_c_api)

	include(GNUInstallDirs)

	set_target_properties(
		qsvt_fortran_api
		PROPERTIES
			Fortran_MODULE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/mod/qsvt_fortran_api"
			Fortran_STANDARD 2018
			Fortran_STANDARD_REQUIRED YES
	)

	target_include_directories(
		qsvt_fortran_api
		INTERFACE
			$<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}/mod/qsvt_fortran_api>
			$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}/qsvt_fortran>
	)

	if(NOT CMAKE_SKIP_INSTALL_RULES)
		install(
			DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/mod/qsvt_fortran_api/"
			DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/qsvt_fortran"
			FILES_MATCHING PATTERN "*.mod"
		)
	endif()
endif()
