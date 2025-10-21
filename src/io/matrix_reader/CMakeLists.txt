add_library(loader_common EXCLUDE_FROM_ALL)
target_link_libraries(loader_common PRIVATE quest_qsvt_options quest_qsvt_warnings)
target_link_libraries(loader_common PRIVATE qsvt_config)
target_link_libraries(loader_common PRIVATE Eigen3::Eigen)
target_link_libraries(loader_common PRIVATE fmt::fmt-header-only)

target_sources(
        loader_common
        PUBLIC
        FILE_SET headers TYPE HEADERS
        BASE_DIRS include
        FILES
        include/loader_common.hpp

        PRIVATE
        src/loader_common.cpp
)


add_library(h5_loader EXCLUDE_FROM_ALL)
target_link_libraries(h5_loader PRIVATE quest_qsvt_options quest_qsvt_warnings)
target_link_libraries(h5_loader PRIVATE qsvt_config)
target_link_libraries(h5_loader PRIVATE HDF5::HDF5)
target_link_libraries(h5_loader PRIVATE h5pp::h5pp)
target_link_libraries(h5_loader PRIVATE fmt::fmt-header-only)
target_link_libraries(h5_loader PRIVATE spdlog::spdlog_header_only)
target_link_libraries(h5_loader PRIVATE Eigen3::Eigen)
target_link_libraries(h5_loader PRIVATE range-v3::range-v3)
target_link_libraries(h5_loader PRIVATE loader_common)
target_link_libraries(h5_loader PUBLIC utilities)

target_sources(h5_loader
        PRIVATE
        src/h5_loader.cpp
        PUBLIC
        FILE_SET headers TYPE HEADERS
        BASE_DIRS include
        FILES
        include/h5_loader.hpp
)


add_library(np_loader EXCLUDE_FROM_ALL)
target_link_libraries(np_loader PRIVATE quest_qsvt_options quest_qsvt_warnings)
target_link_libraries(np_loader PRIVATE qsvt_config)
target_link_libraries(np_loader PRIVATE fmt::fmt-header-only)
target_link_libraries(np_loader PRIVATE spdlog::spdlog_header_only)
target_link_libraries(np_loader PRIVATE Eigen3::Eigen)
target_link_libraries(np_loader PRIVATE range-v3::range-v3)
target_link_libraries(np_loader PRIVATE loader_common)
target_link_libraries(np_loader PRIVATE cnpy ZLIB::ZLIB)

target_sources(np_loader
        PUBLIC
        FILE_SET headers TYPE HEADERS
        BASE_DIRS include
        FILES
        include/npz_loader.hpp

        PRIVATE
        src/npz_loader.cpp
)


# Matrix loader library
add_library(matrix_loader)

add_library(quest_qsvt::matrix_loader ALIAS matrix_loader)
target_link_libraries(matrix_loader PRIVATE quest_qsvt_options quest_qsvt_warnings)
target_link_libraries(matrix_loader PUBLIC Eigen3::Eigen)
target_link_libraries(matrix_loader PRIVATE qsvt_config)
target_link_libraries(matrix_loader PRIVATE fmt::fmt-header-only)
target_link_libraries(matrix_loader PRIVATE spdlog::spdlog_header_only)
target_link_libraries(matrix_loader PRIVATE range-v3::range-v3)
target_link_libraries(matrix_loader PRIVATE cnpy)
target_link_libraries(matrix_loader PUBLIC loader_common)
target_link_libraries(matrix_loader PRIVATE h5_loader)
target_link_libraries(matrix_loader PRIVATE h5pp::h5pp)
target_link_libraries(matrix_loader PRIVATE np_loader)


target_sources(matrix_loader
        PUBLIC
        FILE_SET headers TYPE HEADERS
        BASE_DIRS include
        FILES
        include/matrix_loader.hpp
)

target_sources(matrix_loader
        PRIVATE
        src/matrix_loader.cpp
)

if (OpenMP_FOUND)
    target_link_libraries(matrix_loader PUBLIC OpenMP::OpenMP_CXX)
elseif (MPI_FOUND)
    target_link_libraries(matrix_loader PUBLIC MPI::MPI_CXX)
endif ()