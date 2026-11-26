cmake_minimum_required(VERSION 3.25)
project(cmake_dependency_prefixes LANGUAGES NONE)

# The recorded prefix list must work without setup hooks or host search paths.
set(CMAKE_FIND_USE_CMAKE_ENVIRONMENT_PATH OFF)
set(CMAKE_FIND_USE_SYSTEM_ENVIRONMENT_PATH OFF)
set(CMAKE_FIND_USE_CMAKE_SYSTEM_PATH OFF)
set(CMAKE_FIND_USE_PACKAGE_REGISTRY OFF)
set(CMAKE_FIND_USE_SYSTEM_PACKAGE_REGISTRY OFF)
list(APPEND CMAKE_MODULE_PATH "${HPX_DIR}")

# HPXConfig supplies Hwloc_ROOT as the development output. Exercise the same
# installed find module, including its search for the separate library output.
find_package(Hwloc REQUIRED MODULE)
get_target_property(hwloc_library Hwloc::hwloc INTERFACE_LINK_LIBRARIES)
cmake_path(IS_PREFIX EXPECT_HWLOC_LIBRARY_DIR "${hwloc_library}" NORMALIZE expected_library)
if(NOT expected_library)
    message(FATAL_ERROR "Hwloc::hwloc must use the pinned hwloc library output")
endif()

foreach(discovered IN ITEMS "${Hwloc_INCLUDE_DIR}" "${hwloc_library}")
    set(recorded FALSE)
    foreach(prefix IN LISTS CMAKE_PREFIX_PATH)
        cmake_path(IS_PREFIX prefix "${discovered}" NORMALIZE in_prefix)
        if(in_prefix)
            set(recorded TRUE)
        endif()
    endforeach()
    if(NOT recorded)
        message(FATAL_ERROR "Discovered hwloc input is outside the recorded prefixes: ${discovered}")
    endif()
endforeach()
