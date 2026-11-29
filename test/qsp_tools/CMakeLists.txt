# Template-heavy QSP suites are grouped so each executable stays well below the
# debug-information size limits of a full Debug link.
set(qsp_test_libraries quest_qsvt::qsp_tools)

quest_qsvt_add_test(
	unit_tests_polynomial HEAVY
	SOURCES
		unit_tests_poly.cpp
		polynomial_foundation_tests.cpp
		polynomial_fft_tests.cpp
		poly_disc_norm_tests.cpp
		poly_interval_norm_tests.cpp
		poly_laurent_norm_tests.cpp
		chebyshev_conversion_tests.cpp
		chebyshev_eval_tests.cpp
		chebyshev_roundtrip_tests.cpp
		unit_tests_golden_search.cpp
		disc_norm_general_public_tests.cpp
		disc_norm_adaptive_high_degree_tests.cpp
		polynomial/foundation_analytic_tests.cpp
		polynomial/foundation_basis_preparation_tests.cpp
		polynomial/foundation_contract_tests.cpp
		polynomial/foundation_robustness_tests.cpp
		polynomial/foundation_tail_tests.cpp
	LIBRARIES ${qsp_test_libraries}
)

quest_qsvt_add_test(
	unit_tests_critical_points HEAVY
	SOURCES
		critical_contractor_tests.cpp
		critical_finder_tests.cpp
		critical_root_isolation_tests.cpp
		interval_derivative_tests.cpp
	LIBRARIES ${qsp_test_libraries}
)

quest_qsvt_add_test(
	unit_tests_nlft HEAVY
	SOURCES
		nlft/inverse_tests.cpp
		nlft/public_transform_tests.cpp
		nlft/public_transform_float_tests.cpp
		nlft/public_transform_long_double_tests.cpp
		nlft_structured_convolution_tests.cpp
	LIBRARIES ${qsp_test_libraries}
)
target_include_directories(unit_tests_nlft PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")

quest_qsvt_add_test(
	unit_tests_weiss HEAVY
	SOURCES
		unit_tests_weiss.cpp
		weiss_float_tests.cpp
		weiss_long_double_tests.cpp
		weiss_block_policy_tests.cpp
	LIBRARIES ${qsp_test_libraries}
)

quest_qsvt_add_test(
	unit_tests_approximation HEAVY
	SOURCES
		remez/analytic_filter_tests.cpp
		remez/approximation_integration_tests.cpp
		remez/constrained_boundary_tests.cpp
		remez/constrained_tests.cpp
		remez/domain_map_tests.cpp
		remez/exchange_tests.cpp
		remez/fixed_degree_tests.cpp
		remez/interpolation_synthesis_tests.cpp
		remez/interpolation_tests.cpp
		remez/invariant_callable_tests.cpp
		remez/mapping_certification_tests.cpp
		remez/reciprocal_construction_tests.cpp
		remez/retry_precision_tests.cpp
		remez/retry_strategy_tests.cpp
		remez/strategy_precision_contract_tests.cpp
		remez/tolerance_search_tests.cpp
		polynomial/hamiltonian_approximation_tests.cpp
		polynomial/hamiltonian_strategy_tests.cpp
		polynomial/hamiltonian_synthesis_tests.cpp
	LIBRARIES ${qsp_test_libraries}
)

quest_qsvt_add_test(
	unit_tests_qsp_solvers HEAVY
	SOURCES
		qsp_direct_certificate_tests.cpp
		solvers/analytic_filter_composition_tests.cpp
		solvers/barycentric_construction_tests.cpp
		solvers/barycentric_mapping_tests.cpp
		solvers/barycentric_synthesis_tests.cpp
		solvers/classic_oracle_tests.cpp
		solvers/classic_pipeline_tests.cpp
		solvers/classic_request_test_support.cpp
		solvers/contractivity_structure_tests.cpp
		solvers/control_catalog_tests.cpp
		solvers/control_lifetime_zero_tests.cpp
		solvers/control_pipeline_tests.cpp
		solvers/control_request_test_support.cpp
		solvers/convention_error_promotion_tests.cpp
		solvers/convention_oracle_tests.cpp
		solvers/inverse_catalog_resource_tests.cpp
		solvers/inverse_request_test_support.cpp
		solvers/operator_only_composition_tests.cpp
		solvers/phase_certificate_evidence_tests.cpp
		solvers/pipeline_validation_tests.cpp
		solvers/public_contract_tests.cpp
		solvers/reciprocal_composition_tests.cpp
		solvers/request_validation_resource_tests.cpp
		solvers/solver_test_support.cpp
	LIBRARIES ${qsp_test_libraries} quest_qsvt::json_reader
)

quest_qsvt_add_test(
	unit_tests_qsp_pipeline HEAVY
	SOURCES
		pipeline/admission_threshold_tests.cpp
		pipeline/optional_control_analysis_tests.cpp
		pipeline/optional_phase_analysis_tests.cpp
		pipeline/phase_total_acceptance_tests.cpp
		pipeline/reuse_policy_tests.cpp
		pipeline/synthesis_admission_tests.cpp
	LIBRARIES ${qsp_test_libraries}
)
