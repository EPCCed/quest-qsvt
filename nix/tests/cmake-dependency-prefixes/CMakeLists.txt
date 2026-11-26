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

# The pinned Glaze config requires OpenSSL and exports both imported libraries.
# Resolve it through the same recorded prefixes as the controlled generator.
find_package(glaze CONFIG REQUIRED)
get_target_property(openssl_crypto OpenSSL::Crypto IMPORTED_LOCATION)
get_target_property(openssl_ssl OpenSSL::SSL IMPORTED_LOCATION)
foreach(library IN ITEMS "${openssl_crypto}" "${openssl_ssl}")
    cmake_path(IS_PREFIX EXPECT_OPENSSL_LIBRARY_DIR "${library}" NORMALIZE expected_library)
    if(NOT expected_library)
        message(FATAL_ERROR "Glaze must use the pinned OpenSSL library output")
    endif()
endforeach()

# HPXConfig supplies HPX_ASIO_ROOT and exports Asio::asio to its consumers. Finding
# HPX is insufficient if that target's include directory is not recorded too.
find_package(Asio 1.12.0 REQUIRED MODULE)
get_target_property(asio_includes Asio::asio INTERFACE_INCLUDE_DIRECTORIES)

# The generated campaign link uses fmt::fmt's split library output even though
# its package config is found through the development output.
find_package(fmt 12 CONFIG REQUIRED)
get_target_property(fmt_library fmt::fmt IMPORTED_LOCATION_RELEASE)
cmake_path(IS_PREFIX EXPECT_FMT_LIBRARY_DIR "${fmt_library}" NORMALIZE expected_library)
if(NOT expected_library)
    message(FATAL_ERROR "fmt::fmt must use the pinned fmt library output")
endif()

foreach(discovered IN ITEMS
        "${Hwloc_INCLUDE_DIR}" "${hwloc_library}"
        "${OPENSSL_INCLUDE_DIR}" "${openssl_crypto}" "${openssl_ssl}"
        ${asio_includes} "${fmt_library}")
    set(recorded FALSE)
    foreach(prefix IN LISTS CMAKE_PREFIX_PATH)
        cmake_path(IS_PREFIX prefix "${discovered}" NORMALIZE in_prefix)
        if(in_prefix)
            set(recorded TRUE)
        endif()
    endforeach()
    if(NOT recorded)
        message(SEND_ERROR "Discovered dependency input is outside the recorded prefixes: ${discovered}")
    endif()
endforeach()
