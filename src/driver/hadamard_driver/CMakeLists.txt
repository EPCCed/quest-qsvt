add_library(hadamard_driver)
add_library(quest_qsvt::hadamard_driver ALIAS hadamard_driver)
target_sources(
	hadamard_driver
	PRIVATE hadamard_driver.cpp
	PUBLIC FILE_SET
				 cxx_modules
				 TYPE
				 CXX_MODULES
				 FILES
				 hadamard_driver.ixx
)
target_link_libraries(
	hadamard_driver
	PRIVATE quest_qsvt::quest_qsvt_options
					quest_qsvt::quest_qsvt_warnings
					fmt::fmt-header-only
					spdlog::spdlog_header_only
					glaze::glaze
)
target_link_libraries(
	hadamard_driver
	PUBLIC Eigen3::Eigen
				 quest_qsvt::cli_driver
				 range-v3::range-v3
				 qsvt_config
				 qsp_tools
				 qsvt_tools
				 json_reader
				 pennylane_shard
				 matrix_reader
				 io_manager
				 utilities
				 convert
				 Boost::boost
				 quest_qsvt::quest
)

if(MPI_FOUND)
	target_link_libraries(hadamard_driver PUBLIC MPI::MPI_CXX)
endif()
