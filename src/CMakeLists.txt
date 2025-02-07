add_subdirectory(sample_library)


# ---------------------------------------------------------- #

add_executable(qsvt)
target_sources(
        qsvt
        PRIVATE
        main.cpp
)

target_link_libraries(qsvt PRIVATE rr_qsvt::rr_qsvt_options rr_qsvt::rr_qsvt_warnings)
target_link_libraries(qsvt PRIVATE spdlog::spdlog)