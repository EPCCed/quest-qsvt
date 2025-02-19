add_library(quest)

add_library(rr_qsvt::quest ALIAS quest)
target_link_libraries(quest PRIVATE rr_qsvt_options rr_qsvt_warnings)
target_link_libraries(quest PRIVATE QuEST::QuEST)
if (OpenMP_FOUND)
	message("Quest built with OpenMP, so we need to link to it as well")
	target_link_libraries(quest PUBLIC OpenMP::OpenMP_CXX)
elseif (MPI_FOUND)
	message("Quest built with OpenMP, so we need to link to it as well")
	target_link_libraries(quest PUBLIC MPI::MPI_CXX)
endif ()

target_link_libraries(quest PRIVATE utilities)

target_sources(quest
		PUBLIC
		FILE_SET cxx_modules TYPE CXX_MODULES
		FILES quest.ixx
		calculations.ixx
		channels.ixx
		debug.ixx
		decoherence.ixx
		eigen.ixx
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

if (OpenMP_FOUND)
	target_link_libraries(quest PUBLIC OpenMP::OpenMP_CXX)
elseif (MPI_FOUND)
	target_link_libraries(quest PUBLIC MPI::MPI_CXX)
endif ()