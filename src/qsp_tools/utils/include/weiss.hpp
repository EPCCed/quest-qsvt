//
// Created by erich on 30/08/2025.
//
#pragma once

#include "config/eigen.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <complex>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <limits>
#include <memory>
#include <mutex>
#include <new>
#include <optional>
#include <ranges>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include <spdlog/spdlog.h>
#include <Eigen/Dense>
#include <intervals.hpp>
#include <unsupported/Eigen/FFT>

#include "detail/graph_execution.hpp"
#include "detail/weiss_types.hpp"
#include "fft_lifecycle.hpp"
#include "formatter.hpp"
#include "polynomial.hpp"
#include "qsp_utils_export.hpp"

namespace qsp_tools::weiss {

namespace details {

/** Preserve the resource and rounding category of certified norm failures. */
[[nodiscard]] constexpr auto map_sup_norm_failure(
		polynomial::SupNormFailure failure) noexcept -> Error {
	switch (failure) {
		case polynomial::SupNormFailure::DirectedRoundingFailure:
			return Error::DirectedRoundingFailure;
		case polynomial::SupNormFailure::OutwardArithmeticFailure:
			return Error::OutwardArithmeticFailure;
		case polynomial::SupNormFailure::ResourceOverflow:
		case polynomial::SupNormFailure::AccountingOverflow:
			return Error::ResourceOverflow;
		case polynomial::SupNormFailure::AllocationFailure:
			return Error::AllocationFailure;
		case polynomial::SupNormFailure::InvalidConfiguration:
		case polynomial::SupNormFailure::InvalidInput:
		case polynomial::SupNormFailure::NonFiniteCoefficient:
		case polynomial::SupNormFailure::NonFiniteCenter:
		case polynomial::SupNormFailure::InvalidRadius:
		case polynomial::SupNormFailure::InvalidBasisParameters:
		case polynomial::SupNormFailure::InvalidSupport:
		case polynomial::SupNormFailure::InvalidEnclosure:
		case polynomial::SupNormFailure::UnsupportedCertifiedBasis:
			return Error::SupNormFailure;
	}
	return Error::SupNormFailure;
}

/** Map a resource-limited undecided norm enclosure to the Weiss budget. */
[[nodiscard]] constexpr auto map_sup_norm_resource(
		polynomial::SupNormResourceKind kind) noexcept -> Error {
	switch (kind) {
		case polynomial::SupNormResourceKind::WorkspacePeakBytes:
		case polynomial::SupNormResourceKind::LiveArcs:
			return Error::WorkspaceLimit;
		case polynomial::SupNormResourceKind::GridSize:
			return Error::GridLimit;
		case polynomial::SupNormResourceKind::RefinementCount:
		case polynomial::SupNormResourceKind::AdaptiveWork:
			return Error::WorkLimit;
	}
	return Error::SupNormFailure;
}

/** Preserve allocation and representability categories from polynomial work. */
[[nodiscard]] constexpr auto map_polynomial_failure(
		polynomial::PolynomialError failure) noexcept -> Error {
	switch (failure) {
		case polynomial::PolynomialError::AllocationFailure:
			return Error::AllocationFailure;
		case polynomial::PolynomialError::ExponentRangeOverflow:
		case polynomial::PolynomialError::ResourceOverflow:
			return Error::ResourceOverflow;
		case polynomial::PolynomialError::SizeMismatch:
		case polynomial::PolynomialError::UnsupportedBasisConversion:
		case polynomial::PolynomialError::NotLaurent:
		case polynomial::PolynomialError::InvalidArgument:
		case polynomial::PolynomialError::InvalidBasisParameters:
		case polynomial::PolynomialError::IncompatibleBasisParameters:
			return Error::NumericalInstability;
	}
	return Error::NumericalInstability;
}

/** Translate allocation exceptions at an expected-returning public boundary. */
template <typename Operation>
[[nodiscard]] auto translate_resource_exceptions(Operation&& operation)
		-> decltype(std::forward<Operation>(operation)()) {
	using result_type = decltype(std::forward<Operation>(operation)());
	static_assert(std::is_same_v<typename result_type::error_type, Error>);
	try {
		return std::forward<Operation>(operation)();
	} catch (std::bad_alloc const&) {
		return std::unexpected(Error::AllocationFailure);
	} catch (std::length_error const&) {
		return std::unexpected(Error::ResourceOverflow);
	}
}
}  // namespace details

/**
 * @file weiss.hpp
 * @brief Weiss (autocompletion) procedure for
 * constructing \f$A(z)\f$ from \f$B(z)\f$.
 *
 * Provides utilities to:
 * - Interpolate a
 * Laurent polynomial from values sampled on a circle via FFT
 *   demodulation
 * (`interpolate_laurent`).
 * - Compute the Weiss completion: given a Laurent
 * polynomial \f$B(z)\f$ with
 *   sufficiently small supremum norm on the unit disc,
 * find \f$A(z)\f$ such that
 *   \f$\left|A(z)\right|^2 + \left|B(z)\right|^2 \approx 1\f$ by iteratively
 * refining an analytic factor.
 *
 * The completion routine is used in NLFT-style
 * constructions to ensure the
 * pair (A, B) satisfies the unitarity constraint
 * on the unit circle.
 */

namespace details {
inline constexpr auto pointwise_task_cutoff = std::size_t{16'384};
inline constexpr auto residual_pair_task_cutoff = std::size_t{65'536};
inline constexpr auto pointwise_block_grain = pointwise_task_cutoff / 4;
inline constexpr auto maximum_coarse_blocks = std::size_t{256};
static_assert(pointwise_task_cutoff == std::size_t{16'384});
static_assert(residual_pair_task_cutoff == std::size_t{65'536});

using indexed_task_status = std::expected<void, Error>;

namespace graph = qsp_tools::detail::graph_execution;

[[nodiscard]] constexpr auto map_infrastructure_failure(
		graph::InfrastructureFailureKind kind) noexcept -> Error {
	switch (kind) {
		case graph::InfrastructureFailureKind::workspace_limit:
			return Error::WorkspaceLimit;
		case graph::InfrastructureFailureKind::index_overflow:
		case graph::InfrastructureFailureKind::length_error:
		case graph::InfrastructureFailureKind::invalid_block_policy:
			return Error::ResourceOverflow;
		case graph::InfrastructureFailureKind::floating_environment_capture:
		case graph::InfrastructureFailureKind::floating_environment_install:
		case graph::InfrastructureFailureKind::floating_environment_restore:
			return Error::DirectedRoundingFailure;
		case graph::InfrastructureFailureKind::allocation_failure:
			return Error::AllocationFailure;
		case graph::InfrastructureFailureKind::unexpected_exception:
			return Error::NumericalInstability;
	}
	return Error::NumericalInstability;
}

template <typename Expected, typename Operation, typename OnFailure>
[[nodiscard]] auto protect_async_root(Operation&& operation,
                                      OnFailure&& on_failure)
		-> hpx::future<Expected> {
	static_assert(std::same_as<typename Expected::error_type, Error>);
	static_assert(
			std::same_as<std::invoke_result_t<Operation&&>, hpx::future<Expected>>);
	static_assert(std::is_nothrow_invocable_v<OnFailure&&>);
	try {
		return std::invoke(std::forward<Operation>(operation));
	} catch (...) {
		auto const failure = map_infrastructure_failure(
				graph::implementation::classify_current_exception().kind);
		std::invoke(std::forward<OnFailure>(on_failure));
		return hpx::make_ready_future(
				Expected{std::unexpected(std::move(failure))});
	}
}

[[nodiscard]] QSP_UTILS_EXPORT auto balanced_blocks(std::size_t count,
                                                std::size_t block_count)
		-> std::vector<graph::BlockSpec>;

[[nodiscard]] QSP_UTILS_EXPORT auto pointwise_blocks(std::size_t count)
		-> std::vector<graph::BlockSpec>;

[[nodiscard]] constexpr auto residual_pair_weight(std::size_t index,
                                                  std::size_t radius,
                                                  std::size_t a_size,
                                                  std::size_t b_size) noexcept
		-> std::size_t {
	auto const lag = index > radius ? index - radius : radius - index;
	return (lag < a_size ? a_size - lag : std::size_t{}) +
	       (lag < b_size ? b_size - lag : std::size_t{});
}

[[nodiscard]] QSP_UTILS_EXPORT auto residual_blocks(
		std::size_t coefficient_count,
		std::size_t radius,
		std::size_t a_size,
		std::size_t b_size,
		std::size_t pair_operations) -> std::vector<graph::BlockSpec>;

template <typename Value,
          graph::GraphExecutor Executor,
          graph::GraphObserver Observer>
[[nodiscard]] auto project_graph_root(
		graph::GraphContext<Executor, Observer> const& context,
		graph::IndexedNodeTask<Value, Error> root)
		-> hpx::future<std::expected<Value, Error>> {
	auto const root_node = root.node;
	return std::move(root.task).then(
			hpx::launch::sync,
			[context, root_node](graph::NodeTask<Value, Error> completed) mutable
					-> std::expected<Value, Error> {
				try {
					auto ready = completed.get();
					if (ready) {
						context.finish(root_node);
						return std::move(*ready);
					}
					auto const outcome =
							ready.error().body_error() != nullptr
					        ? graph::GraphEventOutcome::body_failure
					        : graph::GraphEventOutcome::infrastructure_failure;
					context.finish(root_node, outcome);
					if (auto* body = ready.error().body_error(); body != nullptr) {
						return std::unexpected(std::move(*body));
					}
					return std::unexpected(map_infrastructure_failure(
							ready.error().infrastructure_error()->kind));
				} catch (...) {
					context.finish(root_node,
					               graph::GraphEventOutcome::infrastructure_failure);
					return std::unexpected(map_infrastructure_failure(
							graph::implementation::classify_current_exception().kind));
				}
			});
}

template <typename Value, typename BodyError>
[[nodiscard]] auto make_index_overflow_task(graph::NodeId node)
		-> graph::IndexedNodeTask<Value, BodyError> {
	using result_type = graph::NodeResult<Value, BodyError>;
	return {
			node,
			hpx::make_ready_future(
					result_type{std::unexpected(graph::IndexedFailure<BodyError>{
							node,
							graph::InfrastructureFailure{
									.kind =
											graph::InfrastructureFailureKind::index_overflow}})})};
}

template <typename Value, typename BodyError>
[[nodiscard]] auto make_body_failure_task(graph::NodeId node, BodyError error)
		-> graph::IndexedNodeTask<Value, BodyError> {
	using result_type = graph::NodeResult<Value, BodyError>;
	return {node,
	        hpx::make_ready_future(result_type{std::unexpected(
							graph::IndexedFailure<BodyError>{node, std::move(error)})})};
}

template <typename Slots>
[[nodiscard]] auto first_indexed_failure(Slots const& slots)
		-> std::optional<Error> {
	for (auto const& slot : slots) {
		if (!slot) {
			return slot.error();
		}
	}
	return std::nullopt;
}

/**
 * @brief Map a contiguous C++ range to an Eigen vector (internal helper).

 */
template <typename Rng>
	requires(std::ranges::contiguous_range<Rng> &&
	         (complex_number<std::ranges::range_value_t<Rng>> ||
	          floating_point<std::ranges::range_value_t<Rng>>))
auto convert_to_eigen(Rng const& rng)
		-> Eigen::VectorX<std::ranges::range_value_t<Rng>> {
	using value_type = std::ranges::range_value_t<Rng>;
	using Vec = Eigen::VectorX<value_type>;
	Vec result = Eigen::Map<Vec>(std::to_address(std::ranges::begin(rng)),
	                             std::ranges::size(rng));
	return result;
}

}  // namespace details

namespace details {

template <complex_number Scalar>
struct InterpolationState final {
	using real_type = real_t<Scalar>;
	using vector_type = Eigen::VectorX<Scalar>;

	InterpolationState(vector_type owned_points,
	                   real_type radius,
	                   real_type phase)
			: points{std::move(owned_points)},
				rho{radius},
				theta0{phase},
				statuses(static_cast<std::size_t>(points.rows())),
				fourier(points.rows()),
				coefficients(points.rows()) {}

	vector_type points;
	real_type rho{};
	real_type theta0{};
	std::vector<indexed_task_status> statuses;
	vector_type fourier;
	vector_type coefficients;
};

template <graph::GraphExecutor Executor,
          graph::GraphObserver Observer,
          complex_number Scalar>
[[nodiscard]] QSP_UTILS_EXPORT auto submit_interpolation_validation(
		graph::GraphContext<Executor, Observer> const& context,
		graph::NodeId root_node,
		std::shared_ptr<InterpolationState<Scalar>> state)
		-> graph::IndexedNodeTask<std::shared_ptr<InterpolationState<Scalar>>,
		                          Error> {
	using state_pointer = std::shared_ptr<InterpolationState<Scalar>>;
	auto const blocks = pointwise_blocks(state->statuses.size());
	auto const join_node = graph::NodeId{.stage = graph::StageId::completion,
	                                     .index = root_node.index + 258};
	auto joined = graph::submit_weiss_block_specs(
			context, graph::StageId::completion, root_node.index + 1,
			graph::SemanticNode::weiss_pointwise, join_node,
			graph::SemanticNode::weiss_pointwise_join,
			graph::BlockSpec{.begin = 0, .end = state->statuses.size()}, blocks,
			[](graph::BlockSpec) { return std::size_t{}; },
			[state](graph::BlockSpec block) -> std::expected<std::monostate, Error> {
				for (auto index = block.begin; index < block.end; ++index) {
					auto const point = state->points[static_cast<Eigen::Index>(index)];
					state->statuses[index] =
							std::isfinite(point.real()) && std::isfinite(point.imag())
					        ? indexed_task_status{}
					        : indexed_task_status{std::unexpected(Error::NonFiniteInput)};
				}
				return std::monostate{};
			});
	auto joined_task = graph::IndexedNodeTask<std::vector<std::monostate>, Error>{
			join_node, std::move(joined)};
	auto const checked_node = graph::NodeId{.stage = graph::StageId::completion,
	                                        .index = root_node.index + 259};
	auto checked = graph::dataflow_leaf(
			context, checked_node, graph::SemanticNode::weiss_interpolate, 0,
			std::move(joined_task),
			[state](std::vector<std::monostate>&&)
					-> std::expected<state_pointer, Error> {
				if (auto failure = first_indexed_failure(state->statuses)) {
					return std::unexpected(*failure);
				}
				return state;
			});
	return {checked_node, std::move(checked)};
}

template <graph::GraphExecutor Executor,
          graph::GraphObserver Observer,
          complex_number Scalar>
[[nodiscard]] QSP_UTILS_EXPORT auto submit_interpolation_demodulation(
		graph::GraphContext<Executor, Observer> const& context,
		graph::NodeId root_node,
		std::shared_ptr<InterpolationState<Scalar>> state)
		-> graph::IndexedNodeTask<std::shared_ptr<InterpolationState<Scalar>>,
		                          Error> {
	using real_type = real_t<Scalar>;
	using state_pointer = std::shared_ptr<InterpolationState<Scalar>>;
	auto const integer_power = [](real_type base, unsigned exponent) {
		auto result = real_type{1};
		while (exponent != 0U) {
			if ((exponent & 1U) != 0U) {
				result *= base;
			}
			exponent >>= 1U;
			if (exponent != 0U) {
				base *= base;
			}
		}
		return result;
	};
	auto const count = state->statuses.size();
	auto const blocks = pointwise_blocks(count);
	auto const join_node = graph::NodeId{.stage = graph::StageId::completion,
	                                     .index = root_node.index + 518};
	auto joined = graph::submit_weiss_block_specs(
			context, graph::StageId::completion, root_node.index + 261,
			graph::SemanticNode::weiss_pointwise, join_node,
			graph::SemanticNode::weiss_pointwise_join,
			graph::BlockSpec{.begin = 0, .end = count}, blocks,
			[](graph::BlockSpec) { return std::size_t{}; },
			[state, integer_power](
					graph::BlockSpec block) -> std::expected<std::monostate, Error> {
				auto const count_int = static_cast<int>(state->points.rows());
				auto const first_exponent = -(count_int / 2);
				for (auto index = block.begin; index < block.end; ++index) {
					auto const exponent = first_exponent + static_cast<int>(index);
					auto const fft_index = exponent < 0 ? exponent + count_int : exponent;
					auto radial_factor = integer_power(
							state->rho,
							static_cast<unsigned>(exponent < 0 ? -exponent : exponent));
					if (exponent < 0) {
						radial_factor = real_type{1} / radial_factor;
					}
					auto const phase = std::exp(
							Scalar{real_type{}, real_type(exponent) * state->theta0});
					auto const coefficient =
							state->fourier[fft_index] / (radial_factor * phase);
					if (!std::isfinite(coefficient.real()) ||
					    !std::isfinite(coefficient.imag())) {
						state->statuses[index] = std::unexpected(Error::NonFiniteInput);
					} else {
						state->coefficients[static_cast<Eigen::Index>(index)] = coefficient;
						state->statuses[index] = {};
					}
				}
				return std::monostate{};
			});
	auto joined_task = graph::IndexedNodeTask<std::vector<std::monostate>, Error>{
			join_node, std::move(joined)};
	auto const checked_node = graph::NodeId{.stage = graph::StageId::completion,
	                                        .index = root_node.index + 519};
	auto checked = graph::dataflow_leaf(
			context, checked_node, graph::SemanticNode::weiss_interpolate, 0,
			std::move(joined_task),
			[state](std::vector<std::monostate>&&)
					-> std::expected<state_pointer, Error> {
				if (auto failure = first_indexed_failure(state->statuses)) {
					return std::unexpected(*failure);
				}
				std::vector<indexed_task_status>{}.swap(state->statuses);
				return state;
			});
	return {checked_node, std::move(checked)};
}

template <graph::GraphExecutor Executor,
          graph::GraphObserver Observer,
          complex_number Scalar>
[[nodiscard]] QSP_UTILS_EXPORT auto submit_interpolate_laurent(
		graph::GraphContext<Executor, Observer> const& context,
		graph::NodeId root_node,
		Eigen::VectorX<Scalar> points,
		real_t<Scalar> rho,
		real_t<Scalar> theta0)
		-> graph::IndexedNodeTask<polynomial::Laurent<Scalar>, Error> {
	using state_type = InterpolationState<Scalar>;
	using state_pointer = std::shared_ptr<state_type>;
	constexpr auto final_node_offset = std::size_t{522};
	if (root_node.index >
	    std::numeric_limits<std::size_t>::max() - final_node_offset) {
		return make_index_overflow_task<polynomial::Laurent<Scalar>, Error>(
				root_node);
	}
	auto const prepare_node = graph::NodeId{.stage = graph::StageId::completion,
	                                        .index = root_node.index};
	auto prepared = graph::submit_leaf(
			context, prepare_node, graph::SemanticNode::weiss_interpolate, 0,
			[points = std::move(points), rho,
			 theta0]() mutable -> std::expected<state_pointer, Error> {
				auto const count = points.rows();
				if (count <= 0 || count > std::numeric_limits<int>::max() ||
				    !std::isfinite(rho) || rho <= real_t<Scalar>{} ||
				    !std::isfinite(theta0)) {
					return std::unexpected(Error::InvalidInterpolationInput);
				}
				return std::make_shared<state_type>(std::move(points), rho, theta0);
			});
	auto prepared_task = graph::IndexedNodeTask<state_pointer, Error>{
			prepare_node, std::move(prepared)};
	auto const validation_planner = graph::NodeId{
			.stage = graph::StageId::completion, .index = root_node.index + 260};
	auto validated = graph::dataflow_subgraph(
			context, validation_planner, graph::SemanticNode::weiss_pointwise,
			std::move(prepared_task), [context, root_node](state_pointer&& state) {
				auto submitted = submit_interpolation_validation(context, root_node,
				                                                 std::move(state));
				return std::move(submitted.task);
			});
	auto validated_task = graph::IndexedNodeTask<state_pointer, Error>{
			validation_planner, std::move(validated)};
	auto const fft_node = graph::NodeId{.stage = graph::StageId::completion,
	                                    .index = root_node.index + 520};
	auto transformed = graph::dataflow_leaf(
			context, fft_node, graph::SemanticNode::weiss_interpolate, 0,
			std::move(validated_task),
			[](state_pointer&& state) -> std::expected<state_pointer, Error> {
				using real_type = real_t<Scalar>;
				{
#if defined(EIGEN_FFTW_DEFAULT)
					auto lock = std::scoped_lock{
							utils::transform::fft_lifecycle::process_mutex()};
#endif
					Eigen::FFT<real_type> fft;
					fft.SetFlag(Eigen::FFT<real_type>::Unscaled);
					fft.fwd(state->fourier, state->points);
				}
				state->fourier *=
						real_type{1} / static_cast<real_type>(state->points.rows());
				return std::move(state);
			});
	auto transformed_task = graph::IndexedNodeTask<state_pointer, Error>{
			fft_node, std::move(transformed)};
	auto const demodulation_planner = graph::NodeId{
			.stage = graph::StageId::completion, .index = root_node.index + 521};
	auto demodulated = graph::dataflow_subgraph(
			context, demodulation_planner, graph::SemanticNode::weiss_pointwise,
			std::move(transformed_task), [context, root_node](state_pointer&& state) {
				auto submitted = submit_interpolation_demodulation(context, root_node,
				                                                   std::move(state));
				return std::move(submitted.task);
			});
	auto demodulated_task = graph::IndexedNodeTask<state_pointer, Error>{
			demodulation_planner, std::move(demodulated)};
	auto const final_node = graph::NodeId{.stage = graph::StageId::completion,
	                                      .index = root_node.index + 522};
	auto finalized = graph::dataflow_leaf(
			context, final_node, graph::SemanticNode::weiss_interpolate, 0,
			std::move(demodulated_task),
			[](state_pointer&& state)
					-> std::expected<polynomial::Laurent<Scalar>, Error> {
				auto const first_exponent =
						-(static_cast<int>(state->coefficients.rows()) / 2);
				return polynomial::Laurent<Scalar>{std::move(state->coefficients),
				                                   first_exponent};
			});
	return {final_node, std::move(finalized)};
}

}  // namespace details

template <details::graph::GraphExecutor Executor, complex_number Scalar>
[[nodiscard]] QSP_UTILS_EXPORT auto interpolate_laurent(
		Executor executor,
		Eigen::VectorX<Scalar> points,
		real_t<Scalar> rho = real_t<Scalar>{1},
		real_t<Scalar> theta0 = real_t<Scalar>{})
		-> hpx::future<std::expected<polynomial::Laurent<Scalar>, Error>> {
	using Result = std::expected<polynomial::Laurent<Scalar>, Error>;
	return details::protect_async_root<Result>(
			[executor = std::move(executor), points = std::move(points), rho,
			 theta0]() mutable -> hpx::future<Result> {
				auto const root = details::graph::RootDescriptor{
						.domain = std::uint64_t{0x5745495353494e54ULL},
						.instance = static_cast<std::uint64_t>(
								std::max<Eigen::Index>(points.rows(), Eigen::Index{})),
						.attempt = 0,
						.route = 0};
				auto context =
						details::graph::make_graph_context(std::move(executor), root, 1, 1);
				if (!context) {
					return hpx::make_ready_future(Result{std::unexpected(
							details::map_infrastructure_failure(context.error().kind))});
				}
				auto const root_node = details::graph::NodeId{
						.stage = details::graph::StageId::completion, .index = 0};
				try {
					auto submitted = details::submit_interpolate_laurent(
							*context, root_node, std::move(points), rho, theta0);
					return details::project_graph_root(*context, std::move(submitted));
				} catch (...) {
					context->finish(
							root_node,
							details::graph::GraphEventOutcome::infrastructure_failure);
					throw;
				}
			},
			[]() noexcept {});
}

template <complex_number Scalar>
/**
 * @brief Recover a Laurent polynomial from samples on \f$\rho·e^{i(\theta_{0} +
 * \frac{2\pi k}{N})}\f$.
 *
 * Interprets `points` as samples \f$y_k = f(\rho·e^{i(\theta_{0} + \frac{2\pi
 * k}{N})})\f$ of a Laurent polynomial f, performs an FFT to obtain Fourier
 * coefficients, rotates them so zero frequency is centered, and demodulates by
 * \f$\rho^k e^{ik\theta_{0}}\f$ to recover Laurent coefficients.
 *
 * @tparam Scalar Complex scalar type.
 * @param points  Vector of N complex samples ordered by increasing k.
 * @param rho     Radius ρ of the sampling circle (default 1).
 * @param theta0  Phase offset θ0 added to each angular sample (default 0).
 * @return Laurent polynomial f with offset −⌊N/2⌋ and N coefficients,
 * or a typed failure for invalid or non-finite sampling data.
 */
QSP_UTILS_EXPORT auto interpolate_laurent(
		Eigen::VectorX<Scalar> const& points,
		real_t<Scalar> const& rho = real_t<Scalar>{1},
		real_t<Scalar> const& theta0 = real_t<Scalar>{})
		-> std::expected<polynomial::Laurent<Scalar>, Error> {
	using Result = std::expected<polynomial::Laurent<Scalar>, Error>;
	return details::translate_resource_exceptions([&]() -> Result {
		return interpolate_laurent(hpx::execution::sequenced_executor{},
		                           Eigen::VectorX<Scalar>{points}, rho, theta0)
		    .get();
	});
}

}  // namespace qsp_tools::weiss

/** @cond INTERNAL */
#define QUEST_QSVT_WEISS_DECLARE_ALIASES 1
#ifndef QUEST_QSVT_WEISS_DEFINING_INTERP_HELPERS
#define QUEST_QSVT_WEISS_STAGE_INTERP_HELPERS(Exec, Obs, Scalar)              \
	extern template auto submit_interpolation_validation<Exec, Obs, Scalar>(    \
			graph::GraphContext<Exec, Obs> const&,                                  \
			graph::NodeId,                                                          \
			std::shared_ptr<InterpolationState<Scalar>>)                            \
			-> graph::IndexedNodeTask<std::shared_ptr<InterpolationState<Scalar>>,  \
			                          Error>;                                       \
	extern template auto submit_interpolation_demodulation<Exec, Obs, Scalar>(  \
			graph::GraphContext<Exec, Obs> const&,                                  \
			graph::NodeId,                                                          \
			std::shared_ptr<InterpolationState<Scalar>>)                            \
			-> graph::IndexedNodeTask<std::shared_ptr<InterpolationState<Scalar>>,  \
			                          Error>;                                       \
	extern template auto submit_interpolate_laurent<Exec, Obs, Scalar>(         \
			graph::GraphContext<Exec, Obs> const&,                                  \
			graph::NodeId,                                                          \
			Eigen::VectorX<Scalar>,                                                 \
			real_t<Scalar>,                                                         \
			real_t<Scalar>)                                                         \
			-> graph::IndexedNodeTask<polynomial::Laurent<Scalar>, Error>;
#endif
#ifndef QUEST_QSVT_WEISS_DEFINING_INTERP
#define QUEST_QSVT_WEISS_ENTRY_INTERP(Exec, Scalar)                           \
	extern template auto interpolate_laurent<Exec, Scalar>(                     \
			Exec, Eigen::VectorX<Scalar>, real_t<Scalar>, real_t<Scalar>)           \
			-> hpx::future<std::expected<polynomial::Laurent<Scalar>, Error>>;
#endif
#include "detail/weiss_instantiations.inc"
#undef QUEST_QSVT_WEISS_DECLARE_ALIASES
#undef QUEST_QSVT_WEISS_STAGE_INTERP_HELPERS
#undef QUEST_QSVT_WEISS_ENTRY_INTERP
#ifndef QUEST_QSVT_WEISS_DEFINING_INTERP
namespace qsp_tools::weiss {
extern template auto interpolate_laurent<details::instantiations::ComplexDouble>(
		Eigen::VectorX<details::instantiations::ComplexDouble> const&,
		double const&,
		double const&)
		-> std::expected<polynomial::Laurent<details::instantiations::ComplexDouble>,
		                 Error>;
}  // namespace qsp_tools::weiss
#endif
/** @endcond */

namespace qsp_tools::weiss {

namespace details {
/** @cond INTERNAL */
/** Independent certified disc-norm resource policy for a completion graph. */
struct NormOptions final {
	std::size_t max_grid_size{};
	std::size_t max_workspace_bytes{};
	std::size_t max_work{};
};

/** Preserve the standalone API's historical shared-cap behavior exactly. */
[[nodiscard]] constexpr auto standalone_norm_options(
		Options const& options) noexcept -> NormOptions {
	return {.max_grid_size = options.max_grid_size,
	        .max_workspace_bytes = options.max_workspace_bytes,
	        .max_work = options.max_work};
}
/** @endcond */
}  // namespace details

namespace details {

[[nodiscard]] constexpr auto checked_add(std::size_t left, std::size_t right)
		-> std::optional<std::size_t> {
	if (right > std::numeric_limits<std::size_t>::max() - left) {
		return std::nullopt;
	}
	return left + right;
}

[[nodiscard]] constexpr auto checked_multiply(std::size_t left,
                                              std::size_t right)
		-> std::optional<std::size_t> {
	if (left != 0 && right > std::numeric_limits<std::size_t>::max() / left) {
		return std::nullopt;
	}
	return left * right;
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
struct ComplexInterval {
	using interval_type = quest_qsvt::intervals::interval<Real>;
	interval_type real = interval_type::point(Real{});
	interval_type imaginary = interval_type::point(Real{});
};

template <quest_qsvt::intervals::production_interval_endpoint Real>
using residual_coefficient_result = std::expected<ComplexInterval<Real>, Error>;

/**
 * Deterministic work charged by the allocation-free exact-constant path:
 * ordinary magnitude/radicand/factor construction plus outward squares,
 * additions, subtraction, absolute value, and validation. Phase-4 norm work
 * and memory remain separately available in the retained norm enclosure.
 */
inline constexpr auto exact_constant_work = std::size_t{16};

template <complex_number Scalar>
	requires quest_qsvt::intervals::production_interval_endpoint<real_t<Scalar>>
[[nodiscard]] QSP_UTILS_EXPORT auto exact_constant_residual_upper_bound(
		Scalar a,
		Scalar b) -> std::expected<real_t<Scalar>, Error> {
	using real_type = real_t<Scalar>;
	using interval_type = quest_qsvt::intervals::interval<real_type>;

	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	if (!rounding) {
		return std::unexpected(Error::DirectedRoundingFailure);
	}
	auto const squared_magnitude = [](Scalar value) {
		auto const real = interval_type::point(value.real());
		auto const imaginary = interval_type::point(value.imag());
		return quest_qsvt::intervals::square(real) +
		       quest_qsvt::intervals::square(imaginary);
	};
	auto const residual = squared_magnitude(a) + squared_magnitude(b) -
	                      interval_type::point(real_type{1});
	auto const magnitude = quest_qsvt::intervals::abs(residual);
	if (magnitude.is_empty() || !std::isfinite(magnitude.upper_unchecked()) ||
	    magnitude.upper_unchecked() < real_type{}) {
		return std::unexpected(Error::OutwardArithmeticFailure);
	}
	return magnitude.upper_unchecked();
}

template <complex_number Scalar>
	requires quest_qsvt::intervals::production_interval_endpoint<real_t<Scalar>>
[[nodiscard]] QSP_UTILS_EXPORT auto coefficient_l1_residual_upper_bound_impl(
		polynomial::Laurent<Scalar> const& a,
		polynomial::Laurent<Scalar> const& b)
		-> std::expected<real_t<Scalar>, Error> {
	using real_type = real_t<Scalar>;
	using interval_type = quest_qsvt::intervals::interval<real_type>;
	using complex_interval = ComplexInterval<real_type>;
	using coefficient_result = residual_coefficient_result<real_type>;

	auto const a_span =
			a.size() == 0 ? std::size_t{} : static_cast<std::size_t>(a.size() - 1);
	auto const b_span =
			b.size() == 0 ? std::size_t{} : static_cast<std::size_t>(b.size() - 1);
	auto const radius = std::max(a_span, b_span);
	auto const doubled_radius = checked_multiply(radius, std::size_t{2});
	if (!doubled_radius) {
		return std::unexpected(Error::ResourceOverflow);
	}
	auto const coefficient_count = checked_add(*doubled_radius, std::size_t{1});
	if (!coefficient_count || !std::in_range<std::int64_t>(*doubled_radius) ||
	    !std::in_range<std::int64_t>(radius)) {
		return std::unexpected(Error::ResourceOverflow);
	}
	auto const a_size = static_cast<std::size_t>(a.size());
	auto const b_size = static_cast<std::size_t>(b.size());
	auto const a_pairs = checked_multiply(a_size, a_size);
	auto const b_pairs = checked_multiply(b_size, b_size);
	if (!a_pairs || !b_pairs) {
		return std::unexpected(Error::ResourceOverflow);
	}
	auto const pair_operations = checked_add(*a_pairs, *b_pairs);
	if (!pair_operations) {
		return std::unexpected(Error::ResourceOverflow);
	}

	auto residual = std::vector<coefficient_result>(*coefficient_count);
	auto coefficient_at = [&](std::size_t index) -> coefficient_result {
		auto rounding = quest_qsvt::intervals::scoped_rounding::create();
		if (!rounding) {
			return std::unexpected(Error::DirectedRoundingFailure);
		}

		auto coefficient = complex_interval{};
		auto const lag =
				static_cast<std::int64_t>(index) - static_cast<std::int64_t>(radius);
		auto const accumulate = [&](polynomial::Laurent<Scalar> const& series) {
			auto const size = static_cast<std::int64_t>(series.size());
			auto const first_left = std::max(std::int64_t{}, lag);
			auto const last_left = std::min(size, size + lag);
			for (auto left_index = first_left; left_index < last_left; ++left_index) {
				auto const right_index = left_index - lag;
				auto const left = series.coeffs_dense()[left_index];
				auto const right = series.coeffs_dense()[right_index];
				auto const left_real = interval_type::point(left.real());
				auto const left_imaginary = interval_type::point(left.imag());
				auto const right_real = interval_type::point(right.real());
				auto const right_imaginary = interval_type::point(right.imag());
				coefficient.real +=
						(left_real * right_real) + (left_imaginary * right_imaginary);
				coefficient.imaginary +=
						(left_imaginary * right_real) - (left_real * right_imaginary);
			}
		};
		accumulate(a);
		accumulate(b);
		if (index == radius) {
			coefficient.real -= interval_type::point(real_type{1});
		}
		return coefficient;
	};
	for (auto index = std::size_t{}; index < *coefficient_count; ++index) {
		residual[index] = coefficient_at(index);
	}
	if (auto failure = first_indexed_failure(residual)) {
		return std::unexpected(*failure);
	}

	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	if (!rounding) {
		return std::unexpected(Error::DirectedRoundingFailure);
	}
	auto sum = interval_type::point(real_type{});
	for (auto const& coefficient_entry : residual) {
		auto const& coefficient = *coefficient_entry;
		auto const magnitude = quest_qsvt::intervals::sqrt(
				quest_qsvt::intervals::square(coefficient.real) +
				quest_qsvt::intervals::square(coefficient.imaginary));
		if (magnitude.is_empty() || !std::isfinite(magnitude.upper_unchecked())) {
			return std::unexpected(Error::OutwardArithmeticFailure);
		}
		sum += magnitude;
	}
	if (sum.is_empty() || !std::isfinite(sum.upper_unchecked()) ||
	    sum.upper_unchecked() < real_type{}) {
		return std::unexpected(Error::OutwardArithmeticFailure);
	}
	return sum.upper_unchecked();
}

template <complex_number Scalar>
	requires quest_qsvt::intervals::production_interval_endpoint<real_t<Scalar>>
[[nodiscard]] QSP_UTILS_EXPORT auto coefficient_l1_residual_upper_bound(
		polynomial::Laurent<Scalar> const& a,
		polynomial::Laurent<Scalar> const& b)
		-> std::expected<real_t<Scalar>, Error> {
	return coefficient_l1_residual_upper_bound_impl<Scalar>(a, b);
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] QSP_UTILS_EXPORT auto contractivity_gap_lower_bound(
		polynomial::SupNormEnclosure<Real> const& enclosure)
		-> std::expected<Real, Error> {
	using interval_type = quest_qsvt::intervals::interval<Real>;
	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	if (!rounding) {
		return std::unexpected(Error::DirectedRoundingFailure);
	}
	auto const gap = interval_type::point(Real{1}) -
	                 interval_type::point(enclosure.upper_bound());
	if (gap.is_empty() || !std::isfinite(gap.lower_unchecked())) {
		return std::unexpected(Error::OutwardArithmeticFailure);
	}
	return gap.lower_unchecked();
}

template <complex_number Scalar>
	requires quest_qsvt::intervals::production_interval_endpoint<real_t<Scalar>>
[[nodiscard]] auto modeled_workspace_bytes(std::size_t grid,
                                           std::size_t degree,
                                           std::size_t b_size)
		-> std::expected<std::size_t, Error> {
	using real_type = real_t<Scalar>;
	auto scalar_slots = checked_multiply(grid, std::size_t{16});
	if (!scalar_slots) {
		return std::unexpected(Error::ResourceOverflow);
	}
	auto scalar_bytes = checked_multiply(*scalar_slots, sizeof(Scalar));
	if (!scalar_bytes) {
		return std::unexpected(Error::ResourceOverflow);
	}
	auto const residual_radius = std::max(degree, b_size - 1);
	auto residual_count = checked_multiply(residual_radius, std::size_t{2});
	if (!residual_count) {
		return std::unexpected(Error::ResourceOverflow);
	}
	residual_count = checked_add(*residual_count, std::size_t{1});
	if (!residual_count) {
		return std::unexpected(Error::ResourceOverflow);
	}
	auto residual_bytes = checked_multiply(
			*residual_count, sizeof(residual_coefficient_result<real_type>));
	if (!residual_bytes) {
		return std::unexpected(Error::ResourceOverflow);
	}
	auto status_bytes = checked_multiply(grid, sizeof(indexed_task_status));
	if (!status_bytes) {
		return std::unexpected(Error::ResourceOverflow);
	}
	auto total =
			checked_add(*scalar_bytes, std::max(*status_bytes, *residual_bytes));
	if (!total) {
		return std::unexpected(Error::ResourceOverflow);
	}
	return *total;
}

template <complex_number Scalar>
	requires quest_qsvt::intervals::production_interval_endpoint<real_t<Scalar>>
[[nodiscard]] auto modeled_iteration_work(std::size_t grid,
                                          std::size_t degree,
                                          std::size_t b_size)
		-> std::expected<std::size_t, Error> {
	auto const log_grid = static_cast<std::size_t>(std::bit_width(grid) - 1);
	// Four FFT-based grid passes, their coefficient/grid evaluation work, and
	// pointwise logarithm/exponential/demodulation are covered conservatively.
	auto fft_factor = checked_multiply(log_grid, std::size_t{8});
	if (!fft_factor) {
		return std::unexpected(Error::ResourceOverflow);
	}
	fft_factor = checked_add(*fft_factor, std::size_t{32});
	if (!fft_factor) {
		return std::unexpected(Error::ResourceOverflow);
	}
	auto grid_work = checked_multiply(grid, *fft_factor);
	auto a_size = checked_add(degree, std::size_t{1});
	if (!grid_work || !a_size) {
		return std::unexpected(Error::ResourceOverflow);
	}
	auto a_pairs = checked_multiply(*a_size, *a_size);
	auto b_pairs = checked_multiply(b_size, b_size);
	if (!a_pairs || !b_pairs) {
		return std::unexpected(Error::ResourceOverflow);
	}
	// Each complex interval autocorrelation pair requires multiple directed
	// products and sums; charge sixteen logical operations per pair.
	auto residual_pairs = checked_add(*a_pairs, *b_pairs);
	if (!residual_pairs) {
		return std::unexpected(Error::ResourceOverflow);
	}
	auto residual_work = checked_multiply(*residual_pairs, std::size_t{16});
	if (!residual_work) {
		return std::unexpected(Error::ResourceOverflow);
	}
	auto total = checked_add(*grid_work, *residual_work);
	if (!total) {
		return std::unexpected(Error::ResourceOverflow);
	}
	return *total;
}

/** @cond INTERNAL */
class CompletionReportFactory final {
 public:
	/** Checked invariant construction after numerical/resource validation. */
	template <complex_number Scalar>
		requires quest_qsvt::intervals::production_interval_endpoint<real_t<Scalar>>
	[[nodiscard]] static auto make_report(
			polynomial::Laurent<Scalar> a,
			polynomial::SupNormEnclosure<real_t<Scalar>> enclosure,
			real_t<Scalar> gap,
			real_t<Scalar> residual,
			Termination termination,
			std::size_t iterations,
			std::size_t final_grid,
			std::size_t peak_grid,
			std::size_t final_workspace,
			std::size_t peak_workspace,
			std::size_t work) -> CompletionReport<Scalar> {
		return CompletionReport<Scalar>{
				std::move(a),    std::move(enclosure), gap,        residual,
				termination,     iterations,           final_grid, peak_grid,
				final_workspace, peak_workspace,       work};
	}

 private:
	CompletionReportFactory() = delete;
};

inline constexpr auto completion_iteration_node_stride = std::size_t{4096};
inline constexpr auto completion_first_iteration_offset = std::size_t{1024};
inline constexpr auto completion_branch_planner_offset = std::size_t{4};
inline constexpr auto completion_exact_constant_offset = std::size_t{5};
inline constexpr auto completion_iteration_continuation_offset =
		std::size_t{1885};
inline constexpr auto completion_iteration_report_offset = std::size_t{1886};
inline constexpr auto completion_iteration_last_offset =
		completion_iteration_report_offset;
static_assert(completion_branch_planner_offset <
              completion_exact_constant_offset);
static_assert(completion_exact_constant_offset <
              completion_first_iteration_offset);
static_assert(completion_iteration_continuation_offset <
              completion_iteration_report_offset);
static_assert(completion_iteration_report_offset <
              completion_iteration_node_stride);

template <complex_number Scalar>
	requires quest_qsvt::intervals::production_interval_endpoint<real_t<Scalar>>
struct CompletionGraphState final {
	using real_type = real_t<Scalar>;
	using polynomial_type = polynomial::Laurent<Scalar>;
	using enclosure_type = polynomial::SupNormEnclosure<real_type>;

	CompletionGraphState(polynomial_type input,
	                     real_type tolerance,
	                     Options options,
	                     NormOptions norm_options)
			: poly_b{std::move(input)},
				tol{tolerance},
				config{options},
				norm_policy{norm_options} {}

	polynomial_type poly_b;
	real_type tol{};
	std::optional<real_type> required_margin;
	Options config{};
	NormOptions norm_policy{};
	std::optional<int> first_nonzero;
	std::optional<int> last_nonzero;
	std::optional<polynomial::CertifiedDiscNormInput<real_type>> norm_input;
	std::optional<polynomial::SupNormConfig<real_type>> norm_config;
	std::optional<enclosure_type> enclosure;
	real_type gap{};
	std::optional<polynomial_type> working_b;
	bool exact_constant{};
	std::size_t degree{};
	std::size_t grid{};
	std::size_t iteration{};
	std::size_t total_work{};
	std::size_t peak_grid{};
	std::size_t peak_workspace{};
	std::size_t current_workspace{};
	CompletionProgress<real_type> progress{};

	std::vector<Scalar> b_unity;
	Eigen::VectorX<Scalar> pointwise_values;
	std::vector<indexed_task_status> statuses;
	std::optional<polynomial_type> interpolated;
	std::vector<Scalar> analytic_values;
	std::optional<polynomial_type> a;
	std::vector<residual_coefficient_result<real_type>> residual_coefficients;
	std::size_t residual_radius{};
	std::size_t residual_pair_operations{};
	real_type residual{};
};

template <complex_number Scalar>
using completion_state_pointer = std::shared_ptr<CompletionGraphState<Scalar>>;

template <complex_number Scalar>
	requires quest_qsvt::intervals::production_interval_endpoint<real_t<Scalar>>
[[nodiscard]] QSP_UTILS_EXPORT auto validate_completion_request(
		polynomial::Laurent<Scalar> poly_b,
		real_t<Scalar> tol,
		Options config,
		NormOptions norm_policy,
		std::optional<real_t<Scalar>> required_margin = {},
		std::optional<polynomial::SupNormEnclosure<real_t<Scalar>>>
				admitted_enclosure = {})
		-> std::expected<completion_state_pointer<Scalar>, Error> {
	using real_type = real_t<Scalar>;
	using state_type = CompletionGraphState<Scalar>;
	if (!std::isfinite(tol) || tol <= real_type{} || tol >= real_type{1} ||
	    config.max_iterations == 0 || config.max_grid_size == 0 ||
	    config.max_workspace_bytes == 0 || config.max_work == 0 ||
	    !config.block_execution.valid() || norm_policy.max_grid_size == 0 ||
	    norm_policy.max_workspace_bytes == 0 || norm_policy.max_work == 0 ||
	    (required_margin &&
	     (!std::isfinite(*required_margin) || *required_margin <= real_type{} ||
	      *required_margin >= real_type{1}))) {
		return std::unexpected(Error::InvalidConfiguration);
	}
	if (poly_b.size() == 0) {
		return std::unexpected(Error::InvalidPolynomial);
	}

	auto state = std::make_shared<state_type>(
			std::move(poly_b), tol, std::move(config), std::move(norm_policy));
	state->required_margin = required_margin;
	for (auto index = 0; index < state->poly_b.size(); ++index) {
		auto const exponent_wide =
				static_cast<std::int64_t>(state->poly_b.offset()) +
				static_cast<std::int64_t>(index);
		if (exponent_wide < std::numeric_limits<int>::min() ||
		    exponent_wide > std::numeric_limits<int>::max()) {
			return std::unexpected(Error::ResourceOverflow);
		}
		auto const coefficient = state->poly_b.coeffs_dense()[index];
		if (!std::isfinite(coefficient.real()) ||
		    !std::isfinite(coefficient.imag())) {
			return std::unexpected(Error::NonFiniteInput);
		}
		if (coefficient != Scalar{}) {
			auto const exponent = static_cast<int>(exponent_wide);
			if (!state->first_nonzero) {
				state->first_nonzero = exponent;
			}
			state->last_nonzero = exponent;
		}
	}
	if (state->first_nonzero && *state->first_nonzero < 0) {
		return std::unexpected(Error::NonAnalyticPolynomial);
	}

	// Internal callers may supply only evidence owned with this exact polynomial.
	// Reuse avoids both a new immutable norm snapshot and a norm submission.
	if (admitted_enclosure) {
		state->enclosure.emplace(std::move(*admitted_enclosure));
	} else {
		auto certified_input = polynomial::make_certified_disc_norm_input(
				state->poly_b, Scalar{}, real_type{1});
		if (!certified_input) {
			return std::unexpected(map_sup_norm_failure(certified_input.error()));
		}
		auto norm_options = polynomial::SupNormOptions<real_type>{};
		norm_options.tail_policy = polynomial::CoefficientTailPolicy::ExactZero;
		norm_options.coefficient_threshold = real_type{};
		norm_options.maximum_grid_size = state->norm_policy.max_grid_size;
		norm_options.maximum_workspace_bytes =
				state->norm_policy.max_workspace_bytes;
		norm_options.maximum_adaptive_work = state->norm_policy.max_work;
		auto norm_config =
				polynomial::SupNormConfig<real_type>::create(std::move(norm_options));
		if (!norm_config) {
			return std::unexpected(map_sup_norm_failure(norm_config.error()));
		}
		state->norm_input.emplace(std::move(*certified_input));
		state->norm_config.emplace(std::move(*norm_config));
	}
	state->working_b.emplace(state->poly_b.trimmed(real_type{}));
	if (!state->first_nonzero) {
		state->working_b.emplace(polynomial::Laurent<Scalar>({Scalar{}}, 0));
	}
	return state;
}

template <graph::GraphExecutor Executor,
          graph::GraphObserver Observer,
          complex_number Scalar>
	requires quest_qsvt::intervals::production_interval_endpoint<real_t<Scalar>>
[[nodiscard]] QSP_UTILS_EXPORT auto submit_completion_norm(
		graph::GraphContext<Executor, Observer> const& context,
		graph::NodeId root_node,
		completion_state_pointer<Scalar> state)
		-> graph::IndexedNodeTask<completion_state_pointer<Scalar>, Error> {
	if (state->enclosure) {
		auto const attached = graph::NodeId{.stage = graph::StageId::completion,
		                                    .index = root_node.index + 2};
		using Result = graph::NodeResult<completion_state_pointer<Scalar>, Error>;
		return {attached, hpx::make_ready_future(Result{std::move(state)})};
	}

	auto const norm_node =
			graph::NodeId{.stage = graph::StageId::norm, .index = root_node.index};
	auto submitted = polynomial::detail::submit_certify_sup_norm(
			context, norm_node, std::move(*state->norm_input),
			std::move(*state->norm_config));
	state->norm_input.reset();
	state->norm_config.reset();
	auto mapped = graph::map_indexed_error(
			context, std::move(submitted), [](polynomial::SupNormFailure&& failure) {
				return map_sup_norm_failure(failure);
			});
	auto const attach_node = graph::NodeId{.stage = graph::StageId::completion,
	                                       .index = root_node.index + 2};
	auto attached = graph::dataflow_leaf(
			context, attach_node, graph::SemanticNode::weiss_certify, 0,
			std::move(mapped),
			[state](polynomial::SupNormEnclosure<real_t<Scalar>>&& enclosure)
					-> std::expected<completion_state_pointer<Scalar>, Error> {
				state->enclosure.emplace(std::move(enclosure));
				return state;
			});
	return {attach_node, std::move(attached)};
}

}  // namespace details
}  // namespace qsp_tools::weiss

/** @cond INTERNAL */
#ifndef QUEST_QSVT_WEISS_DEFINING_NORM
#define QUEST_QSVT_WEISS_STAGE_NORM(Exec, Obs, Scalar)                        \
	extern template auto submit_completion_norm<Exec, Obs, Scalar>(             \
			graph::GraphContext<Exec, Obs> const&,                                  \
			graph::NodeId,                                                          \
			completion_state_pointer<Scalar>)                                       \
			-> graph::IndexedNodeTask<completion_state_pointer<Scalar>, Error>;
#endif
#include "detail/weiss_instantiations.inc"
#undef QUEST_QSVT_WEISS_STAGE_NORM
/** @endcond */

namespace qsp_tools::weiss {
namespace details {

struct IgnoreCompletionAdmission final {
	template <typename Enclosure, typename Real>
	constexpr auto operator()(Enclosure const&, Real) const noexcept -> void {}
};

struct IgnoreCompletionProgress final {
	template <std::floating_point Real>
	constexpr auto operator()(CompletionProgress<Real> const&) const noexcept
			-> void {}
};

template <complex_number Scalar,
          typename AdmissionSink = IgnoreCompletionAdmission,
          typename ProgressSink = IgnoreCompletionProgress>
	requires quest_qsvt::intervals::production_interval_endpoint<
							 real_t<Scalar>> &&
	         std::is_nothrow_invocable_v<
							 ProgressSink const&,
							 CompletionProgress<real_t<Scalar>> const&>
[[nodiscard]] QSP_UTILS_EXPORT auto check_completion_gap(
		completion_state_pointer<Scalar> state,
		AdmissionSink const& admission_sink = {},
		ProgressSink const& progress_sink = {})
		-> std::expected<completion_state_pointer<Scalar>, Error> {
	using real_type = real_t<Scalar>;
	auto const& enclosure = *state->enclosure;
	if (!std::isfinite(enclosure.lower_bound()) ||
	    !std::isfinite(enclosure.upper_bound())) {
		return std::unexpected(Error::SupNormFailure);
	}
	if (enclosure.lower_bound() >= real_type{1}) {
		return std::unexpected(Error::InvalidPolynomial);
	}
	auto gap = contractivity_gap_lower_bound(enclosure);
	if (!gap) {
		return std::unexpected(gap.error());
	}
	state->gap = *gap;
	auto const covers_margin = state->required_margin
	                               ? state->gap >= *state->required_margin
	                               : state->gap > state->tol;
	if (!covers_margin) {
		if (enclosure.resource_evidence()) {
			return std::unexpected(
					map_sup_norm_resource(enclosure.resource_evidence()->kind()));
		}
		return std::unexpected(Error::InsufficientContractivityMargin);
	}

	// Admission is complete before any factorization resource is admitted.
	std::invoke(admission_sink, enclosure, state->gap);
	state->exact_constant =
			!state->first_nonzero ||
			(*state->first_nonzero == 0 && *state->last_nonzero == 0);
	if (state->exact_constant) {
		return state;
	}
	state->degree = static_cast<std::size_t>(*state->last_nonzero);
	auto const requested_long_double =
			std::ceil(static_cast<long double>(state->degree) /
			          static_cast<long double>(state->gap)) +
			1.0L;
	if (!std::isfinite(requested_long_double) || requested_long_double < 0.0L ||
	    requested_long_double > static_cast<long double>(std::bit_floor(
																	std::numeric_limits<std::size_t>::max()))) {
		return std::unexpected(Error::ResourceOverflow);
	}
	auto const requested =
			std::max(std::size_t{2}, static_cast<std::size_t>(requested_long_double));
	if (requested > std::bit_floor(std::numeric_limits<std::size_t>::max())) {
		return std::unexpected(Error::ResourceOverflow);
	}
	state->grid = std::bit_ceil(requested);
	if (state->grid > state->config.max_grid_size) {
		state->progress.resource =
				CompletionResource{.kind = CompletionResourceKind::grid_size,
				                   .requested = state->grid,
				                   .available = state->config.max_grid_size};
		std::invoke(progress_sink, state->progress);
		return std::unexpected(Error::GridLimit);
	}
	if (state->grid > static_cast<std::size_t>(std::numeric_limits<int>::max()) ||
	    state->grid >
	        static_cast<std::size_t>(std::numeric_limits<Eigen::Index>::max())) {
		return std::unexpected(Error::ResourceOverflow);
	}
	return state;
}

template <complex_number Scalar,
          typename ProgressSink = IgnoreCompletionProgress>
	requires quest_qsvt::intervals::production_interval_endpoint<
							 real_t<Scalar>> &&
	         std::is_nothrow_invocable_v<
							 ProgressSink const&,
							 CompletionProgress<real_t<Scalar>> const&>
[[nodiscard]] QSP_UTILS_EXPORT auto complete_exact_constant(
		completion_state_pointer<Scalar> state,
		ProgressSink const& progress_sink = {}) -> CompletionResult<Scalar> {
	using real_type = real_t<Scalar>;
	state->progress.modeled_workspace_bytes = 0;
	std::invoke(progress_sink, state->progress);
	auto const coefficient =
			state->first_nonzero ? state->working_b->at(0) : Scalar{};
	auto const radicand = real_type{1} - std::norm(coefficient);
	if (!std::isfinite(radicand) || radicand < real_type{}) {
		return std::unexpected(Error::NumericalInstability);
	}
	polynomial::Laurent<Scalar> a({Scalar{std::sqrt(radicand), real_type{}}}, 0);
	if (exact_constant_work > state->config.max_work) {
		state->progress.resource =
				CompletionResource{.kind = CompletionResourceKind::logical_work,
				                   .requested = exact_constant_work,
				                   .available = state->config.max_work};
		std::invoke(progress_sink, state->progress);
		return std::unexpected(Error::WorkLimit);
	}
	state->progress.charged_logical_work = exact_constant_work;
	std::invoke(progress_sink, state->progress);
	auto residual =
			exact_constant_residual_upper_bound(a.at(0), state->working_b->at(0));
	if (!residual) {
		return std::unexpected(residual.error());
	}
	state->progress.residual_upper_bound = *residual;
	state->progress.completed_iteration = 0;
	state->progress.completed_grid_size = 0;
	std::invoke(progress_sink, state->progress);
	if (!std::isfinite(*residual) || *residual > state->tol) {
		return std::unexpected(Error::NotConverged);
	}
	return CompletionReportFactory::make_report(
			std::move(a), std::move(*state->enclosure), state->gap, *residual,
			Termination::ExactConstant, 0, 0, 0, 0, 0, exact_constant_work);
}

[[nodiscard]] constexpr auto completion_attempt_base(std::size_t root_index,
                                                     std::size_t iteration)
		-> std::optional<std::size_t> {
	auto const scaled =
			checked_multiply(iteration, completion_iteration_node_stride);
	if (!scaled) {
		return std::nullopt;
	}
	auto const first = checked_add(root_index, completion_first_iteration_offset);
	if (!first) {
		return std::nullopt;
	}
	auto const base = checked_add(*first, *scaled);
	if (!base || !checked_add(*base, completion_iteration_last_offset)) {
		return std::nullopt;
	}
	return base;
}

template <complex_number Scalar,
          typename ProgressSink = IgnoreCompletionProgress>
	requires quest_qsvt::intervals::production_interval_endpoint<
							 real_t<Scalar>> &&
	         std::is_nothrow_invocable_v<
							 ProgressSink const&,
							 CompletionProgress<real_t<Scalar>> const&>
[[nodiscard]] QSP_UTILS_EXPORT auto preflight_completion_iteration(
		completion_state_pointer<Scalar> state,
		ProgressSink const& progress_sink = {})
		-> std::expected<completion_state_pointer<Scalar>, Error> {
	auto workspace = modeled_workspace_bytes<Scalar>(
			state->grid, state->degree,
			static_cast<std::size_t>(state->working_b->size()));
	if (!workspace) {
		return std::unexpected(workspace.error());
	}
	state->progress.modeled_workspace_bytes = *workspace;
	std::invoke(progress_sink, state->progress);
	if (*workspace > state->config.max_workspace_bytes) {
		state->progress.resource =
				CompletionResource{.kind = CompletionResourceKind::workspace_bytes,
				                   .requested = *workspace,
				                   .available = state->config.max_workspace_bytes};
		std::invoke(progress_sink, state->progress);
		return std::unexpected(Error::WorkspaceLimit);
	}
	auto iteration_work = modeled_iteration_work<Scalar>(
			state->grid, state->degree,
			static_cast<std::size_t>(state->working_b->size()));
	if (!iteration_work) {
		return std::unexpected(iteration_work.error());
	}
	auto prospective_work = checked_add(state->total_work, *iteration_work);
	if (!prospective_work) {
		return std::unexpected(Error::ResourceOverflow);
	}
	if (*prospective_work > state->config.max_work) {
		state->progress.resource =
				CompletionResource{.kind = CompletionResourceKind::logical_work,
				                   .requested = *prospective_work,
				                   .available = state->config.max_work};
		std::invoke(progress_sink, state->progress);
		return std::unexpected(Error::WorkLimit);
	}
	state->total_work = *prospective_work;
	state->peak_grid = std::max(state->peak_grid, state->grid);
	state->peak_workspace = std::max(state->peak_workspace, *workspace);
	state->current_workspace = *workspace;
	state->progress.charged_logical_work = state->total_work;
	state->progress.peak_admitted_workspace_bytes = state->peak_workspace;
	std::invoke(progress_sink, state->progress);
	return state;
}

template <complex_number Scalar>
	requires quest_qsvt::intervals::production_interval_endpoint<real_t<Scalar>>
[[nodiscard]] QSP_UTILS_EXPORT auto evaluate_completion_grid(
		completion_state_pointer<Scalar> state)
		-> std::expected<completion_state_pointer<Scalar>, Error> {
	auto evaluated = [&] {
		return state->working_b->try_evaluate_at_roots_of_unity(state->grid);
	}();
	if (!evaluated) {
		return std::unexpected(map_polynomial_failure(evaluated.error()));
	}
	if (evaluated->size() != state->grid) {
		return std::unexpected(Error::NumericalInstability);
	}
	state->b_unity = std::move(*evaluated);
	state->pointwise_values.resize(static_cast<Eigen::Index>(state->grid));
	state->statuses = std::vector<indexed_task_status>(state->grid);
	return state;
}

template <graph::GraphExecutor Executor,
          graph::GraphObserver Observer,
          complex_number Scalar>
	requires quest_qsvt::intervals::production_interval_endpoint<real_t<Scalar>>
[[nodiscard]] QSP_UTILS_EXPORT auto submit_completion_logarithms(
		graph::GraphContext<Executor, Observer> const& context,
		std::size_t attempt_base,
		completion_state_pointer<Scalar> state)
		-> graph::IndexedNodeTask<completion_state_pointer<Scalar>, Error> {
	using real_type = real_t<Scalar>;
	auto const blocks = pointwise_blocks(state->grid);
	auto const join_node = graph::NodeId{.stage = graph::StageId::completion,
	                                     .index = attempt_base + 258};
	auto joined = graph::submit_weiss_block_specs(
			context, graph::StageId::completion, attempt_base + 2,
			graph::SemanticNode::weiss_pointwise, join_node,
			graph::SemanticNode::weiss_pointwise_join,
			graph::BlockSpec{.begin = 0, .end = state->grid}, blocks,
			[](graph::BlockSpec) { return std::size_t{}; },
			[state](graph::BlockSpec block) -> std::expected<std::monostate, Error> {
				for (auto index = block.begin; index < block.end; ++index) {
					auto const point = state->b_unity[index];
					auto const remainder = real_type{1} - std::norm(point);
					if (!std::isfinite(remainder) || remainder <= real_type{}) {
						state->statuses[index] =
								std::unexpected(Error::NumericalInstability);
						continue;
					}
					auto const value = real_type{0.5} * std::log(remainder);
					if (!std::isfinite(value)) {
						state->statuses[index] =
								std::unexpected(Error::NumericalInstability);
						continue;
					}
					state->pointwise_values[static_cast<Eigen::Index>(index)] =
							Scalar{value, real_type{}};
					state->statuses[index] = {};
				}
				return std::monostate{};
			});
	auto joined_task = graph::IndexedNodeTask<std::vector<std::monostate>, Error>{
			join_node, std::move(joined)};
	auto const checked_node = graph::NodeId{.stage = graph::StageId::completion,
	                                        .index = attempt_base + 259};
	auto checked = graph::dataflow_leaf(
			context, checked_node, graph::SemanticNode::weiss_pointwise_join, 0,
			std::move(joined_task),
			[state](std::vector<std::monostate>&&)
					-> std::expected<completion_state_pointer<Scalar>, Error> {
				if (auto failure = first_indexed_failure(state->statuses)) {
					return std::unexpected(*failure);
				}
				std::vector<indexed_task_status>{}.swap(state->statuses);
				return state;
			});
	return {checked_node, std::move(checked)};
}

template <graph::GraphExecutor Executor,
          graph::GraphObserver Observer,
          complex_number Scalar>
	requires quest_qsvt::intervals::production_interval_endpoint<real_t<Scalar>>
[[nodiscard]] QSP_UTILS_EXPORT auto submit_first_completion_interpolation(
		graph::GraphContext<Executor, Observer> const& context,
		std::size_t attempt_base,
		completion_state_pointer<Scalar> state)
		-> graph::IndexedNodeTask<completion_state_pointer<Scalar>, Error> {
	auto points = Eigen::VectorX<Scalar>{};
	points.swap(state->pointwise_values);
	auto interpolated = submit_interpolate_laurent(
			context,
			graph::NodeId{.stage = graph::StageId::completion,
			              .index = attempt_base + 300},
			std::move(points), real_t<Scalar>{1}, real_t<Scalar>{});
	auto const attach_node = graph::NodeId{.stage = graph::StageId::completion,
	                                       .index = attempt_base + 823};
	auto attached = graph::dataflow_leaf(
			context, attach_node, graph::SemanticNode::weiss_interpolate, 0,
			std::move(interpolated),
			[state](polynomial::Laurent<Scalar>&& value)
					-> std::expected<completion_state_pointer<Scalar>, Error> {
				state->interpolated.emplace(std::move(value));
				return state;
			});
	return {attach_node, std::move(attached)};
}

template <complex_number Scalar>
	requires quest_qsvt::intervals::production_interval_endpoint<real_t<Scalar>>
[[nodiscard]] QSP_UTILS_EXPORT auto evaluate_analytic_completion_factor(
		completion_state_pointer<Scalar> state)
		-> std::expected<completion_state_pointer<Scalar>, Error> {
	auto analytic_log = state->interpolated->schwarz_transform();
	state->interpolated.reset();
	auto evaluated = [&] {
		return analytic_log.try_evaluate_at_roots_of_unity(state->grid);
	}();
	if (!evaluated) {
		return std::unexpected(map_polynomial_failure(evaluated.error()));
	}
	if (evaluated->size() != state->grid) {
		return std::unexpected(Error::NumericalInstability);
	}
	state->analytic_values = std::move(*evaluated);
	state->pointwise_values.resize(static_cast<Eigen::Index>(state->grid));
	state->statuses = std::vector<indexed_task_status>(state->grid);
	return state;
}

template <graph::GraphExecutor Executor,
          graph::GraphObserver Observer,
          complex_number Scalar>
	requires quest_qsvt::intervals::production_interval_endpoint<real_t<Scalar>>
[[nodiscard]] QSP_UTILS_EXPORT auto submit_completion_exponentials(
		graph::GraphContext<Executor, Observer> const& context,
		std::size_t attempt_base,
		completion_state_pointer<Scalar> state)
		-> graph::IndexedNodeTask<completion_state_pointer<Scalar>, Error> {
	auto const blocks = pointwise_blocks(state->grid);
	auto const join_node = graph::NodeId{.stage = graph::StageId::completion,
	                                     .index = attempt_base + 1081};
	auto joined = graph::submit_weiss_block_specs(
			context, graph::StageId::completion, attempt_base + 825,
			graph::SemanticNode::weiss_pointwise, join_node,
			graph::SemanticNode::weiss_pointwise_join,
			graph::BlockSpec{.begin = 0, .end = state->grid}, blocks,
			[](graph::BlockSpec) { return std::size_t{}; },
			[state](graph::BlockSpec block) -> std::expected<std::monostate, Error> {
				for (auto index = block.begin; index < block.end; ++index) {
					auto const value = std::exp(state->analytic_values[index]);
					if (!std::isfinite(value.real()) || !std::isfinite(value.imag())) {
						state->statuses[index] =
								std::unexpected(Error::NumericalInstability);
						continue;
					}
					state->pointwise_values[static_cast<Eigen::Index>(index)] = value;
					state->statuses[index] = {};
				}
				return std::monostate{};
			});
	auto joined_task = graph::IndexedNodeTask<std::vector<std::monostate>, Error>{
			join_node, std::move(joined)};
	auto const checked_node = graph::NodeId{.stage = graph::StageId::completion,
	                                        .index = attempt_base + 1082};
	auto checked = graph::dataflow_leaf(
			context, checked_node, graph::SemanticNode::weiss_pointwise_join, 0,
			std::move(joined_task),
			[state](std::vector<std::monostate>&&)
					-> std::expected<completion_state_pointer<Scalar>, Error> {
				if (auto failure = first_indexed_failure(state->statuses)) {
					return std::unexpected(*failure);
				}
				std::vector<indexed_task_status>{}.swap(state->statuses);
				return state;
			});
	return {checked_node, std::move(checked)};
}

template <graph::GraphExecutor Executor,
          graph::GraphObserver Observer,
          complex_number Scalar>
	requires quest_qsvt::intervals::production_interval_endpoint<real_t<Scalar>>
[[nodiscard]] QSP_UTILS_EXPORT auto submit_second_completion_interpolation(
		graph::GraphContext<Executor, Observer> const& context,
		std::size_t attempt_base,
		completion_state_pointer<Scalar> state)
		-> graph::IndexedNodeTask<completion_state_pointer<Scalar>, Error> {
	auto points = Eigen::VectorX<Scalar>{};
	points.swap(state->pointwise_values);
	auto interpolated = submit_interpolate_laurent(
			context,
			graph::NodeId{.stage = graph::StageId::completion,
			              .index = attempt_base + 1100},
			std::move(points), real_t<Scalar>{1}, real_t<Scalar>{});
	auto const attach_node = graph::NodeId{.stage = graph::StageId::completion,
	                                       .index = attempt_base + 1623};
	auto attached = graph::dataflow_leaf(
			context, attach_node, graph::SemanticNode::weiss_interpolate, 0,
			std::move(interpolated),
			[state](polynomial::Laurent<Scalar>&& value)
					-> std::expected<completion_state_pointer<Scalar>, Error> {
				state->interpolated.emplace(std::move(value));
				return state;
			});
	return {attach_node, std::move(attached)};
}

}  // namespace details
}  // namespace qsp_tools::weiss

/** @cond INTERNAL */
#ifndef QUEST_QSVT_WEISS_DEFINING_POINTWISE
#define QUEST_QSVT_WEISS_STAGE_POINTWISE(Exec, Obs, Scalar)                   \
	extern template auto submit_completion_logarithms<Exec, Obs, Scalar>(       \
			graph::GraphContext<Exec, Obs> const&,                                  \
			std::size_t,                                                            \
			completion_state_pointer<Scalar>)                                       \
			-> graph::IndexedNodeTask<completion_state_pointer<Scalar>, Error>;     \
	extern template auto                                                        \
	submit_first_completion_interpolation<Exec, Obs, Scalar>(                   \
			graph::GraphContext<Exec, Obs> const&,                                  \
			std::size_t,                                                            \
			completion_state_pointer<Scalar>)                                       \
			-> graph::IndexedNodeTask<completion_state_pointer<Scalar>, Error>;     \
	extern template auto submit_completion_exponentials<Exec, Obs, Scalar>(     \
			graph::GraphContext<Exec, Obs> const&,                                  \
			std::size_t,                                                            \
			completion_state_pointer<Scalar>)                                       \
			-> graph::IndexedNodeTask<completion_state_pointer<Scalar>, Error>;     \
	extern template auto                                                        \
	submit_second_completion_interpolation<Exec, Obs, Scalar>(                  \
			graph::GraphContext<Exec, Obs> const&,                                  \
			std::size_t,                                                            \
			completion_state_pointer<Scalar>)                                       \
			-> graph::IndexedNodeTask<completion_state_pointer<Scalar>, Error>;
#endif
#include "detail/weiss_instantiations.inc"
#undef QUEST_QSVT_WEISS_STAGE_POINTWISE
/** @endcond */

namespace qsp_tools::weiss {
namespace details {

template <complex_number Scalar>
	requires quest_qsvt::intervals::production_interval_endpoint<real_t<Scalar>>
[[nodiscard]] QSP_UTILS_EXPORT auto prepare_completion_residual(
		completion_state_pointer<Scalar> state)
		-> std::expected<completion_state_pointer<Scalar>, Error> {
	state->a.emplace(
			state->interpolated->truncate(-static_cast<int>(state->degree), 0));
	state->interpolated.reset();
	for (auto const coefficient : state->a->coeffs_dense()) {
		if (!std::isfinite(coefficient.real()) ||
		    !std::isfinite(coefficient.imag())) {
			return std::unexpected(Error::NumericalInstability);
		}
	}
	std::vector<Scalar>{}.swap(state->b_unity);
	std::vector<Scalar>{}.swap(state->analytic_values);
	Eigen::VectorX<Scalar>{}.swap(state->pointwise_values);
	std::vector<indexed_task_status>{}.swap(state->statuses);

	auto const a_span = state->a->size() == 0
	                        ? std::size_t{}
	                        : static_cast<std::size_t>(state->a->size() - 1);
	auto const b_span =
			state->working_b->size() == 0
	        ? std::size_t{}
	        : static_cast<std::size_t>(state->working_b->size() - 1);
	state->residual_radius = std::max(a_span, b_span);
	auto const doubled_radius =
			checked_multiply(state->residual_radius, std::size_t{2});
	if (!doubled_radius) {
		return std::unexpected(Error::ResourceOverflow);
	}
	auto const coefficient_count = checked_add(*doubled_radius, std::size_t{1});
	if (!coefficient_count || !std::in_range<std::int64_t>(*doubled_radius) ||
	    !std::in_range<std::int64_t>(state->residual_radius)) {
		return std::unexpected(Error::ResourceOverflow);
	}
	auto const a_size = static_cast<std::size_t>(state->a->size());
	auto const b_size = static_cast<std::size_t>(state->working_b->size());
	auto const a_pairs = checked_multiply(a_size, a_size);
	auto const b_pairs = checked_multiply(b_size, b_size);
	if (!a_pairs || !b_pairs) {
		return std::unexpected(Error::ResourceOverflow);
	}
	auto const pair_operations = checked_add(*a_pairs, *b_pairs);
	if (!pair_operations) {
		return std::unexpected(Error::ResourceOverflow);
	}
	state->residual_pair_operations = *pair_operations;
	state->residual_coefficients =
			std::vector<residual_coefficient_result<real_t<Scalar>>>(
					*coefficient_count);
	return state;
}

template <complex_number Scalar>
	requires quest_qsvt::intervals::production_interval_endpoint<real_t<Scalar>>
[[nodiscard]] QSP_UTILS_EXPORT auto completion_residual_coefficient(
		completion_state_pointer<Scalar> const& state,
		std::size_t index) -> residual_coefficient_result<real_t<Scalar>> {
	using real_type = real_t<Scalar>;
	using interval_type = quest_qsvt::intervals::interval<real_type>;
	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	if (!rounding) {
		return std::unexpected(Error::DirectedRoundingFailure);
	}
	auto coefficient = ComplexInterval<real_type>{};
	auto const lag = static_cast<std::int64_t>(index) -
	                 static_cast<std::int64_t>(state->residual_radius);
	auto const accumulate = [&](polynomial::Laurent<Scalar> const& series) {
		auto const size = static_cast<std::int64_t>(series.size());
		auto const first_left = std::max(std::int64_t{}, lag);
		auto const last_left = std::min(size, size + lag);
		for (auto left_index = first_left; left_index < last_left; ++left_index) {
			auto const right_index = left_index - lag;
			auto const left = series.coeffs_dense()[left_index];
			auto const right = series.coeffs_dense()[right_index];
			auto const left_real = interval_type::point(left.real());
			auto const left_imaginary = interval_type::point(left.imag());
			auto const right_real = interval_type::point(right.real());
			auto const right_imaginary = interval_type::point(right.imag());
			coefficient.real +=
					(left_real * right_real) + (left_imaginary * right_imaginary);
			coefficient.imaginary +=
					(left_imaginary * right_real) - (left_real * right_imaginary);
		}
	};
	accumulate(*state->a);
	accumulate(*state->working_b);
	if (index == state->residual_radius) {
		coefficient.real -= interval_type::point(real_type{1});
	}
	return coefficient;
}

template <graph::GraphExecutor Executor,
          graph::GraphObserver Observer,
          complex_number Scalar,
          typename ProgressSink = IgnoreCompletionProgress>
	requires quest_qsvt::intervals::production_interval_endpoint<
							 real_t<Scalar>> &&
	         std::is_nothrow_invocable_v<
							 ProgressSink const&,
							 CompletionProgress<real_t<Scalar>> const&>
[[nodiscard]] QSP_UTILS_EXPORT auto submit_completion_residual(
		graph::GraphContext<Executor, Observer> const& context,
		std::size_t attempt_base,
		completion_state_pointer<Scalar> state,
		ProgressSink progress_sink = {})
		-> graph::IndexedNodeTask<completion_state_pointer<Scalar>, Error> {
	auto const coefficient_count = state->residual_coefficients.size();
	auto const a_size = static_cast<std::size_t>(state->a->size());
	auto const b_size = static_cast<std::size_t>(state->working_b->size());
	auto const blocks =
			residual_blocks(coefficient_count, state->residual_radius, a_size, b_size,
			                state->residual_pair_operations);
	auto const join_node = graph::NodeId{.stage = graph::StageId::completion,
	                                     .index = attempt_base + 1881};
	auto joined = graph::submit_weiss_block_specs_with_metrics(
			context, graph::StageId::completion, attempt_base + 1625,
			graph::SemanticNode::weiss_residual, join_node,
			graph::SemanticNode::weiss_pointwise_join,
			graph::BlockSpec{.begin = 0, .end = coefficient_count}, blocks,
			[radius = state->residual_radius, a_size,
			 b_size](graph::BlockSpec block) noexcept -> graph::GraphEventMetrics {
				auto pairs = std::size_t{};
				for (auto index = block.begin; index < block.end; ++index) {
					auto const next = checked_add(
							pairs, residual_pair_weight(index, radius, a_size, b_size));
					if (!next) {
						return graph::transient_resource_metrics(0);
					}
					pairs = *next;
				}
				auto const work = checked_multiply(pairs, std::size_t{16});
				return work ? graph::GraphEventMetrics{.logical_work = *work,
				                                       .resource_bytes = 0,
				                                       .has_logical_work = true,
				                                       .has_resource_bytes = true}
				            : graph::transient_resource_metrics(0);
			},
			[state](graph::BlockSpec block) -> std::expected<std::monostate, Error> {
				for (auto index = block.begin; index < block.end; ++index) {
					state->residual_coefficients[index] =
							completion_residual_coefficient(state, index);
				}
				return std::monostate{};
			});
	auto joined_task = graph::IndexedNodeTask<std::vector<std::monostate>, Error>{
			join_node, std::move(joined)};
	auto const reduce_node = graph::NodeId{.stage = graph::StageId::completion,
	                                       .index = attempt_base + 1882};
	auto reduced = graph::dataflow_leaf(
			context, reduce_node, graph::SemanticNode::weiss_residual, 0,
			std::move(joined_task),
			[state,
			 progress_sink = std::move(progress_sink)](std::vector<std::monostate>&&)
					-> std::expected<completion_state_pointer<Scalar>, Error> {
				using real_type = real_t<Scalar>;
				using interval_type = quest_qsvt::intervals::interval<real_type>;
				if (auto failure =
				        first_indexed_failure(state->residual_coefficients)) {
					return std::unexpected(*failure);
				}
				auto rounding = quest_qsvt::intervals::scoped_rounding::create();
				if (!rounding) {
					return std::unexpected(Error::DirectedRoundingFailure);
				}
				auto sum = interval_type::point(real_type{});
				for (auto const& coefficient_entry : state->residual_coefficients) {
					auto const& coefficient = *coefficient_entry;
					auto const magnitude = quest_qsvt::intervals::sqrt(
							quest_qsvt::intervals::square(coefficient.real) +
							quest_qsvt::intervals::square(coefficient.imaginary));
					if (magnitude.is_empty() ||
					    !std::isfinite(magnitude.upper_unchecked())) {
						return std::unexpected(Error::OutwardArithmeticFailure);
					}
					sum += magnitude;
				}
				if (sum.is_empty() || !std::isfinite(sum.upper_unchecked()) ||
				    sum.upper_unchecked() < real_type{}) {
					return std::unexpected(Error::OutwardArithmeticFailure);
				}
				state->residual = sum.upper_unchecked();
				state->progress.residual_upper_bound = state->residual;
				state->progress.completed_iteration = state->iteration + 1;
				state->progress.completed_grid_size = state->grid;
				std::invoke(progress_sink, state->progress);
				return state;
			});
	return {reduce_node, std::move(reduced)};
}

}  // namespace details
}  // namespace qsp_tools::weiss

/** @cond INTERNAL */
#ifndef QUEST_QSVT_WEISS_DEFINING_RESIDUAL
#define QUEST_QSVT_WEISS_STAGE_RESIDUAL(Exec, Obs, Scalar)                    \
	extern template auto                                                        \
	submit_completion_residual<Exec, Obs, Scalar, IgnoreCompletionProgress>(    \
			graph::GraphContext<Exec, Obs> const&,                                  \
			std::size_t,                                                            \
			completion_state_pointer<Scalar>,                                       \
			IgnoreCompletionProgress)                                               \
			-> graph::IndexedNodeTask<completion_state_pointer<Scalar>, Error>;
#endif
#include "detail/weiss_instantiations.inc"
#undef QUEST_QSVT_WEISS_STAGE_RESIDUAL
/** @endcond */

namespace qsp_tools::weiss {
namespace details {

template <complex_number Scalar>
	requires quest_qsvt::intervals::production_interval_endpoint<real_t<Scalar>>
using completion_decision =
		std::variant<CompletionReport<Scalar>, completion_state_pointer<Scalar>>;

template <complex_number Scalar,
          typename ProgressSink = IgnoreCompletionProgress>
	requires quest_qsvt::intervals::production_interval_endpoint<
							 real_t<Scalar>> &&
	         std::is_nothrow_invocable_v<
							 ProgressSink const&,
							 CompletionProgress<real_t<Scalar>> const&>
[[nodiscard]] QSP_UTILS_EXPORT auto decide_completion_iteration(
		completion_state_pointer<Scalar> state,
		ProgressSink const& progress_sink = {})
		-> std::expected<completion_decision<Scalar>, Error> {
	if (state->config.verbose) {
		spdlog::info("Weiss: grid = {}, certified residual upper = {}", state->grid,
		             state->residual);
	}
	if (std::isfinite(state->residual) && state->residual <= state->tol) {
		return completion_decision<Scalar>{
				std::in_place_index<0>,
				CompletionReportFactory::make_report(
						std::move(*state->a), std::move(*state->enclosure), state->gap,
						state->residual, Termination::CertifiedResidual,
						state->iteration + 1, state->grid, state->peak_grid,
						state->current_workspace, state->peak_workspace,
						state->total_work)};
	}
	if (state->iteration + 1 == state->config.max_iterations) {
		state->progress.resource =
				CompletionResource{.kind = CompletionResourceKind::iterations,
				                   .requested = state->iteration + 2,
				                   .available = state->config.max_iterations};
		std::invoke(progress_sink, state->progress);
		return std::unexpected(Error::NotConverged);
	}
	if (state->grid > std::numeric_limits<std::size_t>::max() / 2) {
		return std::unexpected(Error::ResourceOverflow);
	}
	state->grid *= 2;
	if (state->grid > state->config.max_grid_size) {
		state->progress.resource =
				CompletionResource{.kind = CompletionResourceKind::grid_size,
				                   .requested = state->grid,
				                   .available = state->config.max_grid_size};
		std::invoke(progress_sink, state->progress);
		return std::unexpected(Error::GridLimit);
	}
	if (state->grid > static_cast<std::size_t>(std::numeric_limits<int>::max()) ||
	    state->grid >
	        static_cast<std::size_t>(std::numeric_limits<Eigen::Index>::max())) {
		return std::unexpected(Error::ResourceOverflow);
	}
	++state->iteration;
	state->a.reset();
	std::vector<residual_coefficient_result<real_t<Scalar>>>{}.swap(
			state->residual_coefficients);
	return completion_decision<Scalar>{std::in_place_index<1>, std::move(state)};
}

}  // namespace details
}  // namespace qsp_tools::weiss

/** @cond INTERNAL */
#ifndef QUEST_QSVT_WEISS_DEFINING_KERNELS
#define QUEST_QSVT_WEISS_KERNEL(Scalar)                                       \
	extern template auto exact_constant_residual_upper_bound<Scalar>(Scalar,    \
	                                                                 Scalar)    \
			-> std::expected<real_t<Scalar>, Error>;                                \
	extern template auto coefficient_l1_residual_upper_bound_impl<Scalar>(      \
			polynomial::Laurent<Scalar> const&, polynomial::Laurent<Scalar> const&) \
			-> std::expected<real_t<Scalar>, Error>;                                \
	extern template auto coefficient_l1_residual_upper_bound<Scalar>(           \
			polynomial::Laurent<Scalar> const&, polynomial::Laurent<Scalar> const&) \
			-> std::expected<real_t<Scalar>, Error>;                                \
	extern template auto contractivity_gap_lower_bound<real_t<Scalar>>(         \
			polynomial::SupNormEnclosure<real_t<Scalar>> const&)                    \
			-> std::expected<real_t<Scalar>, Error>;                                \
	extern template auto validate_completion_request<Scalar>(                   \
			polynomial::Laurent<Scalar>,                                            \
			real_t<Scalar>,                                                         \
			Options,                                                                \
			NormOptions,                                                            \
			std::optional<real_t<Scalar>>,                                          \
			std::optional<polynomial::SupNormEnclosure<real_t<Scalar>>>)            \
			-> std::expected<completion_state_pointer<Scalar>, Error>;              \
	extern template auto check_completion_gap<                                  \
			Scalar,                                                                 \
			IgnoreCompletionAdmission,                                              \
			IgnoreCompletionProgress>(completion_state_pointer<Scalar>,             \
	                              IgnoreCompletionAdmission const&,             \
	                              IgnoreCompletionProgress const&)              \
			-> std::expected<completion_state_pointer<Scalar>, Error>;              \
	extern template auto                                                        \
	complete_exact_constant<Scalar, IgnoreCompletionProgress>(                  \
			completion_state_pointer<Scalar>, IgnoreCompletionProgress const&)      \
			-> CompletionResult<Scalar>;                                            \
	extern template auto                                                        \
	preflight_completion_iteration<Scalar, IgnoreCompletionProgress>(           \
			completion_state_pointer<Scalar>, IgnoreCompletionProgress const&)      \
			-> std::expected<completion_state_pointer<Scalar>, Error>;              \
	extern template auto evaluate_completion_grid<Scalar>(                      \
			completion_state_pointer<Scalar>)                                       \
			-> std::expected<completion_state_pointer<Scalar>, Error>;              \
	extern template auto evaluate_analytic_completion_factor<Scalar>(           \
			completion_state_pointer<Scalar>)                                       \
			-> std::expected<completion_state_pointer<Scalar>, Error>;              \
	extern template auto prepare_completion_residual<Scalar>(                   \
			completion_state_pointer<Scalar>)                                       \
			-> std::expected<completion_state_pointer<Scalar>, Error>;              \
	extern template auto completion_residual_coefficient<Scalar>(               \
			completion_state_pointer<Scalar> const&, std::size_t)                   \
			-> residual_coefficient_result<real_t<Scalar>>;                         \
	extern template auto                                                        \
	decide_completion_iteration<Scalar, IgnoreCompletionProgress>(              \
			completion_state_pointer<Scalar>, IgnoreCompletionProgress const&)      \
			-> std::expected<completion_decision<Scalar>, Error>;
#endif
#include "detail/weiss_instantiations.inc"
#undef QUEST_QSVT_WEISS_KERNEL
/** @endcond */

namespace qsp_tools::weiss {
namespace details {

template <graph::GraphExecutor Executor,
          graph::GraphObserver Observer,
          complex_number Scalar,
          typename ProgressSink = IgnoreCompletionProgress>
	requires quest_qsvt::intervals::production_interval_endpoint<real_t<Scalar>>
[[nodiscard]] auto submit_completion_iteration(
		graph::GraphContext<Executor, Observer> const& context,
		graph::NodeId root_node,
		completion_state_pointer<Scalar> state,
		ProgressSink progress_sink = {})
		-> graph::IndexedNodeTask<CompletionReport<Scalar>, Error>;

template <graph::GraphExecutor Executor,
          graph::GraphObserver Observer,
          complex_number Scalar,
          typename ProgressSink>
	requires quest_qsvt::intervals::production_interval_endpoint<real_t<Scalar>>
[[nodiscard]] QSP_UTILS_EXPORT auto submit_completion_iteration(
		graph::GraphContext<Executor, Observer> const& context,
		graph::NodeId root_node,
		completion_state_pointer<Scalar> state,
		ProgressSink progress_sink)
		-> graph::IndexedNodeTask<CompletionReport<Scalar>, Error> {
	auto const attempt =
			completion_attempt_base(root_node.index, state->iteration);
	if (!attempt) {
		return make_body_failure_task<CompletionReport<Scalar>, Error>(
				root_node, Error::ResourceOverflow);
	}
	auto const attempt_base = *attempt;
	auto const preflight_node =
			graph::NodeId{.stage = graph::StageId::completion, .index = attempt_base};
	auto preflight = graph::submit_leaf(
			context, preflight_node, graph::SemanticNode::weiss_certify, 0,
			[state, progress_sink]() {
				return preflight_completion_iteration(state, progress_sink);
			});
	auto preflight_task =
			graph::IndexedNodeTask<completion_state_pointer<Scalar>, Error>{
					preflight_node, std::move(preflight)};
	auto const evaluate_node = graph::NodeId{.stage = graph::StageId::completion,
	                                         .index = attempt_base + 1};
	auto evaluated = graph::dataflow_leaf(
			context, evaluate_node, graph::SemanticNode::weiss_pointwise, 0,
			std::move(preflight_task), [](completion_state_pointer<Scalar>&& ready) {
				return evaluate_completion_grid(std::move(ready));
			});
	auto evaluated_task =
			graph::IndexedNodeTask<completion_state_pointer<Scalar>, Error>{
					evaluate_node, std::move(evaluated)};
	auto const logarithm_planner = graph::NodeId{
			.stage = graph::StageId::completion, .index = attempt_base + 260};
	auto logarithms = graph::dataflow_subgraph(
			context, logarithm_planner, graph::SemanticNode::weiss_pointwise,
			std::move(evaluated_task),
			[context, attempt_base](completion_state_pointer<Scalar>&& ready) {
				auto submitted = submit_completion_logarithms(context, attempt_base,
				                                              std::move(ready));
				return std::move(submitted.task);
			});
	auto logarithms_task =
			graph::IndexedNodeTask<completion_state_pointer<Scalar>, Error>{
					logarithm_planner, std::move(logarithms)};
	auto const first_interpolation_planner = graph::NodeId{
			.stage = graph::StageId::completion, .index = attempt_base + 261};
	auto first_interpolation = graph::dataflow_subgraph(
			context, first_interpolation_planner,
			graph::SemanticNode::weiss_interpolate, std::move(logarithms_task),
			[context, attempt_base](completion_state_pointer<Scalar>&& ready) {
				auto submitted = submit_first_completion_interpolation(
						context, attempt_base, std::move(ready));
				return std::move(submitted.task);
			});
	auto first_interpolation_task =
			graph::IndexedNodeTask<completion_state_pointer<Scalar>, Error>{
					first_interpolation_planner, std::move(first_interpolation)};
	auto const analytic_node = graph::NodeId{.stage = graph::StageId::completion,
	                                         .index = attempt_base + 824};
	auto analytic = graph::dataflow_leaf(
			context, analytic_node, graph::SemanticNode::weiss_pointwise, 0,
			std::move(first_interpolation_task),
			[](completion_state_pointer<Scalar>&& ready) {
				return evaluate_analytic_completion_factor(std::move(ready));
			});
	auto analytic_task =
			graph::IndexedNodeTask<completion_state_pointer<Scalar>, Error>{
					analytic_node, std::move(analytic)};
	auto const exponential_planner = graph::NodeId{
			.stage = graph::StageId::completion, .index = attempt_base + 1083};
	auto exponentials = graph::dataflow_subgraph(
			context, exponential_planner, graph::SemanticNode::weiss_pointwise,
			std::move(analytic_task),
			[context, attempt_base](completion_state_pointer<Scalar>&& ready) {
				auto submitted = submit_completion_exponentials(context, attempt_base,
				                                                std::move(ready));
				return std::move(submitted.task);
			});
	auto exponentials_task =
			graph::IndexedNodeTask<completion_state_pointer<Scalar>, Error>{
					exponential_planner, std::move(exponentials)};
	auto const second_interpolation_planner = graph::NodeId{
			.stage = graph::StageId::completion, .index = attempt_base + 1084};
	auto second_interpolation = graph::dataflow_subgraph(
			context, second_interpolation_planner,
			graph::SemanticNode::weiss_interpolate, std::move(exponentials_task),
			[context, attempt_base](completion_state_pointer<Scalar>&& ready) {
				auto submitted = submit_second_completion_interpolation(
						context, attempt_base, std::move(ready));
				return std::move(submitted.task);
			});
	auto second_interpolation_task =
			graph::IndexedNodeTask<completion_state_pointer<Scalar>, Error>{
					second_interpolation_planner, std::move(second_interpolation)};
	auto const residual_prepare_node = graph::NodeId{
			.stage = graph::StageId::completion, .index = attempt_base + 1624};
	auto residual_prepared = graph::dataflow_leaf(
			context, residual_prepare_node, graph::SemanticNode::weiss_residual, 0,
			std::move(second_interpolation_task),
			[](completion_state_pointer<Scalar>&& ready) {
				return prepare_completion_residual(std::move(ready));
			});
	auto residual_prepared_task =
			graph::IndexedNodeTask<completion_state_pointer<Scalar>, Error>{
					residual_prepare_node, std::move(residual_prepared)};
	auto const residual_planner = graph::NodeId{
			.stage = graph::StageId::completion, .index = attempt_base + 1883};
	auto residual = graph::dataflow_subgraph(
			context, residual_planner, graph::SemanticNode::weiss_residual,
			std::move(residual_prepared_task),
			[context, attempt_base,
			 progress_sink](completion_state_pointer<Scalar>&& ready) {
				auto submitted = submit_completion_residual(
						context, attempt_base, std::move(ready), progress_sink);
				return std::move(submitted.task);
			});
	auto residual_task =
			graph::IndexedNodeTask<completion_state_pointer<Scalar>, Error>{
					residual_planner, std::move(residual)};
	auto const decision_node = graph::NodeId{.stage = graph::StageId::completion,
	                                         .index = attempt_base + 1884};
	auto decision = graph::dataflow_leaf(
			context, decision_node, graph::SemanticNode::weiss_certify, 0,
			std::move(residual_task),
			[progress_sink](completion_state_pointer<Scalar>&& ready) {
				return decide_completion_iteration(std::move(ready), progress_sink);
			});
	auto decision_task =
			graph::IndexedNodeTask<completion_decision<Scalar>, Error>{
					decision_node, std::move(decision)};
	auto const continuation_node = graph::NodeId{
			.stage = graph::StageId::completion,
			.index = attempt_base + completion_iteration_continuation_offset};
	auto const report_node =
			graph::NodeId{.stage = graph::StageId::completion,
			              .index = attempt_base + completion_iteration_report_offset};
	auto continued = graph::dataflow_subgraph(
			context, continuation_node, graph::SemanticNode::weiss_certify,
			std::move(decision_task),
			[context, root_node, report_node,
			 progress_sink =
			     std::move(progress_sink)](completion_decision<Scalar>&& ready)
					-> graph::NodeTask<CompletionReport<Scalar>, Error> {
				if (ready.index() == 0) {
					auto report = std::get<0>(std::move(ready));
					return graph::submit_leaf(
							context, report_node, graph::SemanticNode::report_seal, 0,
							[report = std::move(report)]() mutable
									-> CompletionResult<Scalar> { return std::move(report); });
				}
				auto submitted = submit_completion_iteration(
						context, root_node, std::get<1>(std::move(ready)), progress_sink);
				return std::move(submitted.task);
			});
	return {continuation_node, std::move(continued)};
}

}  // namespace details
}  // namespace qsp_tools::weiss

/** @cond INTERNAL */
#ifndef QUEST_QSVT_WEISS_DEFINING_ITERATION
#define QUEST_QSVT_WEISS_STAGE_ITERATION(Exec, Obs, Scalar)                   \
	extern template auto                                                        \
	submit_completion_iteration<Exec, Obs, Scalar, IgnoreCompletionProgress>(   \
			graph::GraphContext<Exec, Obs> const&,                                  \
			graph::NodeId,                                                          \
			completion_state_pointer<Scalar>,                                       \
			IgnoreCompletionProgress)                                               \
			-> graph::IndexedNodeTask<CompletionReport<Scalar>, Error>;
#endif
#include "detail/weiss_instantiations.inc"
#undef QUEST_QSVT_WEISS_STAGE_ITERATION
/** @endcond */

namespace qsp_tools::weiss {
namespace details {

template <graph::GraphExecutor Executor,
          graph::GraphObserver Observer,
          complex_number Scalar,
          typename AdmissionSink = IgnoreCompletionAdmission,
          typename ProgressSink = IgnoreCompletionProgress>
	requires quest_qsvt::intervals::production_interval_endpoint<
							 real_t<Scalar>> &&
	         std::is_nothrow_invocable_v<
							 ProgressSink const&,
							 CompletionProgress<real_t<Scalar>> const&>
[[nodiscard]] QSP_UTILS_EXPORT auto submit_complete(
		graph::GraphContext<Executor, Observer> const& context,
		graph::NodeId root_node,
		polynomial::Laurent<Scalar> poly_b,
		real_t<Scalar> tol,
		Options config,
		NormOptions norm_policy,
		AdmissionSink admission_sink = {},
		std::optional<real_t<Scalar>> required_margin = {},
		std::optional<polynomial::SupNormEnclosure<real_t<Scalar>>>
				admitted_enclosure = {},
		ProgressSink progress_sink = {})
		-> graph::IndexedNodeTask<CompletionReport<Scalar>, Error> {
	if (root_node.index > std::numeric_limits<std::size_t>::max() -
	                          completion_exact_constant_offset) {
		return make_index_overflow_task<CompletionReport<Scalar>, Error>(root_node);
	}
	auto validation = graph::submit_leaf(
			context, root_node, graph::SemanticNode::request_validation, 0,
			[poly_b = std::move(poly_b), tol, config, norm_policy, required_margin,
			 admitted_enclosure = std::move(admitted_enclosure)]() mutable {
				return validate_completion_request(std::move(poly_b), tol, config,
				                                   norm_policy, required_margin,
				                                   std::move(admitted_enclosure));
			});
	auto validation_task =
			graph::IndexedNodeTask<completion_state_pointer<Scalar>, Error>{
					root_node, std::move(validation)};
	auto const norm_planner = graph::NodeId{.stage = graph::StageId::completion,
	                                        .index = root_node.index + 1};
	auto norm = graph::dataflow_subgraph(
			context, norm_planner, graph::SemanticNode::norm_batch,
			std::move(validation_task),
			[context, root_node](completion_state_pointer<Scalar>&& ready) {
				auto submitted =
						submit_completion_norm(context, root_node, std::move(ready));
				return std::move(submitted.task);
			});
	auto norm_task =
			graph::IndexedNodeTask<completion_state_pointer<Scalar>, Error>{
					norm_planner, std::move(norm)};
	auto const gap_node = graph::NodeId{.stage = graph::StageId::completion,
	                                    .index = root_node.index + 3};
	auto gap = graph::dataflow_leaf(
			context, gap_node, graph::SemanticNode::weiss_certify, 0,
			std::move(norm_task),
			[admission_sink = std::move(admission_sink),
			 progress_sink](completion_state_pointer<Scalar>&& ready) {
				return check_completion_gap(std::move(ready), admission_sink,
				                            progress_sink);
			});
	auto gap_task =
			graph::IndexedNodeTask<completion_state_pointer<Scalar>, Error>{
					gap_node, std::move(gap)};
	auto const branch_node = graph::NodeId{
			.stage = graph::StageId::completion,
			.index = root_node.index + completion_branch_planner_offset};
	auto const exact_node = graph::NodeId{
			.stage = graph::StageId::completion,
			.index = root_node.index + completion_exact_constant_offset};
	auto branched = graph::dataflow_subgraph(
			context, branch_node, graph::SemanticNode::weiss_certify,
			std::move(gap_task),
			[context, root_node, exact_node,
			 progress_sink =
			     std::move(progress_sink)](completion_state_pointer<Scalar>&& ready)
					-> graph::NodeTask<CompletionReport<Scalar>, Error> {
				if (ready->exact_constant) {
					return graph::submit_leaf(
							context, exact_node, graph::SemanticNode::weiss_certify,
							graph::GraphEventMetrics{.logical_work = exact_constant_work,
							                         .has_logical_work = true},
							[ready = std::move(ready), progress_sink]() mutable {
								return complete_exact_constant(std::move(ready), progress_sink);
							});
				}
				auto submitted = submit_completion_iteration(
						context, root_node, std::move(ready), progress_sink);
				return std::move(submitted.task);
			});
	return {branch_node, std::move(branched)};
}
/** @endcond */

}  // namespace details

/**
 * @brief Certify and construct the Weiss factor \f$A\f$ for analytic \f$B\f$.
 *
 * Admission requires a certified upper bound strictly below `1 - tol`.
 * Success retains that enclosure and an outward-rounded coefficient-l1 upper
 * bound on \f$|A|^2 + |B|^2 - 1\f$ over the unit circle. Norm admission uses
 * exact-zero tail semantics. A resource-limited enclosure may still admit the
 * target when its conservative upper bound proves the strict margin; otherwise
 * its resource dimension is returned as a typed Weiss limit.
 */
template <details::graph::GraphExecutor Executor, complex_number Scalar>
	requires quest_qsvt::intervals::production_interval_endpoint<real_t<Scalar>>
[[nodiscard]] QSP_UTILS_EXPORT auto complete(Executor executor,
                                             polynomial::Laurent<Scalar> poly_b,
                                             real_t<Scalar> tol,
                                             Options config = {})
		-> hpx::future<CompletionResult<Scalar>> {
	using Result = CompletionResult<Scalar>;
	return details::protect_async_root<Result>(
			[executor = std::move(executor), poly_b = std::move(poly_b), tol,
			 config]() mutable -> hpx::future<Result> {
				auto const root = details::graph::RootDescriptor{
						.domain = std::uint64_t{0x5745495353434f4dULL},
						.instance = static_cast<std::uint64_t>(std::max(poly_b.size(), 0)),
						.attempt = 0,
						.route = 0};
				auto context = details::graph::make_graph_context(
						std::move(executor), root, 1, 1,
						details::graph::GraphOptions{.weiss_blocks =
						                                 config.block_execution});
				if (!context) {
					return hpx::make_ready_future(Result{std::unexpected(
							details::map_infrastructure_failure(context.error().kind))});
				}
				auto const root_node = details::graph::NodeId{
						.stage = details::graph::StageId::completion, .index = 0};
				try {
					auto const norm_policy = details::standalone_norm_options(config);
					auto submitted = details::submit_complete(
							*context, root_node, std::move(poly_b), tol, config, norm_policy);
					return details::project_graph_root(*context, std::move(submitted));
				} catch (...) {
					context->finish(
							root_node,
							details::graph::GraphEventOutcome::infrastructure_failure);
					throw;
				}
			},
			[]() noexcept {});
}

template <complex_number Scalar>
	requires quest_qsvt::intervals::production_interval_endpoint<real_t<Scalar>>
[[nodiscard]] QSP_UTILS_EXPORT auto complete(
		polynomial::Laurent<Scalar> const& poly_b,
		real_t<Scalar> tol = polynomial::machine_threshold<Scalar>(),
		Options const& config = {}) -> CompletionResult<Scalar> {
	return details::translate_resource_exceptions(
			[&]() -> CompletionResult<Scalar> {
				return complete(hpx::execution::sequenced_executor{},
				                polynomial::Laurent<Scalar>{poly_b}, tol,
				                Options{config})
				    .get();
			});
}

}  // namespace qsp_tools::weiss

/** @cond INTERNAL */
#ifndef QUEST_QSVT_WEISS_DEFINING_COMPLETE
#define QUEST_QSVT_WEISS_STAGE_COMPLETE(Exec, Obs, Scalar)                    \
	extern template auto submit_complete<                                       \
			Exec,                                                                   \
			Obs,                                                                    \
			Scalar,                                                                 \
			IgnoreCompletionAdmission,                                              \
			IgnoreCompletionProgress>(                                              \
			graph::GraphContext<Exec, Obs> const&,                                  \
			graph::NodeId,                                                          \
			polynomial::Laurent<Scalar>,                                            \
			real_t<Scalar>,                                                         \
			Options,                                                                \
			NormOptions,                                                            \
			IgnoreCompletionAdmission,                                              \
			std::optional<real_t<Scalar>>,                                          \
			std::optional<polynomial::SupNormEnclosure<real_t<Scalar>>>,            \
			IgnoreCompletionProgress)                                               \
			-> graph::IndexedNodeTask<CompletionReport<Scalar>, Error>;
#define QUEST_QSVT_WEISS_ENTRY_COMPLETE(Exec, Scalar)                         \
	extern template auto complete<Exec, Scalar>(                                \
			Exec, polynomial::Laurent<Scalar>, real_t<Scalar>, Options)             \
			-> hpx::future<CompletionResult<Scalar>>;
#endif
#include "detail/weiss_instantiations.inc"
#undef QUEST_QSVT_WEISS_STAGE_COMPLETE
#undef QUEST_QSVT_WEISS_ENTRY_COMPLETE
#ifndef QUEST_QSVT_WEISS_DEFINING_COMPLETE
namespace qsp_tools::weiss {
extern template auto complete<details::instantiations::ComplexDouble>(
		polynomial::Laurent<details::instantiations::ComplexDouble> const&,
		double,
		Options const&) -> CompletionResult<details::instantiations::ComplexDouble>;
}  // namespace qsp_tools::weiss
#endif
/** @endcond */
