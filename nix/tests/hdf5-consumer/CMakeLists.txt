cmake_minimum_required(VERSION 3.28)
project(hdf5_installed_consumer LANGUAGES C CXX)

find_package(HDF5 CONFIG REQUIRED COMPONENTS C HL)
if(NOT TARGET hdf5-shared OR NOT TARGET hdf5_hl-shared)
  message(FATAL_ERROR "HDF5's installed C and HL targets are unavailable")
endif()
if(NOT TARGET libaec::sz-shared OR NOT TARGET libaec::aec-shared)
  message(FATAL_ERROR "HDF5's installed config did not load its libaec dependencies")
endif()

add_executable(hdf5_consumer main.c)
target_link_libraries(hdf5_consumer PRIVATE hdf5_hl-shared hdf5-shared)
enable_testing()
add_test(NAME hdf5.consumer COMMAND hdf5_consumer)

# Match the project's IO discovery policy and exercise h5pp's installed find
# modules as well as HDF5's own exports.
set(CMAKE_FIND_PACKAGE_PREFER_CONFIG ON)
find_package(h5pp CONFIG REQUIRED)
add_executable(h5pp_consumer h5pp.cpp)
target_compile_features(h5pp_consumer PRIVATE cxx_std_23)
target_link_libraries(h5pp_consumer PRIVATE h5pp::h5pp)
add_test(NAME h5pp.consumer COMMAND h5pp_consumer)
install(TARGETS hdf5_consumer h5pp_consumer RUNTIME DESTINATION bin)
