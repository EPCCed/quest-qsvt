add_library(intervals)

add_library(quest_qsvt::intervals ALIAS intervals)
target_link_libraries(
	intervals
	PUBLIC fmt::fmt-header-only
	PRIVATE quest_qsvt_options quest_qsvt_warnings
)
target_compile_features(intervals PUBLIC cxx_std_23)

if(CMAKE_CXX_COMPILER_ID MATCHES "^(GNU|Clang|AppleClang)$")
	target_compile_options(intervals PUBLIC -frounding-math)
else()
	message(
		FATAL_ERROR
			"quest_qsvt intervals requires strict directed-rounding support. "
			"Supported CXX compiler IDs are GNU, Clang, and AppleClang."
	)
endif()

target_sources(
	intervals
	PUBLIC FILE_SET
				 intervals_headers
				 TYPE
				 HEADERS
				 BASE_DIRS
				 include
				 FILES
				 include/intervals.hpp
	PRIVATE src/intervals.cpp
)
