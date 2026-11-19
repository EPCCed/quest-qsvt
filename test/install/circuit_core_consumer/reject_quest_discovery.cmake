# A disabled find-package flag can hide an optional discovery attempt. This
# provider rejects the attempt itself, including find_package(QuEST QUIET).
macro(quest_qsvt_reject_quest_discovery method package_name)
	if("${package_name}" STREQUAL "QuEST")
		message(FATAL_ERROR "backend-neutral consumer attempted QuEST discovery")
	endif()
endmacro()

cmake_language(SET_DEPENDENCY_PROVIDER quest_qsvt_reject_quest_discovery
	SUPPORTED_METHODS FIND_PACKAGE)
