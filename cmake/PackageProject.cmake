# Uses ycm (permissive BSD-3-Clause license) and ForwardArguments (permissive MIT license)

function(quest_qsvt_package_project)
	cmake_policy(SET CMP0103 NEW) # disallow multiple calls with the same NAME

	set(_options ARCH_INDEPENDENT # default to false
	)
	set(_oneValueArgs
			# default to the project_name:
			NAME
			COMPONENT
			# default to project version:
			VERSION
			# default to semver
			COMPATIBILITY
			# default to ${CMAKE_BINARY_DIR}
			CONFIG_EXPORT_DESTINATION
			# default to ${CMAKE_INSTALL_PREFIX}/${CMAKE_INSTALL_DATADIR}/${NAME} suitable for vcpkg, etc.
			CONFIG_INSTALL_DESTINATION
	)
	set(_multiValueArgs
			# recursively found for the current folder if not specified
			TARGETS
			# a list of public/interface include directories or files
			PUBLIC_INCLUDES
			# the names of the INTERFACE/PUBLIC dependencies that are found using `CONFIG`
			PUBLIC_DEPENDENCIES_CONFIGURED
			# the INTERFACE/PUBLIC dependencies that are found by any means using `find_dependency`. the arguments must be
			# specified within double quotes (e.g. "<dependency> 1.0.0 EXACT" or "<dependency> CONFIG").
			PUBLIC_DEPENDENCIES
			# the names of the PRIVATE dependencies that are found using `CONFIG`. Only included when BUILD_SHARED_LIBS is
			# OFF.
			PRIVATE_DEPENDENCIES_CONFIGURED
			# PRIVATE dependencies that are only included when BUILD_SHARED_LIBS is OFF
			PRIVATE_DEPENDENCIES
	)

	cmake_parse_arguments(
		_PackageProject
		"${_options}"
		"${_oneValueArgs}"
		"${_multiValueArgs}"
		"${ARGN}"
	)

	# Set default options
	include(GNUInstallDirs) # Define GNU standard installation directories such as CMAKE_INSTALL_DATADIR

	# set default packaged targets
	if(NOT _PackageProject_TARGETS)
		get_all_installable_targets(_PackageProject_TARGETS)
		message(STATUS "package_project: considering ${_PackageProject_TARGETS} as the exported targets")
	endif()

	# default to the name of the project or the given name
	if("${_PackageProject_NAME}" STREQUAL "")
		set(_PackageProject_NAME ${PROJECT_NAME})
	endif()
	# ycm args
	set(_PackageProject_NAMESPACE "${_PackageProject_NAME}::")
	set(_PackageProject_VARS_PREFIX ${_PackageProject_NAME})
	set(_PackageProject_EXPORT ${_PackageProject_NAME})

	# default version to the project version
	if("${_PackageProject_VERSION}" STREQUAL "")
		set(_PackageProject_VERSION ${PROJECT_VERSION})
	endif()

	# default compatibility to SameMajorVersion
	if("${_PackageProject_COMPATIBILITY}" STREQUAL "")
		set(_PackageProject_COMPATIBILITY "SameMajorVersion")
	endif()

	# default to the build directory
	if("${_PackageProject_CONFIG_EXPORT_DESTINATION}" STREQUAL "")
		set(_PackageProject_CONFIG_EXPORT_DESTINATION "${CMAKE_BINARY_DIR}")
	endif()
	set(_PackageProject_EXPORT_DESTINATION "${_PackageProject_CONFIG_EXPORT_DESTINATION}")

	# use datadir (works better with vcpkg, etc)
	if("${_PackageProject_CONFIG_INSTALL_DESTINATION}" STREQUAL "")
		set(_PackageProject_CONFIG_INSTALL_DESTINATION "${CMAKE_INSTALL_DATADIR}/${_PackageProject_NAME}")
	endif()

	# Installation of package (compatible with vcpkg, etc)
	include(CMakePackageConfigHelpers)
	write_basic_package_version_file(
		"${CMAKE_CURRENT_BINARY_DIR}/${_PackageProject_EXPORT}ConfigVersion.cmake" COMPATIBILITY ExactVersion
	)
	install(FILES "${CMAKE_CURRENT_BINARY_DIR}/${_PackageProject_EXPORT}ConfigVersion.cmake"
					DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/${_PackageProject_NAME}"
	)
	install(
		TARGETS ${_PackageProject_TARGETS}
		EXPORT ${_PackageProject_EXPORT}
		COMPONENT quest_qsvt
		PUBLIC_HEADER
			DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/${_PackageProject_NAME}"
			FILE_SET cxx_modules
			DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/${_PackageProject_NAME}/modules"
			FILE_SET generated_headers
			DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/${_PackageProject_NAME}"
			FILE_SET headers
			DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/${_PackageProject_NAME}"
			FILE_SET qsvt_headers
			DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/${_PackageProject_NAME}/qsvt_tools"
			FILE_SET qsp_headers
			DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/${_PackageProject_NAME}/qsp_tools"
			FILE_SET utils_headers
			DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/${_PackageProject_NAME}/utilities"
			FILE_SET io_headers
			DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/${_PackageProject_NAME}/io_manager"
	)
	install(
		EXPORT ${_PackageProject_EXPORT}
		NAMESPACE ${_PackageProject_NAMESPACE}
		DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/${_PackageProject_NAME}"
		CXX_MODULES_DIRECTORY "modules" EXPORT_PACKAGE_DEPENDENCIES
	)

	install(
		PACKAGE_INFO
		${_PackageProject_NAME}
		EXPORT
		${_PackageProject_EXPORT}
	)

	# install the usage file
	set(_targets_str "")
	foreach(_target ${_PackageProject_TARGETS})
		set(_targets_str "${_targets_str} ${_PackageProject_NAMESPACE}${_target}")
	endforeach()
	set(USAGE_FILE_CONTENT
			"The package ${_PackageProject_NAME} provides CMake targets:

		find_package(${_PackageProject_NAME} CONFIG REQUIRED)
		target_link_libraries(main PRIVATE ${_targets_str})
	"
	)
	install(CODE "MESSAGE(STATUS \"${USAGE_FILE_CONTENT}\")")
	file(WRITE "${_PackageProject_EXPORT_DESTINATION}/usage" "${USAGE_FILE_CONTENT}")
	install(FILES "${_PackageProject_EXPORT_DESTINATION}/usage"
					DESTINATION "${_PackageProject_CONFIG_INSTALL_DESTINATION}"
	)

	unset(_PackageProject_TARGETS)

endfunction()
