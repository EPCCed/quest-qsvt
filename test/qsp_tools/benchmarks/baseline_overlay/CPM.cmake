# QuEST-QSVT campaign-only offline compatibility overlay for the immutable 0.3 baseline.
# The historical source includes this file unconditionally. Dependency resolution is
# required to succeed through the explicitly recorded CMAKE_PREFIX_PATH.

function(CPMAddPackage)
  message(FATAL_ERROR
    "Offline NLFT baseline attempted to download a dependency through CPMAddPackage")
endfunction()

# The immutable 0.3 package asked for the component config packages emitted by
# its former package manager. Standard Boost installations expose the same
# header-only components through Boost::headers. Redirect only those four
# historical component lookups; every other missing dependency remains fatal.
find_package(Boost CONFIG REQUIRED COMPONENTS headers)
foreach(_component IN ITEMS mp11 hana multiprecision uuid)
  set(_package "boost_${_component}")
  file(WRITE "${CMAKE_FIND_PACKAGE_REDIRECTS_DIR}/${_package}-config.cmake"
    "if(NOT TARGET Boost::${_component})\n"
    "  add_library(Boost::${_component} INTERFACE IMPORTED)\n"
    "  set_property(TARGET Boost::${_component} PROPERTY INTERFACE_LINK_LIBRARIES Boost::headers)\n"
    "endif()\n"
    "set(${_package}_FOUND TRUE)\n")
endforeach()
