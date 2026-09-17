include_guard(GLOBAL)

# FFTW's CMake build exports imported targets, while its standard autotools
# installation provides package configs with include/library directory hints.
# Normalize that upstream interface for either operator-provided installation.
function(quest_qsvt_import_fftw_targets)
	foreach(suffix IN ITEMS "" f l)
		set(package "FFTW3${suffix}")
		set(target "FFTW3::fftw3${suffix}")
		if(TARGET "${target}")
			continue()
		endif()
		find_library("quest_qsvt_fftw${suffix}_library"
			NAMES "fftw3${suffix}"
			HINTS ${${package}_LIBRARY_DIRS}
			REQUIRED)
		find_path("quest_qsvt_fftw${suffix}_include"
			NAMES fftw3.h
			HINTS ${${package}_INCLUDE_DIRS}
			REQUIRED)
		add_library("${target}" UNKNOWN IMPORTED GLOBAL)
		set_target_properties("${target}" PROPERTIES
			IMPORTED_LOCATION "${quest_qsvt_fftw${suffix}_library}"
			INTERFACE_INCLUDE_DIRECTORIES "${quest_qsvt_fftw${suffix}_include}")
	endforeach()
endfunction()
