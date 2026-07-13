# Matrix loader library
add_library(json_reader)

add_library(quest_qsvt::json_reader ALIAS json_reader)
target_link_libraries(json_reader PRIVATE quest_qsvt_options quest_qsvt_warnings)
target_link_libraries(json_reader PUBLIC Eigen3::Eigen)
target_link_libraries(json_reader PRIVATE qsvt_config)
target_link_libraries(json_reader PRIVATE fmt::fmt-header-only)
target_link_libraries(json_reader PRIVATE spdlog::spdlog_header_only)
target_link_libraries(json_reader PRIVATE range-v3::range-v3)
target_link_libraries(json_reader PUBLIC glaze::glaze)
target_link_libraries(json_reader PUBLIC qsp_phase_conventions)

target_sources(
	json_reader
	PUBLIC FILE_SET
				 io_headers
				 TYPE
				 HEADERS
				 BASE_DIRS
				 include
				 FILES
				 include/json_reader.hpp
				 include/pennylane_inverse_catalog.hpp
)

set(
	pennylane_inverse_catalog_sources
	src/pennylane_inverse_catalog.cpp
	src/pennylane_inverse_catalog/coeffs_kappa_5_eps_0p001.cpp
	src/pennylane_inverse_catalog/coeffs_kappa_5_eps_0p01.cpp
	src/pennylane_inverse_catalog/coeffs_kappa_5_eps_0p1.cpp
	src/pennylane_inverse_catalog/coeffs_kappa_50_eps_0p001.cpp
	src/pennylane_inverse_catalog/coeffs_kappa_50_eps_0p01.cpp
	src/pennylane_inverse_catalog/coeffs_kappa_50_eps_0p1.cpp
	src/pennylane_inverse_catalog/coeffs_kappa_100_eps_0p001.cpp
	src/pennylane_inverse_catalog/coeffs_kappa_100_eps_0p01.cpp
	src/pennylane_inverse_catalog/coeffs_kappa_100_eps_0p1.cpp
	src/pennylane_inverse_catalog/coeffs_kappa_250_eps_0p001.cpp
	src/pennylane_inverse_catalog/coeffs_kappa_250_eps_0p01.cpp
	src/pennylane_inverse_catalog/coeffs_kappa_250_eps_0p1.cpp
	src/pennylane_inverse_catalog/coeffs_kappa_500_eps_0p001.cpp
	src/pennylane_inverse_catalog/coeffs_kappa_500_eps_0p01.cpp
	src/pennylane_inverse_catalog/coeffs_kappa_500_eps_0p1.cpp
	src/pennylane_inverse_catalog/coeffs_kappa_1000_eps_0p001.cpp
	src/pennylane_inverse_catalog/coeffs_kappa_1000_eps_0p01.cpp
	src/pennylane_inverse_catalog/coeffs_kappa_1000_eps_0p1.cpp
	src/pennylane_inverse_catalog/coeffs_kappa_1500_eps_0p001.cpp
	src/pennylane_inverse_catalog/coeffs_kappa_1500_eps_0p01.cpp
	src/pennylane_inverse_catalog/coeffs_kappa_1500_eps_0p1.cpp
)

target_sources(json_reader PRIVATE src/json_reader.cpp ${pennylane_inverse_catalog_sources})

if(OpenMP_FOUND)
	target_link_libraries(json_reader PUBLIC OpenMP::OpenMP_CXX)
endif()
if(MPI_FOUND)
	target_link_libraries(json_reader PUBLIC MPI::MPI_CXX)
endif()
