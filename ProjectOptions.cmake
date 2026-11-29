include(CMakeDependentOption)

macro(quest_qsvt_setup_options)
    set(
            quest_qsvt_FFT_BACKEND
            "POCKETFFT"
            CACHE STRING
            "Eigen FFT backend used by QSP transforms (POCKETFFT or FFTW)"
    )
    set_property(CACHE quest_qsvt_FFT_BACKEND PROPERTY STRINGS POCKETFFT FFTW)
    if (NOT quest_qsvt_FFT_BACKEND MATCHES "^(POCKETFFT|FFTW)$")
        message(FATAL_ERROR
                "Invalid quest_qsvt_FFT_BACKEND='${quest_qsvt_FFT_BACKEND}'. "
                "Supported values are POCKETFFT and FFTW.")
    endif ()

    option(
            quest_qsvt_ENABLE_QUEST
            "Build QuEST execution, diagnostics, Hadamard workflows, and drivers"
            ON
    )
    cmake_dependent_option(
            quest_qsvt_ENABLE_MPI_TESTS
            "Build the two-rank QuEST executor test"
            OFF
            quest_qsvt_ENABLE_QUEST
            OFF
    )
    option(
            quest_qsvt_ENABLE_CALIPER_PROFILING
            "Build Caliper-instrumented QSP graph profiling tools"
            OFF
    )
    option(quest_qsvt_ENABLE_INSTALL "Generate install and package rules" ${PROJECT_IS_TOP_LEVEL})
    option(quest_qsvt_ENABLE_DOCS "Generate Doxygen documentation" OFF)

    # Build-tuning options.
    option(
            quest_qsvt_REDUCE_DEBUG_INFO
            "Use minimal debug info (-g1 / -gline-tables-only) for tests and generated instantiation TUs in Debug/RelWithDebInfo builds"
            OFF
    )
    option(
            quest_qsvt_ENABLE_SPLIT_DWARF
            "Emit split DWARF (.dwo) debug info (-gsplit-dwarf) for Debug/RelWithDebInfo builds on GNU/Clang"
            OFF
    )
    set(
            quest_qsvt_TEMPLATE_TEST_COMPILE_JOBS
            "4"
            CACHE STRING
            "Maximum concurrent Ninja compile jobs for template-heavy QSP code"
    )
    if (NOT quest_qsvt_TEMPLATE_TEST_COMPILE_JOBS MATCHES "^[1-9][0-9]?[0-9]?[0-9]?$")
        message(FATAL_ERROR
                "quest_qsvt_TEMPLATE_TEST_COMPILE_JOBS must be an integer from 1 to 9999; "
                "got '${quest_qsvt_TEMPLATE_TEST_COMPILE_JOBS}'")
    endif ()

    # Developer and analysis options.
    set(quest_qsvt_developer_options
            ENABLE_IPO "Enable IPO/LTO"
            WARNINGS_AS_ERRORS "Treat warnings as errors"
            ENABLE_USER_LINKER "Enable the user-selected linker"
            ENABLE_SANITIZER_ADDRESS "Enable AddressSanitizer"
            ENABLE_SANITIZER_LEAK "Enable LeakSanitizer"
            ENABLE_SANITIZER_UNDEFINED "Enable UndefinedBehaviorSanitizer"
            ENABLE_SANITIZER_THREAD "Enable ThreadSanitizer"
            ENABLE_SANITIZER_MEMORY "Enable MemorySanitizer"
            ENABLE_UNITY_BUILD "Enable unity builds"
            ENABLE_CLANG_TIDY "Run clang-tidy during compilation"
            ENABLE_CPPCHECK "Run cppcheck during compilation"
            ENABLE_COVERAGE "Enable coverage instrumentation"
            ENABLE_PCH "Enable precompiled headers"
            ENABLE_CACHE "Enable a compiler cache (ccache or sccache)"
    )
    list(LENGTH quest_qsvt_developer_options quest_qsvt_developer_option_count)
    math(EXPR quest_qsvt_developer_option_last "${quest_qsvt_developer_option_count} - 1")
    foreach (index RANGE 0 ${quest_qsvt_developer_option_last} 2)
        math(EXPR description_index "${index} + 1")
        list(GET quest_qsvt_developer_options ${index} name)
        list(GET quest_qsvt_developer_options ${description_index} description)
        option(quest_qsvt_${name} "${description}" OFF)
        if (NOT PROJECT_IS_TOP_LEVEL)
            mark_as_advanced(quest_qsvt_${name})
        endif ()
    endforeach ()
    if (NOT PROJECT_IS_TOP_LEVEL)
        mark_as_advanced(quest_qsvt_REDUCE_DEBUG_INFO quest_qsvt_ENABLE_SPLIT_DWARF)
    endif ()
endmacro()

macro(quest_qsvt_global_options)
    if (quest_qsvt_ENABLE_IPO)
        include(cmake/InterproceduralOptimization.cmake)
        quest_qsvt_enable_ipo()
    endif ()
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

    include(CheckCXXSymbolExists)
    check_cxx_symbol_exists(_LIBCPP_VERSION version LIBCPP)
    if (LIBCPP)
        if (CMAKE_BUILD_TYPE STREQUAL "Debug")
            target_compile_definitions(quest_qsvt_options INTERFACE _LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_FAST)
        endif ()
    endif ()

endmacro()

macro(quest_qsvt_find_dependencies)
    find_package(OpenMP COMPONENTS CXX)

    find_package(autodiff 1.1.2 EXACT CONFIG REQUIRED)
    find_package(fmt 12 CONFIG REQUIRED)
    find_package(spdlog 1.16 CONFIG REQUIRED)
    find_package(range-v3 0.12.0 CONFIG REQUIRED)
    find_package(Eigen3 5.0.1 CONFIG REQUIRED)

    find_package(Boost 1.90 CONFIG REQUIRED COMPONENTS headers)

    # HPX types are part of the installed executor-aware API contract.
    find_package(HPX 2.0 CONFIG REQUIRED)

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
        # MPI follows the QuEST package: an MPI-enabled QuEST discovers its own
        # implementation, and only then do the drivers link it. A single-process
        # QuEST never picks up an unrelated host MPI (whose include directory
        # may also carry incompatible HDF5 headers).
        if (TARGET MPI::MPI_CXX OR quest_qsvt_ENABLE_MPI_TESTS)
            find_package(MPI REQUIRED COMPONENTS CXX)
        endif ()
    endif ()

    # glaze
    find_package(glaze CONFIG REQUIRED)

    if (quest_qsvt_FFT_BACKEND STREQUAL "POCKETFFT")
        find_path(POCKETFFT_INCLUDE_DIRS "pocketfft_hdronly.h" REQUIRED)
    elseif (quest_qsvt_FFT_BACKEND STREQUAL "FFTW")
        find_package(FFTW3 CONFIG REQUIRED)
        find_package(FFTW3f CONFIG REQUIRED HINTS "${FFTW3_DIR}" PATH_SUFFIXES lib/cmake/fftw3 lib64/cmake/fftw3)
        find_package(FFTW3l CONFIG REQUIRED HINTS "${FFTW3_DIR}" PATH_SUFFIXES lib/cmake/fftw3 lib64/cmake/fftw3)
        include("${PROJECT_SOURCE_DIR}/cmake/QuESTQsvtFFTWTargets.cmake")
        quest_qsvt_import_fftw_targets()
    endif ()

endmacro()

macro(quest_qsvt_find_io_dependencies)
    find_package(HDF5 REQUIRED COMPONENTS C HL)
    # h5pp ships fallback Find modules for Eigen, fmt, and spdlog. Prefer the
    # standard package configs for its transitive dependency lookups as well as
    # for this project's direct dependencies.
    block(SCOPE_FOR VARIABLES)
        set(CMAKE_FIND_PACKAGE_PREFER_CONFIG ON)
        find_package(h5pp 1.11.3 EXACT CONFIG REQUIRED)
    endblock()
endmacro()
