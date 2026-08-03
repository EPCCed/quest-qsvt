include(cmake/TestTargetInfrastructure.cmake)

add_subdirectory(support)
add_subdirectory(circuit)
add_subdirectory(encoding)
add_subdirectory(pauli)

if(quest_qsvt_ENABLE_QUEST)
	add_subdirectory(executor)
	add_subdirectory(transforms)
	add_subdirectory(hadamard)
	if(quest_qsvt_ENABLE_BENCHMARKS)
		add_subdirectory(benchmarks)
	endif()
endif()

add_subdirectory(cmake)
include(cmake/TestLayoutContract.cmake)
