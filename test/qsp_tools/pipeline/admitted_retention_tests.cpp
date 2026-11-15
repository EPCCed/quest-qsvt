#include "test_support.hpp"

#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <memory>

namespace {
using namespace qsp_tools;
using namespace qsp_tools::solvers;
using qsp_pipeline_test::Scalar;
namespace graph = qsp_tools::detail::graph_execution;
namespace pipeline = qsp_tools::solvers::detail;

struct NormStarts final {
	std::shared_ptr<std::atomic_size_t> starts;
	auto operator()(graph::GraphEvent event) const noexcept -> void {
		if (event.kind == graph::GraphEventKind::task_start &&
		    event.subject.stage == graph::StageId::norm)
			starts->fetch_add(1, std::memory_order_relaxed);
	}
};

auto target_polynomial() -> polynomial::Laurent<Scalar> {
	return polynomial::Laurent<Scalar>{{Scalar{0.125, 0.0}, Scalar{0.125, 0.0}},
	                                   0};
}

template <typename Options>
auto check_retained_target(Options options) -> void {
	if constexpr (requires { options.retention.admitted_target = true; }) {
		options.retention.admitted_target = true;
		options.required_contractivity_margin = 0.5;
		options.completion.max_grid_size = 1;
		auto retained = [&] {
			auto request =
					make_polynomial_control_request(target_polynomial(), options);
			REQUIRE(request);
			auto result =
					run_qsp(execution::SequencedExecutor{}, std::move(*request));
			REQUIRE_FALSE(result);
			CHECK(result.error().location().stage == PipelineStage::completion);
			CHECK(std::get<PipelineCompletionFailure<double>>(result.error().cause())
			          .cause == weiss::Error::GridLimit);
			auto const& evidence = result.error().available_evidence();
			REQUIRE(evidence);
			REQUIRE(evidence->admitted_target);
			REQUIRE(evidence->source);
			REQUIRE(evidence->normalized_target);
			REQUIRE(evidence->norm_bound);
			CHECK(&evidence->admitted_target->source() == evidence->source.get());
			CHECK(&evidence->admitted_target->polynomial() ==
			      evidence->normalized_target.get());
			CHECK(evidence->admitted_target->route() == PipelineRoute::controls);
			CHECK(evidence->admitted_target->gap_lower_bound() == 0.75);
			CHECK(evidence->admitted_gap_lower_bound == 0.75);
			CHECK(evidence->norm_bound->upper_bound() == 0.25);
			CHECK_FALSE(evidence->completion);
			return evidence->admitted_target;
		}();
		// Only the immutable admitted owner survives the original failure.
		CHECK(retained->polynomial().coeffs_dense() ==
		      target_polynomial().coeffs_dense());
		auto request = make_admitted_control_request(*retained, options);
		REQUIRE(request);
		auto starts = std::make_shared<std::atomic_size_t>();
		auto result =
				pipeline::submit_qsp_observed(
						execution::SequencedExecutor{}, std::move(*request),
						graph::RootDescriptor{.domain = 7, .attempt = 0, .route = 1}, 1, 1,
						NormStarts{starts})
						.get();
		REQUIRE_FALSE(result);
		CHECK(result.error().location().stage == PipelineStage::completion);
		CHECK(std::get<PipelineCompletionFailure<double>>(result.error().cause())
		          .cause == weiss::Error::GridLimit);
		CHECK(starts->load() == 0);
		REQUIRE(result.error().available_evidence());
		REQUIRE(result.error().available_evidence()->admitted_target);
		CHECK(&result.error().available_evidence()->admitted_target->polynomial() ==
		      &retained->polynomial());
	} else {
		FAIL("Reusable admitted-target failure retention is unavailable");
	}
}

template <typename Options>
auto check_retention_admission(Options options) -> void {
	if constexpr (requires { options.retention.admitted_target = true; }) {
		options.retention.admitted_target = true;
		options.retention.max_bytes = 0;
		options.completion.max_grid_size = 1;
		auto starts = std::make_shared<std::atomic_size_t>();
		auto run = [&] {
			starts->store(0);
			auto request =
					make_polynomial_control_request(target_polynomial(), options);
			REQUIRE(request);
			return pipeline::submit_qsp_observed(
								 execution::SequencedExecutor{}, std::move(*request),
								 graph::RootDescriptor{.domain = 7, .attempt = 0, .route = 1},
								 1, 1, NormStarts{starts})
			    .get();
		};
		// Source, prepared target, completed-bound owner, admitted-target owner.
		// Reported charges include the actual current envelopes and payloads.
		for (auto const stage :
		     {PipelineStage::materialization, PipelineStage::preparation,
		      PipelineStage::norm, PipelineStage::norm}) {
			auto result = run();
			REQUIRE_FALSE(result);
			CHECK(result.error().location().stage == stage);
			CHECK(result.error().code() == PipelineFailureCode::resource_limit);
			auto const* cause =
					std::get_if<PipelineInfrastructureFailure>(&result.error().cause());
			REQUIRE(cause);
			CHECK(cause->kind == PipelineInfrastructureFailureKind::retention_limit);
			REQUIRE(cause->requested > cause->available);
			CHECK(cause->available == options.retention.max_bytes);
			CHECK(starts->load() == 0);
			if (auto const& evidence = result.error().available_evidence()) {
				REQUIRE(evidence->source);
				CHECK(static_cast<bool>(evidence->normalized_target) ==
				      (stage == PipelineStage::norm));
				CHECK_FALSE(evidence->norm_bound);
				CHECK_FALSE(evidence->admitted_target);
				CHECK_FALSE(evidence->admitted_gap_lower_bound);
				CHECK_FALSE(evidence->completion);
			} else {
				CHECK(stage == PipelineStage::materialization);
			}
			auto const exact = cause->requested;
			options.retention.max_bytes = exact - 1;
			auto below = run();
			REQUIRE_FALSE(below);
			CHECK(below.error().location().stage == stage);
			CHECK(std::get<PipelineInfrastructureFailure>(below.error().cause())
			          .requested == exact);
			CHECK(starts->load() == 0);
			options.retention.max_bytes = exact;
		}
		auto result = run();
		REQUIRE_FALSE(result);
		CHECK(result.error().location().stage == PipelineStage::completion);
		CHECK(starts->load() == 1);
		REQUIRE(result.error().available_evidence());
		CHECK(result.error().available_evidence()->admitted_target != nullptr);
	} else {
		FAIL("Preproducer admitted-target retention admission is unavailable");
	}
}

template <typename Options>
auto check_no_admitted_claim(Options options) -> void {
	if constexpr (requires { options.retention.admitted_target = true; }) {
		options.retention.admitted_target = true;
		// Function-source history ownership is not available through this policy.
		auto function = make_function_phase_request<double>(
				qsp_pipeline_test::CertifiedConstant{}, 0,
				critical_point::interval_t<double>{-1.0, 1.0}, options);
		REQUIRE_FALSE(function);
		CHECK(function.error().code() ==
		      PipelineFailureCode::invalid_configuration);
		CHECK(std::get<PipelineRequestFailure>(function.error().cause()) ==
		      PipelineRequestFailure::invalid_stage_policy);
		Eigen::VectorX<Scalar> values =
				Eigen::VectorX<Scalar>::Constant(1, Scalar{1.25, 0.0});
		auto request = make_polynomial_control_request(
				polynomial::Laurent<Scalar>{std::move(values), 0}, options);
		REQUIRE(request);
		auto result = run_qsp(execution::SequencedExecutor{}, std::move(*request));
		REQUIRE_FALSE(result);
		CHECK(result.error().location().stage == PipelineStage::norm);
		CHECK(result.error().code() == PipelineFailureCode::non_contractive_target);
		REQUIRE(result.error().available_evidence());
		auto const& evidence = *result.error().available_evidence();
		REQUIRE(evidence.norm_bound);
		CHECK(evidence.norm_bound->lower_bound() == 1.25);
		CHECK_FALSE(evidence.admitted_target);
		CHECK_FALSE(evidence.admitted_gap_lower_bound);
		CHECK_FALSE(evidence.completion);
		options.retention.admitted_target = false;
		options.retention.norm_bound = true;
		options.completion.max_grid_size = 1;
		auto unselected =
				make_polynomial_control_request(target_polynomial(), options);
		REQUIRE(unselected);
		auto absent =
				run_qsp(execution::SequencedExecutor{}, std::move(*unselected));
		REQUIRE_FALSE(absent);
		REQUIRE(absent.error().available_evidence());
		CHECK_FALSE(absent.error().available_evidence()->admitted_target);
	} else {
		FAIL("Admission failures cannot yet express optional admitted ownership");
	}
}
}  // namespace

TEST_CASE("Completion rejection preserves a reusable admitted target",
          "[unit][qsp][pipeline][admitted-retention]") {
	check_retained_target(qsp_pipeline_test::Options{});
}

TEST_CASE("Admitted-target retention ownership precedes norm production",
          "[unit][qsp][pipeline][admitted-retention]") {
	check_retention_admission(qsp_pipeline_test::Options{});
}

TEST_CASE("Failed or unselected admission has no retained admitted claim",
          "[unit][qsp][pipeline][admitted-retention]") {
	check_no_admitted_claim(qsp_pipeline_test::Options{});
}
