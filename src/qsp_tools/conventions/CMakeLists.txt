add_library(qsp_phase_conventions INTERFACE)
add_library(quest_qsvt::qsp_phase_conventions ALIAS qsp_phase_conventions)

target_link_libraries(
	qsp_phase_conventions
	INTERFACE quest_qsvt_options quest_qsvt_warnings
)

target_sources(
	qsp_phase_conventions
	INTERFACE FILE_SET
	          phase_convention_headers
	          TYPE
	          HEADERS
	          BASE_DIRS
	          include
	          FILES
	          include/qsp_phase_convention.hpp
)
