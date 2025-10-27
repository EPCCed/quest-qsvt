add_library(matrix_formatter INTERFACE)
target_link_libraries(matrix_formatter INTERFACE quest_qsvt_options quest_qsvt_warnings)
target_link_libraries(matrix_formatter INTERFACE qsvt_config)
target_link_libraries(matrix_formatter INTERFACE Eigen3::Eigen)
target_link_libraries(matrix_formatter INTERFACE range-v3::range-v3)
target_link_libraries(matrix_formatter INTERFACE fmt::fmt-header-only)

target_sources(
		matrix_formatter
		INTERFACE
		FILE_SET headers TYPE HEADERS
		BASE_DIRS include
		FILES
			include/formatter.hpp
)

add_library(utilities)

add_library(quest_qsvt::utilities ALIAS utilities)
target_link_libraries(utilities PRIVATE quest_qsvt_options quest_qsvt_warnings)
target_link_libraries(utilities PRIVATE Eigen3::Eigen)
target_link_libraries(utilities PRIVATE range-v3::range-v3)
target_link_libraries(utilities PRIVATE qsvt_config)
target_link_libraries(utilities PRIVATE fmt::fmt-header-only)
target_link_libraries(utilities PRIVATE quest)
target_include_directories(utilities PRIVATE ${POCKETFFT_INCLUDE_DIRS})

target_sources(utilities
		PUBLIC
		FILE_SET cxx_modules TYPE CXX_MODULES
		BASE_DIRS include
		FILES
		include/utilities.ixx
		include/conversion.ixx
		include/dct.ixx
		include/matrices.ixx
)

target_sources(utilities
		PRIVATE
		src/conversion.cpp
)