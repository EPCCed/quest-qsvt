#include "test_support.hpp"

#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <limits>
#include <memory>

using namespace qsp_tools;
using namespace qsp_tools::solvers;
using qsp_pipeline_test::Options;
using qsp_pipeline_test::Scalar;
namespace graph = qsp_tools::detail::graph_execution;

namespace {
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

TEST_CASE(
		"Admission alone does not require a representable completion schedule",
		"[unit][qsp][pipeline][admission-policy]") {
	auto options = Options{};
	options.required_contractivity_margin = 0.5;
	options.completion.max_iterations = std::numeric_limits<std::size_t>::max();
	auto request = make_polynomial_control_request(
			polynomial::Laurent<Scalar>{{Scalar{0.125, 0.0}, Scalar{0.125, 0.0}}, 0},
			options);
	REQUIRE(request);
	auto admitted =
			admit_qsp(execution::SequencedExecutor{}, std::move(*request));
	REQUIRE(admitted);
	CHECK(admitted->polynomial().size() == 2);
	CHECK(admitted->gap_lower_bound() == 0.75);
	CHECK(admitted->norm_enclosure().work().adaptive_work_units() == 0);
}

TEST_CASE(
		"Admission logical work includes its coefficient and refinement passes",
		"[unit][qsp][pipeline][admission-policy]") {
	auto const target_polynomial = polynomial::Laurent<Scalar>{
			{Scalar{0.375, 0.0}, Scalar{0.375, 0.0}, Scalar{-0.375, 0.0}}, 0};
	auto options = Options{};
	options.required_contractivity_margin = 0.125;
	auto input = polynomial::make_certified_disc_norm_input(target_polynomial,
	                                                        Scalar{}, 1.0);
	REQUIRE(input);
	auto norm_options = polynomial::SupNormOptions<double>{};
	norm_options.maximum_adaptive_work = 0;
	auto baseline_config =
			polynomial::SupNormConfig<double>::create(norm_options);
	REQUIRE(baseline_config);
	auto baseline =
			polynomial::certify_sup_norm_on_disc(*input, *baseline_config);
	REQUIRE(baseline);
	REQUIRE(baseline->upper_bound() > 1.0);
	REQUIRE(baseline->work().total_work_units() > 0);
	norm_options.maximum_adaptive_work = options.norm.max_work;
	auto refined_config = polynomial::SupNormConfig<double>::create(norm_options);
	REQUIRE(refined_config);
	auto refined = polynomial::certify_sup_norm_on_disc(*input, *refined_config);
	REQUIRE(refined);
	REQUIRE(refined->work().adaptive_work_units() > 0);
	auto request = make_polynomial_control_request(target_polynomial, options);
	REQUIRE(request);
	auto work = std::make_shared<std::atomic_size_t>();
	auto admitted =
			qsp_tools::solvers::detail::submit_qsp_observed(
					execution::SequencedExecutor{},
					qsp_tools::solvers::detail::AdmissionRequest{std::move(*request)},
					graph::RootDescriptor{.domain = 7, .attempt = 0, .route = 1}, 1, 1,
					NormWork{work})
					.get();
	REQUIRE(admitted);
	// Each public norm report keeps its own scope; the admission leaf performs
	// both.
	CHECK(admitted->norm_enclosure().work().total_work_units() ==
	      refined->work().total_work_units());
	CHECK(work->load() == baseline->work().total_work_units() +
	                          refined->work().total_work_units());
}
