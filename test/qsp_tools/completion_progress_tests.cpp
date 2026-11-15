#include "weiss_task_test_access.hpp"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <complex>
#include <limits>
#include <optional>
#include <utility>

namespace {

namespace weiss = qsp_tools::weiss;
namespace graph = qsp_tools::detail::graph_execution;
using Scalar = std::complex<double>;
using Polynomial = qsp_tools::polynomial::Laurent<Scalar>;

struct CaptureCompletionProgress final {
	weiss::CompletionProgress<double>* destination;

	auto operator()(weiss::CompletionProgress<double> const& progress)
			const noexcept -> void {
		*destination = progress;
	}
};

[[nodiscard]] auto complete_with_progress(
		weiss::Options options,
		weiss::CompletionProgress<double>& progress,
		double tolerance = 1e-10,
		Polynomial polynomial = Polynomial{{Scalar{}, Scalar{0.25, 0.0}}, 0})
		-> weiss::CompletionResult<Scalar> {
	auto context = graph::make_graph_context(
			hpx::execution::sequenced_executor{},
			graph::RootDescriptor{.domain = 0x574549535350524fULL,
			                      .instance = 0,
			                      .attempt = 0,
			                      .route = 0},
			1, 1);
	REQUIRE(context);
	auto submitted = weiss::details::submit_complete(
			*context, graph::NodeId{.stage = graph::StageId::completion, .index = 0},
			std::move(polynomial), tolerance, options,
			weiss::details::standalone_norm_options(weiss::Options{}),
			weiss::details::IgnoreCompletionAdmission{}, std::optional<double>{},
			std::optional<qsp_tools::polynomial::SupNormEnclosure<double>>{},
			CaptureCompletionProgress{&progress});
	return weiss::details::project_graph_root(*context, std::move(submitted))
	    .get();
}

TEST_CASE("Initial completion grid rejection has no completed residual",
          "[unit][weiss][completion][progress][initial-grid]") {
	auto options = weiss::Options{};
	options.max_grid_size = 1;
	auto progress = weiss::CompletionProgress<double>{};
	auto result = complete_with_progress(options, progress);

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

TEST_CASE(
		"Completion preflight rejection retains its uncharged resource request",
		"[unit][weiss][completion][progress][preflight]") {
	auto options = weiss::Options{};
	auto cause = weiss::Error::WorkLimit;
	auto resource_kind = weiss::CompletionResourceKind::logical_work;
	SECTION("workspace limit") {
		options.max_workspace_bytes = 1;
		cause = weiss::Error::WorkspaceLimit;
		resource_kind = weiss::CompletionResourceKind::workspace_bytes;
	}
	SECTION("logical work limit") {
		options.max_work = 1;
	}
	auto progress = weiss::CompletionProgress<double>{};
	auto result = complete_with_progress(options, progress);

	REQUIRE_FALSE(result);
	CHECK(result.error() == cause);
	REQUIRE(progress.resource);
	CHECK(progress.resource->kind == resource_kind);
	CHECK(progress.resource->requested > 1);
	CHECK(progress.resource->available == 1);
	REQUIRE(progress.modeled_workspace_bytes);
	CHECK(*progress.modeled_workspace_bytes > 0);
	if (resource_kind == weiss::CompletionResourceKind::workspace_bytes) {
		CHECK(*progress.modeled_workspace_bytes == progress.resource->requested);
	}
	CHECK(progress.charged_logical_work == 0);
	CHECK(progress.peak_admitted_workspace_bytes == 0);
	CHECK_FALSE(progress.residual_upper_bound);
	CHECK_FALSE(progress.completed_iteration);
	CHECK_FALSE(progress.completed_grid_size);
}

TEST_CASE("Completion stopping limits preserve the last completed residual",
          "[unit][weiss][completion][progress][stopping]") {
	auto options = weiss::Options{};
	auto cause = weiss::Error::NotConverged;
	auto resource_kind = weiss::CompletionResourceKind::iterations;
	auto requested = std::size_t{2};
	auto available = std::size_t{1};
	SECTION("iteration limit") {
		options.max_iterations = 1;
	}
	SECTION("next grid exceeds limit") {
		options.max_grid_size = 4;
		cause = weiss::Error::GridLimit;
		resource_kind = weiss::CompletionResourceKind::grid_size;
		requested = 8;
		available = 4;
	}
	auto const tolerance = std::numeric_limits<double>::denorm_min();
	auto progress = weiss::CompletionProgress<double>{};
	auto result = complete_with_progress(options, progress, tolerance);

	REQUIRE_FALSE(result);
	CHECK(result.error() == cause);
	REQUIRE(progress.residual_upper_bound);
	CHECK(std::isfinite(*progress.residual_upper_bound));
	CHECK(*progress.residual_upper_bound > tolerance);
	CHECK(progress.completed_iteration == 1);
	CHECK(progress.completed_grid_size == 4);
	CHECK(progress.charged_logical_work > 0);
	REQUIRE(progress.modeled_workspace_bytes);
	CHECK(*progress.modeled_workspace_bytes > 0);
	CHECK(progress.peak_admitted_workspace_bytes ==
	      *progress.modeled_workspace_bytes);
	REQUIRE(progress.resource);
	CHECK(progress.resource->kind == resource_kind);
	CHECK(progress.resource->requested == requested);
	CHECK(progress.resource->available == available);
}

TEST_CASE(
		"Exact constant completion distinguishes uncomputed and zero residuals",
		"[unit][weiss][completion][progress][constant]") {
	auto options = weiss::Options{};
	options.max_work = 16;
	auto coefficient = 0.25;
	auto expected_error = std::optional{weiss::Error::NotConverged};
	SECTION("work limit precedes the residual") {
		options.max_work = 15;
		expected_error = weiss::Error::WorkLimit;
	}
	SECTION("computed residual exceeds the tolerance") {}
	SECTION("exact zero residual is available") {
		coefficient = 0.0;
		expected_error.reset();
	}
	auto const tolerance = std::numeric_limits<double>::denorm_min();
	auto progress = weiss::CompletionProgress<double>{};
	auto result = complete_with_progress(
			options, progress, tolerance, Polynomial{{Scalar{coefficient, 0.0}}, 0});

	if (expected_error) {
		REQUIRE_FALSE(result);
		CHECK(result.error() == *expected_error);
	} else {
		REQUIRE(result);
		CHECK(result->termination() == weiss::Termination::ExactConstant);
		CHECK(result->residual().upper_bound() == 0.0);
	}
	REQUIRE(progress.modeled_workspace_bytes);
	CHECK(*progress.modeled_workspace_bytes == 0);
	CHECK(progress.peak_admitted_workspace_bytes == 0);
	if (expected_error == weiss::Error::WorkLimit) {
		CHECK(progress.charged_logical_work == 0);
		CHECK_FALSE(progress.residual_upper_bound);
		CHECK_FALSE(progress.completed_iteration);
		CHECK_FALSE(progress.completed_grid_size);
		REQUIRE(progress.resource);
		CHECK(progress.resource->kind ==
		      weiss::CompletionResourceKind::logical_work);
		CHECK(progress.resource->requested == 16);
		CHECK(progress.resource->available == 15);
	} else {
		CHECK(progress.charged_logical_work == 16);
		REQUIRE(progress.residual_upper_bound);
		CHECK(std::isfinite(*progress.residual_upper_bound));
		if (expected_error) {
			CHECK(*progress.residual_upper_bound > tolerance);
		} else {
			CHECK(*progress.residual_upper_bound == 0.0);
		}
		CHECK(progress.completed_iteration == 0);
		CHECK(progress.completed_grid_size == 0);
		CHECK_FALSE(progress.resource);
	}
}

}  // namespace
