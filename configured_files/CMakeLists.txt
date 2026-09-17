# A very simple example of a configured file that might need to be converted to one that is publicly installed in the
# case that you are developing a library
configure_file(config.hpp.in "${CMAKE_BINARY_DIR}/configured_files/include/config/config.hpp" ESCAPE_QUOTES)

add_library(qsvt_config INTERFACE)
add_library(quest_qsvt::qsvt_config ALIAS qsvt_config)
target_link_libraries(qsvt_config INTERFACE quest_qsvt_options quest_qsvt_warnings)

if(quest_qsvt_FFT_BACKEND STREQUAL "POCKETFFT")
	set(QUEST_QSVT_EIGEN_FFT_BACKEND_POCKETFFT 1)
	set(QUEST_QSVT_EIGEN_FFT_BACKEND_FFTW 0)
	target_compile_definitions(qsvt_config INTERFACE EIGEN_POCKETFFT_DEFAULT)
	target_include_directories(
		qsvt_config
		INTERFACE
			$<BUILD_INTERFACE:${POCKETFFT_INCLUDE_DIRS}>
			$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}/quest_qsvt/third_party>
	)
elseif(quest_qsvt_FFT_BACKEND STREQUAL "FFTW")
	set(QUEST_QSVT_EIGEN_FFT_BACKEND_POCKETFFT 0)
	set(QUEST_QSVT_EIGEN_FFT_BACKEND_FFTW 1)
	target_compile_definitions(qsvt_config INTERFACE EIGEN_FFTW_DEFAULT)
	target_link_libraries(
		qsvt_config
		INTERFACE FFTW3::fftw3 FFTW3::fftw3f FFTW3::fftw3l
	)
endif()

if(BLAS_FOUND AND LAPACK_FOUND)
	set(EIGEN_USE_BLAS ON)
	set(EIGEN_USE_LAPACKE ON)
	target_link_libraries(qsvt_config INTERFACE BLAS::BLAS LAPACK::LAPACK)
endif()

configure_file(eigen.hpp.in "${CMAKE_BINARY_DIR}/configured_files/include/config/eigen.hpp")

target_sources(
	qsvt_config
	INTERFACE FILE_SET
						generated_headers
						TYPE
						HEADERS
						BASE_DIRS
						"${CMAKE_BINARY_DIR}/configured_files/include"
						FILES
						"${CMAKE_BINARY_DIR}/configured_files/include/config/config.hpp"
						"${CMAKE_BINARY_DIR}/configured_files/include/config/eigen.hpp"
)
