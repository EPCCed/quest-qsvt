include(cmake/SystemLink.cmake)
include(CMakeDependentOption)
include(CheckCXXCompilerFlag)

macro(rr_qsvt_supports_sanitizers)
    if(
        (
            CMAKE_CXX_COMPILER_ID MATCHES ".*Clang.*"
            OR CMAKE_CXX_COMPILER_ID MATCHES ".*GNU.*"
        )
        AND NOT WIN32
    )
        set(SUPPORTS_UBSAN OFF)
    else()
        set(SUPPORTS_UBSAN OFF)
    endif()

    if(
        (
            CMAKE_CXX_COMPILER_ID MATCHES ".*Clang.*"
            OR CMAKE_CXX_COMPILER_ID MATCHES ".*GNU.*"
        )
        AND WIN32
    )
        set(SUPPORTS_ASAN OFF)
    else()
        set(SUPPORTS_ASAN ON)
    endif()
endmacro()

macro(rr_qsvt_setup_options)
    option(rr_qsvt_ENABLE_COVERAGE "Enable coverage reporting" OFF)
    cmake_dependent_option(
        rr_qsvt_ENABLE_GLOBAL_HARDENING
        "Attempt to push hardening options to built dependencies"
        ON
        rr_qsvt_ENABLE_HARDENING
        OFF
    )

    rr_qsvt_supports_sanitizers()

    if(NOT PROJECT_IS_TOP_LEVEL OR rr_qsvt_PACKAGING_MAINTAINER_MODE)
        option(rr_qsvt_ENABLE_IPO "Enable IPO/LTO" OFF)
        option(rr_qsvt_WARNINGS_AS_ERRORS "Treat Warnings As Errors" OFF)
        option(rr_qsvt_ENABLE_USER_LINKER "Enable user-selected linker" OFF)
        option(rr_qsvt_ENABLE_SANITIZER_ADDRESS "Enable address sanitizer" OFF)
        option(rr_qsvt_ENABLE_SANITIZER_LEAK "Enable leak sanitizer" OFF)
        option(
            rr_qsvt_ENABLE_SANITIZER_UNDEFINED
            "Enable undefined sanitizer"
            OFF
        )
        option(rr_qsvt_ENABLE_SANITIZER_THREAD "Enable thread sanitizer" OFF)
        option(rr_qsvt_ENABLE_SANITIZER_MEMORY "Enable memory sanitizer" OFF)
        option(rr_qsvt_ENABLE_UNITY_BUILD "Enable unity builds" OFF)
        option(rr_qsvt_ENABLE_CLANG_TIDY "Enable clang-tidy" OFF)
        option(rr_qsvt_ENABLE_CPPCHECK "Enable cpp-check analysis" OFF)
        option(rr_qsvt_ENABLE_PCH "Enable precompiled headers" OFF)
        option(rr_qsvt_ENABLE_CACHE "Enable ccache" OFF)
    else()
        option(rr_qsvt_ENABLE_IPO "Enable IPO/LTO" ON)
        option(rr_qsvt_WARNINGS_AS_ERRORS "Treat Warnings As Errors" OFF)
        option(rr_qsvt_ENABLE_USER_LINKER "Enable user-selected linker" OFF)
        option(
            rr_qsvt_ENABLE_SANITIZER_ADDRESS
            "Enable address sanitizer"
            ${SUPPORTS_ASAN}
        )
        option(rr_qsvt_ENABLE_SANITIZER_LEAK "Enable leak sanitizer" OFF)
        option(
            rr_qsvt_ENABLE_SANITIZER_UNDEFINED
            "Enable undefined sanitizer"
            ${SUPPORTS_UBSAN}
        )
        option(rr_qsvt_ENABLE_SANITIZER_THREAD "Enable thread sanitizer" OFF)
        option(rr_qsvt_ENABLE_SANITIZER_MEMORY "Enable memory sanitizer" OFF)
        option(rr_qsvt_ENABLE_UNITY_BUILD "Enable unity builds" OFF)
        option(rr_qsvt_ENABLE_CLANG_TIDY "Enable clang-tidy" OFF)
        option(rr_qsvt_ENABLE_CPPCHECK "Enable cpp-check analysis" OFF)
        option(rr_qsvt_ENABLE_PCH "Enable precompiled headers" OFF)
        option(rr_qsvt_ENABLE_CACHE "Enable ccache" OFF)
    endif()

    if(NOT PROJECT_IS_TOP_LEVEL)
        mark_as_advanced(
            rr_qsvt_ENABLE_IPO
            rr_qsvt_WARNINGS_AS_ERRORS
            rr_qsvt_ENABLE_USER_LINKER
            rr_qsvt_ENABLE_SANITIZER_ADDRESS
            rr_qsvt_ENABLE_SANITIZER_LEAK
            rr_qsvt_ENABLE_SANITIZER_UNDEFINED
            rr_qsvt_ENABLE_SANITIZER_THREAD
            rr_qsvt_ENABLE_SANITIZER_MEMORY
            rr_qsvt_ENABLE_UNITY_BUILD
            rr_qsvt_ENABLE_CLANG_TIDY
            rr_qsvt_ENABLE_CPPCHECK
            rr_qsvt_ENABLE_COVERAGE
            rr_qsvt_ENABLE_PCH
            rr_qsvt_ENABLE_CACHE
        )
    endif()
endmacro()

macro(rr_qsvt_global_options)
    if(rr_qsvt_ENABLE_IPO)
        include(cmake/InterproceduralOptimization.cmake)
        rr_qsvt_enable_ipo()
    endif()

    rr_qsvt_supports_sanitizers()
endmacro()

macro(rr_qsvt_local_options)
    if(PROJECT_IS_TOP_LEVEL)
        include(cmake/StandardProjectSettings.cmake)
    endif()

    add_library(rr_qsvt_warnings INTERFACE)
    add_library(rr_qsvt_options INTERFACE)

    include(cmake/CompilerWarnings.cmake)
    rr_qsvt_set_project_warnings(
      rr_qsvt_warnings
      ${rr_qsvt_WARNINGS_AS_ERRORS}
      ""
      ""
      ""
      ""
    )

    if(rr_qsvt_ENABLE_USER_LINKER)
        include(cmake/Linker.cmake)
        rr_qsvt_configure_linker(rr_qsvt_options)
    endif()

    include(cmake/Sanitizers.cmake)
    rr_qsvt_enable_sanitizers(
      rr_qsvt_options
      ${rr_qsvt_ENABLE_SANITIZER_ADDRESS}
      ${rr_qsvt_ENABLE_SANITIZER_LEAK}
      ${rr_qsvt_ENABLE_SANITIZER_UNDEFINED}
      ${rr_qsvt_ENABLE_SANITIZER_THREAD}
      ${rr_qsvt_ENABLE_SANITIZER_MEMORY}
    )

    set_target_properties(
        rr_qsvt_options
        PROPERTIES UNITY_BUILD ${rr_qsvt_ENABLE_UNITY_BUILD}
    )

    if(rr_qsvt_ENABLE_PCH)
        target_precompile_headers(
            rr_qsvt_options
            INTERFACE <vector> <string> <utility>
        )
    endif()

    if(rr_qsvt_ENABLE_CACHE)
        include(cmake/Cache.cmake)
        rr_qsvt_enable_cache()
    endif()

    include(cmake/StaticAnalyzers.cmake)
    if(rr_qsvt_ENABLE_CLANG_TIDY)
        rr_qsvt_enable_clang_tidy(rr_qsvt_options ${rr_qsvt_WARNINGS_AS_ERRORS})
    endif()

    if(rr_qsvt_ENABLE_CPPCHECK)
        rr_qsvt_enable_cppcheck(${rr_qsvt_WARNINGS_AS_ERRORS} "" # override cppcheck options
        )
    endif()

    if(rr_qsvt_ENABLE_COVERAGE)
        include(cmake/Tests.cmake)
        rr_qsvt_enable_coverage(rr_qsvt_options)
    endif()

    if(rr_qsvt_WARNINGS_AS_ERRORS)
        check_cxx_compiler_flag("-Wl,--fatal-warnings" LINKER_FATAL_WARNINGS)
        if(LINKER_FATAL_WARNINGS)
            # This is not working consistently, so disabling for now
            # target_link_options(rr_qsvt_options INTERFACE -Wl,--fatal-warnings)
        endif()
    endif()
endmacro()

macro(rr_qsvt_find_dependencies)
    find_package(fmt CONFIG REQUIRED)
    find_package(spdlog CONFIG REQUIRED)

    # Numeric Dependencies
    find_package(Eigen3 CONFIG REQUIRED)
    find_package(spectra CONFIG REQUIRED)
endmacro()
