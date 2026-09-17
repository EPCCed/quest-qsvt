#include "qsvt_driver_test_helpers.hpp"

#include "detail.hpp"

#include <algorithm>
#include <array>
#include <concepts>
#include <ranges>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

namespace {

template <typename Spec>
concept TypedGeneralizedSpec =
		requires(Spec const& spec) {
			{ spec.transform } -> std::same_as<qsvt_tools::GQSVTTransform const&>;
			{ spec.presentation_gate_count } -> std::same_as<std::size_t const&>;
		} && !requires(Spec const& spec) { spec.circuit; } &&
		!requires(Spec const& spec) { spec.strategy; } &&
		!requires(Spec const& spec) { spec.postselection; } &&
		!requires(Spec const& spec) { spec.parity; } &&
		!requires(Spec const& spec) { spec.total_qubits; };

template <typename Spec>
concept TypedClassicSpec =
		requires(Spec const& spec) {
			{ spec.transform } -> std::same_as<qsvt_tools::QSVTTransform const&>;
			{ spec.presentation_phase_count } -> std::same_as<std::size_t const&>;
		} && !requires(Spec const& spec) { spec.circuit; } &&
		!requires(Spec const& spec) { spec.phases; } &&
		!requires(Spec const& spec) { spec.total_qubits; };

static_assert(TypedGeneralizedSpec<qsvt::driver::impl::GQSVTSpec>);
static_assert(TypedClassicSpec<qsvt::driver::impl::QSVTSpec>);

}  // namespace

TEST_CASE("driver tests start with a live QuEST environment",
          "[qsvt-driver][quest-env]") {
	auto sandbox = TestSandbox{"driver-test"};
	REQUIRE(isQuESTEnvInit() != 0);
}

TEST_CASE("parse_init_state recognises presets", "[qsvt-driver][init]") {
	auto sandbox = TestSandbox{"driver-test"};
	auto zero = qsvt::driver::parse_init_state("zero");
	REQUIRE(zero);
	CHECK(*zero == InitialStatePreset::Zero);

	auto plus = qsvt::driver::parse_init_state("plus");
	REQUIRE(plus);
	CHECK(*plus == InitialStatePreset::Plus);

	auto random = qsvt::driver::parse_init_state("random");
	REQUIRE(random);
	CHECK(*random == InitialStatePreset::Random);

	auto invalid = qsvt::driver::parse_init_state("invalid");
	CHECK_FALSE(invalid);
}

TEST_CASE("parse_postselection recognises all modes",
          "[qsvt-driver][postselection]") {
	auto sandbox = TestSandbox{"driver-test"};
	auto auto_mode = qsvt::driver::parse_postselection("auto");
	REQUIRE(auto_mode);
	CHECK(*auto_mode == PostselectionMode::Auto);
	CHECK(qsvt::driver::postselection_label(*auto_mode) == "auto");

	auto odd_mode = qsvt::driver::parse_postselection("odd");
	REQUIRE(odd_mode);
	CHECK(*odd_mode == PostselectionMode::Odd);

	auto even_mode = qsvt::driver::parse_postselection("even");
	REQUIRE(even_mode);
	CHECK(*even_mode == PostselectionMode::Even);

	auto none_mode = qsvt::driver::parse_postselection("none");
	REQUIRE(none_mode);
	CHECK(*none_mode == PostselectionMode::None);

	auto invalid = qsvt::driver::parse_postselection("invalid");
	CHECK_FALSE(invalid);
}

TEST_CASE("parse_method recognises supported methods",
          "[qsvt-driver][method]") {
	auto sandbox = TestSandbox{"driver-test"};
	auto generalized = qsvt::driver::parse_method("generalized");
	REQUIRE(generalized);
	CHECK(*generalized == QSVTMethod::Generalized);
	CHECK(qsvt::driver::method_label(*generalized) == "generalized");

	auto classic = qsvt::driver::parse_method("classic");
	REQUIRE(classic);
	CHECK(*classic == QSVTMethod::Classic);

	auto invalid = qsvt::driver::parse_method("invalid");
	CHECK_FALSE(invalid);
}

TEST_CASE("parse_generalized_strategy recognises supported routes",
          "[qsvt-driver][strategy]") {
	auto sandbox = TestSandbox{"driver-test"};
	auto auto_route = qsvt::driver::parse_generalized_strategy("auto");
	REQUIRE(auto_route.has_value());
	CHECK(*auto_route == qsvt_tools::GQSVTStrategy::Auto);
	CHECK(qsvt::driver::generalized_strategy_label(*auto_route) == "auto");

	auto direct = qsvt::driver::parse_generalized_strategy("direct-hermitian");
	REQUIRE(direct.has_value());
	CHECK(*direct == qsvt_tools::GQSVTStrategy::DirectHermitian);

	auto hermitianized =
			qsvt::driver::parse_generalized_strategy("hermitianized");
	REQUIRE(hermitianized.has_value());
	CHECK(*hermitianized == qsvt_tools::GQSVTStrategy::Hermitianized);

	auto multiplication =
			qsvt::driver::parse_generalized_strategy("multiplication");
	REQUIRE(multiplication.has_value());
	CHECK(*multiplication == qsvt_tools::GQSVTStrategy::Multiplication);

	auto invalid = qsvt::driver::parse_generalized_strategy("invalid");
	CHECK_FALSE(invalid.has_value());
}

TEST_CASE("qsp_failure_to_string preserves stable solver diagnostics",
          "[qsvt-driver][errors]") {
	auto sandbox = TestSandbox{"driver-test"};
	using Code = qsvt::cli_driver::qsp_solvers::PipelineFailureCode;
	using enum qsvt::cli_driver::qsp_solvers::PipelineFailureCode;
	auto constexpr cases = std::array{
			std::pair{invalid_request, std::string_view{"invalid solver parameters"}},
			std::pair{invalid_configuration,
	              std::string_view{"invalid solver parameters"}},
			std::pair{approximation_failure, std::string_view{"convergence failure"}},
			std::pair{invalid_polynomial, std::string_view{"invalid polynomial"}},
			std::pair{
					basis_conversion_failure,
					std::string_view{
							"invalid polynomial: unsupported basis conversion to Laurent"}},
			std::pair{non_contractive_target,
	              std::string_view{"invalid polynomial: unit-circle sup norm "
	                               "must satisfy ||B||_inf < 1"}},
			std::pair{convergence_failure, std::string_view{"convergence failure"}},
			std::pair{numerical_failure, std::string_view{"numerical instability"}},
			std::pair{resource_limit, std::string_view{"solver resource limit"}},
			std::pair{executor_failure, std::string_view{"solver executor failure"}},
			std::pair{unknown_failure, std::string_view{"unknown error"}},
	};
	std::ranges::for_each(cases, [](std::pair<Code, std::string_view> test_case) {
		CHECK(qsvt::cli_driver::qsp_failure_to_string(test_case.first) ==
		      test_case.second);
	});
}

TEST_CASE("driver diagnostics reject the minimum Laurent offset without UB",
          "[qsvt-driver][polynomial][support]") {
	auto sandbox = TestSandbox{"driver-test"};
	Eigen::VectorXcd coefficients(1);
	coefficients << std::complex<double>{0.25, 0.0};
	qsvt::cli_driver::PolyVariant const input{qsvt::cli_driver::PolyLaurent{
			std::move(coefficients), std::numeric_limits<int>::min()}};

	auto const normalized = qsvt::cli_driver::make_gqsp_solver_polynomial(input);
	auto const& retained = std::get<qsvt::cli_driver::PolyLaurent>(normalized);
	CHECK(retained.offset() == std::numeric_limits<int>::min());
	CHECK_FALSE(qsvt::cli_driver::estimate_unit_circle_sup_norm(input));
}

TEST_CASE("driver preserves negative Laurent support for solver rejection",
          "[qsvt-driver][polynomial][support]") {
	auto sandbox = TestSandbox{"driver-test"};
	Eigen::VectorXcd coefficients(1);
	coefficients << std::complex<double>{0.25, 0.0};
	qsvt::cli_driver::PolyVariant const input{
			qsvt::cli_driver::PolyLaurent{std::move(coefficients), -1}};

	auto const prepared = qsvt::cli_driver::make_gqsp_solver_polynomial(input);
	auto const& retained = std::get<qsvt::cli_driver::PolyLaurent>(prepared);

	CHECK(retained.offset() == -1);
	CHECK(retained.size() == 1);
	CHECK(retained.at(-1) == std::complex<double>{0.25, 0.0});
}

TEST_CASE("driver retains tiny nonzero negative Laurent coefficients",
          "[qsvt-driver][polynomial][support]") {
	auto sandbox = TestSandbox{"driver-test"};
	auto const tiny = std::numeric_limits<double>::denorm_min();
	Eigen::VectorXcd coefficients(2);
	coefficients << std::complex<double>{tiny, 0.0},
			std::complex<double>{0.25, 0.0};
	qsvt::cli_driver::PolyVariant const input{
			qsvt::cli_driver::PolyLaurent{std::move(coefficients), -1}};

	auto const prepared = qsvt::cli_driver::make_gqsp_solver_polynomial(input);
	auto const& retained = std::get<qsvt::cli_driver::PolyLaurent>(prepared);

	CHECK(retained.offset() == -1);
	CHECK(retained.size() == 2);
	CHECK(retained.at(-1) == std::complex<double>{tiny, 0.0});
	CHECK(retained.at(0) == std::complex<double>{0.25, 0.0});
}

TEST_CASE("driver error formatting preserves every structured executor family",
          "[qsvt-driver][errors][structured]") {
	auto sandbox = TestSandbox{"driver-test"};
	using qsvt::driver::impl::DriverError;
	using qsvt::driver::impl::format_driver_error;

	auto const build =
			format_driver_error(DriverError{qsvt_tools::TransformBuildError{
					.code = qsvt_tools::TransformBuildErrorCode::circuit_build_failed,
					.cause =
							qsvt_tools::circuit::BuildError{
									.code = qsvt_tools::circuit::BuildErrorCode::duplicate_target,
							},
					.detail = "factory rejected the circuit",
			}});
	CHECK(build.find("[circuit-build-failed]") != std::string::npos);
	CHECK(build.find("factory rejected the circuit") != std::string::npos);
	CHECK(build.find("cause:") != std::string::npos);

	auto const preparation = qsvt_tools::backend::quest::PrepareError{
			.code = qsvt_tools::backend::quest::PrepareErrorCode::lowering_failed,
			.instruction_index = 7U,
			.detail = "native lowering rejected a gate",
	};
	auto const prepared = format_driver_error(DriverError{preparation});
	CHECK(prepared.find("[lowering-failed]") != std::string::npos);
	CHECK(prepared.find("instruction 7") != std::string::npos);
	CHECK(prepared.find("native lowering rejected a gate") != std::string::npos);

	auto const executed = format_driver_error(
			DriverError{qsvt_tools::backend::quest::ExecutionError{
					.code = qsvt_tools::backend::quest::ExecutionErrorCode::
							preparation_failed,
					.instruction_index = 3U,
					.qureg_invariant = qsvt_tools::backend::quest::QuregScalarInvariant::
							amplitude_count_mismatch,
					.preparation_cause = preparation,
					.detail = "execution could not start",
			}});
	CHECK(executed.find("[preparation-failed]") != std::string::npos);
	CHECK(executed.find("instruction 3") != std::string::npos);
	CHECK(executed.find("amplitude-count-mismatch") != std::string::npos);
	CHECK(executed.find("[lowering-failed]") != std::string::npos);

	auto const transformed = format_driver_error(
			DriverError{qsvt_tools::backend::quest::QuestTransformError{
					.context =
							{
									.code = qsvt_tools::TransformExecutionErrorCode::
											output_postselection_failed,
									.detail = "projector application failed",
							},
					.cause =
							qsvt_tools::backend::quest::ExecutionError{
									.code = qsvt_tools::backend::quest::ExecutionErrorCode::
											preparation_failed,
									.instruction_index = 3U,
									.qureg_invariant = qsvt_tools::backend::quest::
											QuregScalarInvariant::amplitude_count_mismatch,
									.preparation_cause = preparation,
									.detail = "execution could not start",
							},
			}});
	CHECK(transformed.find("[output-postselection-failed]") != std::string::npos);
	CHECK(transformed.find("projector application failed") != std::string::npos);
	CHECK(transformed.find("[preparation-failed]") != std::string::npos);
	CHECK(transformed.find("instruction 3") != std::string::npos);
	CHECK(transformed.find("amplitude-count-mismatch") != std::string::npos);
	CHECK(transformed.find("[lowering-failed]") != std::string::npos);
}

TEST_CASE("convert_to_dense handles sparse matrices", "[qsvt-driver][matrix]") {
	auto sandbox = TestSandbox{"driver-test"};
	Eigen::SparseMatrix<double> sparse(2, 2);
	sparse.insert(0, 0) = 1.0;
	sparse.insert(1, 1) = -0.5;
	sparse.makeCompressed();

	qsvt::driver::detail::MatrixVariant variant = sparse;
	auto dense = qsvt::driver::detail::convert_to_dense(variant);

	REQUIRE(dense.rows() == 2);
	REQUIRE(dense.cols() == 2);
	CHECK(dense(0, 0) == std::complex<double>{1.0, 0.0});
	CHECK(dense(1, 1) == std::complex<double>{-0.5, 0.0});
	CHECK(dense(0, 1) == std::complex<double>{0.0, 0.0});
}

TEST_CASE("compute_required_qubits validates power of two sizes",
          "[qsvt-driver][qubits]") {
	auto sandbox = TestSandbox{"driver-test"};
	Eigen::MatrixXcd matrix = Eigen::MatrixXcd::Zero(2, 2);
	auto ok = qsvt::driver::detail::compute_required_qubits(matrix);
	REQUIRE(ok);
	CHECK(*ok >= 0);
	auto classic = qsvt::driver::detail::compute_required_qubits(
			matrix, QSVTMethod::Classic);
	REQUIRE(classic);
	CHECK(*classic < *ok);

	Eigen::MatrixXcd rectangular = Eigen::MatrixXcd::Zero(3, 5);
	auto rectangular_gqsvt =
			qsvt::driver::detail::compute_required_qubits(rectangular);
	auto rectangular_classic = qsvt::driver::detail::compute_required_qubits(
			rectangular, QSVTMethod::Classic);
	REQUIRE(rectangular_gqsvt);
	REQUIRE(rectangular_classic);
	CHECK(*rectangular_gqsvt == 6);
	CHECK(*rectangular_classic == 5);
}
