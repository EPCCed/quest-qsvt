include_guard(GLOBAL)

function(quest_qsvt_package_project)
	set(one_value_args NAME VERSION COMPATIBILITY)
	set(multi_value_args TARGETS)
	cmake_parse_arguments(
		PACKAGE
		""
		"${one_value_args}"
		"${multi_value_args}"
		${ARGN}
	)

	if(NOT PACKAGE_NAME)
		set(PACKAGE_NAME "${PROJECT_NAME}")
	endif()
	if(NOT PACKAGE_VERSION)
		set(PACKAGE_VERSION "${PROJECT_VERSION}")
	endif()
	if(NOT PACKAGE_COMPATIBILITY)
		set(PACKAGE_COMPATIBILITY SameMajorVersion)
	endif()
	if(NOT PACKAGE_TARGETS)
		message(FATAL_ERROR "quest_qsvt_package_project requires an explicit TARGETS list")
	endif()

	include(CMakePackageConfigHelpers)
	set(package_destination "${CMAKE_INSTALL_LIBDIR}/cmake/${PACKAGE_NAME}")
	set(package_config "${CMAKE_CURRENT_BINARY_DIR}/${PACKAGE_NAME}Config.cmake")
	set(package_version "${CMAKE_CURRENT_BINARY_DIR}/${PACKAGE_NAME}ConfigVersion.cmake")
	set(autodiff_package_destination "${CMAKE_INSTALL_LIBDIR}/cmake/autodiff")
	set(autodiff_package_config
		"${CMAKE_CURRENT_BINARY_DIR}/autodiffConfig.cmake")
	if(quest_qsvt_ENABLE_QUEST)
		set(
			QUEST_QSVT_QUEST_DEPENDENCY_BLOCK
			[=[find_dependency(QuEST CONFIG)]=]
		)
	else()
		set(QUEST_QSVT_QUEST_DEPENDENCY_BLOCK "")
	endif()
	if(quest_qsvt_FFT_BACKEND STREQUAL "FFTW")
		set(
			QUEST_QSVT_FFT_DEPENDENCY_BLOCK
			[=[find_dependency(FFTW3 CONFIG REQUIRED)
find_dependency(FFTW3f CONFIG REQUIRED)
find_dependency(FFTW3l CONFIG REQUIRED)]=]
		)
	else()
		set(QUEST_QSVT_FFT_DEPENDENCY_BLOCK "")
	endif()

	configure_package_config_file(
		"${CMAKE_SOURCE_DIR}/cmake/quest_qsvtConfig.cmake.in"
		"${package_config}"
		INSTALL_DESTINATION "${package_destination}"
	)
	configure_package_config_file(
		"${CMAKE_SOURCE_DIR}/cmake/autodiffConfig.cmake.in"
		"${autodiff_package_config}"
		INSTALL_DESTINATION "${autodiff_package_destination}"
	)
	write_basic_package_version_file(
		"${package_version}"
		VERSION "${PACKAGE_VERSION}"
		COMPATIBILITY "${PACKAGE_COMPATIBILITY}"
	)

	install(
		TARGETS ${PACKAGE_TARGETS}
		EXPORT ${PACKAGE_NAME}Targets
		ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}"
		LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}"
		RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
		FILE_SET generated_headers
			DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/${PACKAGE_NAME}"
		FILE_SET qsvt_headers
			DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/${PACKAGE_NAME}/qsvt_tools"
		FILE_SET qsp_headers
			DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/${PACKAGE_NAME}/qsp_tools"
		FILE_SET phase_convention_headers
			DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/${PACKAGE_NAME}/qsp_tools"
		FILE_SET intervals_headers
			DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/${PACKAGE_NAME}/intervals"
		FILE_SET utils_headers
			DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/${PACKAGE_NAME}/utilities"
	)
	install(
		EXPORT ${PACKAGE_NAME}Targets
		FILE ${PACKAGE_NAME}Targets.cmake
		NAMESPACE ${PACKAGE_NAME}::
		DESTINATION "${package_destination}"
	)
	install(
		FILES
			"${package_config}"
			"${package_version}"
		DESTINATION "${package_destination}"
	)
	# qsp_utils exposes autodiff types. The dependency is vendored by this
	# project, so install its relocatable header-only package beside ours.
	install(
		DIRECTORY "${CMAKE_SOURCE_DIR}/extern/autodiff/include/autodiff"
		DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}"
	)
	install(
		FILES
			"${autodiff_package_config}"
			"${CMAKE_SOURCE_DIR}/extern/autodiff/lib/cmake/autodiff/autodiffConfigVersion.cmake"
			"${CMAKE_SOURCE_DIR}/extern/autodiff/lib/cmake/autodiff/autodiffTargets.cmake"
		DESTINATION "${autodiff_package_destination}"
	)
	if(quest_qsvt_FFT_BACKEND STREQUAL "POCKETFFT")
		install(
			FILES "${POCKETFFT_INCLUDE_DIRS}/pocketfft_hdronly.h"
			DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/${PACKAGE_NAME}/third_party"
		)
	endif()
endfunction()
