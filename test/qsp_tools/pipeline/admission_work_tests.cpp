#include "admission_work_test_support.hpp"
#include "graph_observer_test_support.hpp"
#include "late_inverse_test_support.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <atomic>
#include <cfenv>
#include <limits>
#include <memory>
#include <variant>

namespace {
using namespace qsp_tools;
using namespace qsp_tools::solvers;
using qsp_pipeline_test::Options;
using qsp_pipeline_test::Scalar;
using qsp_pipeline_test::admission_work::sign_source;
using qsp_pipeline_test::admission_work::sign_target;
namespace graph = qsp_tools::detail::graph_execution;
namespace pipeline = qsp_tools::solvers::detail;

struct NormWork final {
	std::shared_ptr<std::atomic_size_t> work;
	auto operator()(graph::GraphEvent event) const noexcept -> void {
		if (event.kind == graph::GraphEventKind::task_finish &&
		    event.subject.stage == graph::StageId::norm && event.has_logical_work) {
			work->fetch_add(event.logical_work, std::memory_order_relaxed);
		}
	}
};
}  // namespace

TEST_CASE("Sign requests reject invalid contractivity margins before admission",
          "[unit][qsp][pipeline][admission-work]") {
	auto const margin = GENERATE(1.0, std::numeric_limits<double>::max());
	CAPTURE(margin);
	auto options = Options{};
	options.required_contractivity_margin = margin;
	auto request = make_polynomial_phase_request(sign_source(), options);
	REQUIRE_FALSE(request);
	CHECK(request.error().location().stage == PipelineStage::validation);
	CHECK(request.error().code() == PipelineFailureCode::invalid_configuration);
	CHECK(std::get<PipelineRequestFailure>(request.error().cause()) ==
	      PipelineRequestFailure::invalid_stage_policy);
}

TEST_CASE("Sign admission retains exact evidence at independent norm caps",
          "[unit][qsp][pipeline][admission-work]") {
	auto const scheduled = GENERATE(false, true);
	auto const margin = GENERATE(0x1p-5, 0x1p-4, 0x1p-3);
	CAPTURE(scheduled, margin);
	qsp_pipeline_test::with_executor(scheduled, [&](auto executor) {
		for (auto const cause : {weiss::Error::WorkLimit, weiss::Error::GridLimit,
		                         weiss::Error::WorkspaceLimit}) {
			CAPTURE(cause);
			auto options = Options{};
			options.required_contractivity_margin = margin;
			options.norm.max_work = 65536;
			options.retention.admitted_target = true;
			if (cause == weiss::Error::WorkLimit)
				options.norm.max_work = 1;
			if (cause == weiss::Error::GridLimit)
				options.norm.max_grid_size = 1;
			if (cause == weiss::Error::WorkspaceLimit)
				options.norm.max_workspace_bytes = 1;
			auto request = make_polynomial_phase_request(sign_source(), options);
			REQUIRE(request);
			auto const rounding = std::fegetround();
			auto result = admit_qsp(executor, std::move(*request));
			CHECK(std::fegetround() == rounding);
			REQUIRE_FALSE(result);
			CHECK(result.error().location().stage == PipelineStage::norm);
			CHECK(result.error().code() == PipelineFailureCode::resource_limit);
			CHECK(std::get<weiss::Error>(result.error().cause()) == cause);
			auto const& evidence = result.error().available_evidence();
			REQUIRE(evidence);
			REQUIRE(evidence->source);
			REQUIRE(evidence->normalized_target);
			CHECK(evidence->normalized_target->offset() == 0);
			CHECK(evidence->normalized_target->coeffs_dense() ==
			      sign_target().coeffs_dense());
			REQUIRE(evidence->norm_bound);
			CHECK(evidence->norm_bound->upper_bound() > 0x1.fp-1);
			CHECK(evidence->norm_bound->work().adaptive_work_units() <=
			      options.norm.max_work);
			REQUIRE(evidence->norm_bound->resource_evidence());
			CHECK_FALSE(evidence->admitted_target);
			CHECK_FALSE(evidence->admitted_gap_lower_bound);
			CHECK_FALSE(evidence->completion);
		}
	});
}

TEST_CASE("Sign synthesis retains bounded admission through completion",
          "[unit][qsp][pipeline][admission-work]") {
	auto const scheduled = GENERATE(false, true);
	auto const limit_completion = GENERATE(false, true);
	CAPTURE(scheduled, limit_completion);
	if (scheduled)
		qsp_pipeline_test::admission_work::check_synthesis_scheduled(
				limit_completion);
	else
		qsp_pipeline_test::admission_work::check_synthesis_sequenced(
				limit_completion);
}

TEST_CASE("Rising norm witnesses share the admission refinement budget",
          "[unit][qsp][pipeline][admission-work]") {
	auto const scheduled = GENERATE(false, true);
	auto const margin = GENERATE(0.125, 0.16);
	CAPTURE(scheduled, margin);
	qsp_pipeline_test::with_executor(scheduled, [&](auto executor) {
		auto const target = polynomial::Laurent<Scalar>{
				{Scalar{0.375, 0.0}, Scalar{0.375, 0.0}, Scalar{-0.375, 0.0}}, 0};
		auto input =
				polynomial::make_certified_disc_norm_input(target, Scalar{}, 1.0);
		REQUIRE(input);
		auto norm_options = polynomial::SupNormOptions<double>{};
		norm_options.maximum_adaptive_work = 0;
		auto config = polynomial::SupNormConfig<double>::create(norm_options);
		REQUIRE(config);
		auto baseline = polynomial::certify_sup_norm_on_disc(*input, *config);
		REQUIRE(baseline);
		auto options = Options{};
		options.required_contractivity_margin = margin;
		options.norm.max_work = 65536;
		auto request = make_polynomial_control_request(target, options);
		REQUIRE(request);
		auto work = std::make_shared<std::atomic_size_t>();
		auto admitted =
				pipeline::submit_qsp_observed(
						executor, pipeline::AdmissionRequest{std::move(*request)},
						graph::RootDescriptor{.domain = 7, .attempt = 0, .route = 1}, 1, 1,
						qsp_pipeline_test::CallbackObserver::make(NormWork{work}))
						.get();
		REQUIRE(admitted);
		CHECK(admitted->covers_margin(margin));
		CHECK(admitted->polynomial().coeffs_dense() == target.coeffs_dense());
		auto const& bound = admitted->norm_enclosure();
		CHECK(bound.lower_bound() > baseline->lower_bound());
		CHECK(bound.work().adaptive_work_units() <=
		      bound.config().maximum_adaptive_work());
		REQUIRE(bound.config().maximum_adaptive_work() <= options.norm.max_work);
		auto const cumulative_adaptive =
				options.norm.max_work - bound.config().maximum_adaptive_work() +
				bound.work().adaptive_work_units();
		CHECK(cumulative_adaptive <= options.norm.max_work);
		CHECK(work->load() >= baseline->work().total_work_units() +
		                          bound.work().total_work_units());
		CHECK(work->load() >= baseline->work().total_work_units() +
		                          cumulative_adaptive);
	});
}

TEST_CASE("Admission bounds work by the requested sign target margin",
          "[unit][qsp][pipeline][admission-work]") {
	auto const scheduled = GENERATE(false, true);
	CAPTURE(scheduled);
	qsp_pipeline_test::with_executor(scheduled, [&](auto executor) {
		auto options = Options{};
		options.required_contractivity_margin = 0x1p-5;
		options.norm.max_work = 65536;
		auto source = sign_source();
		auto const expected = sign_target();
		auto request = make_polynomial_phase_request(source, options);
		REQUIRE(request);
		auto admitted = admit_qsp(executor, std::move(*request));
		INFO("admission code="
		     << (admitted ? -1 : static_cast<int>(admitted.error().code())));
		REQUIRE(admitted);
		CHECK(admitted->route() == PipelineRoute::phases);
		CHECK(admitted->polynomial().offset() == expected.offset());
		CHECK(admitted->polynomial().coeffs_dense() == expected.coeffs_dense());
		CHECK(std::get<PolynomialSourceSnapshot<double>>(admitted->source())
		          .coefficients == source.coeffs_dense());
		CHECK(admitted->covers_margin(options.required_contractivity_margin));
		CHECK(admitted->gap_lower_bound() >= options.required_contractivity_margin);
		auto const& bound = admitted->norm_enclosure();
		CHECK(bound.center() == Scalar{});
		CHECK(bound.radius() == 1.0);
		CHECK(bound.rigor() == polynomial::SupNormRigor::OutwardRounded);
		CHECK(bound.lower_bound() <= 0x1.ep-1);
		CHECK(bound.upper_bound() >= 0x1.ep-1);
		CHECK(bound.upper_bound() <= 0x1.fp-1);
		CHECK(bound.work().adaptive_work_units() > 0);
		// The larger safety cap bounds a regressed run. Admission must establish
		// this visible gap without spending that cap on generic norm accuracy.
		CHECK(bound.work().adaptive_work_units() <= 16384);
	});
}
