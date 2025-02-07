add_library(qsp_tools)

add_library(rr_qsvt::qsp_tools ALIAS qsp_tools)
target_link_libraries(qsp_tools PRIVATE rr_qsvt_options rr_qsvt_warnings)
target_link_libraries(qsp_tools PRIVATE fmt::fmt)
target_link_libraries(qsp_tools PRIVATE spdlog::spdlog)
target_link_libraries(qsp_tools PRIVATE Eigen3::Eigen)

target_sources(qsp_tools
        PUBLIC
            FILE_SET cxx_modules TYPE CXX_MODULES
            FILES qsp_tools.ixx
        PRIVATE
            qsp_tools.cpp
)