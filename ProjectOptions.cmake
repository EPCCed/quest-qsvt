include(cmake/SystemLink.cmake)
include(CMakeDependentOption)
include(CheckCXXCompilerFlag)
include(cmake/CPM.cmake)
include(cmake/CheckHpxGraphExecution.cmake)
include(cmake/RequireIntervals.cmake)

macro(quest_qsvt_supports_sanitizers)
    if (
    (
            CMAKE_CXX_COMPILER_ID MATCHES ".*Clang.*"
            OR CMAKE_CXX_COMPILER_ID MATCHES ".*GNU.*"
    )
            AND NOT WIN32
    )
        set(SUPPORTS_UBSAN OFF)
    else ()
        set(SUPPORTS_UBSAN OFF)
    endif ()

    if (
    (
            CMAKE_CXX_COMPILER_ID MATCHES ".*Clang.*"
            OR CMAKE_CXX_COMPILER_ID MATCHES ".*GNU.*"
    )
            AND WIN32
    )
        set(SUPPORTS_ASAN OFF)
    else ()
        set(SUPPORTS_ASAN ON)
    endif ()
endmacro()

macro(quest_qsvt_setup_options)
    set(
            quest_qsvt_FFT_BACKEND
            "POCKETFFT"
            CACHE STRING
            "Eigen FFT backend used by QSP transforms (POCKETFFT or FFTW)"
    )
    set_property(
            CACHE quest_qsvt_FFT_BACKEND
            PROPERTY STRINGS POCKETFFT FFTW
    )
    set(quest_qsvt_supported_fft_backends POCKETFFT FFTW)
    if (NOT quest_qsvt_FFT_BACKEND IN_LIST quest_qsvt_supported_fft_backends)
        message(
                FATAL_ERROR
                "Invalid quest_qsvt_FFT_BACKEND='${quest_qsvt_FFT_BACKEND}'. "
                "Supported values are POCKETFFT and FFTW."
        )
    endif ()

    option(quest_qsvt_ENABLE_COVERAGE "Enable coverage reporting" OFF)
    option(
            quest_qsvt_ENABLE_CALIPER_PROFILING
            "Build Caliper-instrumented QSP graph profiling tools"
            OFF
    )
    cmake_dependent_option(
            quest_qsvt_ENABLE_GLOBAL_HARDENING
            "Attempt to push hardening options to built dependencies"
            ON
            quest_qsvt_ENABLE_HARDENING
            OFF
    )

    quest_qsvt_supports_sanitizers()
    option(quest_qsvt_FETCH_DEPS "Enable cmake to fetch dependencies" OFF)
    option(
            quest_qsvt_ENABLE_QUEST
            "Build QuEST execution, diagnostics, Hadamard workflows, and drivers"
            ON
    )
    option(
            quest_qsvt_ENABLE_INTERVALS
            "Build the required strict directed-rounding dependency for qsp_utils and qsvt_transforms"
            ON
    )
    quest_qsvt_require_intervals()
    cmake_dependent_option(
            quest_qsvt_ENABLE_BENCHMARKS
            "Build opt-in circuit construction and execution benchmarks"
            OFF
            quest_qsvt_ENABLE_QUEST
            OFF
    )
    cmake_dependent_option(
            quest_qsvt_ENABLE_MPI_TESTS
            "Build the opt-in two-rank QuEST executor acceptance test"
            OFF
            quest_qsvt_ENABLE_QUEST
            OFF
    )
    if (PROJECT_IS_TOP_LEVEL)
        option(quest_qsvt_ENABLE_INSTALL "Enable cmake to generated install targets" ON)
    else ()
        option(quest_qsvt_ENABLE_INSTALL "Enable cmake to generated install targets" OFF)
    endif ()
    if (NOT PROJECT_IS_TOP_LEVEL OR quest_qsvt_PACKAGING_MAINTAINER_MODE)
        option(quest_qsvt_ENABLE_IPO "Enable IPO/LTO" OFF)
        option(quest_qsvt_WARNINGS_AS_ERRORS "Treat Warnings As Errors" OFF)
        option(quest_qsvt_ENABLE_USER_LINKER "Enable user-selected linker" OFF)
        option(quest_qsvt_ENABLE_SANITIZER_ADDRESS "Enable address sanitizer" OFF)
        option(quest_qsvt_ENABLE_SANITIZER_LEAK "Enable leak sanitizer" OFF)
        option(
                quest_qsvt_ENABLE_SANITIZER_UNDEFINED
                "Enable undefined sanitizer"
                OFF
        )
        option(quest_qsvt_ENABLE_SANITIZER_THREAD "Enable thread sanitizer" OFF)
        option(quest_qsvt_ENABLE_SANITIZER_MEMORY "Enable memory sanitizer" OFF)
        option(quest_qsvt_ENABLE_UNITY_BUILD "Enable unity builds" OFF)
        option(quest_qsvt_ENABLE_CLANG_TIDY "Enable clang-tidy" OFF)
        option(quest_qsvt_ENABLE_CPPCHECK "Enable cpp-check analysis" OFF)
        option(quest_qsvt_ENABLE_PCH "Enable precompiled headers" OFF)
        option(quest_qsvt_ENABLE_CACHE "Enable ccache" OFF)
        option(quest_qsvt_ENABLE_DOCS "Enable documentation" OFF)
    else ()
        option(quest_qsvt_ENABLE_IPO "Enable IPO/LTO" OFF)
        option(quest_qsvt_WARNINGS_AS_ERRORS "Treat Warnings As Errors" OFF)
        option(quest_qsvt_ENABLE_USER_LINKER "Enable user-selected linker" OFF)
        option(
                quest_qsvt_ENABLE_SANITIZER_ADDRESS
                "Enable address sanitizer"
                OFF #${SUPPORTS_ASAN}
        )
        option(quest_qsvt_ENABLE_SANITIZER_LEAK "Enable leak sanitizer" OFF)
        option(
                quest_qsvt_ENABLE_SANITIZER_UNDEFINED
                "Enable undefined sanitizer"
                OFF #${SUPPORTS_UBSAN}
        )
        option(quest_qsvt_ENABLE_SANITIZER_THREAD "Enable thread sanitizer" OFF)
        option(quest_qsvt_ENABLE_SANITIZER_MEMORY "Enable memory sanitizer" OFF)
        option(quest_qsvt_ENABLE_UNITY_BUILD "Enable unity builds" OFF)
        option(quest_qsvt_ENABLE_CLANG_TIDY "Enable clang-tidy" OFF)
        option(quest_qsvt_ENABLE_CPPCHECK "Enable cpp-check analysis" OFF)
        option(quest_qsvt_ENABLE_PCH "Enable precompiled headers" OFF)
        option(quest_qsvt_ENABLE_CACHE "Enable ccache" OFF)
        option(quest_qsvt_ENABLE_DOCS "Enable documentation" OFF)
    endif ()

    if (NOT PROJECT_IS_TOP_LEVEL)
        mark_as_advanced(
                quest_qsvt_ENABLE_IPO
                quest_qsvt_WARNINGS_AS_ERRORS
                quest_qsvt_ENABLE_USER_LINKER
                quest_qsvt_ENABLE_SANITIZER_ADDRESS
                quest_qsvt_ENABLE_SANITIZER_LEAK
                quest_qsvt_ENABLE_SANITIZER_UNDEFINED
                quest_qsvt_ENABLE_SANITIZER_THREAD
                quest_qsvt_ENABLE_SANITIZER_MEMORY
                quest_qsvt_ENABLE_UNITY_BUILD
                quest_qsvt_ENABLE_CLANG_TIDY
                quest_qsvt_ENABLE_CPPCHECK
                quest_qsvt_ENABLE_COVERAGE
                quest_qsvt_ENABLE_PCH
                quest_qsvt_ENABLE_CACHE
        )
    endif ()
endmacro()

macro(quest_qsvt_global_options)
    if (quest_qsvt_ENABLE_IPO)
        include(cmake/InterproceduralOptimization.cmake)
        quest_qsvt_enable_ipo()
    endif ()

    quest_qsvt_supports_sanitizers()
endmacro()

macro(quest_qsvt_local_options)
    if (PROJECT_IS_TOP_LEVEL)
        include(cmake/StandardProjectSettings.cmake)
    endif ()

    add_library(quest_qsvt_warnings INTERFACE)
    add_library(quest_qsvt_options INTERFACE)

    include(cmake/CompilerWarnings.cmake)
    quest_qsvt_set_project_warnings(
            quest_qsvt_warnings
            ${quest_qsvt_WARNINGS_AS_ERRORS}
            ""
            ""
            ""
            ""
    )

    if (quest_qsvt_ENABLE_USER_LINKER)
        include(cmake/Linker.cmake)
        quest_qsvt_configure_linker(quest_qsvt_options)
    endif ()

    include(cmake/Sanitizers.cmake)
    quest_qsvt_enable_sanitizers(
            quest_qsvt_options
            ${quest_qsvt_ENABLE_SANITIZER_ADDRESS}
            ${quest_qsvt_ENABLE_SANITIZER_LEAK}
            ${quest_qsvt_ENABLE_SANITIZER_UNDEFINED}
            ${quest_qsvt_ENABLE_SANITIZER_THREAD}
            ${quest_qsvt_ENABLE_SANITIZER_MEMORY}
    )

    set_target_properties(
            quest_qsvt_options
            PROPERTIES UNITY_BUILD ${quest_qsvt_ENABLE_UNITY_BUILD}
    )

    if (quest_qsvt_ENABLE_PCH)
        target_precompile_headers(
                quest_qsvt_options
                INTERFACE <vector> <string> <utility>
        )
    endif ()

    if (quest_qsvt_ENABLE_CACHE)
        include(cmake/Cache.cmake)
        quest_qsvt_enable_cache()
    endif ()

    include(cmake/StaticAnalyzers.cmake)
    if (quest_qsvt_ENABLE_CLANG_TIDY)
        quest_qsvt_enable_clang_tidy(quest_qsvt_options ${quest_qsvt_WARNINGS_AS_ERRORS})
    endif ()

    if (quest_qsvt_ENABLE_CPPCHECK)
        quest_qsvt_enable_cppcheck(${quest_qsvt_WARNINGS_AS_ERRORS} "" # override cppcheck options
        )
    endif ()

    if (quest_qsvt_ENABLE_COVERAGE)
        include(cmake/Tests.cmake)
        quest_qsvt_enable_coverage(quest_qsvt_options)
    endif ()

    if (quest_qsvt_WARNINGS_AS_ERRORS)
        check_cxx_compiler_flag("-Wl,--fatal-warnings" LINKER_FATAL_WARNINGS)
        if (LINKER_FATAL_WARNINGS)
            # This is not working consistently, so disabling for now
            # target_link_options(quest_qsvt_options INTERFACE -Wl,--fatal-warnings)
        endif ()
    endif ()

    include(CheckCXXSymbolExists)
    if (cxx_std_20 IN_LIST CMAKE_CXX_COMPILE_FEATURES)
        set(header version)
    else ()
        set(header ciso646)
    endif ()

    check_cxx_symbol_exists(_LIBCPP_VERSION ${header} LIBCPP)
    if (LIBCPP)
        if (CMAKE_BUILD_TYPE STREQUAL "Debug")
            target_compile_definitions(quest_qsvt_options INTERFACE _LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_FAST)
        endif ()
    endif ()

endmacro()

macro(quest_qsvt_find_dependencies)
    include(CMakePrintHelpers)
    set(external_libraries
            extern/autodiff/lib/cmake/autodiff
            extern/h5pp/lib/cmake/h5pp
    )
    foreach (lib_path ${external_libraries})
        set(CMAKE_PREFIX_PATH ${CMAKE_PREFIX_PATH};${CMAKE_SOURCE_DIR}/${lib_path})
    endforeach ()

    cmake_print_variables(CMAKE_PREFIX_PATH)

    find_package(OpenMP COMPONENTS CXX)
    find_package(MPI QUIET COMPONENTS CXX)

    # autodiff
    find_package(autodiff CONFIG REQUIRED)

    # {fmt}
    find_package(fmt CONFIG QUIET)
    if ((NOT fmt_FOUND) AND quest_qsvt_FETCH_DEPS)
        CPMAddPackage(
                URI "gh:fmtlib/fmt#12.0.0"
        )
    else ()
        find_package(fmt CONFIG REQUIRED)
    endif ()

    # spdlog
    find_package(spdlog CONFIG QUIET)
    if ((NOT spdlog_FOUND) AND quest_qsvt_FETCH_DEPS)
        CPMAddPackage(
                URI "gh:gabime/spdlog@1.16.0"
                OPTIONS "SPDLOG_FMT_EXTERNAL_HO ON"
        )
    else ()
        find_package(spdlog CONFIG REQUIRED)
    endif ()


    # range-v3
    find_package(range-v3 CONFIG REQUIRED)

    # Numeric Dependencies
    find_package(Eigen3 CONFIG REQUIRED)
    find_package(Boost CONFIG REQUIRED COMPONENTS headers mp11 hana multiprecision uuid)

    # HPX types are part of the installed executor-aware API contract.
    find_package(HPX 1.11 CONFIG REQUIRED)
    quest_qsvt_check_hpx_graph_execution()

    # Profiling is optional and remains a concrete observer at the driver edge;
    # it does not change the statically dispatched numerical API.
    if (quest_qsvt_ENABLE_CALIPER_PROFILING)
        find_package(caliper CONFIG QUIET)
        if (NOT TARGET caliper)
            message(
                    FATAL_ERROR
                    "quest_qsvt_ENABLE_CALIPER_PROFILING=ON requires a usable "
                    "Caliper package providing the 'caliper' CMake target"
            )
        endif ()
    endif ()

    if (quest_qsvt_ENABLE_QUEST)
        # The real executor and consumer targets are the compatibility authority;
        # QuEST's development 4.3 API still reports 4.2.0 package metadata.
        find_package(QuEST CONFIG REQUIRED)
    endif ()

    # glaze
    find_package(glaze REQUIRED)

    if (quest_qsvt_FFT_BACKEND STREQUAL "POCKETFFT")
        find_path(POCKETFFT_INCLUDE_DIRS "pocketfft_hdronly.h" REQUIRED)
    elseif (quest_qsvt_FFT_BACKEND STREQUAL "FFTW")
        find_package(FFTW3 CONFIG REQUIRED)
        find_package(FFTW3f CONFIG REQUIRED)
        find_package(FFTW3l CONFIG REQUIRED)
    endif ()

    # BLAS/LAPACK
    if (OFF)
        find_package(BLAS)
        find_package(LAPACK)
    endif ()
endmacro()

macro(quest_qsvt_find_io_dependencies)
    find_package(HDF5 REQUIRED)
    find_package(h5pp REQUIRED)
endmacro()
