cmake_minimum_required(VERSION 3.28..4.1)

project(quest_qsvt_nlft_frozen_adapter LANGUAGES CXX)

include(ValidateSha256.cmake)

foreach(required
        QUEST_QSVT_ADAPTER_API
        QUEST_QSVT_ADAPTER_PACKAGE_PREFIX
        QUEST_QSVT_ADAPTER_PACKAGE_VERSION
        QUEST_QSVT_ADAPTER_FFT_BACKEND
        QUEST_QSVT_BENCH_BUILD_IDENTITY_SHA256)
  if(NOT DEFINED ${required} OR "${${required}}" STREQUAL "")
    message(FATAL_ERROR "${required} is required")
  endif()
endforeach()

if(NOT QUEST_QSVT_ADAPTER_API MATCHES "^(0\\.2|0\\.3|0\\.4)$")
  message(FATAL_ERROR "QUEST_QSVT_ADAPTER_API must be 0.2, 0.3, or 0.4")
endif()
if(NOT QUEST_QSVT_ADAPTER_PACKAGE_VERSION STREQUAL
   "${QUEST_QSVT_ADAPTER_API}.0")
  message(FATAL_ERROR "adapter API and package version disagree")
endif()
if(NOT QUEST_QSVT_ADAPTER_FFT_BACKEND STREQUAL "POCKETFFT")
  message(FATAL_ERROR "frozen adapters require the PocketFFT package")
endif()
quest_qsvt_benchmark_require_sha256(
  "${QUEST_QSVT_BENCH_BUILD_IDENTITY_SHA256}" "build identity")

# Resolve the external package first: historical installations also contain
# their former bundled autodiff headers.  All campaign routes must consume the
# same operator-provided dependency.
find_package(autodiff 1.1.2 EXACT CONFIG REQUIRED)

set(quest_qsvt_DIR
    "${QUEST_QSVT_ADAPTER_PACKAGE_PREFIX}/lib/cmake/quest_qsvt"
    CACHE PATH "Exact frozen quest_qsvt package directory" FORCE)
find_package(
  quest_qsvt ${QUEST_QSVT_ADAPTER_PACKAGE_VERSION} EXACT CONFIG REQUIRED
  PATHS "${quest_qsvt_DIR}"
  NO_DEFAULT_PATH)
find_package(CLI11 CONFIG REQUIRED)
find_package(fmt CONFIG REQUIRED)
find_package(glaze CONFIG REQUIRED)

string(REPLACE "." "_" adapter_api_suffix "${QUEST_QSVT_ADAPTER_API}")
set(adapter_source "api_${adapter_api_suffix}.cpp")
if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${adapter_source}")
  message(FATAL_ERROR "missing exact typed adapter source ${adapter_source}")
endif()

add_executable(nlft_bench_frozen_adapter "${adapter_source}")
target_sources(
  nlft_bench_frozen_adapter
  PRIVATE
    FILE_SET neutral_headers
    TYPE HEADERS
    BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/../.."
    FILES
      "${CMAKE_CURRENT_SOURCE_DIR}/../../nlft_bench_contract.hpp"
      "${CMAKE_CURRENT_SOURCE_DIR}/../../nlft_bench_exchange.hpp"
      "${CMAKE_CURRENT_SOURCE_DIR}/../../nlft_bench_glaze.hpp"
      "${CMAKE_CURRENT_SOURCE_DIR}/../../nlft_bench_hash.hpp"
      "${CMAKE_CURRENT_SOURCE_DIR}/../../nlft_bench_file_io.hpp"
      "${CMAKE_CURRENT_SOURCE_DIR}/../../nlft_bench_input_bundle.hpp"
      "${CMAKE_CURRENT_SOURCE_DIR}/../../nlft_bench_measurement.hpp"
      "${CMAKE_CURRENT_SOURCE_DIR}/../../nlft_bench_process.hpp"
      "${CMAKE_CURRENT_SOURCE_DIR}/../../nlft_bench_schema_io.hpp")
target_compile_features(nlft_bench_frozen_adapter PRIVATE cxx_std_23)
get_target_property(
  _external_autodiff_includes
  autodiff::autodiff INTERFACE_INCLUDE_DIRECTORIES)
list(LENGTH _external_autodiff_includes _external_autodiff_include_count)
if(NOT _external_autodiff_include_count EQUAL 1 OR
   NOT IS_ABSOLUTE "${_external_autodiff_includes}")
  message(FATAL_ERROR "operator-provided autodiff include directory is missing")
endif()
# Keep this parent a real directory; symlinking the parent would let compiler
# include-path canonicalization restore precedence to the historical headers.
set(
  _external_autodiff_override
  "${CMAKE_CURRENT_BINARY_DIR}/nlft_bench_external_autodiff_include")
file(MAKE_DIRECTORY "${_external_autodiff_override}")
file(
  CREATE_LINK "${_external_autodiff_includes}/autodiff"
  "${_external_autodiff_override}/autodiff"
  SYMBOLIC RESULT _external_autodiff_link_result)
if(NOT _external_autodiff_link_result STREQUAL "0")
  message(
    FATAL_ERROR
    "cannot create external autodiff include link: ${_external_autodiff_link_result}")
endif()
target_compile_options(
  nlft_bench_frozen_adapter
  BEFORE PRIVATE "-I${_external_autodiff_override}")
target_compile_definitions(
  nlft_bench_frozen_adapter
  PRIVATE
    QUEST_QSVT_BENCH_EXTERNAL_AUTODIFF_OVERRIDE=1
    "QUEST_QSVT_BENCH_BUILD_IDENTITY_SHA256=\"${QUEST_QSVT_BENCH_BUILD_IDENTITY_SHA256}\"")
target_link_libraries(
  nlft_bench_frozen_adapter
  PRIVATE CLI11::CLI11 fmt::fmt-header-only glaze::glaze
          quest_qsvt::qsp_utils)

if(QUEST_QSVT_ADAPTER_API STREQUAL "0.4")
  find_package(OpenMP REQUIRED COMPONENTS CXX)
  target_link_libraries(nlft_bench_frozen_adapter PRIVATE OpenMP::OpenMP_CXX)
elseif(DEFINED OpenMP_CXX_FOUND AND OpenMP_CXX_FOUND)
  message(FATAL_ERROR "serial frozen adapters must not discover OpenMP")
endif()

set_target_properties(
  nlft_bench_frozen_adapter
  PROPERTIES CXX_EXTENSIONS OFF CXX_VISIBILITY_PRESET hidden)
