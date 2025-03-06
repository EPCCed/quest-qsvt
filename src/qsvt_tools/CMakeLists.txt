add_library(qsvt_tools base.cpp gates.cpp operations.cpp circuit.cpp)

add_library(rr_qsvt::qsvt_tools ALIAS qsvt_tools)
target_link_libraries(qsvt_tools PRIVATE rr_qsvt_options rr_qsvt_warnings)
target_link_libraries(qsvt_tools PUBLIC fmt::fmt)
target_link_libraries(qsvt_tools PUBLIC spdlog::spdlog)
target_link_libraries(qsvt_tools PUBLIC Eigen3::Eigen)
target_link_libraries(qsvt_tools PUBLIC Spectra::Spectra)

target_link_libraries(qsvt_tools PRIVATE utilities)
target_link_libraries(qsvt_tools PRIVATE quest)
target_link_libraries(qsvt_tools PRIVATE qsvt_config)
target_link_libraries(qsvt_tools PRIVATE convert)


target_sources(qsvt_tools
		PUBLIC
		FILE_SET cxx_modules TYPE CXX_MODULES
		FILES qsvt.ixx
		base.ixx
		circuit.ixx
		encoding.ixx
		hermitianisation.ixx
		gates.ixx
		operations.ixx
)

if (OpenMP_FOUND)
	target_link_libraries(qsvt_tools PUBLIC OpenMP::OpenMP_CXX)
elseif (MPI_FOUND)
	target_link_libraries(qsvt_tools PUBLIC MPI::MPI_CXX)
endif ()
