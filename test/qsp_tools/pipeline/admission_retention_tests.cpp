#include "graph_observer_test_support.hpp"
#include "test_support.hpp"

#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <memory>

namespace {
using namespace qsp_tools;
using namespace qsp_tools::solvers;
using qsp_pipeline_test::Real;
using qsp_pipeline_test::Scalar;
namespace graph = qsp_tools::detail::graph_execution;
namespace pipeline = qsp_tools::solvers::detail;

struct NormProducers final {
	std::shared_ptr<std::atomic_size_t> starts;
	auto operator()(graph::GraphEvent event) const noexcept -> void {
		if (event.kind == graph::GraphEventKind::task_start &&
		    event.semantic == graph::SemanticNode::norm_batch) {
			starts->fetch_add(1, std::memory_order_relaxed);
		}
	}
};

auto constant(Real coefficient) -> polynomial::Laurent<Scalar> {
	Eigen::VectorX<Scalar> values =
			Eigen::VectorX<Scalar>::Constant(1, Scalar{coefficient, 0.0});
	return polynomial::Laurent<Scalar>{std::move(values), 0};
}

template <typename Options>
auto check_rejected_bound(Options options) -> void {
	if constexpr (requires { options.retention.norm_bound = true; }) {
		options.retention.source = true;
		options.retention.normalized_target = true;
		options.retention.norm_bound = true;
		options.required_contractivity_margin = 0.25;
		auto target = constant(1.25);
		auto expected_code = PipelineFailureCode::non_contractive_target;
		auto expected_cause = weiss::Error::InvalidPolynomial;
		SECTION("proven violation") {}
		SECTION("insufficient established gap") {
			target = constant(0.875);
			expected_code = PipelineFailureCode::convergence_failure;
			expected_cause = weiss::Error::InsufficientContractivityMargin;
		}
		SECTION("resource-limited inconclusive bound") {
			target = polynomial::Laurent<Scalar>{
					{Scalar{0.375, 0.0}, Scalar{0.375, 0.0}, Scalar{-0.375, 0.0}}, 0};
			options.required_contractivity_margin = 0.125;
			options.norm.max_work = 1;
			expected_code = PipelineFailureCode::resource_limit;
			expected_cause = weiss::Error::WorkLimit;
		}
		auto request = make_polynomial_control_request(target, options);
		REQUIRE(request);
		auto result =
				admit_qsp(execution::SequencedExecutor{}, std::move(*request));
		REQUIRE_FALSE(result);
		CHECK(result.error().location().stage == PipelineStage::norm);
		CHECK(result.error().code() == expected_code);
		CHECK(std::get<weiss::Error>(result.error().cause()) == expected_cause);
		auto const& evidence = result.error().available_evidence();
		REQUIRE(evidence);
		REQUIRE(evidence->source);
		REQUIRE(evidence->normalized_target);
		CHECK(evidence->normalized_target->coeffs_dense() == target.coeffs_dense());
		CHECK(evidence->normalized_target->offset() == target.offset());
		REQUIRE(evidence->norm_bound);
		CHECK(evidence->norm_bound->center() == Scalar{});
		CHECK(evidence->norm_bound->radius() == 1.0);
		if (expected_code == PipelineFailureCode::resource_limit) {
			REQUIRE(evidence->norm_bound->resource_evidence());
			CHECK(evidence->norm_bound->resource_evidence()->kind() ==
			      polynomial::SupNormResourceKind::AdaptiveWork);
			CHECK(evidence->norm_bound->upper_bound() >= 1.0);
		} else {
			CHECK(evidence->norm_bound->lower_bound() ==
			      target.coeffs_dense()(0).real());
			CHECK(evidence->norm_bound->upper_bound() ==
			      target.coeffs_dense()(0).real());
		}
		CHECK_FALSE(evidence->admitted_gap_lower_bound);
		CHECK_FALSE(evidence->completion);
		options.retention.norm_bound = false;
		auto unrequested = make_polynomial_control_request(target, options);
		REQUIRE(unrequested);
		auto absent =
				admit_qsp(execution::SequencedExecutor{}, std::move(*unrequested));
		REQUIRE_FALSE(absent);
		REQUIRE(absent.error().available_evidence());
		CHECK_FALSE(absent.error().available_evidence()->norm_bound);
		// A selected bound must still own its exact polynomial when the
		// independent source/target selections are absent.
		options.retention.norm_bound = true;
		options.retention.source = false;
		options.retention.normalized_target = false;
		auto bound_only = make_polynomial_control_request(target, options);
		REQUIRE(bound_only);
		auto associated =
				admit_qsp(execution::SequencedExecutor{}, std::move(*bound_only));
		REQUIRE_FALSE(associated);
		REQUIRE(associated.error().available_evidence());
		auto const& association = *associated.error().available_evidence();
		CHECK_FALSE(association.source);
		REQUIRE(association.normalized_target);
		CHECK(association.normalized_target->coeffs_dense() ==
		      target.coeffs_dense());
		REQUIRE(association.norm_bound);
	} else {
		FAIL("Opt-in completed norm-bound retention is unavailable");
	}
}

template <typename Options>
auto check_preproducer_retention(Options options) -> void {
	if constexpr (requires { options.retention.norm_bound = true; }) {
		options.retention.source = true;
		options.retention.normalized_target = true;
		options.retention.norm_bound = true;
		options.retention.max_bytes = 0;
		auto starts = std::make_shared<std::atomic_size_t>();
		auto run = [&] {
			starts->store(0);
			auto request = make_polynomial_control_request(constant(1.25), options);
			REQUIRE(request);
			return pipeline::submit_qsp_observed(
								 execution::SequencedExecutor{},
								 pipeline::AdmissionRequest{std::move(*request)},
								 graph::RootDescriptor{.domain = 7, .attempt = 0, .route = 1},
								 1, 1, qsp_pipeline_test::CallbackObserver::make(NormProducers{starts}))
			    .get();
		};
		for (auto const stage : {PipelineStage::materialization,
		                         PipelineStage::preparation, PipelineStage::norm}) {
			auto result = run();
			REQUIRE_FALSE(result);
			CHECK(result.error().location().stage == stage);
			CHECK(result.error().code() == PipelineFailureCode::resource_limit);
			auto const* cause =
					std::get_if<PipelineInfrastructureFailure>(&result.error().cause());
			REQUIRE(cause);
			CHECK(cause->kind == PipelineInfrastructureFailureKind::retention_limit);
			CHECK(cause->available == options.retention.max_bytes);
			REQUIRE(cause->requested > cause->available);
			CHECK(starts->load() == 0);
			auto const& evidence = result.error().available_evidence();
			if (stage == PipelineStage::materialization) {
				CHECK_FALSE(evidence);
			} else {
				REQUIRE(evidence);
				REQUIRE(evidence->source);
				CHECK(static_cast<bool>(evidence->normalized_target) ==
				      (stage == PipelineStage::norm));
				CHECK_FALSE(evidence->norm_bound);
				CHECK_FALSE(evidence->admitted_gap_lower_bound);
				CHECK_FALSE(evidence->completion);
			}
			auto const exact = cause->requested;
			options.retention.max_bytes = exact - 1U;
			auto below = run();
			REQUIRE_FALSE(below);
			CHECK(below.error().location().stage == stage);
			auto const* below_cause =
					std::get_if<PipelineInfrastructureFailure>(&below.error().cause());
			REQUIRE(below_cause);
			CHECK(below_cause->kind ==
			      PipelineInfrastructureFailureKind::retention_limit);
			CHECK(below_cause->requested == exact);
			CHECK(starts->load() == 0);
			options.retention.max_bytes = exact;
		}
		auto result = run();
		REQUIRE_FALSE(result);
		CHECK(result.error().code() == PipelineFailureCode::non_contractive_target);
		CHECK(starts->load() == 1);
		REQUIRE(result.error().available_evidence());
		CHECK(result.error().available_evidence()->norm_bound != nullptr);
	} else {
		FAIL("Preproducer norm-bound retention admission is unavailable");
	}
}
}  // namespace

TEST_CASE("Rejected admission preserves selected completed norm evidence",
          "[unit][qsp][pipeline][admission-retention]") {
	check_rejected_bound(qsp_pipeline_test::Options{});
}

TEST_CASE("Norm-bound retention is admitted before its producer starts",
          "[unit][qsp][pipeline][admission-retention]") {
	check_preproducer_retention(qsp_pipeline_test::Options{});
}
