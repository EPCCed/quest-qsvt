#include "solver_test_support.hpp"

#include <hpx/modules/executors.hpp>

#include <Eigen/Core>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <complex>
#include <cstddef>
#include <expected>
#include <limits>
#include <utility>
#include <variant>

using namespace qsp_tools;
using namespace qsp_tools::solvers;
using namespace test::qsp_solvers;

namespace {

template <typename RequestResult>
void check_request_failure(RequestResult const& request,
							 PipelineFailureCode code,
							 PipelineRequestFailure cause) {
	REQUIRE_FALSE(request.has_value());
	CHECK(request.error().location() ==
	      (PipelineFailureLocation{.stage = PipelineStage::validation, .index = 0}));
	CHECK(request.error().code() == code);
	auto const* request_cause =
			std::get_if<PipelineRequestFailure>(&request.error().cause());
	REQUIRE(request_cause != nullptr);
	CHECK(*request_cause == cause);
}

template <typename Polynomial>
[[nodiscard]] auto run_typed_control(Polynomial polynomial,
										 PipelineOptions<Real> options = {}) -> Result {
	auto request = make_polynomial_control_request(std::move(polynomial),
	                                               std::move(options));
	if (!request) {
		return std::unexpected(std::move(request.error()));
	}
	return run_qsp(hpx::execution::sequenced_executor{}, std::move(*request));
}

}  // namespace

TEST_CASE("NLFT solver rejects non-finite coefficients in every input basis",
					"[unit][qsp_solver][invalid][finite]") {
	auto const reject_non_finite = []<typename Polynomial>() {
		for (auto const invalid : {
				 std::numeric_limits<Real>::quiet_NaN(),
				 std::numeric_limits<Real>::infinity(),
				 -std::numeric_limits<Real>::infinity(),
		 }) {
			Eigen::VectorX<Scalar> coefficients(2);
			coefficients << Scalar{}, Scalar{invalid, 0.0};
			auto const polynomial = Polynomial{std::move(coefficients), 0};
			auto request = make_polynomial_control_request(polynomial);

			INFO("basis=" << static_cast<int>(Polynomial::basis_v));
			INFO("invalid=" << invalid);
			check_request_failure(request, PipelineFailureCode::invalid_request,
			                      PipelineRequestFailure::non_finite_polynomial);
		}
	};

	reject_non_finite.template operator()<polynomial::Monomial<Scalar>>();
	reject_non_finite.template operator()<polynomial::Chebyshev<Scalar>>();
	reject_non_finite.template operator()<polynomial::Hermite<Scalar>>();
	reject_non_finite.template operator()<polynomial::Laguerre<Scalar>>();
	reject_non_finite.template operator()<polynomial::Jacobi<Scalar>>();
	reject_non_finite.template operator()<polynomial::Laurent<Scalar>>();
}

TEST_CASE(
		"NLFT solver rejects invalid public parameters before target analysis",
		"[unit][qsp_solver][invalid][parameters]") {
	auto const target = Monomial{{Scalar{}, Scalar{0.5, 0.0}}, 0};
	auto const invalid_tolerances = std::array{
			std::numeric_limits<Real>::quiet_NaN(),
			std::numeric_limits<Real>::infinity(),
			Real{0.0},
			Real{-1.0},
			Real{1.0},
			Real{2.0},
	};

	auto const check_common_options = [&](Options const& options) {
		auto phase = make_polynomial_phase_request(target, options);
		auto control = make_polynomial_control_request(target, options);
		check_request_failure(phase, PipelineFailureCode::invalid_configuration,
		                      PipelineRequestFailure::invalid_stage_policy);
		check_request_failure(control, PipelineFailureCode::invalid_configuration,
		                      PipelineRequestFailure::invalid_stage_policy);
	};

	for (auto const tolerance : invalid_tolerances) {
		auto options = Options{};
		options.completion_tolerance = tolerance;
		INFO("completion_tolerance=" << tolerance);
		check_common_options(options);
	}

	auto invalid_resource_options = std::array{
			[] {
				auto options = Options{};
				options.completion.max_iterations = 0;
				return options;
			}(),
			[] {
				auto options = Options{};
				options.completion.max_grid_size = 0;
				return options;
			}(),
			[] {
				auto options = Options{};
				options.completion.max_workspace_bytes = 0;
				return options;
			}(),
			[] {
				auto options = Options{};
				options.completion.max_work = 0;
				return options;
			}(),
	};
	for (auto const& options : invalid_resource_options) {
		check_common_options(options);
	}

	for (auto const tolerance : invalid_tolerances) {
		auto projection = Options{};
		projection.projection_tolerance = tolerance;
		check_request_failure(
				make_polynomial_phase_request(target, projection),
				PipelineFailureCode::invalid_configuration,
				PipelineRequestFailure::invalid_stage_policy);

		auto response = Options{};
		response.phase_response_tolerance = tolerance;
		check_request_failure(
				make_polynomial_phase_request(target, response),
				PipelineFailureCode::invalid_configuration,
				PipelineRequestFailure::invalid_stage_policy);
	}
}

TEST_CASE("Phase total-error caps require certified source scope",
					"[unit][qsp_solver][invalid][outward_total]") {
	auto options = Options{};
	options.max_outward_response_error = 0x1p-10;

	auto const monomial = Monomial{{Scalar{}, Scalar{0x1p-1, 0.0}}, 0};
	check_request_failure(
			make_polynomial_phase_request(monomial, options),
			PipelineFailureCode::invalid_configuration,
			PipelineRequestFailure::invalid_stage_policy);

	CHECK(make_polynomial_phase_request(monomial).has_value());
	auto const chebyshev = Chebyshev{{Scalar{}, Scalar{0x1p-1, 0.0}}, 0};
	CHECK(make_polynomial_phase_request(chebyshev, options).has_value());

	auto const laurent = Laurent{{Scalar{0x1p-2, 0.0}}, 0};
	check_request_failure(
			make_polynomial_control_request(laurent, options),
			PipelineFailureCode::invalid_configuration,
			PipelineRequestFailure::invalid_stage_policy);
	CHECK(make_polynomial_control_request(laurent).has_value());
}

TEST_CASE("Phase total-error caps are enforced against certified totals",
					"[unit][qsp_solver][evidence][outward_total]") {
	auto loose_options = Options{};
	loose_options.max_outward_response_error = 0x1p-10;
	auto accepted = run_phase(
			Chebyshev{{Scalar{0x1p-2, 0.0}}, 0}, loose_options);
	REQUIRE(accepted.has_value());
	auto const total = accepted->outward_total_upper_bound();
	REQUIRE(total.has_value());
	CHECK(*total > 0.0);
	CHECK(*total <= *loose_options.max_outward_response_error);

	auto zero_options = Options{};
	zero_options.max_outward_response_error = 0.0;
	auto rejected =
			run_phase(Chebyshev{{Scalar{0x1p-2, 0.0}}, 0}, zero_options);
	REQUIRE_FALSE(rejected.has_value());
	CHECK(rejected.error().location() ==
	      (PipelineFailureLocation{.stage = PipelineStage::report, .index = 0}));
	CHECK(rejected.error().code() == PipelineFailureCode::convergence_failure);
	auto const* tolerance =
			std::get_if<PipelineToleranceFailure<Real>>(&rejected.error().cause());
	REQUIRE(tolerance != nullptr);
	CHECK(tolerance->kind == PipelineToleranceKind::outward_total);
	CHECK(tolerance->upper_bound > 0.0);
	CHECK(tolerance->tolerance == 0.0);
	CHECK(tolerance->direct_report.has_value());
}

TEST_CASE("NLFT solver rejects empty targets at every public route",
					"[unit][qsp_solver][invalid][empty]") {
	check_request_failure(make_polynomial_phase_request(Monomial{}),
	                      PipelineFailureCode::invalid_request,
	                      PipelineRequestFailure::empty_polynomial);
	check_request_failure(make_polynomial_control_request(Laurent{}),
	                      PipelineFailureCode::invalid_request,
	                      PipelineRequestFailure::empty_polynomial);
}

TEST_CASE("Impossible Laurent support arithmetic returns a typed QSP error",
					"[unit][qsp_solver][invalid][support][overflow]") {
	auto values = Eigen::VectorX<Scalar>::Constant(2, Scalar{0.25, 0.0});
	auto overflowing = Laurent::create(
			std::move(values), std::numeric_limits<int>::max());
	REQUIRE_FALSE(overflowing.has_value());
	CHECK(overflowing.error() == polynomial::PolynomialError::ExponentRangeOverflow);

	auto minimum_values =
			Eigen::VectorX<Scalar>::Constant(1, Scalar{0.25, 0.0});
	auto minimum_offset = Laurent{
			std::move(minimum_values), std::numeric_limits<int>::min()};
	auto result = run_typed_control(std::move(minimum_offset));
	REQUIRE_FALSE(result.has_value());
	CHECK(result.error().code() == PipelineFailureCode::invalid_polynomial);
	CHECK(result.error().location().stage == PipelineStage::preparation);
}

TEST_CASE("Positive Laurent delay obeys preallocation resource limits",
					"[unit][qsp_solver][resource][support]") {
	auto values = Eigen::VectorX<Scalar>::Constant(1, Scalar{0.25, 0.0});
	auto delayed = Laurent{std::move(values), 32};
	auto options = Options{};
	options.preparation.max_coefficients = 32;

	auto request = make_polynomial_control_request(std::move(delayed), options);
	REQUIRE(request.has_value());
	auto result =
			run_qsp(hpx::execution::sequenced_executor{}, std::move(*request));
	REQUIRE_FALSE(result.has_value());
	CHECK(result.error().code() == PipelineFailureCode::resource_limit);
	CHECK(result.error().location().stage == PipelineStage::preparation);
	auto const* cause =
			std::get_if<PipelineInfrastructureFailure>(&result.error().cause());
	REQUIRE(cause != nullptr);
	CHECK(cause->kind == PipelineInfrastructureFailureKind::coefficient_limit);
	CHECK(cause->requested == 33U);
	CHECK(cause->available == 32U);
}
