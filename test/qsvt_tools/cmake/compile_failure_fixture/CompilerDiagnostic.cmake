function(compiler_error_contains output expected result)
	set(found FALSE)
	string(REPLACE "\r\n" "\n" normalized_output "${output}")
	string(REPLACE "\r" "\n" normalized_output "${normalized_output}")
	string(ASCII 27 escape)
	string(REGEX REPLACE
		"${escape}\\[[0-?]*[ -/]*[@-~]"
		""
		normalized_output
		"${normalized_output}"
	)
	string(REPLACE "\n" ";" output_lines "${normalized_output}")

	foreach(output_line IN LISTS output_lines)
		string(REGEX MATCH
			"(^|[ \t])((fatal[ \t]+)?error)([ \t]+[A-Za-z]+[0-9]+)?:[ \t]*(.*)$"
			error_match
			"${output_line}"
		)
		if(NOT error_match)
			continue()
		endif()

		set(diagnostic "${CMAKE_MATCH_5}")
		string(REGEX REPLACE
			"[ \t]+\\[[^]]+\\.(vcxproj|proj)\\][ \t]*$"
			""
			diagnostic
			"${diagnostic}"
		)
		string(FIND "${diagnostic}" "${expected}" diagnostic_position)
		if(NOT diagnostic_position EQUAL -1)
			set(found TRUE)
			break()
		endif()
	endforeach()

	set(${result} "${found}" PARENT_SCOPE)
endfunction()
