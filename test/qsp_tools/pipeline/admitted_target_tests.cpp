#include "graph_observer_test_support.hpp"
#include "test_support.hpp"

#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <memory>

namespace {
using namespace qsp_tools;
using namespace qsp_tools::solvers;
namespace graph = qsp_tools::detail::graph_execution;

struct NormStarts final {
	std::shared_ptr<std::atomic_size_t> count;
	auto operator()(graph::GraphEvent event) const noexcept -> void {
		if (event.kind == graph::GraphEventKind::task_start &&
		    event.subject.stage == graph::StageId::norm) {
			count->fetch_add(1, std::memory_order_relaxed);
		}
	}
};

template <typename Target>
auto check_reuse(Target const& target) -> void {
	auto options = PipelineOptions<double>{};
	options.required_contractivity_margin = 0.5;
	if constexpr (requires { make_admitted_control_request(target, options); }) {
		auto request = make_admitted_control_request(target, options);
		REQUIRE(request);
		CHECK(&request->target().polynomial() == &target.polynomial());
		auto starts = std::make_shared<std::atomic_size_t>();
		auto report =
				qsp_tools::solvers::detail::submit_qsp_observed(
						execution::SequencedExecutor{}, std::move(*request),
						graph::RootDescriptor{.domain = 7, .attempt = 0, .route = 1}, 1, 1,
						qsp_pipeline_test::CallbackObserver::make(NormStarts{starts}))
						.get();
		REQUIRE(report);
		CHECK(starts->load() == 0);
		CHECK(report->numerical->facts.admitted_gap_lower_bound ==
		      target.gap_lower_bound());
		options.required_contractivity_margin = 0.875;
		auto uncovered = make_admitted_control_request(target, options);
		REQUIRE_FALSE(uncovered);
		CHECK(uncovered.error().code() == PipelineFailureCode::convergence_failure);
		CHECK(target.gap_lower_bound() == 0.75);
	} else {
		FAIL("Reusable admitted-target requests are unavailable");
	}
}
}  // namespace

TEST_CASE("Admitted QSP targets reuse exact ownership and sufficient evidence",
          "[unit][qsp][pipeline][admitted-target][reuse]") {
	using Scalar = std::complex<double>;
	auto request = make_polynomial_control_request(
			polynomial::Laurent<Scalar>{{Scalar{0.125, 0.0}, Scalar{0.125, 0.0}}, 0});
	REQUIRE(request);
	auto admitted =
			admit_qsp(execution::SequencedExecutor{}, std::move(*request));
	REQUIRE(admitted);
	auto moved = std::move(*admitted);
	CHECK(&moved.polynomial() == &admitted->polynomial());
	check_reuse(moved);
}
