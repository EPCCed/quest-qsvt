add_library(intervals)

add_library(quest_qsvt::intervals ALIAS intervals)
target_link_libraries(intervals PRIVATE quest_qsvt_options quest_qsvt_warnings)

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
