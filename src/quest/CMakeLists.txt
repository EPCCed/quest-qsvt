add_library(quest)

add_library(rr_qsvt::quest ALIAS quest)
target_link_libraries(quest PRIVATE rr_qsvt_options rr_qsvt_warnings)
target_link_libraries(quest PRIVATE QuEST::QuEST)

target_link_libraries(quest PRIVATE utilities)

target_sources(quest
		PUBLIC
		FILE_SET rr_qsvt_module TYPE CXX_MODULES
		FILES quest.ixx
			  types.ixx
		      precision.ixx
		      pauli.ixx
		      matrices.ixx
)