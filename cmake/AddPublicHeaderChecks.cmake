include_guard(GLOBAL)

function(add_public_header_checks)
	cmake_parse_arguments(
		PARSE_ARGV
		0
		arg
		""
		"TARGET;FILE_SET;CHECK_TARGET"
		""
	)

	if(arg_UNPARSED_ARGUMENTS)
		message(FATAL_ERROR "add_public_header_checks received unexpected arguments: ${arg_UNPARSED_ARGUMENTS}")
	endif()

	foreach(required_argument TARGET FILE_SET CHECK_TARGET)
		if(NOT arg_${required_argument})
			message(FATAL_ERROR "add_public_header_checks requires ${required_argument}")
		endif()
	endforeach()

	if(NOT TARGET "${arg_TARGET}")
		message(FATAL_ERROR "add_public_header_checks target does not exist: ${arg_TARGET}")
	endif()

	get_target_property(public_headers "${arg_TARGET}" "HEADER_SET_${arg_FILE_SET}")
	get_target_property(header_base_directories "${arg_TARGET}" "HEADER_DIRS_${arg_FILE_SET}")
	if(NOT public_headers OR NOT header_base_directories)
		message(FATAL_ERROR "${arg_TARGET} does not define the public header file set ${arg_FILE_SET}")
	endif()

	if(NOT TARGET "${arg_CHECK_TARGET}")
		add_custom_target("${arg_CHECK_TARGET}")
	endif()

	foreach(public_header IN LISTS public_headers)
		cmake_path(
			NORMAL_PATH
			public_header
			OUTPUT_VARIABLE
			normalized_header
		)
		unset(public_include_path)
		foreach(header_base_directory IN LISTS header_base_directories)
			cmake_path(
				NORMAL_PATH
				header_base_directory
				OUTPUT_VARIABLE
				normalized_base_directory
			)
			cmake_path(
				RELATIVE_PATH
				normalized_header
				BASE_DIRECTORY
				"${normalized_base_directory}"
				OUTPUT_VARIABLE
				candidate_include_path
			)
			if(NOT
				 candidate_include_path
				 STREQUAL
				 ".."
				 AND NOT
						 candidate_include_path
						 MATCHES
						 "^\\.\\./"
			)
				set(public_include_path "${candidate_include_path}")
				break()
			endif()
		endforeach()

		if(NOT public_include_path)
			message(FATAL_ERROR "Public header ${public_header} is outside ${arg_FILE_SET}'s base directories")
		endif()

		string(MAKE_C_IDENTIFIER "${arg_TARGET}_${arg_FILE_SET}_${public_include_path}" check_identifier)
		set(object_target "${arg_CHECK_TARGET}_${check_identifier}")
		set(check_source "${CMAKE_CURRENT_BINARY_DIR}/${object_target}.cpp")
		file(
			GENERATE
			OUTPUT "${check_source}"
			CONTENT "#include <${public_include_path}>\n"
		)

		add_library("${object_target}" OBJECT EXCLUDE_FROM_ALL "${check_source}")
		target_link_libraries("${object_target}" PRIVATE "${arg_TARGET}")
		target_compile_options(
			"${object_target}"
			PRIVATE
				$<$<COMPILE_LANG_AND_ID:CXX,Clang,AppleClang>:-Werror=undefined-inline>
		)
		add_dependencies("${arg_CHECK_TARGET}" "${object_target}")
	endforeach()
endfunction()
