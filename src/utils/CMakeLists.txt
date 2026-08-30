add_library(utilities)

add_library(quest_qsvt::utilities ALIAS utilities)
set_target_properties(
	utilities
	PROPERTIES CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN YES
)

include(GenerateExportHeader)
set(utilities_generated_include_dir "${CMAKE_CURRENT_BINARY_DIR}/include")
set(utilities_export_header
	"${utilities_generated_include_dir}/utilities_export.hpp"
)
generate_export_header(
	utilities
	BASE_NAME utilities
	EXPORT_FILE_NAME "${utilities_export_header}"
)

target_link_libraries(utilities PUBLIC quest_qsvt_options quest_qsvt_warnings)
target_link_libraries(utilities PUBLIC Eigen3::Eigen)
target_link_libraries(utilities PUBLIC range-v3::range-v3)
target_link_libraries(utilities PUBLIC qsvt_config)
target_link_libraries(utilities PUBLIC fmt::fmt-header-only)

target_sources(
	utilities
	PUBLIC FILE_SET
						utils_headers
						TYPE
						HEADERS
						BASE_DIRS
						include "${utilities_generated_include_dir}"
						FILES
						"${utilities_export_header}"
						include/formatter.hpp
						include/matrices.hpp
						include/utilities.hpp
						include/dct.hpp
						include/fft_lifecycle.hpp
						include/native_floating_environment.hpp
)

target_sources(utilities PRIVATE src/fft_lifecycle.cpp)

if(MPI_FOUND)
	target_link_libraries(utilities PUBLIC MPI::MPI_CXX)
endif()

if(quest_qsvt_ENABLE_QUEST)
add_library(convert)

add_library(quest_qsvt::convert ALIAS convert)
target_link_libraries(convert PRIVATE quest_qsvt_options quest_qsvt_warnings)
target_link_libraries(convert PUBLIC Eigen3::Eigen)
target_link_libraries(convert PRIVATE QuEST::QuEST)
target_link_libraries(convert PUBLIC range-v3::range-v3)
target_link_libraries(convert PUBLIC qsvt_config)

target_sources(
	convert
	PUBLIC FILE_SET
				 utils_headers
				 TYPE
				 HEADERS
				 BASE_DIRS
				 include
				 FILES
				 include/conversion.hpp
)

target_sources(convert PRIVATE src/conversion.cpp)
endif()
