add_library(reader_common EXCLUDE_FROM_ALL)
target_link_libraries(reader_common PRIVATE quest_qsvt_options quest_qsvt_warnings)
target_link_libraries(reader_common PRIVATE qsvt_config)
target_link_libraries(reader_common PRIVATE Eigen3::Eigen)
target_link_libraries(reader_common PRIVATE fmt::fmt-header-only)

target_sources(
        reader_common
        PUBLIC
        FILE_SET cxx_modules TYPE CXX_MODULES
        BASE_DIRS include
        FILES
        include/reader_common.ixx

        PRIVATE
        src/reader_common.cpp
)
if (OpenMP_FOUND)
    target_link_libraries(reader_common PRIVATE OpenMP::OpenMP_CXX)
elseif (MPI_FOUND)
    target_link_libraries(reader_common PRIVATE MPI::MPI_CXX)
endif ()


add_library(h5_reader EXCLUDE_FROM_ALL)
target_link_libraries(h5_reader PRIVATE quest_qsvt_options quest_qsvt_warnings)
target_link_libraries(h5_reader PRIVATE qsvt_config)
target_link_libraries(h5_reader PRIVATE HDF5::HDF5)
target_link_libraries(h5_reader PRIVATE h5pp::h5pp)
target_link_libraries(h5_reader PRIVATE fmt::fmt-header-only)
target_link_libraries(h5_reader PRIVATE spdlog::spdlog_header_only)
target_link_libraries(h5_reader PRIVATE Eigen3::Eigen)
target_link_libraries(h5_reader PRIVATE range-v3::range-v3)
target_link_libraries(h5_reader PRIVATE reader_common)

target_sources(h5_reader
        PRIVATE
        src/h5_reader.cpp
        PUBLIC
        FILE_SET cxx_modules TYPE CXX_MODULES
        BASE_DIRS include
        FILES
        include/h5_reader.ixx
)
if (OpenMP_FOUND)
    target_link_libraries(h5_reader PRIVATE OpenMP::OpenMP_CXX)
elseif (MPI_FOUND)
    target_link_libraries(h5_reader PRIVATE MPI::MPI_CXX)
endif ()


# Matrix loader library
add_library(matrix_reader)

add_library(quest_qsvt::matrix_reader ALIAS matrix_reader)
target_link_libraries(matrix_reader PRIVATE quest_qsvt_options quest_qsvt_warnings)
target_link_libraries(matrix_reader PUBLIC Eigen3::Eigen)
target_link_libraries(matrix_reader PRIVATE qsvt_config)
target_link_libraries(matrix_reader PRIVATE fmt::fmt-header-only)
target_link_libraries(matrix_reader PRIVATE spdlog::spdlog_header_only)
target_link_libraries(matrix_reader PRIVATE range-v3::range-v3)
target_link_libraries(matrix_reader PUBLIC reader_common)
target_link_libraries(matrix_reader PRIVATE h5_reader)
target_link_libraries(matrix_reader PRIVATE h5pp::h5pp)


target_sources(matrix_reader
        PUBLIC
        FILE_SET cxx_modules TYPE CXX_MODULES
        BASE_DIRS include
        FILES
        include/matrix_reader.ixx

        PRIVATE
        src/matrix_reader.cpp
)
if (OpenMP_FOUND)
    target_link_libraries(matrix_reader PUBLIC OpenMP::OpenMP_CXX)
elseif (MPI_FOUND)
    target_link_libraries(matrix_reader PUBLIC MPI::MPI_CXX)
endif ()