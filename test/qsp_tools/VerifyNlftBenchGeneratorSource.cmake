cmake_minimum_required(VERSION 3.25)

if(DEFINED ATTESTED_BUILD AND NOT ATTESTED_BUILD)
    return()
endif()

foreach(required IN ITEMS
        GIT_EXECUTABLE
        SOURCE_DIR
        EXPECTED_COMMIT
        EXPECTED_TREE
        EXPECTED_INVENTORY_SHA256)
    if(NOT DEFINED ${required} OR "${${required}}" STREQUAL "")
        message(FATAL_ERROR "NLFT input-generator source guard lacks ${required}")
    endif()
endforeach()

execute_process(
    COMMAND "${GIT_EXECUTABLE}" rev-parse HEAD
    WORKING_DIRECTORY "${SOURCE_DIR}"
    RESULT_VARIABLE commit_result
    OUTPUT_VARIABLE actual_commit
    OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_QUIET
)
execute_process(
    COMMAND "${GIT_EXECUTABLE}" rev-parse "HEAD^{tree}"
    WORKING_DIRECTORY "${SOURCE_DIR}"
    RESULT_VARIABLE tree_result
    OUTPUT_VARIABLE actual_tree
    OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_QUIET
)
execute_process(
    COMMAND "${GIT_EXECUTABLE}" status --porcelain=v1 --untracked-files=all
    WORKING_DIRECTORY "${SOURCE_DIR}"
    RESULT_VARIABLE status_result
    OUTPUT_VARIABLE source_status
    ERROR_QUIET
)
execute_process(
    COMMAND "${GIT_EXECUTABLE}" ls-tree -r --full-tree HEAD
    WORKING_DIRECTORY "${SOURCE_DIR}"
    RESULT_VARIABLE inventory_result
    OUTPUT_VARIABLE source_inventory
    ERROR_QUIET
)
string(SHA256 actual_inventory_sha256 "${source_inventory}")

if(NOT commit_result EQUAL 0 OR NOT tree_result EQUAL 0 OR
   NOT status_result EQUAL 0 OR NOT inventory_result EQUAL 0)
    message(FATAL_ERROR "NLFT input-generator source identity cannot be inspected")
endif()
if(NOT source_status STREQUAL "")
    message(FATAL_ERROR "NLFT input-generator source is not clean")
endif()
if(NOT actual_commit STREQUAL EXPECTED_COMMIT)
    message(FATAL_ERROR "NLFT input-generator source commit changed after configure")
endif()
if(NOT actual_tree STREQUAL EXPECTED_TREE)
    message(FATAL_ERROR "NLFT input-generator source tree changed after configure")
endif()
if(NOT actual_inventory_sha256 STREQUAL EXPECTED_INVENTORY_SHA256)
    message(FATAL_ERROR
        "NLFT input-generator tracked inventory changed after configure")
endif()
