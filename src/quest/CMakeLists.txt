add_library(quest OBJECT)

add_library(quest_qsvt::quest ALIAS quest)
target_link_libraries(quest PRIVATE quest_qsvt_options quest_qsvt_warnings)
target_link_libraries(quest PUBLIC QuEST::QuEST)

if (OpenMP_FOUND)
    message("Quest built with OpenMP, so we need to link to it as well")
    target_link_libraries(quest PUBLIC OpenMP::OpenMP_CXX)
elseif (MPI_FOUND)
    message("Quest built with OpenMP, so we need to link to it as well")
    target_link_libraries(quest PUBLIC MPI::MPI_CXX)
endif ()

target_sources(quest
        PUBLIC
        FILE_SET cxx_modules TYPE CXX_MODULES
        FILES quest.ixx
        calculations.ixx
        channels.ixx
        debug.ixx
        decoherence.ixx
        environment.ixx
        initialisations.ixx
        matrices.ixx
        modes.ixx
        multiplication.ixx
        operations.ixx
        pauli.ixx
        precision.ixx
        qureg.ixx
        trotterisation.ixx
        types.ixx
)