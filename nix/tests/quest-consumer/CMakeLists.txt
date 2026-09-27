cmake_minimum_required(VERSION 3.28)
project(quest_installed_consumer LANGUAGES CXX)

foreach(feature IN ITEMS MPI SUBCOMM CUDA CUQUANTUM)
  option(EXPECT_${feature} "Expect QuEST ${feature} support" OFF)
endforeach()

if(EXPECT_SUBCOMM AND NOT EXPECT_MPI)
  message(FATAL_ERROR "Subcommunicator support requires MPI support")
endif()
if(EXPECT_CUQUANTUM AND NOT EXPECT_CUDA)
  message(FATAL_ERROR "cuQuantum support requires CUDA support")
endif()

find_package(QuEST CONFIG REQUIRED)
include(CTest)

add_executable(quest_feature_contract feature_contract.cpp)
target_compile_features(quest_feature_contract PRIVATE cxx_std_17)
target_link_libraries(quest_feature_contract PRIVATE QuEST::QuEST)
foreach(feature IN ITEMS MPI SUBCOMM CUDA CUQUANTUM)
  if(EXPECT_${feature})
    target_compile_definitions(quest_feature_contract PRIVATE EXPECT_${feature}=1)
  else()
    target_compile_definitions(quest_feature_contract PRIVATE EXPECT_${feature}=0)
  endif()
endforeach()
add_test(NAME quest.feature_contract COMMAND quest_feature_contract)

add_executable(quest_cpu_smoke cpu_smoke.cpp)
target_compile_features(quest_cpu_smoke PRIVATE cxx_std_17)
target_link_libraries(quest_cpu_smoke PRIVATE QuEST::QuEST)
add_test(NAME quest.cpu_smoke COMMAND quest_cpu_smoke)
install(TARGETS quest_feature_contract quest_cpu_smoke RUNTIME DESTINATION bin)

if(EXPECT_MPI AND EXPECT_SUBCOMM)
  if(NOT TARGET MPI::MPI_CXX)
    message(FATAL_ERROR "QuEST's installed package did not discover MPI::MPI_CXX")
  endif()
  if(NOT MPIEXEC_EXECUTABLE OR NOT EXISTS "${MPIEXEC_EXECUTABLE}")
    message(FATAL_ERROR
      "QuEST subcommunicator acceptance requires an available MPI launcher")
  endif()
  add_executable(quest_subcomm_smoke subcomm_smoke.cpp)
  target_compile_features(quest_subcomm_smoke PRIVATE cxx_std_17)
  target_link_libraries(quest_subcomm_smoke PRIVATE QuEST::QuEST)
  install(TARGETS quest_subcomm_smoke RUNTIME DESTINATION bin)
  add_test(
    NAME quest.subcomm_smoke
    COMMAND "${MPIEXEC_EXECUTABLE}" "${MPIEXEC_NUMPROC_FLAG}" 4
            ${MPIEXEC_PREFLAGS} $<TARGET_FILE:quest_subcomm_smoke>
            ${MPIEXEC_POSTFLAGS})
  set_tests_properties(quest.subcomm_smoke PROPERTIES
    PROCESSORS 4 RUN_SERIAL TRUE TIMEOUT 60)
endif()

if(EXPECT_CUQUANTUM)
  add_executable(quest_gpu_smoke gpu_smoke.cpp)
  target_compile_features(quest_gpu_smoke PRIVATE cxx_std_17)
  target_link_libraries(quest_gpu_smoke PRIVATE QuEST::QuEST)
  install(TARGETS quest_gpu_smoke RUNTIME DESTINATION bin)
  add_test(NAME quest.gpu_smoke COMMAND quest_gpu_smoke)
  set_tests_properties(quest.gpu_smoke PROPERTIES TIMEOUT 60)
endif()
