#include "weiss_task_test_access.hpp"

#include <catch2/catch_test_macros.hpp>

#include <complex>
#include <optional>
#include <utility>

namespace {

namespace weiss = qsp_tools::weiss;
namespace graph = qsp_tools::detail::graph_execution;
using Scalar = std::complex<double>;
using Polynomial = qsp_tools::polynomial::Laurent<Scalar>;

struct CaptureCompletionProgress final {
	weiss::CompletionProgress<double>* destination;

	auto operator()(weiss::CompletionProgress<double> const& progress) const
			noexcept -> void {
		*destination = progress;
	}
};

TEST_CASE("Initial completion grid rejection has no completed residual",
          "[unit][weiss][completion][progress][initial-grid]") {
	auto options = weiss::Options{};
	options.max_grid_size = 1;
	auto progress = weiss::CompletionProgress<double>{};
	auto context = graph::make_graph_context(
			hpx::execution::sequenced_executor{},
			graph::RootDescriptor{.domain = 0x574549535350524fULL,
			                      .instance = 0,
			                      .attempt = 0,
			                      .route = 0},
			1, 1);
	REQUIRE(context);
	auto submitted = weiss::details::submit_complete(
			*context,
			graph::NodeId{.stage = graph::StageId::completion, .index = 0},
			Polynomial{{Scalar{}, Scalar{0.25, 0.0}}, 0}, 1e-10, options,
			weiss::details::standalone_norm_options(weiss::Options{}),
			weiss::details::IgnoreCompletionAdmission{}, std::optional<double>{},
			std::optional<qsp_tools::polynomial::SupNormEnclosure<double>>{},
			CaptureCompletionProgress{&progress});
	auto result =
			weiss::details::project_graph_root(*context, std::move(submitted)).get();

	REQUIRE_FALSE(result);
	CHECK(result.error() == weiss::Error::GridLimit);
	REQUIRE(progress.resource);
	CHECK(progress.resource->kind == weiss::CompletionResourceKind::grid_size);
	CHECK(progress.resource->requested == 4);
	CHECK(progress.resource->available == 1);
	CHECK_FALSE(progress.residual_upper_bound);
	CHECK_FALSE(progress.completed_iteration);
	CHECK_FALSE(progress.completed_grid_size);
	CHECK(progress.charged_logical_work == 0);
	CHECK_FALSE(progress.modeled_workspace_bytes);
	CHECK(progress.peak_admitted_workspace_bytes == 0);
}

}  // namespace
