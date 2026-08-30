#pragma once

#include <cstddef>
#include <expected>
#include <utility>
#include <vector>

#include "weiss.hpp"

namespace qsp_tools::weiss::task_fixture {

namespace graph = qsp_tools::detail::graph_execution;

inline constexpr auto pointwise_task_cutoff = details::pointwise_task_cutoff;
inline constexpr auto pointwise_block_grain = details::pointwise_block_grain;
inline constexpr auto residual_pair_task_cutoff =
		details::residual_pair_task_cutoff;
inline constexpr auto maximum_coarse_blocks = details::maximum_coarse_blocks;

using status_slot = details::indexed_task_status;
using block_spec = graph::BlockSpec;
using norm_options = details::NormOptions;

template <complex_number Scalar>
using residual_slot = details::residual_coefficient_result<real_t<Scalar>>;

[[nodiscard]] inline auto pointwise_block_plan(std::size_t count)
		-> std::vector<block_spec> {
	return details::pointwise_blocks(count);
}

[[nodiscard]] constexpr auto residual_pair_weight(std::size_t index,
                                                  std::size_t radius,
                                                  std::size_t a_size,
                                                  std::size_t b_size) noexcept
		-> std::size_t {
	return details::residual_pair_weight(index, radius, a_size, b_size);
}

[[nodiscard]] inline auto residual_block_plan(std::size_t coefficient_count,
                                              std::size_t radius,
                                              std::size_t a_size,
                                              std::size_t b_size,
                                              std::size_t pair_operations)
		-> std::vector<block_spec> {
	return details::residual_blocks(coefficient_count, radius, a_size, b_size,
	                                pair_operations);
}

template <complex_number Scalar>
[[nodiscard]] auto modeled_workspace_bytes(std::size_t grid,
                                           std::size_t degree,
                                           std::size_t b_size)
		-> std::expected<std::size_t, Error> {
	return details::modeled_workspace_bytes<Scalar>(grid, degree, b_size);
}

template <complex_number Scalar>
	requires quest_qsvt::intervals::production_interval_endpoint<real_t<Scalar>>
[[nodiscard]] auto residual(polynomial::Laurent<Scalar> const& a,
                            polynomial::Laurent<Scalar> const& b)
		-> std::expected<real_t<Scalar>, Error> {
	return details::coefficient_l1_residual_upper_bound(a, b);
}

template <typename Expected, typename Operation, typename OnFailure>
[[nodiscard]] auto protect_async_root(Operation&& operation,
                                      OnFailure&& on_failure)
		-> hpx::future<Expected> {
	return details::protect_async_root<Expected>(
			std::forward<Operation>(operation), std::forward<OnFailure>(on_failure));
}

template <graph::GraphExecutor Executor,
          graph::GraphObserver Observer,
          complex_number Scalar>
	requires quest_qsvt::intervals::production_interval_endpoint<real_t<Scalar>>
[[nodiscard]] auto complete_with_observer(Executor executor,
                                          Observer observer,
                                          polynomial::Laurent<Scalar> poly_b,
                                          real_t<Scalar> tolerance,
                                          Options options = {})
		-> hpx::future<CompletionResult<Scalar>> {
	auto context = graph::make_graph_context(
			std::move(executor),
			graph::RootDescriptor{.domain = 0x5745495353544553ULL,
			                      .instance = 0,
			                      .attempt = 0,
			                      .route = 0},
			1, 1, graph::GraphOptions{}, std::move(observer));
	if (!context) {
		return hpx::make_ready_future(CompletionResult<Scalar>{std::unexpected(
				details::map_infrastructure_failure(context.error().kind))});
	}
	auto submitted = details::submit_complete(
			*context, graph::NodeId{.stage = graph::StageId::completion, .index = 0},
			std::move(poly_b), tolerance, options,
			details::standalone_norm_options(options));
	return details::project_graph_root(*context, std::move(submitted));
}

template <graph::GraphObserver Observer, complex_number Scalar>
	requires quest_qsvt::intervals::production_interval_endpoint<real_t<Scalar>>
[[nodiscard]] auto complete_with_observer(Observer observer,
                                          polynomial::Laurent<Scalar> poly_b,
                                          real_t<Scalar> tolerance,
                                          Options options = {})
		-> CompletionResult<Scalar> {
	return complete_with_observer(hpx::execution::sequenced_executor{},
	                              std::move(observer), std::move(poly_b),
	                              tolerance, options)
	    .get();
}

template <graph::GraphObserver Observer, complex_number Scalar>
	requires quest_qsvt::intervals::production_interval_endpoint<real_t<Scalar>>
[[nodiscard]] auto complete_with_independent_norm_policy(
		Observer observer,
		polynomial::Laurent<Scalar> poly_b,
		real_t<Scalar> tolerance,
		Options completion_options,
		norm_options norm_policy) -> CompletionResult<Scalar> {
	auto context = graph::make_graph_context(
			hpx::execution::sequenced_executor{},
			graph::RootDescriptor{.domain = 0x57454953534e4f52ULL,
			                      .instance = 0,
			                      .attempt = 0,
			                      .route = 0},
			1, 1, graph::GraphOptions{}, std::move(observer));
	if (!context) {
		return std::unexpected(
				details::map_infrastructure_failure(context.error().kind));
	}
	auto submitted = details::submit_complete(
			*context, graph::NodeId{.stage = graph::StageId::completion, .index = 0},
			std::move(poly_b), tolerance, completion_options, norm_policy);
	return details::project_graph_root(*context, std::move(submitted)).get();
}

}  // namespace qsp_tools::weiss::task_fixture
