include("${MATCHER}")

function(expect_match label expected output)
	compiler_error_contains("${output}" "${expected}" matched)
	if(NOT matched)
		message(FATAL_ERROR "${label}: expected '${expected}' in compiler error")
	endif()
endfunction()

function(expect_no_match label expected output)
	compiler_error_contains("${output}" "${expected}" matched)
	if(matched)
		message(FATAL_ERROR "${label}: unexpectedly matched '${expected}'")
	endif()
endfunction()

expect_match(
	clang_private
	private
	"/private/tmp/probe.cpp:13:10: error: calling a private constructor"
)
string(ASCII 27 escape)
expect_match(
	clang_colored_private
	private
	"/private/tmp/probe.cpp:13:10: ${escape}[0;1;31merror:${escape}[0m calling a private constructor"
)
expect_match(
	gcc_private
	private
	"/src/probe.cpp:13:10: error: ProjectorHandle constructor is private within this context"
)
expect_no_match(
	path_is_not_diagnostic
	private
	"/private/tmp/probe.cpp:13:10: error: no matching constructor"
)
expect_match(
	msvc_private
	private
	"C:/src/probe.cpp(13): error C2248: cannot access private member [C:/build/probe.vcxproj]"
)
expect_no_match(
	msbuild_suffix_is_not_diagnostic
	private
	"C:/src/probe.cpp(13): error C2664: cannot convert argument [C:/private/build/probe.vcxproj]"
)
expect_match(
	msvc_missing_header
	semantic_view.hpp
	"C:/src/probe.cpp(1): fatal error C1083: Cannot open include file: 'semantic_view.hpp' [C:/build/probe.vcxproj]"
)
expect_no_match(
	warning_is_not_error
	private
	"/private/tmp/probe.cpp:13:10: warning: private constructor is unused"
)
