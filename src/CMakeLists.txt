add_subdirectory(quest)
add_subdirectory(utils)
add_subdirectory(qsp_tools)
add_subdirectory(qsvt)

# ---------------------------------------------------------- #

add_executable(qsvt)
target_sources(
		qsvt
		PRIVATE
		main.cpp
)

target_link_libraries(qsvt PRIVATE rr_qsvt::rr_qsvt_options rr_qsvt::rr_qsvt_warnings)
target_link_libraries(qsvt PRIVATE
		qsp_tools
		qsvt_tools
)