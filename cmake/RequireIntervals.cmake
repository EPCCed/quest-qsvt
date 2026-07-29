include_guard(GLOBAL)

function(quest_qsvt_require_intervals)
	if(NOT quest_qsvt_ENABLE_INTERVALS)
		message(
			FATAL_ERROR
				"quest_qsvt_ENABLE_INTERVALS=OFF is unsupported: qsp_utils and "
				"qsvt_transforms expose the quest_qsvt::intervals target as a "
				"required public dependency. Making intervals optional requires a "
				"future qsp_utils/transforms component split."
		)
	endif()
endfunction()
