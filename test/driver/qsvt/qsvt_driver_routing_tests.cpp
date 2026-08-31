#include "qsvt_driver_test_helpers.hpp"

#include "detail.hpp"

#include <array>
#include <cfenv>
#include <limits>
#include <random>

namespace {

class ScopedRoundingMode final {
 public:
	explicit ScopedRoundingMode(int mode) : previous_{std::fegetround()} {
		REQUIRE(std::fesetround(mode) == 0);
	}
	~ScopedRoundingMode() { static_cast<void>(std::fesetround(previous_)); }
	ScopedRoundingMode(ScopedRoundingMode const&) = delete;
	auto operator=(ScopedRoundingMode const&) -> ScopedRoundingMode& = delete;

 private:
	int previous_{};
};

}  // namespace

TEST_CASE("execution records absolute probability before separate conditioning",
          "[qsvt-driver][integration][postselection]") {
	auto sandbox = TestSandbox{"driver-test"};
	using namespace qsvt::driver::impl;
	auto const matrix = Eigen::Matrix2cd::Identity().eval();
	auto const input = OperatorInput{
			.matrix = matrix,
			.geometry = describe_matrix_geometry(matrix),
			.factory = {},
			.alpha = 0.0,
	};
	auto const polynomial = utils::reader::json::Polynomial{
			.coefficients = {0.0, 0.5},
			.basis = utils::reader::json::Basis::Monomial,
			.parameters = {},
			.minimum_order = 0,
	};
	auto qsp_execution = make_sequenced_qsp_execution();
	auto built = polynomial_gqsvt_spec(
			qsp_execution, polynomial, input, WorkflowMode::Embedded,
			PostselectionMode::Auto, qsvt_tools::GQSVTStrategy::Auto);
	REQUIRE(built);
	REQUIRE(built->transform.postselection().requested() ==
	        qsvt_tools::GQSVTPostselection::Odd);
	auto spec = TransformSpec{std::in_place_type<GQSVTSpec>, std::move(*built)};

	auto solve_plan = prepare_transform(spec);
	REQUIRE(solve_plan);
	auto width = required_qubits(*solve_plan);
	REQUIRE(width);
	auto embedded_input = embed_logical_state(
			input_layout(spec), test::support::basis_state(2, 0), *width);
	REQUIRE(embedded_input);
	auto initialize = [&](Qureg& qureg) {
		auto amplitudes = eigen_to_qcomp_vector(*embedded_input);
		initArbitraryPureState(qureg, amplitudes.data());
	};

	QuregGuard solve_register{*width};
	initialize(solve_register.qureg);
	auto subnormalised = run_transform(*solve_plan, spec, solve_register.qureg,
	                                   WorkflowMode::Solve);
	REQUIRE(subnormalised);
	REQUIRE(subnormalised->postselection);
	CHECK_FALSE(subnormalised->conditioned);
	CHECK_THAT(calcTotalProb(solve_register.qureg),
	           Catch::Matchers::WithinAbs(
								 subnormalised->postselection->output_probability, 1e-12));
	CHECK(subnormalised->postselection->output_probability < 1.0);

	auto conditioned = qsvt_tools::backend::quest::condition(
			solve_register.qureg, *subnormalised->postselection);
	REQUIRE(conditioned);
	CHECK_THAT(calcTotalProb(solve_register.qureg),
	           Catch::Matchers::WithinAbs(1.0, 1e-12));
	auto const manually_conditioned = qureg_amps_to_eigen(solve_register.qureg);

	auto embedded_plan = prepare_transform(spec);
	REQUIRE(embedded_plan);
	QuregGuard embedded_register{*width};
	initialize(embedded_register.qureg);
	auto embedded = run_transform(*embedded_plan, spec, embedded_register.qureg,
	                              WorkflowMode::Embedded);
	REQUIRE(embedded);
	REQUIRE(embedded->postselection);
	CHECK(embedded->conditioned);
	CHECK_THAT(embedded->postselection->output_probability,
	           Catch::Matchers::WithinAbs(
								 subnormalised->postselection->output_probability, 1e-12));
	CHECK_THAT(calcTotalProb(embedded_register.qureg),
	           Catch::Matchers::WithinAbs(1.0, 1e-12));
	auto const embedded_conditioned =
			qureg_amps_to_eigen(embedded_register.qureg);
	CHECK((embedded_conditioned - manually_conditioned).norm() < 1e-12);
}

TEST_CASE("qsvt driver preserves a real generalized preparation failure",
          "[qsvt-driver][integration][errors][structured]") {
	auto sandbox = TestSandbox{"driver-test"};
	using namespace qsvt::driver::impl;
	auto const matrix = Eigen::Matrix2cd::Identity().eval();
	auto const input = OperatorInput{
			.matrix = matrix,
			.geometry = describe_matrix_geometry(matrix),
			.factory = {},
			.alpha = 0.0,
	};
	auto const polynomial = utils::reader::json::Polynomial{
			.coefficients = {0.0, 0.5},
			.basis = utils::reader::json::Basis::Monomial,
			.parameters = {},
			.minimum_order = 0,
	};
	auto qsp_execution = make_sequenced_qsp_execution();
	auto built = polynomial_gqsvt_spec(
			qsp_execution, polynomial, input, WorkflowMode::Embedded,
			PostselectionMode::Auto, qsvt_tools::GQSVTStrategy::Auto);
	REQUIRE(built);
	auto spec = TransformSpec{std::in_place_type<GQSVTSpec>, std::move(*built)};
	auto rejected =
			std::optional<std::expected<PreparedTransform, DriverError>>{};
	{
		auto rounding = ScopedRoundingMode{FE_DOWNWARD};
		rejected.emplace(prepare_transform(spec));
	}

	REQUIRE(rejected);
	REQUIRE_FALSE(*rejected);
	auto const* staged =
			std::get_if<qsvt_tools::backend::quest::QuestTransformError>(
					&rejected->error().cause);
	REQUIRE(staged != nullptr);
	CHECK(staged->context.code ==
	      qsvt_tools::TransformExecutionErrorCode::resource_preparation_failed);
	auto const* cause =
			std::get_if<qsvt_tools::backend::quest::PrepareError>(&staged->cause);
	REQUIRE(cause != nullptr);
	CHECK(cause->code == qsvt_tools::backend::quest::PrepareErrorCode::
	                         quest_validation_incompatible);

	auto const formatted = format_driver_error(rejected->error());
	for (auto const evidence : {
					 "resource-preparation-failed",
					 "shared staged program preparation failed",
					 "quest-validation-incompatible",
					 "numeric environment",
			 }) {
		INFO(evidence);
		CHECK(formatted.find(evidence) != std::string::npos);
	}
}

TEST_CASE("none postselection executes only the admitted unitary",
          "[qsvt-driver][integration][postselection][none]") {
	auto sandbox = TestSandbox{"driver-test"};
	using namespace qsvt::driver::impl;
	Eigen::Matrix2cd matrix = Eigen::Matrix2cd::Zero();
	matrix(0, 1) = 0.75;
	auto const input = OperatorInput{
			.matrix = matrix,
			.geometry = describe_matrix_geometry(matrix),
			.factory = {},
			.alpha = 0.0,
	};
	auto const angles = json_gqsp_angles{
			.phi = {0.2, -0.1, 0.3},
			.psi = {0.0, 0.1, -0.2},
	};
	auto built = make_gqsp_spec(angles, input, WorkflowMode::Embedded,
	                            PostselectionMode::None,
	                            qsvt_tools::GQSVTStrategy::Hermitianized);
	REQUIRE(built);
	REQUIRE(built->transform.postselection().requested() ==
	        qsvt_tools::GQSVTPostselection::None);
	auto spec = TransformSpec{std::in_place_type<GQSVTSpec>, std::move(*built)};
	auto plan = prepare_transform(spec);
	REQUIRE(plan);
	auto width = required_qubits(*plan);
	REQUIRE(width);

	Eigen::VectorXcd state(static_cast<Eigen::Index>(
			std::size_t{1} << static_cast<unsigned>(*width)));
	std::ranges::generate(state, [index = std::size_t{}]() mutable {
		auto const value = static_cast<double>(index++);
		return std::complex<double>{0.25 + 0.03 * value, -0.1 + 0.02 * value};
	});
	state.normalize();
	auto initialize = [&](Qureg& qureg) {
		auto amplitudes = eigen_to_qcomp_vector(state);
		initArbitraryPureState(qureg, amplitudes.data());
	};

	QuregGuard actual_register{*width};
	QuregGuard reference_register{*width};
	initialize(actual_register.qureg);
	initialize(reference_register.qureg);
	auto actual =
			run_transform(*plan, spec, actual_register.qureg, WorkflowMode::Embedded);
	REQUIRE(actual);
	REQUIRE(actual->postselection);
	CHECK_FALSE(actual->conditioned);
	CHECK_THAT(actual->postselection->input_probability,
	           Catch::Matchers::WithinAbs(1.0, 1e-12));
	CHECK_THAT(actual->postselection->output_probability,
	           Catch::Matchers::WithinAbs(1.0, 1e-12));

	auto const& transform = std::get<GQSVTSpec>(spec).transform;
	auto reference = qsvt_tools::backend::quest::QuESTExecutor{}.execute(
			transform.circuit(), reference_register.qureg);
	REQUIRE(reference);
	CHECK((qureg_amps_to_eigen(actual_register.qureg) -
	       qureg_amps_to_eigen(reference_register.qureg))
	          .norm() < 1e-12);
}

TEST_CASE("explicit generalized controls do not acquire a parallel QSP runtime",
          "[qsvt-driver][qsp-execution][lazy][explicit-controls]") {
	auto sandbox = TestSandbox{"driver-test"};
	using namespace qsvt::driver::impl;
	auto evidence = driver_common::resolve_qsp_worker_request(
			std::size_t{2}, std::size_t{2}, false);
	REQUIRE(evidence.has_value());
	auto execution = driver_common::QspExecutionOwner::create(*evidence);
	REQUIRE(execution.has_value());

	auto const matrix = Eigen::Matrix2cd::Identity().eval();
	auto const input = OperatorInput{
			.matrix = matrix,
			.geometry = describe_matrix_geometry(matrix),
			.factory = {},
			.alpha = 0.0,
	};
	json_input const explicit_controls{json_gqsp_angles{
			.phi = {0.2, -0.1, 0.3},
			.psi = {0.0, 0.1, -0.2},
	}};
	auto built = make_gqsvt_spec(*execution, explicit_controls, input,
	                             WorkflowMode::Embedded, PostselectionMode::None,
	                             qsvt_tools::GQSVTStrategy::Hermitianized);
	REQUIRE(built.has_value());
	CHECK_FALSE(execution->started());
	REQUIRE(execution->finish().has_value());
}

TEST_CASE("explicit classic phases do not acquire a parallel QSP runtime",
          "[qsvt-driver][qsp-execution][lazy][explicit-phases]") {
	using namespace qsvt::driver::impl;
	auto evidence = driver_common::resolve_qsp_worker_request(
			std::size_t{2}, std::size_t{2}, false);
	REQUIRE(evidence.has_value());
	auto execution = driver_common::QspExecutionOwner::create(*evidence);
	REQUIRE(execution.has_value());

	auto const phases =
			qsp_tools::solvers::make_pyqsp_wx_symmetric_phases<double>(
					std::array{0.125, -0.5, 0.125});
	REQUIRE(phases.has_value());
	json_input const explicit_phases{*phases};
	auto payload = resolve_classic_payload(*execution, explicit_phases);
	REQUIRE(payload.has_value());
	CHECK(phase_count_of(*payload) == 3U);
	CHECK_FALSE(execution->started());
	REQUIRE(execution->finish().has_value());
}

TEST_CASE("Auto hermitianizes postselected Hermitian polynomials",
          "[qsvt-driver][integration][poly][route][direct][hermitianized]") {
	auto sandbox = TestSandbox{"driver-test"};
	Eigen::Matrix2d const matrix = (Eigen::Vector2d(-0.5, 1.0)).asDiagonal();
	auto matrix_file = sandbox.file("matrix", ".h5");
	auto poly_file = sandbox.file("poly-odd", ".json");
	auto data_file = sandbox.file("data", ".h5");
	auto auto_output = sandbox.file("state-auto", ".h5");
	auto direct_output = sandbox.file("state-direct", ".h5");
	auto hermitianized_output = sandbox.file("state-hermitianized", ".h5");
	write_dense_matrix_h5(matrix_file, matrix);
	write_polynomial_json(poly_file, {0.0, 0.5},
	                      utils::reader::json::Basis::Monomial);
	REQUIRE(utils::io::state_vector::write_state_vector(
			data_file, test::support::basis_state(2, 0)));

	REQUIRE(run_driver_with_data_state(
							matrix_file, poly_file, data_file, auto_output,
							PostselectionMode::Auto, false, QSVTMethod::Generalized,
							qsvt_tools::GQSVTStrategy::Auto) == EXIT_SUCCESS);
	REQUIRE(run_driver_with_data_state(
							matrix_file, poly_file, data_file, direct_output,
							PostselectionMode::Auto, false, QSVTMethod::Generalized,
							qsvt_tools::GQSVTStrategy::DirectHermitian) == EXIT_FAILURE);
	REQUIRE(run_driver_with_data_state(
							matrix_file, poly_file, data_file, hermitianized_output,
							PostselectionMode::Auto, false, QSVTMethod::Generalized,
							qsvt_tools::GQSVTStrategy::Hermitianized) == EXIT_SUCCESS);

	auto auto_state = utils::io::state_vector::read_state_vector(auto_output);
	auto hermitianized_state =
			utils::io::state_vector::read_state_vector(hermitianized_output);
	REQUIRE(auto_state.has_value());
	REQUIRE(hermitianized_state.has_value());
	REQUIRE_FALSE(std::filesystem::exists(direct_output));
	REQUIRE(hermitianized_state->size() == 16);
	REQUIRE(auto_state->size() == hermitianized_state->size());
	auto aligned_hermitianized =
			align_global_phase(*hermitianized_state, *auto_state);
	REQUIRE((aligned_hermitianized - *auto_state).norm() < 1e-10);
}

TEST_CASE(
		"run_simulation generalized auto routes non-Hermitian odd polynomials "
		"through multiplication",
		"[qsvt-driver][integration][poly][route][multiplication]") {
	auto sandbox = TestSandbox{"driver-test"};
	Eigen::Matrix2d matrix = Eigen::Matrix2d::Zero();
	matrix(0, 1) = 1.0;
	auto matrix_file = sandbox.file("matrix", ".h5");
	auto poly_file = sandbox.file("poly-odd", ".json");
	auto data_file = sandbox.file("data", ".h5");
	auto auto_output = sandbox.file("state-auto", ".h5");
	auto multiplication_output = sandbox.file("state-multiplication", ".h5");
	auto hermitianized_output = sandbox.file("state-hermitianized", ".h5");
	write_dense_matrix_h5(matrix_file, matrix);
	write_polynomial_json(poly_file, {0.0, 0.5},
	                      utils::reader::json::Basis::Monomial);
	REQUIRE(utils::io::state_vector::write_state_vector(
			data_file, test::support::basis_state(2, 1)));

	REQUIRE(run_driver_with_data_state(
							matrix_file, poly_file, data_file, auto_output,
							PostselectionMode::Auto, false, QSVTMethod::Generalized,
							qsvt_tools::GQSVTStrategy::Auto) == EXIT_SUCCESS);
	REQUIRE(run_driver_with_data_state(
							matrix_file, poly_file, data_file, multiplication_output,
							PostselectionMode::Auto, false, QSVTMethod::Generalized,
							qsvt_tools::GQSVTStrategy::Multiplication) == EXIT_SUCCESS);
	REQUIRE(run_driver_with_data_state(
							matrix_file, poly_file, data_file, hermitianized_output,
							PostselectionMode::Auto, false, QSVTMethod::Generalized,
							qsvt_tools::GQSVTStrategy::Hermitianized) == EXIT_SUCCESS);

	auto auto_state = utils::io::state_vector::read_state_vector(auto_output);
	auto multiplication_state =
			utils::io::state_vector::read_state_vector(multiplication_output);
	auto hermitianized_state =
			utils::io::state_vector::read_state_vector(hermitianized_output);
	REQUIRE(auto_state.has_value());
	REQUIRE(multiplication_state.has_value());
	REQUIRE(hermitianized_state.has_value());
	REQUIRE(auto_state->size() == multiplication_state->size());
	REQUIRE(auto_state->size() == hermitianized_state->size());
	auto aligned_multiplication =
			align_global_phase(*multiplication_state, *auto_state);
	REQUIRE((aligned_multiplication - *auto_state).norm() < 1e-10);
	auto aligned_hermitianized =
			align_global_phase(*hermitianized_state, *auto_state);
	REQUIRE((aligned_hermitianized - *auto_state).norm() < 1e-10);
}

TEST_CASE(
		"run_simulation keeps nonnegative Laurent payloads eligible for "
		"multiplication routing",
		"[qsvt-driver][integration][poly][laurent][route][multiplication]") {
	auto sandbox = TestSandbox{"driver-test"};
	Eigen::Matrix2d matrix = Eigen::Matrix2d::Zero();
	matrix(0, 1) = 1.0;
	auto matrix_file = sandbox.file("matrix", ".h5");
	auto poly_file = sandbox.file("poly-laurent-odd", ".json");
	auto data_file = sandbox.file("data", ".h5");
	auto auto_output = sandbox.file("state-auto", ".h5");
	auto multiplication_output = sandbox.file("state-multiplication", ".h5");
	auto monomial_output = sandbox.file("state-monomial", ".h5");
	write_dense_matrix_h5(matrix_file, matrix);
	write_polynomial_json(poly_file, {0.5}, utils::reader::json::Basis::Laurent,
	                      1);
	REQUIRE(utils::io::state_vector::write_state_vector(
			data_file, test::support::basis_state(2, 1)));

	REQUIRE(run_driver_with_data_state(
							matrix_file, poly_file, data_file, auto_output,
							PostselectionMode::Auto, false, QSVTMethod::Generalized,
							qsvt_tools::GQSVTStrategy::Auto) == EXIT_SUCCESS);
	REQUIRE(run_driver_with_data_state(
							matrix_file, poly_file, data_file, multiplication_output,
							PostselectionMode::Auto, false, QSVTMethod::Generalized,
							qsvt_tools::GQSVTStrategy::Multiplication) == EXIT_SUCCESS);

	write_polynomial_json(poly_file, {0.0, 0.5},
	                      utils::reader::json::Basis::Monomial);
	REQUIRE(run_driver_with_data_state(
							matrix_file, poly_file, data_file, monomial_output,
							PostselectionMode::Auto, false, QSVTMethod::Generalized,
							qsvt_tools::GQSVTStrategy::Multiplication) == EXIT_SUCCESS);

	auto auto_state = utils::io::state_vector::read_state_vector(auto_output);
	auto multiplication_state =
			utils::io::state_vector::read_state_vector(multiplication_output);
	auto monomial_state =
			utils::io::state_vector::read_state_vector(monomial_output);
	REQUIRE(auto_state.has_value());
	REQUIRE(multiplication_state.has_value());
	REQUIRE(monomial_state.has_value());
	REQUIRE(auto_state->size() == multiplication_state->size());
	REQUIRE(auto_state->size() == monomial_state->size());
	auto aligned_multiplication =
			align_global_phase(*multiplication_state, *auto_state);
	REQUIRE((aligned_multiplication - *auto_state).norm() < 1e-10);
	auto aligned_monomial = align_global_phase(*monomial_state, *auto_state);
	REQUIRE((aligned_monomial - *auto_state).norm() < 1e-10);
}

TEST_CASE(
		"run_simulation generalized auto routes non-Hermitian even polynomials "
		"through multiplication",
		"[qsvt-driver][integration][poly][route][even]") {
	auto sandbox = TestSandbox{"driver-test"};
	Eigen::Matrix2d matrix = Eigen::Matrix2d::Zero();
	matrix(0, 1) = 1.0;
	auto matrix_file = sandbox.file("matrix", ".h5");
	auto poly_file = sandbox.file("poly-even", ".json");
	auto data_file = sandbox.file("data", ".h5");
	auto auto_output = sandbox.file("state-auto", ".h5");
	auto multiplication_output = sandbox.file("state-multiplication", ".h5");
	write_dense_matrix_h5(matrix_file, matrix);
	write_polynomial_json(poly_file, {0.0, 0.0, 0.5},
	                      utils::reader::json::Basis::Monomial);
	REQUIRE(utils::io::state_vector::write_state_vector(
			data_file, test::support::basis_state(2, 1)));

	REQUIRE(run_driver_with_data_state(
							matrix_file, poly_file, data_file, auto_output,
							PostselectionMode::Auto, false, QSVTMethod::Generalized,
							qsvt_tools::GQSVTStrategy::Auto) == EXIT_SUCCESS);
	REQUIRE(run_driver_with_data_state(
							matrix_file, poly_file, data_file, multiplication_output,
							PostselectionMode::Auto, false, QSVTMethod::Generalized,
							qsvt_tools::GQSVTStrategy::Multiplication) == EXIT_SUCCESS);

	auto auto_state = utils::io::state_vector::read_state_vector(auto_output);
	auto multiplication_state =
			utils::io::state_vector::read_state_vector(multiplication_output);
	REQUIRE(auto_state.has_value());
	REQUIRE(multiplication_state.has_value());
	REQUIRE(auto_state->size() == multiplication_state->size());
	auto aligned_multiplication =
			align_global_phase(*multiplication_state, *auto_state);
	REQUIRE((aligned_multiplication - *auto_state).norm() < 1e-10);
}

TEST_CASE(
		"explicit multiplication rejects mixed-parity polynomial payloads before "
		"compression",
		"[qsvt-driver][poly][route][multiplication][parity]") {
	auto sandbox = TestSandbox{"driver-test"};
	using namespace qsvt::driver::impl;
	Eigen::Matrix2cd matrix = Eigen::Matrix2cd::Zero();
	matrix(0, 1) = 1.0;
	auto const input = OperatorInput{
			.matrix = matrix,
			.geometry = describe_matrix_geometry(matrix),
			.factory = {},
			.alpha = 0.0,
	};
	auto const mixed_parity = utils::reader::json::Polynomial{
			.coefficients = {0.25, 0.25},
			.basis = utils::reader::json::Basis::Monomial,
			.parameters = {},
			.minimum_order = 0,
	};
	auto qsp_execution = make_sequenced_qsp_execution();
	auto const build = [&](WorkflowMode workflow,
	                       PostselectionMode postselection) {
		return polynomial_gqsvt_spec(qsp_execution, mixed_parity, input, workflow,
		                             postselection,
		                             qsvt_tools::GQSVTStrategy::Multiplication);
	};
	auto const require_definite_parity_rejection = [](auto const& built) {
		REQUIRE_FALSE(built);
		CHECK(format_driver_error(built.error())
		          .find("Multiplication routing requires a polynomial payload with "
		                "definite "
		                "odd or even parity in non-negative monomial support") !=
		      std::string::npos);
	};

	SECTION("embedded odd postselection") {
		require_definite_parity_rejection(
				build(WorkflowMode::Embedded, PostselectionMode::Odd));
	}
	SECTION("embedded even postselection") {
		require_definite_parity_rejection(
				build(WorkflowMode::Embedded, PostselectionMode::Even));
	}
	SECTION("solve workflow default postselection") {
		auto built = build(WorkflowMode::Solve, PostselectionMode::Auto);
		REQUIRE_FALSE(built);
		CHECK(format_driver_error(built.error())
		          .find("Solve workflow only supports definite-odd polynomial "
		                "payloads") != std::string::npos);
	}
}

TEST_CASE(
		"solve workflow rejects mixed-parity generalized polynomials before "
		"routing",
		"[qsvt-driver][poly][route][solve][parity]") {
	auto sandbox = TestSandbox{"driver-test"};
	using namespace qsvt::driver::impl;
	auto const matrix = Eigen::Matrix2cd::Identity().eval();
	auto const input = OperatorInput{
			.matrix = matrix,
			.geometry = describe_matrix_geometry(matrix),
			.factory = {},
			.alpha = 0.0,
	};
	auto const mixed_parity = utils::reader::json::Polynomial{
			.coefficients = {0.25, 0.25},
			.basis = utils::reader::json::Basis::Monomial,
			.parameters = {},
			.minimum_order = 0,
	};

	auto qsp_execution = make_sequenced_qsp_execution();
	for (auto const strategy : {qsvt_tools::GQSVTStrategy::Auto,
	                            qsvt_tools::GQSVTStrategy::Hermitianized}) {
		auto built = polynomial_gqsvt_spec(qsp_execution, mixed_parity, input,
		                                   WorkflowMode::Solve,
		                                   PostselectionMode::Auto, strategy);
		INFO("strategy=" << static_cast<int>(strategy));
		REQUIRE_FALSE(built);
		CHECK(format_driver_error(built.error())
		          .find("Solve workflow only supports definite-odd polynomial "
		                "payloads") != std::string::npos);
	}
}

TEST_CASE("Chebyshev inputs preserve native parity",
          "[qsvt-driver][poly][route][multiplication][chebyshev]") {
	auto sandbox = TestSandbox{"driver-test"};
	using namespace qsvt::driver::impl;
	auto const polynomial = utils::reader::json::Polynomial{
			.coefficients = {0.0, 0.2, 0.0, 0.1},
			.basis = utils::reader::json::Basis::Chebyshev,
			.parameters = {},
			.minimum_order = 0,
	};
	auto route = classify_polynomial_route(polynomial);
	REQUIRE(route);
	CHECK(route->parity == qsvt_tools::GQSVTParity::Odd);
	CHECK_FALSE(route->multiplication_compatible);
	CHECK_FALSE(route->monomial.has_value());

	Eigen::Matrix2cd matrix = Eigen::Matrix2cd::Zero();
	matrix(0, 1) = 1.0;
	auto const input = OperatorInput{
			.matrix = matrix,
			.geometry = describe_matrix_geometry(matrix),
			.factory = {},
			.alpha = 0.0,
	};
	auto qsp_execution = make_sequenced_qsp_execution();
	auto built = polynomial_gqsvt_spec(
			qsp_execution, polynomial, input, WorkflowMode::Embedded,
			PostselectionMode::Auto, qsvt_tools::GQSVTStrategy::Auto);
	REQUIRE(built);
	CHECK(built->transform.route() == qsvt_tools::GQSVTStrategy::Hermitianized);
}

TEST_CASE("Inverse catalog payloads reject multiplication routing",
          "[qsvt-driver][poly][route][multiplication][inverse-catalog]") {
	auto sandbox = TestSandbox{"driver-test"};
	using namespace qsvt::driver::impl;
	auto const* family =
			utils::reader::inverse::PennylaneInverseCatalog::find(1500, 0.001);
	REQUIRE(family != nullptr);
	REQUIRE(family->degree == 8105);
	auto const polynomial =
			qsvt::cli_driver::make_inverse_polynomial_payload(*family);

	auto route = classify_polynomial_route(polynomial);
	REQUIRE(route);
	CHECK(route->parity == qsvt_tools::GQSVTParity::Odd);
	CHECK_FALSE(route->multiplication_compatible);
	CHECK_FALSE(route->monomial.has_value());
	CHECK_FALSE(
			constant_target_from_variant(route->original_variant).has_value());

	auto const matrix = Eigen::Matrix2cd::Identity().eval();
	auto const input = OperatorInput{
			.matrix = matrix,
			.geometry = describe_matrix_geometry(matrix),
			.factory = {},
			.alpha = 0.0,
	};
	auto qsp_execution = make_sequenced_qsp_execution();
	auto built = polynomial_gqsvt_spec(
			qsp_execution, polynomial, input, WorkflowMode::Solve,
			PostselectionMode::Auto, qsvt_tools::GQSVTStrategy::Multiplication);
	REQUIRE_FALSE(built);
	CHECK(
			format_driver_error(built.error())
					.find(
							"Multiplication routing only supports polynomial payloads "
							"already "
							"expressed in Monomial basis or Laurent basis with non-negative "
							"support") != std::string::npos);
}

TEST_CASE(
		"multiplication parity reduction satisfies the independent square-variable "
		"identity",
		"[qsvt-driver][poly][route][multiplication][reduction]") {
	auto sandbox = TestSandbox{"driver-test"};
	using namespace qsvt::driver::impl;
	using Scalar = std::complex<double>;
	std::mt19937_64 rng{0x5eed'23ULL};
	std::uniform_real_distribution<double> coefficient{-0.2, 0.2};
	auto const samples = std::array{-1.0, -0.73, -0.25, 0.0, 0.19, 0.61, 1.0};

	for (auto const parity :
	     {qsvt_tools::GQSVTParity::Even, qsvt_tools::GQSVTParity::Odd}) {
		Eigen::VectorXcd coefficients = Eigen::VectorXcd::Zero(12);
		int const first = parity == qsvt_tools::GQSVTParity::Even ? 0 : 1;
		for (int exponent = first; exponent < coefficients.size(); exponent += 2) {
			double sampled = coefficient(rng);
			if (std::abs(sampled) < 0.01) {
				sampled += 0.05;
			}
			coefficients(exponent) = Scalar{sampled, 0.0};
		}
		driver_common::PolyMonomial const polynomial{coefficients, 0};
		auto reduced = compress_polynomial_by_parity(polynomial, parity);
		REQUIRE(reduced);

		for (double const x : samples) {
			Scalar expected{};
			for (int exponent = 0; exponent < coefficients.size(); ++exponent) {
				expected += coefficients(exponent) * std::pow(x, exponent);
			}
			Scalar reduced_at_square{};
			for (int exponent = 0; exponent < reduced->size(); ++exponent) {
				reduced_at_square += reduced->at(exponent) * std::pow(x * x, exponent);
			}
			Scalar const reconstructed = parity == qsvt_tools::GQSVTParity::Odd
			                                 ? Scalar{x, 0.0} * reduced_at_square
			                                 : reduced_at_square;
			INFO("parity=" << static_cast<int>(parity));
			INFO("x=" << x);
			CHECK_THAT(std::abs(reconstructed - expected),
			           Catch::Matchers::WithinAbs(0.0, 1e-13));
		}
	}
}

TEST_CASE("driver routing rejects non-finite constant polynomial coefficients",
          "[qsvt-driver][poly][controls][invalid][finite]") {
	auto sandbox = TestSandbox{"driver-test"};
	using namespace qsvt::driver::impl;
	auto qsp_execution = make_sequenced_qsp_execution();
	for (double const invalid : {
					 std::numeric_limits<double>::quiet_NaN(),
					 std::numeric_limits<double>::infinity(),
			 }) {
		auto const payload = utils::reader::json::Polynomial{
				.coefficients = {invalid},
				.basis = utils::reader::json::Basis::Monomial,
				.parameters = {},
				.minimum_order = 0,
		};
		auto variant = driver_common::make_polynomial_variant(payload, false);
		REQUIRE(variant);
		CHECK_FALSE(constant_target_from_variant(*variant).has_value());
		auto controls = solve_controls(qsp_execution, *variant);
		INFO("invalid=" << invalid);
		REQUIRE_FALSE(controls);
		CHECK(controls.error() == "Generalized phase solving failed");
	}
}

TEST_CASE("Auto hermitianizes non-Hermitian GQSP inputs",
          "[qsvt-driver][integration][gqsp][route][fallback]") {
	auto sandbox = TestSandbox{"driver-test"};
	Eigen::Matrix2d matrix = Eigen::Matrix2d::Zero();
	matrix(0, 1) = 1.0;
	auto matrix_file = sandbox.file("matrix", ".h5");
	auto gqsp_file = sandbox.file("gqsp", ".json");
	auto data_file = sandbox.file("data", ".h5");
	auto auto_output = sandbox.file("state-auto", ".h5");
	auto hermitianized_output = sandbox.file("state-hermitianized", ".h5");
	write_dense_matrix_h5(matrix_file, matrix);
	write_gqsp_angles_json(gqsp_file, {0.2, -0.1, 0.3}, {0.0, 0.1, -0.2});
	REQUIRE(utils::io::state_vector::write_state_vector(
			data_file, test::support::basis_state(2, 1)));

	REQUIRE(run_driver_with_data_state(
							matrix_file, gqsp_file, data_file, auto_output,
							PostselectionMode::Auto, false, QSVTMethod::Generalized,
							qsvt_tools::GQSVTStrategy::Auto) == EXIT_SUCCESS);
	REQUIRE(run_driver_with_data_state(
							matrix_file, gqsp_file, data_file, hermitianized_output,
							PostselectionMode::Auto, false, QSVTMethod::Generalized,
							qsvt_tools::GQSVTStrategy::Hermitianized) == EXIT_SUCCESS);

	auto auto_state = utils::io::state_vector::read_state_vector(auto_output);
	auto hermitianized_state =
			utils::io::state_vector::read_state_vector(hermitianized_output);
	REQUIRE(auto_state.has_value());
	REQUIRE(hermitianized_state.has_value());
	REQUIRE(auto_state->size() == 16);
	REQUIRE(hermitianized_state->size() == 16);
	auto aligned_hermitianized =
			align_global_phase(*hermitianized_state, *auto_state);
	REQUIRE((aligned_hermitianized - *auto_state).norm() < 1e-10);
}

TEST_CASE(
		"run_simulation polynomial auto path is stable for simple 0.5x^n monomials",
		"[qsvt-driver][integration][poly][monomial]") {
	auto sandbox = TestSandbox{"driver-test"};
	Eigen::Matrix4d const matrix =
			(Eigen::Vector4d(-1.0, -0.5, 0.5, 1.0)).asDiagonal();
	auto matrix_file = sandbox.file("matrix", ".h5");
	write_dense_matrix_h5(matrix_file, matrix);

	for (int degree = 1; degree <= 5; ++degree) {
		std::vector<double> coeffs(static_cast<std::size_t>(degree + 1), 0.0);
		coeffs[static_cast<std::size_t>(degree)] = 0.5;
		auto poly_file = sandbox.file("poly-monomial", ".json");
		write_polynomial_json(poly_file, coeffs,
		                      utils::reader::json::Basis::Monomial);

		qsvt::driver::CliConfig const cfg{
				.matrix_path = matrix_file,
				.embedded_operator_file = std::nullopt,
				.qsp_input_path = poly_file,
				.verbose = false,
				.quiet = true,
				.workflow = WorkflowMode::Embedded,
				.rhs_state_file = std::nullopt,
				.state_file = std::nullopt,
				.data_state_file = std::nullopt,
				.preset_state = InitialStatePreset::Plus,
				.state_output = std::nullopt,
				.solution_output = std::nullopt,
				.postselection = PostselectionMode::Auto,
				.qsp_profile = std::nullopt,
		};
		REQUIRE(qsvt::driver::run_simulation(cfg) == EXIT_SUCCESS);
	}
}

TEST_CASE("run_simulation rejects non-contractive polynomial payload",
          "[qsvt-driver][integration][poly][invalid]") {
	auto sandbox = TestSandbox{"driver-test"};
	Eigen::Matrix2d const identity = Eigen::Matrix2d::Identity();
	Eigen::MatrixXcd matrix_dynamic = identity.cast<std::complex<double>>();
	auto qubits_expected =
			qsvt::driver::detail::compute_required_qubits(matrix_dynamic);
	REQUIRE(qubits_expected);
	int const total_qubits = qubits_expected.value_or(0);
	REQUIRE(total_qubits > 0);

	auto matrix_file = sandbox.file("matrix", ".h5");
	auto poly_file = sandbox.file("poly-invalid", ".json");
	auto input_state_file = sandbox.file("state-in", ".h5");
	auto output_state_file = sandbox.file("state-out", ".h5");

	write_dense_matrix_h5(matrix_file, identity);
	write_polynomial_json(poly_file, {1.1}, utils::reader::json::Basis::Monomial,
	                      0);

	Eigen::Vector2cd input;
	input << std::complex<double>{1.0, 0.0}, std::complex<double>{0.0, 0.0};
	auto full_input = embed_right_isometry_input(input, total_qubits);
	REQUIRE(utils::io::state_vector::write_state_vector(input_state_file,
	                                                    full_input));

	int const rc =
			run_driver_with_state(matrix_file, poly_file, input_state_file,
	                          output_state_file, PostselectionMode::None);
	REQUIRE(rc == EXIT_FAILURE);
}

TEST_CASE("run_simulation rejects Laurent payload with negative minimum order",
          "[qsvt-driver][integration][poly][laurent]") {
	auto sandbox = TestSandbox{"driver-test"};
	Eigen::Matrix2d const identity = Eigen::Matrix2d::Identity();
	auto matrix_file = sandbox.file("matrix", ".h5");
	auto laurent_poly_file = sandbox.file("poly-laurent", ".json");
	auto data_file = sandbox.file("data-in", ".h5");
	auto laurent_auto_output = sandbox.file("state-out-laurent-auto", ".h5");
	auto laurent_direct_output = sandbox.file("state-out-laurent-direct", ".h5");

	write_dense_matrix_h5(matrix_file, identity);
	write_polynomial_json(laurent_poly_file, {0.3, 0.4},
	                      utils::reader::json::Basis::Laurent, -1);

	Eigen::Vector2cd input;
	input << std::complex<double>{0.31, -0.21}, std::complex<double>{0.49, 0.77};
	input.normalize();
	REQUIRE(utils::io::state_vector::write_state_vector(data_file, input));

	int const rc_laurent_auto =
			run_driver_with_data_state(matrix_file, laurent_poly_file, data_file,
	                               laurent_auto_output, PostselectionMode::None);
	REQUIRE(rc_laurent_auto == EXIT_FAILURE);
	REQUIRE(run_driver_with_data_state(
							matrix_file, laurent_poly_file, data_file, laurent_direct_output,
							PostselectionMode::None, false, QSVTMethod::Generalized,
							qsvt_tools::GQSVTStrategy::DirectHermitian) == EXIT_FAILURE);
}

TEST_CASE("run_simulation preserves positive-offset Laurent payloads",
          "[qsvt-driver][integration][poly][laurent]") {
	auto sandbox = TestSandbox{"driver-test"};
	Eigen::Matrix2d const matrix = (Eigen::Vector2d(0.25, -0.75)).asDiagonal();
	auto matrix_file = sandbox.file("matrix", ".h5");
	auto positive_laurent_file = sandbox.file("poly-laurent-positive", ".json");
	auto constant_laurent_file = sandbox.file("poly-laurent-constant", ".json");
	auto data_file = sandbox.file("data-in", ".h5");
	auto positive_output = sandbox.file("state-out-positive-laurent", ".h5");
	auto constant_output = sandbox.file("state-out-constant-laurent", ".h5");

	write_dense_matrix_h5(matrix_file, matrix);
	write_polynomial_json(positive_laurent_file, {0.5},
	                      utils::reader::json::Basis::Laurent, 2);
	write_polynomial_json(constant_laurent_file, {0.5},
	                      utils::reader::json::Basis::Laurent, 0);

	Eigen::Vector2cd input;
	input << std::complex<double>{0.38, -0.17}, std::complex<double>{0.44, 0.79};
	input.normalize();
	REQUIRE(utils::io::state_vector::write_state_vector(data_file, input));

	REQUIRE(run_driver_with_data_state(
							matrix_file, positive_laurent_file, data_file, positive_output,
							PostselectionMode::None, false, QSVTMethod::Generalized,
							qsvt_tools::GQSVTStrategy::DirectHermitian) == EXIT_SUCCESS);
	REQUIRE(run_driver_with_data_state(
							matrix_file, constant_laurent_file, data_file, constant_output,
							PostselectionMode::None, false, QSVTMethod::Generalized,
							qsvt_tools::GQSVTStrategy::DirectHermitian) == EXIT_SUCCESS);

	auto positive_state =
			utils::io::state_vector::read_state_vector(positive_output);
	auto constant_state =
			utils::io::state_vector::read_state_vector(constant_output);
	REQUIRE(positive_state);
	REQUIRE(constant_state);
	REQUIRE(positive_state->size() == constant_state->size());

	auto aligned_constant = align_global_phase(*constant_state, *positive_state);
	REQUIRE((aligned_constant - *positive_state).norm() > 1e-3);
}
