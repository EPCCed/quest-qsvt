#include "solver_test_support.hpp"

#include <hpx/manage_runtime.hpp>
#include <hpx/modules/executors.hpp>
#include <hpx/modules/resource_partitioner.hpp>
#include <hpx/runtime_local/run_as_hpx_thread.hpp>

#include <Eigen/Core>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <complex>
#include <cstddef>
#include <expected>
#include <limits>
#include <optional>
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
	      (PipelineFailureLocation{.stage = PipelineStage::validation,
	                               .index = 0}));
	CHECK(request.error().code() == code);
	auto const* request_cause =
			std::get_if<PipelineRequestFailure>(&request.error().cause());
	REQUIRE(request_cause != nullptr);
	CHECK(*request_cause == cause);
}

template <typename Polynomial>
[[nodiscard]] auto run_typed_control(Polynomial polynomial,
                                     PipelineOptions<Real> options = {})
		-> ControlResult {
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
		check_request_failure(make_polynomial_phase_request(target, projection),
		                      PipelineFailureCode::invalid_configuration,
		                      PipelineRequestFailure::invalid_stage_policy);

		auto response = Options{};
		response.phase_response_tolerance = tolerance;
		check_request_failure(make_polynomial_phase_request(target, response),
		                      PipelineFailureCode::invalid_configuration,
		                      PipelineRequestFailure::invalid_stage_policy);
	}
}

TEST_CASE("Phase total-error caps require certified source scope",
          "[unit][qsp_solver][invalid][outward_total]") {
	auto options = Options{};
	options.max_outward_response_error = 0x1p-10;

	auto const monomial = Monomial{{Scalar{}, Scalar{0x1p-1, 0.0}}, 0};
	check_request_failure(make_polynomial_phase_request(monomial, options),
	                      PipelineFailureCode::invalid_configuration,
	                      PipelineRequestFailure::invalid_stage_policy);

	CHECK(make_polynomial_phase_request(monomial).has_value());
	auto const chebyshev = Chebyshev{{Scalar{}, Scalar{0x1p-1, 0.0}}, 0};
	CHECK(make_polynomial_phase_request(chebyshev, options).has_value());

	auto const laurent = Laurent{{Scalar{0x1p-2, 0.0}}, 0};
	check_request_failure(make_polynomial_control_request(laurent, options),
	                      PipelineFailureCode::invalid_configuration,
	                      PipelineRequestFailure::invalid_stage_policy);
	CHECK(make_polynomial_control_request(laurent).has_value());
}

TEST_CASE("Phase total-error caps are enforced against certified totals",
          "[unit][qsp_solver][evidence][outward_total]") {
	auto loose_options = Options{};
	loose_options.max_outward_response_error = 0x1p-10;
	auto accepted = run_phase(Chebyshev{{Scalar{0x1p-2, 0.0}}, 0}, loose_options);
	REQUIRE(accepted.has_value());
	auto const total = accepted->outward_total_upper_bound();
	REQUIRE(total.has_value());
	CHECK(*total > 0.0);
	CHECK(*total <= *loose_options.max_outward_response_error);

	auto zero_options = Options{};
	zero_options.max_outward_response_error = 0.0;
	auto rejected = run_phase(Chebyshev{{Scalar{0x1p-2, 0.0}}, 0}, zero_options);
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
	auto overflowing =
			Laurent::create(std::move(values), std::numeric_limits<int>::max());
	REQUIRE_FALSE(overflowing.has_value());
	CHECK(overflowing.error() ==
	      polynomial::PolynomialError::ExponentRangeOverflow);

	auto minimum_values = Eigen::VectorX<Scalar>::Constant(1, Scalar{0.25, 0.0});
	auto minimum_offset =
			Laurent{std::move(minimum_values), std::numeric_limits<int>::min()};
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

TEST_CASE("Materialized support admits exact independent preparation caps",
          "[unit][qsp_solver][resource][support][scheduled]") {
	struct Limit final {
		std::size_t PipelinePreparationOptions::* member;
		std::size_t required;
		PipelineInfrastructureFailureKind kind;
	};
	// Degree 32 occupies 33 dense entries. The direct-route envelope covers
	// seven complex vectors and eight logical operations per entry.
	auto const limits =
			std::array{Limit{&PipelinePreparationOptions::max_coefficients, 33U,
			                 PipelineInfrastructureFailureKind::coefficient_limit},
			           Limit{&PipelinePreparationOptions::max_workspace_bytes,
			                 231U * sizeof(Scalar),
			                 PipelineInfrastructureFailureKind::workspace_limit},
			           Limit{&PipelinePreparationOptions::max_work, 264U,
			                 PipelineInfrastructureFailureKind::work_limit}};

	auto check = [&](auto const& executor) {
		for (auto const& limit : limits) {
			for (auto const exact : {false, true}) {
				for (auto const phase : {false, true}) {
					INFO("resource=" << static_cast<int>(limit.kind) << " exact=" << exact
					                 << " phase=" << phase);
					auto options = Options{};
					options.preparation.*limit.member =
							limit.required - (exact ? 0U : 1U);
					options.retention.source = true;
					options.retention.normalized_target = true;
					// Stop after preparation and completion, independently of the
					// preparation cap, rather than require an entire synthesis.
					options.nlft.max_resident_bytes = 1U;
					auto result = [&]() -> std::expected<void, PipelineFailure<Real>> {
						if (phase) {
							auto coefficients = Eigen::VectorX<Scalar>::Zero(33).eval();
							coefficients(32) = Scalar{0.25, 0.0};
							auto request = make_polynomial_phase_request(
									Chebyshev{std::move(coefficients), 0}, options);
							REQUIRE(request.has_value());
							return run_qsp(executor, std::move(*request))
							    .transform([](auto&&) {});
						}
						auto request = make_polynomial_control_request(
								Laurent{Eigen::VectorX<Scalar>::Constant(1, Scalar{0.25, 0.0}),
								        32},
								options);
						REQUIRE(request.has_value());
						return run_qsp(executor, std::move(*request)).transform([](auto&&) {
						});
					}();
					REQUIRE_FALSE(result.has_value());
					CHECK(result.error().code() == PipelineFailureCode::resource_limit);
					if (exact) {
						CHECK(result.error().location().stage ==
						      PipelineStage::inverse_nlft);
						auto const* cause =
								std::get_if<nlft::Error>(&result.error().cause());
						REQUIRE(cause != nullptr);
						CHECK(*cause == nlft::Error::ResourceLimit);
						auto const& evidence = result.error().available_evidence();
						REQUIRE(evidence);
						REQUIRE(evidence->source);
						REQUIRE(evidence->normalized_target);
						CHECK(evidence->normalized_target->size() == 33);
						CHECK(evidence->normalized_target->at(32) ==
						      Scalar{phase ? 0.125 : 0.25, 0.0});
					} else {
						CHECK(result.error().location().stage ==
						      (phase ? PipelineStage::materialization
						             : PipelineStage::preparation));
						auto const* cause = std::get_if<PipelineInfrastructureFailure>(
								&result.error().cause());
						REQUIRE(cause != nullptr);
						CHECK(cause->kind == limit.kind);
						CHECK(cause->requested == limit.required);
						CHECK(cause->available == limit.required - 1U);
						if (phase) {
							CHECK_FALSE(result.error().available_evidence());
						} else {
							auto const& evidence = result.error().available_evidence();
							REQUIRE(evidence);
							REQUIRE(evidence->source);
							auto const* source = std::get_if<PolynomialSourceSnapshot<Real>>(
									evidence->source.get());
							REQUIRE(source != nullptr);
							CHECK(source->offset == 32);
							REQUIRE(source->coefficients.size() == 1);
							CHECK(source->coefficients(0) == Scalar{0.25, 0.0});
							CHECK_FALSE(evidence->normalized_target);
						}
					}
				}
			}
		}
	};

	SECTION("sequenced") {
		check(execution::SequencedExecutor{});
	}
	SECTION("caller-owned HPX runtime") {
		auto runtime = hpx::manage_runtime{};
		auto parameters = hpx::init_params{};
		parameters.mode = hpx::runtime_mode::local;
		parameters.cfg = {"hpx.os_threads=1", "hpx.scheduler=local-priority-fifo"};
#if !defined(__APPLE__)
		parameters.cfg.emplace_back("hpx.use_process_mask!=1");
#endif
		REQUIRE(runtime.start(0, nullptr, parameters));
		struct StopRuntime final {
			hpx::manage_runtime& runtime;
			~StopRuntime() { static_cast<void>(runtime.stop()); }
		} stop{runtime};
		auto executor = hpx::run_as_hpx_thread([] {
			return execution::make_scheduled_executor(
					hpx::resource::get_thread_pool("default"));
		});
		check(executor);
	}
}

TEST_CASE("Laurent target retention uses its admitted materialized support",
          "[unit][qsp_solver][resource][support][retention]") {
	auto values = Eigen::VectorX<Scalar>::Zero(2).eval();
	values(0) = Scalar{0.25, 0.0};
	auto options = Options{};
	options.preparation.max_coefficients = 33U;
	options.retention.normalized_target = true;
	options.retention.max_bytes = 33U * sizeof(Scalar) +
	                              sizeof(std::optional<Laurent>) +
	                              sizeof(PipelinePartialEvidence<Real>);
	options.nlft.max_resident_bytes = 1U;
	auto result = run_typed_control(Laurent{std::move(values), 32}, options);
	REQUIRE_FALSE(result.has_value());
	CHECK(result.error().location().stage == PipelineStage::inverse_nlft);
	auto const& evidence = result.error().available_evidence();
	REQUIRE(evidence);
	REQUIRE(evidence->normalized_target);
	CHECK(evidence->normalized_target->size() == 33);
	CHECK(evidence->normalized_target->at(32) == Scalar{0.25, 0.0});
}
