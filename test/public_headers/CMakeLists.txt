function(quest_qsvt_check_installed_header_set target file_set)
	add_public_header_checks(
		TARGET
		${target}
		FILE_SET
		${file_set}
		CHECK_TARGET
		public_header_checks
	)
endfunction()

quest_qsvt_check_installed_header_set(qsvt_config generated_headers)
quest_qsvt_check_installed_header_set(utilities utils_headers)
quest_qsvt_check_installed_header_set(intervals intervals_headers)
quest_qsvt_check_installed_header_set(
	qsp_phase_conventions
	phase_convention_headers
)
quest_qsvt_check_installed_header_set(qsp_utils qsp_headers)
quest_qsvt_check_installed_header_set(qsp_solver qsp_headers)
quest_qsvt_check_installed_header_set(qsvt_transforms qsvt_headers)
