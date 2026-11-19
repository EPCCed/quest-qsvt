#include "test_support.hpp"

#include <catch2/catch_test_macros.hpp>

#include <array>

using namespace qsp_tools;
using namespace qsp_tools::solvers;
using qsp_pipeline_test::Options;
using qsp_pipeline_test::Scalar;

TEST_CASE("Reuse prospectively admits its actual dense execution copy",
          "[unit][qsp][pipeline][reuse-preparation]") {
	Eigen::VectorX<Scalar> coefficients =
			Eigen::VectorX<Scalar>::Constant(1, Scalar{0.25, 0.0});
	auto source = polynomial::Laurent<Scalar>{std::move(coefficients), 32};
	REQUIRE(source.offset() == 32);
	REQUIRE(source.size() == 1);
	REQUIRE(source.coeffs_dense()(0) == Scalar{0.25, 0.0});
	auto request = make_polynomial_control_request(std::move(source));
	REQUIRE(request);
	auto admitted =
			admit_qsp(execution::SequencedExecutor{}, std::move(*request));
	INFO("admission stage=" << (admitted
																	? -1
																	: static_cast<int>(
																				admitted.error().location().stage)));
	INFO("admission code=" << (admitted
																 ? -1
																 : static_cast<int>(admitted.error().code())));
	INFO("admission cause index="
	     << (admitted ? -1 : static_cast<int>(admitted.error().cause().index())));
	auto const* weiss_error =
			admitted ? nullptr : std::get_if<weiss::Error>(&admitted.error().cause());
	INFO("admission Weiss cause=" << (weiss_error ? static_cast<int>(*weiss_error)
	                                              : -1));
	REQUIRE(admitted);
	REQUIRE(admitted->polynomial().size() == 33);
	struct Limit {
		std::size_t PipelinePreparationOptions::* member;
		std::size_t required;
		PipelineInfrastructureFailureKind kind;
	};
	// Reuse copies 33 complex coefficients, without conversion or norm work.
	auto const limits =
			std::array{Limit{&PipelinePreparationOptions::max_coefficients, 33,
			                 PipelineInfrastructureFailureKind::coefficient_limit},
			           Limit{&PipelinePreparationOptions::max_workspace_bytes,
			                 33 * sizeof(Scalar),
			                 PipelineInfrastructureFailureKind::workspace_limit},
			           Limit{&PipelinePreparationOptions::max_work, 33,
			                 PipelineInfrastructureFailureKind::work_limit}};
	for (auto const& limit : limits) {
		DYNAMIC_SECTION("resource kind " << static_cast<int>(limit.kind)) {
			auto options = Options{};
			options.retention.source = true;
			options.retention.normalized_target = true;
			options.completion.max_grid_size = 1;
			options.preparation.*limit.member = limit.required - 1;
			auto reuse = make_admitted_control_request(*admitted, options);
			REQUIRE(reuse);
			auto result = run_qsp(execution::SequencedExecutor{}, std::move(*reuse));
			REQUIRE_FALSE(result);
			CHECK(result.error().location().stage == PipelineStage::preparation);
			CHECK(result.error().code() == PipelineFailureCode::resource_limit);
			auto const* cause =
					std::get_if<PipelineInfrastructureFailure>(&result.error().cause());
			REQUIRE(cause);
			CHECK(cause->kind == limit.kind);
			CHECK(cause->requested == limit.required);
			CHECK(cause->available == limit.required - 1);
			auto const& evidence = result.error().available_evidence();
			REQUIRE(evidence);
			REQUIRE(evidence->source);
			REQUIRE(evidence->normalized_target);
			CHECK(evidence->normalized_target.get() == &admitted->polynomial());
			options.preparation.*limit.member = limit.required;
			auto exact = make_admitted_control_request(*admitted, options);
			REQUIRE(exact);
			auto next = run_qsp(execution::SequencedExecutor{}, std::move(*exact));
			REQUIRE_FALSE(next);
			CHECK(next.error().location().stage == PipelineStage::completion);
			CHECK(std::get<PipelineCompletionFailure<double>>(next.error().cause())
			          .cause == weiss::Error::GridLimit);
		}
	}
}

TEST_CASE("Compact and dense monomials have the same certified norm",
          "[unit][qsp][pipeline][reuse-preparation]") {
	// Both representations denote exactly z^32 / 4 on the closed unit disc.
	// An explicit vector avoids treating the exponent as a list coefficient.
	auto dense = Eigen::VectorX<Scalar>::Zero(33).eval();
	dense(32) = Scalar{0.25, 0.0};
	auto target_polynomial = polynomial::Laurent<Scalar>{std::move(dense), 0};
	SECTION("compact source") {
		Eigen::VectorX<Scalar> compact =
				Eigen::VectorX<Scalar>::Constant(1, Scalar{0.25, 0.0});
		target_polynomial = polynomial::Laurent<Scalar>{std::move(compact), 32};
		REQUIRE(target_polynomial.offset() == 32);
		REQUIRE(target_polynomial.size() == 1);
	}
	SECTION("dense prepared source") {
		REQUIRE(target_polynomial.offset() == 0);
		REQUIRE(target_polynomial.size() == 33);
	}
	auto input = polynomial::make_certified_disc_norm_input(target_polynomial,
	                                                        Scalar{}, 1.0);
	REQUIRE(input);
	auto options = polynomial::SupNormOptions<double>{};
	options.maximum_adaptive_work = 0;
	auto config = polynomial::SupNormConfig<double>::create(options);
	REQUIRE(config);
	auto norm = polynomial::certify_sup_norm_on_disc(*input, *config);
	INFO("standalone norm failure=" << (norm ? -1
	                                         : static_cast<int>(norm.error())));
	REQUIRE(norm);
	CHECK(norm->lower_bound() == 0.25);
	CHECK(norm->upper_bound() == 0.25);
}
