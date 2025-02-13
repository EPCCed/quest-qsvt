add_library(quest)

add_library(rr_qsvt::quest ALIAS quest)
target_link_libraries(quest PRIVATE rr_qsvt_options rr_qsvt_warnings)
target_link_libraries(quest PRIVATE QuEST::QuEST)

target_link_libraries(quest PRIVATE utilities)

target_sources(quest
		PUBLIC
		FILE_SET CXX_MODULES
		FILES quest.ixx
		calculations.ixx
		channels.ixx
		debug.ixx
		decoherence.ixx
		environment.ixx
		initialisations.ixx
		matrices.ixx
		modes.ixx
		operations.ixx
		pauli.ixx
		precision.ixx
		qureg.ixx
		types.ixx
)