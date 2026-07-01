# Matrix loader library
add_library(pennylane_shard OBJECT EXCLUDE_FROM_ALL)
target_sources(
		pennylane_shard
		PUBLIC FILE_SET
		io_module
		TYPE
		CXX_MODULES
		BASE_DIRS
		src
		FILES
		src/pennylane_inverse_catalog/shards.ixx
)

set(
		pennylane_inverse_catalog_sources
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

target_sources(pennylane_shard PRIVATE ${pennylane_inverse_catalog_sources})

if(OpenMP_FOUND)
	target_link_libraries(pennylane_shard PUBLIC OpenMP::OpenMP_CXX)
endif()
if(MPI_FOUND)
	target_link_libraries(pennylane_shard PUBLIC MPI::MPI_CXX)
endif()




add_library(json_reader OBJECT)

add_library(quest_qsvt::json_reader ALIAS json_reader)
target_link_libraries(json_reader PRIVATE quest_qsvt_options quest_qsvt_warnings)
target_link_libraries(json_reader PUBLIC Eigen3::Eigen)
target_link_libraries(json_reader PRIVATE qsvt_config)
target_link_libraries(json_reader PRIVATE fmt::fmt-header-only)
target_link_libraries(json_reader PRIVATE spdlog::spdlog_header_only)
target_link_libraries(json_reader PRIVATE range-v3::range-v3)
target_link_libraries(json_reader PUBLIC glaze::glaze)
target_link_libraries(json_reader PUBLIC pennylane_shard)
target_sources(json_reader INTERFACE $<TARGET_OBJECTS:pennylane_shard>)

target_sources(
	json_reader
	PUBLIC FILE_SET
				 io_module
				 TYPE
				 CXX_MODULES
				 BASE_DIRS
				 include
				 FILES
				 include/json_reader.ixx
				 include/pennylane_inverse_catalog.ixx
		PRIVATE
		src/json_reader.cpp
		src/pennylane_inverse_catalog.cpp

)



if(OpenMP_FOUND)
	target_link_libraries(json_reader PUBLIC OpenMP::OpenMP_CXX)
endif()
if(MPI_FOUND)
	target_link_libraries(json_reader PUBLIC MPI::MPI_CXX)
endif()
