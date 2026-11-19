#pragma once

#include "weiss_task_test_access.hpp"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <complex>
#include <limits>
#include <optional>
#include <utility>

namespace weiss_progress_later_test {

namespace weiss = qsp_tools::weiss;
namespace graph = qsp_tools::detail::graph_execution;
using Scalar = std::complex<double>;
using Polynomial = qsp_tools::polynomial::Laurent<Scalar>;
using Progress = weiss::CompletionProgress<double>;

enum class Limit { work, workspace };

struct CaptureProgress final {
	Progress* destination;

	auto operator()(Progress const& progress) const noexcept -> void {
		*destination = progress;
	}
};

template <typename Executor>
[[nodiscard]] auto complete_with_progress(Executor executor,
                                          weiss::Options options,
                                          Progress& progress)
		-> weiss::CompletionResult<Scalar> {
	auto context = graph::make_graph_context(
			std::move(executor),
			graph::RootDescriptor{.domain = 0x5745495353504c41ULL,
			                      .instance = 0,
			                      .attempt = 0,
			                      .route = 0},
			1, 1);
	REQUIRE(context);
	auto submitted = weiss::details::submit_complete(
			*context, graph::NodeId{.stage = graph::StageId::completion, .index = 0},
			Polynomial{{Scalar{}, Scalar{0.25, 0.0}}, 0},
			std::numeric_limits<double>::denorm_min(), options,
			weiss::details::standalone_norm_options(weiss::Options{}),
			weiss::details::IgnoreCompletionAdmission{}, std::optional<double>{},
			std::optional<qsp_tools::polynomial::SupNormEnclosure<double>>{},
			CaptureProgress{&progress});
	return weiss::details::project_graph_root(*context, std::move(submitted))
	    .get();
}

struct Observations final {
	Progress first;
	Progress rejected;
	weiss::Error cause;
};

template <typename Executor>
[[nodiscard]] auto check_later_rejection(Executor executor, Limit limit)
		-> Observations {
	// Establish the first completed iteration through real execution. Its
	// reported charges set the next run's cap without duplicating the model.
	auto first_options = weiss::Options{};
	first_options.max_iterations = 1;
	auto first = Progress{};
	auto baseline = complete_with_progress(executor, first_options, first);
	REQUIRE_FALSE(baseline);
	CHECK(baseline.error() == weiss::Error::NotConverged);
	REQUIRE(first.residual_upper_bound);
	CHECK(std::isfinite(*first.residual_upper_bound));
	CHECK(*first.residual_upper_bound >
	      std::numeric_limits<double>::denorm_min());
	CHECK(first.completed_iteration == 1);
	CHECK(first.completed_grid_size == 4);
	REQUIRE(first.modeled_workspace_bytes);
	REQUIRE(first.charged_logical_work > 0);
	REQUIRE(first.peak_admitted_workspace_bytes > 0);
	CHECK(first.peak_admitted_workspace_bytes == *first.modeled_workspace_bytes);

	auto options = weiss::Options{};
	options.max_iterations = 2;
	options.max_grid_size = 8;
	auto expected_cause = weiss::Error::WorkLimit;
	auto expected_resource = weiss::CompletionResourceKind::logical_work;
	auto cap = first.charged_logical_work;
	if (limit == Limit::workspace) {
		expected_cause = weiss::Error::WorkspaceLimit;
		expected_resource = weiss::CompletionResourceKind::workspace_bytes;
		cap = first.peak_admitted_workspace_bytes;
		options.max_workspace_bytes = cap;
	} else {
		options.max_work = cap;
	}
	auto rejected = Progress{};
	auto result = complete_with_progress(std::move(executor), options, rejected);
	REQUIRE_FALSE(result);
	CHECK(result.error() == expected_cause);
	// The next grid's reservation failed. It must not replace completed facts
	// or masquerade as charged work or an admitted workspace peak.
	CHECK(rejected.residual_upper_bound == first.residual_upper_bound);
	CHECK(rejected.completed_iteration == first.completed_iteration);
	CHECK(rejected.completed_grid_size == first.completed_grid_size);
	CHECK(rejected.charged_logical_work == first.charged_logical_work);
	CHECK(rejected.peak_admitted_workspace_bytes ==
	      first.peak_admitted_workspace_bytes);
	REQUIRE(rejected.modeled_workspace_bytes);
	CHECK(*rejected.modeled_workspace_bytes > *first.modeled_workspace_bytes);
	CHECK(*rejected.modeled_workspace_bytes >
	      rejected.peak_admitted_workspace_bytes);
	REQUIRE(rejected.resource);
	CHECK(rejected.resource->kind == expected_resource);
	CHECK(rejected.resource->requested > cap);
	CHECK(rejected.resource->available == cap);
	if (limit == Limit::workspace)
		CHECK(rejected.resource->requested == *rejected.modeled_workspace_bytes);
	return {first, rejected, result.error()};
}

inline auto check_same_progress(Progress const& actual,
                                Progress const& expected) -> void {
	CHECK(actual.residual_upper_bound == expected.residual_upper_bound);
	CHECK(actual.completed_iteration == expected.completed_iteration);
	CHECK(actual.completed_grid_size == expected.completed_grid_size);
	CHECK(actual.charged_logical_work == expected.charged_logical_work);
	CHECK(actual.modeled_workspace_bytes == expected.modeled_workspace_bytes);
	CHECK(actual.peak_admitted_workspace_bytes ==
	      expected.peak_admitted_workspace_bytes);
	REQUIRE(actual.resource.has_value() == expected.resource.has_value());
	if (actual.resource) {
		CHECK(actual.resource->kind == expected.resource->kind);
		CHECK(actual.resource->requested == expected.resource->requested);
		CHECK(actual.resource->available == expected.resource->available);
	}
}

}  // namespace weiss_progress_later_test
