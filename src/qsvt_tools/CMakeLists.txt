add_library(qsvt_tools)

add_library(rr_qsvt::qsvt_tools ALIAS qsvt_tools)
target_link_libraries(qsvt_tools PRIVATE rr_qsvt_options rr_qsvt_warnings)
target_link_libraries(qsvt_tools PUBLIC fmt::fmt-header-only)
target_link_libraries(qsvt_tools PUBLIC spdlog::spdlog_header_only)
target_link_libraries(qsvt_tools PUBLIC Eigen3::Eigen)
target_link_libraries(qsvt_tools PUBLIC Spectra::Spectra)

target_link_libraries(qsvt_tools PRIVATE utilities)
target_link_libraries(qsvt_tools PRIVATE QuEST::QuEST)
target_link_libraries(qsvt_tools PRIVATE qsvt_config)
target_link_libraries(qsvt_tools PRIVATE convert)


target_sources(qsvt_tools
		PUBLIC
		FILE_SET headers TYPE HEADERS
		BASE_DIRS include
		FILES
		include/qsvt.hpp
		include/base.hpp
		include/circuit.hpp
		include/encoding.hpp
		include/hermitianisation.hpp
		include/gates.hpp
		include/pauli_string.hpp
)

target_sources(qsvt_tools
		PRIVATE
		src/base.cpp
		src/circuit.cpp
		src/gates.cpp
		src/pauli_string.cpp
)

if (OpenMP_FOUND)
	target_link_libraries(qsvt_tools PUBLIC OpenMP::OpenMP_CXX)
elseif (MPI_FOUND)
	target_link_libraries(qsvt_tools PUBLIC MPI::MPI_CXX)
endif ()
