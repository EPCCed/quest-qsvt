add_subdirectory(utils)
add_subdirectory(qsp_tools/conventions)
add_subdirectory(io)

set(_intervals_supported_compiler OFF)
if(CMAKE_CXX_COMPILER_ID MATCHES "^(GNU|Clang|AppleClang)$")
	set(_intervals_supported_compiler ON)
endif()

option(
	quest_qsvt_ENABLE_INTERVALS
	"Build the strict directed-rounding interval arithmetic target"
	${_intervals_supported_compiler}
)

if(quest_qsvt_ENABLE_INTERVALS)
	add_subdirectory(intervals)
else()
	message(
		STATUS
			"quest_qsvt intervals target disabled; strict directed rounding is not supported by this compiler configuration"
	)
endif()

add_subdirectory(qsp_tools)
add_subdirectory(qsvt_tools)
add_subdirectory(driver)
