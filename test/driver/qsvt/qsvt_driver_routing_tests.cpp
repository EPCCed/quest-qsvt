#include "qsvt_driver_test_helpers.hpp"

#include "detail.hpp"

#include <array>
#include <cfenv>
#include <charconv>
#include <limits>
#include <random>
#include <sstream>

#include <spdlog/sinks/ostream_sink.h>

namespace {

class ScopedDefaultLogger final {
 public:
	explicit ScopedDefaultLogger(std::ostream& output)
			: previous_{spdlog::default_logger()},
				captured_{std::make_shared<spdlog::logger>(
						"qsvt-driver-capture",
						std::make_shared<spdlog::sinks::ostream_sink_mt>(output))} {
		captured_->set_level(spdlog::level::trace);
		captured_->set_pattern("%v");
		spdlog::set_default_logger(captured_);
	}

	~ScopedDefaultLogger() { spdlog::set_default_logger(previous_); }

	ScopedDefaultLogger(ScopedDefaultLogger const&) = delete;
	auto operator=(ScopedDefaultLogger const&) -> ScopedDefaultLogger& = delete;
	ScopedDefaultLogger(ScopedDefaultLogger&&) = delete;
	auto operator=(ScopedDefaultLogger&&) -> ScopedDefaultLogger& = delete;

 private:
	std::shared_ptr<spdlog::logger> previous_;
	std::shared_ptr<spdlog::logger> captured_;
};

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

auto logged_size(std::string_view text, std::string_view label)
		-> std::optional<std::size_t> {
	auto const found = text.find(label);
	if (found == std::string_view::npos) {
		return std::nullopt;
	}
	auto const first = text.find_first_not_of(' ', found + label.size());
	if (first == std::string_view::npos) {
		return std::nullopt;
	}
	auto value = std::size_t{};
	auto const last = text.find('\n', first);
	auto const end =
			text.data() + (last == std::string_view::npos ? text.size() : last);
	auto const parsed = std::from_chars(text.data() + first, end, value);
	return parsed.ec == std::errc{} ? std::optional{value} : std::nullopt;
}

}  // namespace

TEST_CASE("verbose typed execution reports disjoint storage categories",
          "[qsvt-driver][integration][verbose][storage]") {
	Eigen::Matrix2d matrix = Eigen::Matrix2d::Zero();
	matrix(0, 1) = 0.75;
	TempPath matrix_file{"matrix-verbose", ".h5"};
	TempPath polynomial_file{"poly-verbose", ".json"};
	write_dense_matrix_h5(matrix_file.path, matrix);
	write_polynomial_json(polynomial_file.path, {0.0, 0.5},
	                      utils::reader::json::Basis::Monomial);

	auto const config = qsvt::driver::CliConfig{
			.matrix_path = matrix_file.path,
			.embedded_operator_file = std::nullopt,
			.qsp_input_path = polynomial_file.path,
			.verbose = true,
			.quiet = true,
			.workflow = WorkflowMode::Embedded,
			.method = QSVTMethod::Generalized,
			.rhs_state_file = std::nullopt,
			.state_file = std::nullopt,
			.data_state_file = std::nullopt,
			.preset_state = InitialStatePreset::Plus,
			.state_output = std::nullopt,
			.solution_output = std::nullopt,
			.postselection = PostselectionMode::Auto,
			.generalized_strategy = qsvt_tools::GQSVTStrategy::Auto,
	};

	std::ostringstream log;
	{
		ScopedDefaultLogger capture{log};
		REQUIRE(qsvt::driver::run_simulation(config) == EXIT_SUCCESS);
	}
	auto const text = log.str();
	for (auto const label : {
					 "Postselection input probability (absolute):",
					 "Postselection success probability (absolute):",
					 "Postselection conditioned:",
					 "Circuit persistent host model bytes:",
					 "Circuit persistent unique unitary payload bytes:",
					 "Circuit persistent storage complete:",
					 "Circuit persistent storage overflow:",
					 "Prepared host model total bytes:",
					 "Prepared shared program host model bytes:",
					 "Prepared transform owner host bytes:",
					 "Prepared shared program implementation object bytes:",
					 "Prepared shared program lowered program capacity bytes:",
					 "Prepared shared program native binding capacity bytes:",
					 "Prepared shared program application metadata capacity bytes:",
					 "Prepared shared program execution workspace capacity bytes:",
					 "Prepared shared program native cache owner capacity bytes:",
					 "Prepared shared program native cache lookup capacity bytes:",
					 "Prepared shared program scratch entry capacity bytes:",
					 "Prepared shared program coordinate workspace capacity bytes:",
					 "Prepared shared program coordinate cover capacity bytes:",
					 "Prepared native host element bytes:",
					 "Prepared modeled native device element bytes:",
					 "Prepared structured scratch resident bytes:",
					 "Prepared largest structured scratch bytes:",
					 "Prepared structured scratch matrix count:",
					 "Prepared native matrix compilations:",
					 "Prepared native matrix cache hits:",
					 "Prepared coordinate projector compilations:",
					 "Prepared coordinate projector cache hits:",
					 "Prepared coordinate cover cube count:",
					 "Prepared coordinate cover cube capacity:",
					 "Prepared coordinate uncompressed selected count:",
					 "Prepared predicted coordinate native calls:",
					 "Prepared live native handles:",
					 "Prepared main instruction count:",
					 "Prepared continuation instruction count:",
					 "Prepared host model arithmetic complete:",
					 "Prepared host model overflow:",
					 "Warm execution instructions applied:",
					 "Warm execution preparation storage blocks:",
					 "Warm execution application storage blocks:",
					 "Warm execution native matrix compilations:",
					 "Warm execution scratch refills:",
					 "Warm execution scratch syncs:",
					 "Warm execution coordinate native calls:",
					 "QuEST state-vector logical amplitude bytes:",
					 "Measured process peak RSS (external): not measured by driver",
			 }) {
		INFO(label);
		CHECK(text.find(label) != std::string::npos);
	}
	auto const total = logged_size(text, "Prepared host model total bytes:");
	auto const shared =
			logged_size(text, "Prepared shared program host model bytes:");
	auto const owners = logged_size(text, "Prepared transform owner host bytes:");
	auto const projectors =
			logged_size(text, "Prepared projector host element bytes:");
	auto const main = logged_size(text, "Prepared main instruction count:");
	auto const continuation =
			logged_size(text, "Prepared continuation instruction count:");
	auto const applied =
			logged_size(text, "Warm execution instructions applied:");
	auto const unique_unitary = logged_size(
			text, "Circuit persistent unique unitary payload bytes:");
	auto const prepared_capacity_labels = std::array{
			"Prepared shared program implementation object bytes:",
			"Prepared shared program lowered program capacity bytes:",
			"Prepared shared program native binding capacity bytes:",
			"Prepared shared program application metadata capacity bytes:",
			"Prepared shared program execution workspace capacity bytes:",
			"Prepared shared program native cache owner capacity bytes:",
			"Prepared shared program native cache lookup capacity bytes:",
			"Prepared shared program scratch entry capacity bytes:",
			"Prepared shared program coordinate workspace capacity bytes:",
			"Prepared shared program coordinate cover capacity bytes:",
	};
	auto prepared_capacity_sum = std::size_t{};
	for (auto const label : prepared_capacity_labels) {
		auto const value = logged_size(text, label);
		REQUIRE(value);
		prepared_capacity_sum += *value;
	}
	REQUIRE(total);
	REQUIRE(shared);
	REQUIRE(owners);
	REQUIRE(projectors);
	REQUIRE(main);
	REQUIRE(continuation);
	REQUIRE(applied);
	REQUIRE(unique_unitary);
	CHECK(*unique_unitary > 0U);
	CHECK(*total == *shared + *owners + *projectors);
	CHECK(prepared_capacity_sum <= *shared);
	CHECK(*applied == *main + *continuation);
	CHECK(text.find("Prepared host model arithmetic complete: true") !=
	      std::string::npos);
	CHECK(text.find("Prepared host model overflow: false") != std::string::npos);
}

TEST_CASE(
		"typed execution records absolute probability before separate conditioning",
		"[qsvt-driver][integration][postselection][typed]") {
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
	auto built = polynomial_gqsvt_spec(polynomial, input, WorkflowMode::Embedded,
	                                   PostselectionMode::Auto,
	                                   qsvt_tools::GQSVTStrategy::Auto);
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
	auto built = polynomial_gqsvt_spec(polynomial, input, WorkflowMode::Embedded,
	                                   PostselectionMode::Auto,
	                                   qsvt_tools::GQSVTStrategy::Auto);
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

TEST_CASE("typed driver none postselection executes only the admitted unitary",
          "[qsvt-driver][integration][postselection][none][typed]") {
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

TEST_CASE(
		"run_simulation generalized auto routes postselected Hermitian polynomials "
		"through Hermitianization and rejects direct",
		"[qsvt-driver][integration][poly][route][direct][hermitianized]") {
	Eigen::Matrix2d const matrix = (Eigen::Vector2d(-0.5, 1.0)).asDiagonal();
	TempPath matrix_file{"matrix", ".h5"};
	TempPath poly_file{"poly-odd", ".json"};
	TempPath data_file{"data", ".h5"};
	TempPath auto_output{"state-auto", ".h5"};
	TempPath direct_output{"state-direct", ".h5"};
	TempPath hermitianized_output{"state-hermitianized", ".h5"};
	write_dense_matrix_h5(matrix_file.path, matrix);
	write_polynomial_json(poly_file.path, {0.0, 0.5},
	                      utils::reader::json::Basis::Monomial);
	REQUIRE(utils::io::state_vector::write_state_vector(
			data_file.path, test::support::basis_state(2, 0)));

	REQUIRE(run_driver_with_data_state(
							matrix_file.path, poly_file.path, data_file.path,
							auto_output.path, PostselectionMode::Auto, false,
							QSVTMethod::Generalized,
							qsvt_tools::GQSVTStrategy::Auto) == EXIT_SUCCESS);
	REQUIRE(run_driver_with_data_state(
							matrix_file.path, poly_file.path, data_file.path,
							direct_output.path, PostselectionMode::Auto, false,
							QSVTMethod::Generalized,
							qsvt_tools::GQSVTStrategy::DirectHermitian) == EXIT_FAILURE);
	REQUIRE(run_driver_with_data_state(
							matrix_file.path, poly_file.path, data_file.path,
							hermitianized_output.path, PostselectionMode::Auto, false,
							QSVTMethod::Generalized,
							qsvt_tools::GQSVTStrategy::Hermitianized) == EXIT_SUCCESS);

	auto auto_state =
			utils::io::state_vector::read_state_vector(auto_output.path);
	auto hermitianized_state =
			utils::io::state_vector::read_state_vector(hermitianized_output.path);
	REQUIRE(auto_state.has_value());
	REQUIRE(hermitianized_state.has_value());
	REQUIRE_FALSE(std::filesystem::exists(direct_output.path));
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
	Eigen::Matrix2d matrix = Eigen::Matrix2d::Zero();
	matrix(0, 1) = 1.0;
	TempPath matrix_file{"matrix", ".h5"};
	TempPath poly_file{"poly-odd", ".json"};
	TempPath data_file{"data", ".h5"};
	TempPath auto_output{"state-auto", ".h5"};
	TempPath multiplication_output{"state-multiplication", ".h5"};
	TempPath hermitianized_output{"state-hermitianized", ".h5"};
	write_dense_matrix_h5(matrix_file.path, matrix);
	write_polynomial_json(poly_file.path, {0.0, 0.5},
	                      utils::reader::json::Basis::Monomial);
	REQUIRE(utils::io::state_vector::write_state_vector(
			data_file.path, test::support::basis_state(2, 1)));

	REQUIRE(run_driver_with_data_state(
							matrix_file.path, poly_file.path, data_file.path,
							auto_output.path, PostselectionMode::Auto, false,
							QSVTMethod::Generalized,
							qsvt_tools::GQSVTStrategy::Auto) == EXIT_SUCCESS);
	REQUIRE(run_driver_with_data_state(
							matrix_file.path, poly_file.path, data_file.path,
							multiplication_output.path, PostselectionMode::Auto, false,
							QSVTMethod::Generalized,
							qsvt_tools::GQSVTStrategy::Multiplication) == EXIT_SUCCESS);
	REQUIRE(run_driver_with_data_state(
							matrix_file.path, poly_file.path, data_file.path,
							hermitianized_output.path, PostselectionMode::Auto, false,
							QSVTMethod::Generalized,
							qsvt_tools::GQSVTStrategy::Hermitianized) == EXIT_SUCCESS);

	auto auto_state =
			utils::io::state_vector::read_state_vector(auto_output.path);
	auto multiplication_state =
			utils::io::state_vector::read_state_vector(multiplication_output.path);
	auto hermitianized_state =
			utils::io::state_vector::read_state_vector(hermitianized_output.path);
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
	Eigen::Matrix2d matrix = Eigen::Matrix2d::Zero();
	matrix(0, 1) = 1.0;
	TempPath matrix_file{"matrix", ".h5"};
	TempPath poly_file{"poly-laurent-odd", ".json"};
	TempPath data_file{"data", ".h5"};
	TempPath auto_output{"state-auto", ".h5"};
	TempPath multiplication_output{"state-multiplication", ".h5"};
	TempPath monomial_output{"state-monomial", ".h5"};
	write_dense_matrix_h5(matrix_file.path, matrix);
	write_polynomial_json(poly_file.path, {0.5},
	                      utils::reader::json::Basis::Laurent, 1);
	REQUIRE(utils::io::state_vector::write_state_vector(
			data_file.path, test::support::basis_state(2, 1)));

	REQUIRE(run_driver_with_data_state(
							matrix_file.path, poly_file.path, data_file.path,
							auto_output.path, PostselectionMode::Auto, false,
							QSVTMethod::Generalized,
							qsvt_tools::GQSVTStrategy::Auto) == EXIT_SUCCESS);
	REQUIRE(run_driver_with_data_state(
							matrix_file.path, poly_file.path, data_file.path,
							multiplication_output.path, PostselectionMode::Auto, false,
							QSVTMethod::Generalized,
							qsvt_tools::GQSVTStrategy::Multiplication) == EXIT_SUCCESS);

	write_polynomial_json(poly_file.path, {0.0, 0.5},
	                      utils::reader::json::Basis::Monomial);
	REQUIRE(run_driver_with_data_state(
							matrix_file.path, poly_file.path, data_file.path,
							monomial_output.path, PostselectionMode::Auto, false,
							QSVTMethod::Generalized,
							qsvt_tools::GQSVTStrategy::Multiplication) == EXIT_SUCCESS);

	auto auto_state =
			utils::io::state_vector::read_state_vector(auto_output.path);
	auto multiplication_state =
			utils::io::state_vector::read_state_vector(multiplication_output.path);
	auto monomial_state =
			utils::io::state_vector::read_state_vector(monomial_output.path);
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
	Eigen::Matrix2d matrix = Eigen::Matrix2d::Zero();
	matrix(0, 1) = 1.0;
	TempPath matrix_file{"matrix", ".h5"};
	TempPath poly_file{"poly-even", ".json"};
	TempPath data_file{"data", ".h5"};
	TempPath auto_output{"state-auto", ".h5"};
	TempPath multiplication_output{"state-multiplication", ".h5"};
	write_dense_matrix_h5(matrix_file.path, matrix);
	write_polynomial_json(poly_file.path, {0.0, 0.0, 0.5},
	                      utils::reader::json::Basis::Monomial);
	REQUIRE(utils::io::state_vector::write_state_vector(
			data_file.path, test::support::basis_state(2, 1)));

	REQUIRE(run_driver_with_data_state(
							matrix_file.path, poly_file.path, data_file.path,
							auto_output.path, PostselectionMode::Auto, false,
							QSVTMethod::Generalized,
							qsvt_tools::GQSVTStrategy::Auto) == EXIT_SUCCESS);
	REQUIRE(run_driver_with_data_state(
							matrix_file.path, poly_file.path, data_file.path,
							multiplication_output.path, PostselectionMode::Auto, false,
							QSVTMethod::Generalized,
							qsvt_tools::GQSVTStrategy::Multiplication) == EXIT_SUCCESS);

	auto auto_state =
			utils::io::state_vector::read_state_vector(auto_output.path);
	auto multiplication_state =
			utils::io::state_vector::read_state_vector(multiplication_output.path);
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
	auto const build = [&](WorkflowMode workflow,
	                       PostselectionMode postselection) {
		return polynomial_gqsvt_spec(
				mixed_parity, input, workflow, postselection,
				qsvt_tools::GQSVTStrategy::Multiplication);
	};
	auto const require_definite_parity_rejection = [](auto const& built) {
		REQUIRE_FALSE(built);
		CHECK(format_driver_error(built.error()).find(
					"Multiplication routing requires a polynomial payload with definite "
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
		CHECK(format_driver_error(built.error()).find(
					"Solve workflow only supports definite-odd polynomial payloads") !=
		      std::string::npos);
	}
}

TEST_CASE(
		"solve workflow rejects mixed-parity generalized polynomials before routing",
		"[qsvt-driver][poly][route][solve][parity]") {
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

	for (auto const strategy : {qsvt_tools::GQSVTStrategy::Auto,
	                            qsvt_tools::GQSVTStrategy::Hermitianized}) {
		auto built = polynomial_gqsvt_spec(
				mixed_parity, input, WorkflowMode::Solve, PostselectionMode::Auto,
				strategy);
		INFO("strategy=" << static_cast<int>(strategy));
		REQUIRE_FALSE(built);
		CHECK(format_driver_error(built.error()).find(
					"Solve workflow only supports definite-odd polynomial payloads") !=
		      std::string::npos);
	}
}

TEST_CASE(
		"Chebyshev routing preserves native parity without admitting implicit "
		"multiplication conversion",
		"[qsvt-driver][poly][route][multiplication][chebyshev]") {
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
	auto built = polynomial_gqsvt_spec(
			polynomial, input, WorkflowMode::Embedded, PostselectionMode::Auto,
			qsvt_tools::GQSVTStrategy::Auto);
	REQUIRE(built);
	CHECK(built->transform.route() == qsvt_tools::GQSVTStrategy::Hermitianized);
}

TEST_CASE(
		"degree-8105 inverse catalog payload stays native odd and rejects explicit "
		"multiplication without NLFT synthesis",
		"[qsvt-driver][poly][route][multiplication][inverse-catalog]") {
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
	CHECK_FALSE(constant_target_from_variant(route->original_variant).has_value());

	auto const matrix = Eigen::Matrix2cd::Identity().eval();
	auto const input = OperatorInput{
			.matrix = matrix,
			.geometry = describe_matrix_geometry(matrix),
			.factory = {},
			.alpha = 0.0,
	};
	auto built = polynomial_gqsvt_spec(
			polynomial, input, WorkflowMode::Solve, PostselectionMode::Auto,
			qsvt_tools::GQSVTStrategy::Multiplication);
	REQUIRE_FALSE(built);
	CHECK(format_driver_error(built.error()).find(
				"Multiplication routing only supports polynomial payloads already "
				"expressed in Monomial basis or Laurent basis with non-negative "
				"support") != std::string::npos);
}

TEST_CASE(
		"multiplication parity reduction satisfies the independent square-variable "
		"identity",
		"[qsvt-driver][poly][route][multiplication][reduction]") {
	using namespace qsvt::driver::impl;
	using Scalar = std::complex<double>;
	std::mt19937_64 rng{0x5eed'23ULL};
	std::uniform_real_distribution<double> coefficient{-0.2, 0.2};
	auto const samples = std::array{-1.0, -0.73, -0.25, 0.0,
	                                0.19, 0.61, 1.0};

	for (auto const parity : {qsvt_tools::GQSVTParity::Even,
	                          qsvt_tools::GQSVTParity::Odd}) {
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
				reduced_at_square +=
						reduced->at(exponent) * std::pow(x * x, exponent);
			}
			Scalar const reconstructed =
					parity == qsvt_tools::GQSVTParity::Odd
							? Scalar{x, 0.0} * reduced_at_square
							: reduced_at_square;
			INFO("parity=" << static_cast<int>(parity));
			INFO("x=" << x);
			CHECK_THAT(std::abs(reconstructed - expected),
			           Catch::Matchers::WithinAbs(0.0, 1e-13));
		}
	}
}

TEST_CASE("driver constant shortcut rejects non-finite polynomial coefficients",
			  "[qsvt-driver][poly][controls][invalid][finite]") {
	using namespace qsvt::driver::impl;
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
		auto controls = solve_controls(*variant);
		INFO("invalid=" << invalid);
		REQUIRE_FALSE(controls);
		CHECK(controls.error() == "Generalized phase solving failed");
	}
}

TEST_CASE(
		"run_simulation generalized auto keeps explicit GQSP inputs on the "
		"hermitianized non-Hermitian path",
		"[qsvt-driver][integration][gqsp][route][fallback]") {
	Eigen::Matrix2d matrix = Eigen::Matrix2d::Zero();
	matrix(0, 1) = 1.0;
	TempPath matrix_file{"matrix", ".h5"};
	TempPath gqsp_file{"gqsp", ".json"};
	TempPath data_file{"data", ".h5"};
	TempPath auto_output{"state-auto", ".h5"};
	TempPath hermitianized_output{"state-hermitianized", ".h5"};
	write_dense_matrix_h5(matrix_file.path, matrix);
	write_gqsp_angles_json(gqsp_file.path, {0.2, -0.1, 0.3}, {0.0, 0.1, -0.2});
	REQUIRE(utils::io::state_vector::write_state_vector(
			data_file.path, test::support::basis_state(2, 1)));

	REQUIRE(run_driver_with_data_state(
							matrix_file.path, gqsp_file.path, data_file.path,
							auto_output.path, PostselectionMode::Auto, false,
							QSVTMethod::Generalized,
							qsvt_tools::GQSVTStrategy::Auto) == EXIT_SUCCESS);
	REQUIRE(run_driver_with_data_state(
							matrix_file.path, gqsp_file.path, data_file.path,
							hermitianized_output.path, PostselectionMode::Auto, false,
							QSVTMethod::Generalized,
							qsvt_tools::GQSVTStrategy::Hermitianized) == EXIT_SUCCESS);

	auto auto_state =
			utils::io::state_vector::read_state_vector(auto_output.path);
	auto hermitianized_state =
			utils::io::state_vector::read_state_vector(hermitianized_output.path);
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
	Eigen::Matrix4d const matrix =
			(Eigen::Vector4d(-1.0, -0.5, 0.5, 1.0)).asDiagonal();
	TempPath matrix_file{"matrix", ".h5"};
	write_dense_matrix_h5(matrix_file.path, matrix);

	for (int degree = 1; degree <= 5; ++degree) {
		std::vector<double> coeffs(static_cast<std::size_t>(degree + 1), 0.0);
		coeffs[static_cast<std::size_t>(degree)] = 0.5;
		TempPath poly_file{"poly-monomial", ".json"};
		write_polynomial_json(poly_file.path, coeffs,
		                      utils::reader::json::Basis::Monomial);

		qsvt::driver::CliConfig const cfg{
				.matrix_path = matrix_file.path,
				.embedded_operator_file = std::nullopt,
				.qsp_input_path = poly_file.path,
				.verbose = false,
				.quiet = true,
				.workflow = WorkflowMode::Embedded,
				.state_file = std::nullopt,
				.data_state_file = std::nullopt,
				.preset_state = InitialStatePreset::Plus,
				.state_output = std::nullopt,
				.postselection = PostselectionMode::Auto,
		};
		REQUIRE(qsvt::driver::run_simulation(cfg) == EXIT_SUCCESS);
	}
}

TEST_CASE("run_simulation rejects non-contractive polynomial payload",
          "[qsvt-driver][integration][poly][invalid]") {
	Eigen::Matrix2d const identity = Eigen::Matrix2d::Identity();
	Eigen::MatrixXcd matrix_dynamic = identity.cast<std::complex<double>>();
	auto qubits_expected =
			qsvt::driver::detail::compute_required_qubits(matrix_dynamic);
	REQUIRE(qubits_expected);
	int const total_qubits = qubits_expected.value_or(0);
	REQUIRE(total_qubits > 0);

	TempPath matrix_file{"matrix", ".h5"};
	TempPath poly_file{"poly-invalid", ".json"};
	TempPath input_state_file{"state-in", ".h5"};
	TempPath output_state_file{"state-out", ".h5"};

	write_dense_matrix_h5(matrix_file.path, identity);
	write_polynomial_json(poly_file.path, {1.1},
	                      utils::reader::json::Basis::Monomial, 0);

	Eigen::Vector2cd input;
	input << std::complex<double>{1.0, 0.0}, std::complex<double>{0.0, 0.0};
	auto full_input = embed_right_isometry_input(input, total_qubits);
	REQUIRE(utils::io::state_vector::write_state_vector(input_state_file.path,
	                                                    full_input));

	int const rc = run_driver_with_state(
			matrix_file.path, poly_file.path, input_state_file.path,
			output_state_file.path, PostselectionMode::None);
	REQUIRE(rc == EXIT_FAILURE);
}

TEST_CASE("run_simulation accepts Laurent payload with negative minimum order",
          "[qsvt-driver][integration][poly][laurent]") {
	Eigen::Matrix2d const identity = Eigen::Matrix2d::Identity();
	TempPath matrix_file{"matrix", ".h5"};
	TempPath laurent_poly_file{"poly-laurent", ".json"};
	TempPath data_file{"data-in", ".h5"};
	TempPath laurent_auto_output{"state-out-laurent-auto", ".h5"};
	TempPath laurent_direct_output{"state-out-laurent-direct", ".h5"};

	write_dense_matrix_h5(matrix_file.path, identity);
	write_polynomial_json(laurent_poly_file.path, {0.3, 0.4},
	                      utils::reader::json::Basis::Laurent, -1);

	Eigen::Vector2cd input;
	input << std::complex<double>{0.31, -0.21}, std::complex<double>{0.49, 0.77};
	input.normalize();
	REQUIRE(utils::io::state_vector::write_state_vector(data_file.path, input));

	int const rc_laurent_auto = run_driver_with_data_state(
			matrix_file.path, laurent_poly_file.path, data_file.path,
			laurent_auto_output.path, PostselectionMode::None);
	REQUIRE(rc_laurent_auto == EXIT_SUCCESS);
	REQUIRE(run_driver_with_data_state(
							matrix_file.path, laurent_poly_file.path, data_file.path,
							laurent_direct_output.path, PostselectionMode::None, false,
							QSVTMethod::Generalized,
							qsvt_tools::GQSVTStrategy::DirectHermitian) == EXIT_SUCCESS);

	auto laurent_auto_state =
			utils::io::state_vector::read_state_vector(laurent_auto_output.path);
	auto laurent_direct_state =
			utils::io::state_vector::read_state_vector(laurent_direct_output.path);
	REQUIRE(laurent_auto_state);
	REQUIRE(laurent_direct_state);
	REQUIRE(laurent_auto_state->size() == laurent_direct_state->size());
	auto aligned_direct =
			align_global_phase(*laurent_direct_state, *laurent_auto_state);
	REQUIRE((aligned_direct - *laurent_auto_state).norm() < 1e-10);
}

TEST_CASE("run_simulation preserves positive-offset Laurent payloads",
          "[qsvt-driver][integration][poly][laurent]") {
	Eigen::Matrix2d const matrix = (Eigen::Vector2d(0.25, -0.75)).asDiagonal();
	TempPath matrix_file{"matrix", ".h5"};
	TempPath positive_laurent_file{"poly-laurent-positive", ".json"};
	TempPath constant_laurent_file{"poly-laurent-constant", ".json"};
	TempPath data_file{"data-in", ".h5"};
	TempPath positive_output{"state-out-positive-laurent", ".h5"};
	TempPath constant_output{"state-out-constant-laurent", ".h5"};

	write_dense_matrix_h5(matrix_file.path, matrix);
	write_polynomial_json(positive_laurent_file.path, {0.5},
	                      utils::reader::json::Basis::Laurent, 2);
	write_polynomial_json(constant_laurent_file.path, {0.5},
	                      utils::reader::json::Basis::Laurent, 0);

	Eigen::Vector2cd input;
	input << std::complex<double>{0.38, -0.17}, std::complex<double>{0.44, 0.79};
	input.normalize();
	REQUIRE(utils::io::state_vector::write_state_vector(data_file.path, input));

	REQUIRE(run_driver_with_data_state(
							matrix_file.path, positive_laurent_file.path, data_file.path,
							positive_output.path, PostselectionMode::None, false,
							QSVTMethod::Generalized,
							qsvt_tools::GQSVTStrategy::DirectHermitian) == EXIT_SUCCESS);
	REQUIRE(run_driver_with_data_state(
							matrix_file.path, constant_laurent_file.path, data_file.path,
							constant_output.path, PostselectionMode::None, false,
							QSVTMethod::Generalized,
							qsvt_tools::GQSVTStrategy::DirectHermitian) == EXIT_SUCCESS);

	auto positive_state =
			utils::io::state_vector::read_state_vector(positive_output.path);
	auto constant_state =
			utils::io::state_vector::read_state_vector(constant_output.path);
	REQUIRE(positive_state);
	REQUIRE(constant_state);
	REQUIRE(positive_state->size() == constant_state->size());

	auto aligned_constant = align_global_phase(*constant_state, *positive_state);
	REQUIRE((aligned_constant - *positive_state).norm() > 1e-3);
}
