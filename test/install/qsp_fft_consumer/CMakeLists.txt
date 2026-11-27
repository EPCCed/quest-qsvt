cmake_minimum_required(VERSION 3.28)
project(quest_qsvt_qsp_fft_consumer LANGUAGES CXX)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

find_package(quest_qsvt CONFIG REQUIRED)

foreach(required_target IN ITEMS
	quest_qsvt::qsp_utils
	quest_qsvt::qsvt_config
	quest_qsvt::utilities
)
	if(NOT TARGET "${required_target}")
		message(FATAL_ERROR "missing installed target ${required_target}")
	endif()
endforeach()

if(NOT DEFINED quest_qsvt_FFT_BACKEND)
	message(FATAL_ERROR
		"installed quest_qsvt package does not export quest_qsvt_FFT_BACKEND")
endif()
if(NOT quest_qsvt_FFT_BACKEND STREQUAL "POCKETFFT" AND
	NOT quest_qsvt_FFT_BACKEND STREQUAL "FFTW")
	message(FATAL_ERROR
		"installed quest_qsvt package exports unsupported FFT backend "
		"'${quest_qsvt_FFT_BACKEND}'")
endif()

get_target_property(
	quest_qsvt_fft_definitions
	quest_qsvt::qsvt_config
	INTERFACE_COMPILE_DEFINITIONS
)
if(NOT quest_qsvt_fft_definitions)
	message(FATAL_ERROR
		"installed quest_qsvt::qsvt_config has no FFT selector definition")
endif()

set(quest_qsvt_known_fft_definitions
	EIGEN_POCKETFFT_DEFAULT
	EIGEN_FFTW_DEFAULT
	EIGEN_MKL_DEFAULT
	EIGEN_DUCCFFT_DEFAULT
)
set(quest_qsvt_selected_fft_definitions)
foreach(definition IN LISTS quest_qsvt_fft_definitions)
	if(definition IN_LIST quest_qsvt_known_fft_definitions)
		list(APPEND quest_qsvt_selected_fft_definitions "${definition}")
	endif()
endforeach()
list(LENGTH quest_qsvt_selected_fft_definitions quest_qsvt_fft_definition_count)
if(NOT quest_qsvt_fft_definition_count EQUAL 1)
	message(FATAL_ERROR
		"installed quest_qsvt::qsvt_config must export exactly one Eigen FFT "
		"selector; found '${quest_qsvt_selected_fft_definitions}'")
endif()

get_target_property(
	quest_qsvt_fft_links
	quest_qsvt::qsvt_config
	INTERFACE_LINK_LIBRARIES
)
if(NOT quest_qsvt_fft_links)
	set(quest_qsvt_fft_links)
endif()
set(quest_qsvt_fftw_targets
	FFTW3::fftw3
	FFTW3::fftw3f
	FFTW3::fftw3l
)

if(quest_qsvt_FFT_BACKEND STREQUAL "POCKETFFT")
	if(NOT EIGEN_POCKETFFT_DEFAULT IN_LIST quest_qsvt_fft_definitions)
		message(FATAL_ERROR
			"PocketFFT package does not export EIGEN_POCKETFFT_DEFAULT")
	endif()
	foreach(fftw_target IN LISTS quest_qsvt_fftw_targets)
		if(fftw_target IN_LIST quest_qsvt_fft_links)
			message(FATAL_ERROR
				"PocketFFT package unexpectedly links ${fftw_target}")
		endif()
	endforeach()
	set(quest_qsvt_expected_fft_definition
		QUEST_QSVT_CONSUMER_EXPECT_POCKETFFT)
else()
	if(NOT EIGEN_FFTW_DEFAULT IN_LIST quest_qsvt_fft_definitions)
		message(FATAL_ERROR "FFTW package does not export EIGEN_FFTW_DEFAULT")
	endif()
	foreach(fftw_target IN LISTS quest_qsvt_fftw_targets)
		if(NOT TARGET "${fftw_target}")
			message(FATAL_ERROR
				"FFTW package does not provide dependency target ${fftw_target}")
		endif()
		if(NOT fftw_target IN_LIST quest_qsvt_fft_links)
			message(FATAL_ERROR
				"quest_qsvt::qsvt_config does not propagate ${fftw_target}")
		endif()
	endforeach()
	set(quest_qsvt_expected_fft_definition QUEST_QSVT_CONSUMER_EXPECT_FFTW)
endif()

add_executable(qsp_fft_consumer main.cpp interpolation.cpp domain_map.cpp barycentric.cpp)
target_compile_features(qsp_fft_consumer PRIVATE cxx_std_23)
target_compile_definitions(
	qsp_fft_consumer
	PRIVATE "${quest_qsvt_expected_fft_definition}=1"
)
target_link_libraries(
	qsp_fft_consumer
	PRIVATE quest_qsvt::qsp_utils quest_qsvt::utilities
)

get_target_property(qsp_fft_consumer_links qsp_fft_consumer LINK_LIBRARIES)
if(NOT quest_qsvt::utilities IN_LIST qsp_fft_consumer_links)
	message(FATAL_ERROR
		"qsp_fft_consumer must link quest_qsvt::utilities directly")
endif()
