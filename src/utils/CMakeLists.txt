add_library(utilities)

add_library(quest_qsvt::utilities ALIAS utilities)
target_link_libraries(utilities INTERFACE quest_qsvt_options quest_qsvt_warnings)
target_link_libraries(utilities INTERFACE Eigen3::Eigen)
target_link_libraries(utilities INTERFACE range-v3::range-v3)
target_link_libraries(utilities INTERFACE qsvt_config)
target_link_libraries(utilities INTERFACE fmt::fmt-header-only)
target_include_directories(utilities INTERFACE ${POCKETFFT_INCLUDE_DIRS})

target_sources(utilities
		PUBLIC
		FILE_SET cxx_modules TYPE CXX_MODULES
		BASE_DIRS include
		FILES
		include/utilities.ixx
		include/conversion.ixx
		include/dct.ixx
		include/formatter.ixx
		include/matrices.ixx
)

target_sources(utilities
		PRIVATE
		src/conversion.cpp
)