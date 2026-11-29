#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <complex>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <ranges>
#include <span>
#include <stdexcept>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

#include "nlft.hpp"
#include "qsp_utils_export.hpp"

#include "detail/graph_execution.hpp"
#include "detail/graph_publication.hpp"
#include "detail/nlft_plan.hpp"
#include "detail/nlft_structured_convolution.hpp"
#include "detail/nlft_workspace.hpp"

/** @cond INTERNAL */
namespace qsp_tools::nlft::details {

namespace graph = qsp_tools::detail::graph_execution;

enum class InverseProblemComponent : std::uint8_t { AStar, B };

template <NlftFftScalar Scalar>
struct InverseProblemStorage final {
	Laurent<Scalar> a_star;
	Laurent<Scalar> b;
};

/**
 * A checked coefficient slice whose optional pair owner crosses HPX
 * continuations with it. Borrowed views are reserved for synchronous kernel
 * calls whose polynomial owners remain in the same stack frame.
 */
template <NlftFftScalar Scalar>
class LaurentCoefficientView final {
	using Storage = InverseProblemStorage<Scalar>;
	using Real = real_t<Scalar>;

 public:
	[[nodiscard]] static auto owning(std::shared_ptr<Storage const> owner,
	                                 InverseProblemComponent component)
			-> std::expected<LaurentCoefficientView, Error> {
		if (owner == nullptr) {
			return std::unexpected(Error::InvalidInput);
		}
		auto const& polynomial =
				component == InverseProblemComponent::AStar ? owner->a_star : owner->b;
		return create(std::move(owner), polynomial, dense_coefficients(polynomial),
		              polynomial.allocated_range().first);
	}

	[[nodiscard]] static auto owning_rebased(std::shared_ptr<Storage const> owner,
	                                         InverseProblemComponent component,
	                                         int first)
			-> std::expected<LaurentCoefficientView, Error> {
		if (owner == nullptr) {
			return std::unexpected(Error::InvalidInput);
		}
		auto const& polynomial =
				component == InverseProblemComponent::AStar ? owner->a_star : owner->b;
		return create(std::move(owner), polynomial, dense_coefficients(polynomial),
		              first);
	}

	[[nodiscard]] static auto borrowed(Laurent<Scalar> const& polynomial)
			-> std::expected<LaurentCoefficientView, Error> {
		return create({}, polynomial, dense_coefficients(polynomial),
		              polynomial.allocated_range().first);
	}

	[[nodiscard]] static auto borrowed_rebased(Laurent<Scalar> const& polynomial,
	                                           int first)
			-> std::expected<LaurentCoefficientView, Error> {
		return create({}, polynomial, dense_coefficients(polynomial), first);
	}

	[[nodiscard]] auto subview(int first, std::size_t count) const
			-> std::expected<LaurentCoefficientView, Error> {
		if (count == 0 || first < first_) {
			return std::unexpected(Error::InvalidInput);
		}
		auto const begin = static_cast<std::int64_t>(first) - first_;
		if (begin < 0 || static_cast<std::uint64_t>(begin) > coefficients_.size() ||
		    count > coefficients_.size() - static_cast<std::size_t>(begin)) {
			return std::unexpected(Error::InvalidInput);
		}
		return create(owner_, *polynomial_,
		              coefficients_.subspan(static_cast<std::size_t>(begin), count),
		              first);
	}

	[[nodiscard]] auto prefix(std::size_t count) const
			-> std::expected<LaurentCoefficientView, Error> {
		return subview(first_, count);
	}

	[[nodiscard]] auto size() const noexcept -> std::size_t {
		return coefficients_.size();
	}
	[[nodiscard]] auto allocated_range() const noexcept -> std::pair<int, int> {
		return {first_, first_ + static_cast<int>(coefficients_.size() - 1U)};
	}
	[[nodiscard]] auto coeffs_dense() const noexcept -> std::span<Scalar const> {
		return coefficients_;
	}
	[[nodiscard]] auto params() const noexcept
			-> polynomial::BasisParams<Real> const& {
		return polynomial_->params();
	}
	[[nodiscard]] auto owns_lifetime() const noexcept -> bool {
		return owner_ != nullptr;
	}

 private:
	LaurentCoefficientView(std::shared_ptr<Storage const> owner,
	                       Laurent<Scalar> const& polynomial,
	                       std::span<Scalar const> coefficients,
	                       int first) noexcept
			: owner_{std::move(owner)},
				polynomial_{std::addressof(polynomial)},
				coefficients_{coefficients},
				first_{first} {}

	[[nodiscard]] static auto dense_coefficients(
			Laurent<Scalar> const& polynomial) noexcept -> std::span<Scalar const> {
		return {polynomial.coeffs_dense().data(),
		        static_cast<std::size_t>(polynomial.coeffs_dense().size())};
	}

	[[nodiscard]] static auto create(std::shared_ptr<Storage const> owner,
	                                 Laurent<Scalar> const& polynomial,
	                                 std::span<Scalar const> coefficients,
	                                 int first)
			-> std::expected<LaurentCoefficientView, Error> {
		if (coefficients.empty() || polynomial.size() <= 0 ||
		    coefficients.size() - 1U >
		        static_cast<std::size_t>(std::numeric_limits<int>::max())) {
			return std::unexpected(Error::InvalidInput);
		}
		auto const selected_last =
				static_cast<std::int64_t>(first) +
				static_cast<std::int64_t>(coefficients.size() - 1U);
		if (selected_last > std::numeric_limits<int>::max()) {
			return std::unexpected(Error::InvalidInput);
		}
		return LaurentCoefficientView{std::move(owner), polynomial, coefficients,
		                              first};
	}

	std::shared_ptr<Storage const> owner_;
	Laurent<Scalar> const* polynomial_{};
	std::span<Scalar const> coefficients_;
	int first_{};
};

template <NlftFftScalar Scalar>
struct InverseProblem final {
	std::shared_ptr<typename NlftWorkspace<Scalar>::CoefficientLease> residence;
	LaurentCoefficientView<Scalar> a_star;
	LaurentCoefficientView<Scalar> b;
};

/** Conjugate-reflect an exclusively owned Laurent polynomial in place. */
template <NlftFftScalar Scalar>
[[nodiscard]] QSP_UTILS_EXPORT auto conjugate_owned(Laurent<Scalar> value)
		-> std::expected<Laurent<Scalar>, Error> {
	if (value.size() <= 0) {
		return std::unexpected(Error::InvalidInput);
	}
	auto const [first, last] = value.allocated_range();
	auto const reflected_first = -static_cast<std::int64_t>(last);
	auto const shift = reflected_first - static_cast<std::int64_t>(first);
	if (reflected_first < std::numeric_limits<int>::min() ||
	    reflected_first > std::numeric_limits<int>::max() ||
	    shift < std::numeric_limits<int>::min() ||
	    shift > std::numeric_limits<int>::max()) {
		return std::unexpected(Error::InvalidInput);
	}

	auto dense = value.coeffs_dense();
	auto coefficients =
			std::span<Scalar>{dense.data(), static_cast<std::size_t>(dense.size())};
	std::ranges::reverse(coefficients);
	std::ranges::for_each(coefficients, [](auto& coefficient) {
		coefficient = std::conj(coefficient);
	});
	auto shifted = value.try_shift(static_cast<int>(shift));
	if (!shifted) {
		return std::unexpected(map_error(shifted.error()));
	}
	return value;
}

template <NlftFftScalar Scalar>
[[nodiscard]] QSP_UTILS_EXPORT auto make_inverse_problem(Laurent<Scalar> a_star,
                                                         Laurent<Scalar> b)
		-> std::expected<InverseProblem<Scalar>, Error> {
	if (a_star.size() <= 0 || a_star.size() != b.size() ||
	    !a_star.params().template compatible_with<polynomial::Basis::Laurent>(
					b.params())) {
		return std::unexpected(Error::InvalidInput);
	}
	try {
		auto owner = std::make_shared<InverseProblemStorage<Scalar> const>(
				InverseProblemStorage<Scalar>{.a_star = std::move(a_star),
				                              .b = std::move(b)});
		auto first = LaurentCoefficientView<Scalar>::owning_rebased(
				owner, InverseProblemComponent::AStar, 0);
		auto second = LaurentCoefficientView<Scalar>::owning_rebased(
				std::move(owner), InverseProblemComponent::B, 0);
		if (!first || !second) {
			return std::unexpected(Error::InvalidInput);
		}
		return InverseProblem<Scalar>{
				.residence = {}, .a_star = std::move(*first), .b = std::move(*second)};
	} catch (std::bad_alloc const&) {
		return std::unexpected(Error::ResourceLimit);
	} catch (std::length_error const&) {
		return std::unexpected(Error::ResourceLimit);
	}
}

template <NlftFftScalar Scalar>
[[nodiscard]] QSP_UTILS_EXPORT auto borrow_inverse_problem_rebased(
		Laurent<Scalar> const& a_star,
		Laurent<Scalar> const& b)
		-> std::expected<InverseProblem<Scalar>, Error> {
	auto first = LaurentCoefficientView<Scalar>::borrowed_rebased(a_star, 0);
	auto second = LaurentCoefficientView<Scalar>::borrowed_rebased(b, 0);
	if (!first || !second || first->size() != second->size() ||
	    !first->params().template compatible_with<polynomial::Basis::Laurent>(
					second->params())) {
		return std::unexpected(Error::InvalidInput);
	}
	return InverseProblem<Scalar>{
			.residence = {}, .a_star = std::move(*first), .b = std::move(*second)};
}

template <NlftFftScalar Scalar>
[[nodiscard]] auto borrow_inverse_problem(Laurent<Scalar> const& a_star,
                                          Laurent<Scalar> const& b)
		-> std::expected<InverseProblem<Scalar>, Error> {
	auto first = LaurentCoefficientView<Scalar>::borrowed(a_star);
	auto second = LaurentCoefficientView<Scalar>::borrowed(b);
	if (!first || !second ||
	    first->allocated_range() != second->allocated_range() ||
	    !first->params().template compatible_with<polynomial::Basis::Laurent>(
					second->params())) {
		return std::unexpected(Error::InvalidInput);
	}
	return InverseProblem<Scalar>{
			.residence = {}, .a_star = std::move(*first), .b = std::move(*second)};
}

template <NlftFftScalar Scalar>
[[nodiscard]] auto prefix(InverseProblem<Scalar> const& problem,
                          std::size_t count)
		-> std::expected<InverseProblem<Scalar>, Error> {
	auto first = problem.a_star.prefix(count);
	auto second = problem.b.prefix(count);
	if (!first || !second) {
		return std::unexpected(Error::InvalidInput);
	}
	return InverseProblem<Scalar>{.residence = problem.residence,
	                              .a_star = std::move(*first),
	                              .b = std::move(*second)};
}

namespace nlft_graph_implementation {

[[nodiscard]] constexpr auto map_workspace_failure(
		NlftWorkspaceFailureKind failure) noexcept -> Error;

template <NlftFftScalar Scalar>
[[nodiscard]] auto borrow_reflection_coefficients(
		std::vector<Scalar> const& coefficients) noexcept
		-> std::shared_ptr<std::vector<Scalar> const> {
	return {std::shared_ptr<std::vector<Scalar> const>{},
	        std::addressof(coefficients)};
}

template <NlftFftScalar Scalar>
using CoefficientLease = typename NlftWorkspace<Scalar>::CoefficientLease;

template <NlftFftScalar Scalar, typename Value>
struct ResidentValue final {
	CoefficientLease<Scalar> residence;
	Value value;
};

template <NlftFftScalar Scalar>
struct ForwardCoefficientSource final {
	CoefficientLease<Scalar> residence;
	std::shared_ptr<std::vector<Scalar> const> coefficients;
};

template <NlftFftScalar Scalar>
struct GammaStorage final {
	CoefficientLease<Scalar> residence;
	std::vector<Scalar> coefficients;
};

template <NlftFftScalar Scalar>
[[nodiscard]] constexpr auto coefficient_bytes(std::size_t slots)
		-> std::expected<std::size_t, Error> {
	if (slots > std::numeric_limits<std::size_t>::max() / sizeof(Scalar)) {
		return std::unexpected(Error::ResourceLimit);
	}
	return slots * sizeof(Scalar);
}

template <NlftFftScalar Scalar>
[[nodiscard]] auto reserve_coefficient_slots(
		std::shared_ptr<NlftWorkspace<Scalar>> const& workspace,
		std::size_t slots) -> std::expected<CoefficientLease<Scalar>, Error> {
	auto const requested_bytes = coefficient_bytes<Scalar>(slots);
	if (!requested_bytes) {
		return std::unexpected(requested_bytes.error());
	}
	auto admitted = workspace->reserve_coefficients(*requested_bytes);
	if (!admitted) {
		return std::unexpected(map_workspace_failure(admitted.error().kind));
	}
	return std::move(*admitted);
}

template <NlftFftScalar Scalar>
[[nodiscard]] auto reserve_pair_coefficients(
		std::shared_ptr<NlftWorkspace<Scalar>> const& workspace,
		std::size_t count) -> std::expected<CoefficientLease<Scalar>, Error> {
	if (count > std::numeric_limits<std::size_t>::max() / 2U) {
		return std::unexpected(Error::ResourceLimit);
	}
	return reserve_coefficient_slots(workspace, 2U * count);
}

[[nodiscard]] constexpr auto checked_slot_product(std::size_t count,
                                                  std::size_t factor)
		-> std::expected<std::size_t, Error> {
	if (count == 0 || factor > std::numeric_limits<std::size_t>::max() / count) {
		return std::unexpected(Error::ResourceLimit);
	}
	return count * factor;
}

/** Exact generated-coefficient peak for one non-suspending forward leaf. */
[[nodiscard]] constexpr auto forward_serial_coefficient_slots(std::size_t count)
		-> std::expected<std::size_t, Error> {
	return checked_slot_product(count, count == 1 ? 2U : 4U);
}

/** Exact generated-coefficient peak for a complete inverse subtree. */
[[nodiscard]] constexpr auto inverse_serial_coefficient_slots(std::size_t count)
		-> std::expected<std::size_t, Error> {
	if (count == 1) {
		return std::size_t{2};
	}
	auto const base = checked_slot_product(count, 4U);
	auto const lower = checked_slot_product(count / 2U, 2U);
	if (!base || !lower ||
	    *lower > std::numeric_limits<std::size_t>::max() - *base) {
		return std::unexpected(Error::ResourceLimit);
	}
	return *base + *lower;
}

/** Exact generated-coefficient peak when only the root Eq. 40 is omitted. */
[[nodiscard]] constexpr auto gamma_serial_coefficient_slots(std::size_t count)
		-> std::expected<std::size_t, Error> {
	if (count == 1) {
		return std::size_t{2};
	}
	auto const lower_count = count / 2U;
	auto const upper_count = count - lower_count;
	auto const upper = inverse_serial_coefficient_slots(upper_count);
	auto const lower = inverse_serial_coefficient_slots(lower_count);
	auto const inputs = checked_slot_product(count, 2U);
	if (!upper || !lower || !inputs ||
	    *lower > std::numeric_limits<std::size_t>::max() - *inputs) {
		return std::unexpected(Error::ResourceLimit);
	}
	return std::max(*upper, *inputs + *lower);
}

[[nodiscard]] constexpr auto inverse_serial_retained_slots(std::size_t count,
                                                           bool omit_output)
		-> std::expected<std::size_t, Error> {
	auto const retained_count = omit_output && count != 1 ? count / 2U : count;
	return checked_slot_product(retained_count, 2U);
}

template <typename Type>
struct ExpectedTraits;

template <typename Value, typename Failure>
struct ExpectedTraits<std::expected<Value, Failure>> final {
	using value_type = Value;
	using error_type = Failure;
};

template <typename Type>
concept ExpectedResult = requires {
	typename ExpectedTraits<std::remove_cvref_t<Type>>::value_type;
	typename ExpectedTraits<std::remove_cvref_t<Type>>::error_type;
};

[[nodiscard]] constexpr auto map_plan_failure(PlanFailure failure) noexcept
		-> Error {
	switch (classify_plan_failure(failure)) {
		case PlanFailureClass::InvalidInput:
			return Error::InvalidInput;
		case PlanFailureClass::FftDomain:
			return Error::FftDomain;
		case PlanFailureClass::ResourceLimit:
			return Error::ResourceLimit;
	}
	return Error::ResourceLimit;
}

[[nodiscard]] constexpr auto map_workspace_failure(
		NlftWorkspaceFailureKind failure) noexcept -> Error {
	switch (failure) {
		case NlftWorkspaceFailureKind::InvalidTransformLength:
			return Error::FftDomain;
		case NlftWorkspaceFailureKind::ResourceOverflow:
		case NlftWorkspaceFailureKind::ResourceLimit:
		case NlftWorkspaceFailureKind::AllocationFailure:
			return Error::ResourceLimit;
		case NlftWorkspaceFailureKind::BackendFailure:
			return Error::MultiplyFailed;
	}
	return Error::MultiplyFailed;
}

[[nodiscard]] constexpr auto map_infrastructure_failure(
		graph::InfrastructureFailureKind failure) noexcept -> Error {
	switch (failure) {
		case graph::InfrastructureFailureKind::workspace_limit:
		case graph::InfrastructureFailureKind::index_overflow:
		case graph::InfrastructureFailureKind::allocation_failure:
		case graph::InfrastructureFailureKind::length_error:
			return Error::ResourceLimit;
		case graph::InfrastructureFailureKind::invalid_block_policy:
			return Error::InvalidInput;
		case graph::InfrastructureFailureKind::floating_environment_capture:
		case graph::InfrastructureFailureKind::floating_environment_install:
		case graph::InfrastructureFailureKind::floating_environment_restore:
		case graph::InfrastructureFailureKind::unexpected_exception:
			return Error::MultiplyFailed;
	}
	return Error::MultiplyFailed;
}

[[nodiscard]] QSP_UTILS_EXPORT auto map_current_exception() noexcept -> Error;

template <typename Result, typename Operation>
[[nodiscard]] auto protect_async_root(Operation&& operation)
		-> hpx::future<Result> {
	static_assert(std::same_as<typename Result::error_type, Error>);
	try {
		return std::invoke(std::forward<Operation>(operation));
	} catch (...) {
		return hpx::make_ready_future(
				Result{std::unexpected(map_current_exception())});
	}
}

class PlanNodeIndex final {
	struct Key final {
		NodeKind kind{};
		std::size_t begin{};
		std::size_t count{};
		auto operator==(Key const&) const -> bool = default;
	};

	struct KeyHash final {
		[[nodiscard]] auto operator()(Key const& key) const noexcept
				-> std::size_t {
			auto seed = static_cast<std::size_t>(key.kind);
			auto const combine = [&seed](std::size_t value) {
				constexpr auto ratio = std::size_t{0x9e3779b9U};
				seed ^= value + ratio + (seed << 6U) + (seed >> 2U);
			};
			combine(key.begin);
			combine(key.count);
			return seed;
		}
	};

	using Entries = std::unordered_map<Key, PlanNode, KeyHash>;

 public:
	struct FullInverseEndpoints final {
		PlanNode const* entry{};
		PlanNode const* terminal{};
	};

	[[nodiscard]] QSP_UTILS_EXPORT static auto create(
			std::span<PlanNode const> nodes) -> PlanNodeIndex;

	[[nodiscard]] QSP_UTILS_EXPORT auto find(
			NodeKind kind, std::size_t begin, std::size_t count) const noexcept
			-> PlanNode const*;

	[[nodiscard]] QSP_UTILS_EXPORT auto full_inverse_endpoints(
			std::size_t begin, std::size_t count) const noexcept
			-> std::optional<FullInverseEndpoints>;

 private:
	explicit PlanNodeIndex(Entries entries) : entries_{std::move(entries)} {}

	Entries entries_;
};

/** Checked placement of one immutable NLFT plan in a containing graph. */
class PlanNodePlacement final {
 public:
	PlanNodePlacement(PlanNodePlacement const&) noexcept = default;
	auto operator=(PlanNodePlacement const&) noexcept
			-> PlanNodePlacement& = default;
	PlanNodePlacement(PlanNodePlacement&&) noexcept = default;
	auto operator=(PlanNodePlacement&&) noexcept -> PlanNodePlacement& = default;

	[[nodiscard]] QSP_UTILS_EXPORT static auto create(
			NlftPlan const& plan,
			graph::StageId stage = graph::StageId::inverse_nlft,
			std::size_t base = 0) -> std::expected<PlanNodePlacement, Error>;

	[[nodiscard]] constexpr auto admits(NlftPlan const& plan) const noexcept
			-> bool {
		return !plan.nodes().empty() &&
		       std::ranges::all_of(plan.nodes(), [this](PlanNode const& node) {
						 return node.ordinal <= maximum_ordinal_;
					 });
	}

 private:
	friend constexpr auto node_id(PlanNode const&,
	                              PlanNodePlacement const&) noexcept
			-> graph::NodeId;

	constexpr PlanNodePlacement(graph::StageId stage,
	                            std::size_t base,
	                            std::size_t maximum_ordinal) noexcept
			: stage_{stage}, base_{base}, maximum_ordinal_{maximum_ordinal} {}

	graph::StageId stage_{graph::StageId::inverse_nlft};
	std::size_t base_{};
	std::size_t maximum_ordinal_{};
};

[[nodiscard]] constexpr auto node_id(
		PlanNode const& node,
		PlanNodePlacement const& placement) noexcept -> graph::NodeId {
	return {.stage = placement.stage_, .index = placement.base_ + node.ordinal};
}

[[nodiscard]] constexpr auto node_metrics(PlanNode const& node) noexcept
		-> graph::GraphEventMetrics {
	return {.logical_work = node.modeled_work, .has_logical_work = true};
}

[[nodiscard]] constexpr auto node_id(PlanNode const& node) noexcept
		-> graph::NodeId {
	return {.stage = graph::StageId::inverse_nlft, .index = node.ordinal};
}

template <typename Value>
[[nodiscard]] auto body_failure_task(graph::NodeId node, Error error)
		-> graph::IndexedNodeTask<Value, Error> {
	using Result = graph::NodeResult<Value, Error>;
	return {node, hpx::make_ready_future(Result{std::unexpected(
										graph::IndexedFailure<Error>{node, error})})};
}

[[nodiscard]] QSP_UTILS_EXPORT auto required_transform_lengths(
		std::size_t maximum) -> std::vector<std::size_t>;

[[nodiscard]] QSP_UTILS_EXPORT auto lane_request(PlanNode const& node)
		-> NlftLaneRequest;

template <NlftFftScalar Scalar>
[[nodiscard]] auto maximum_lane_bytes(NlftPlan const& plan)
		-> std::expected<std::size_t, Error> {
	auto maximum = std::size_t{};
	for (auto const& node : plan.nodes()) {
		maximum = std::max(maximum, node.fft_length);
	}
	if (maximum == 0) {
		return std::size_t{};
	}
	constexpr auto buffers = std::size_t{4};
	if (maximum > std::numeric_limits<std::size_t>::max() / buffers) {
		return std::unexpected(Error::ResourceLimit);
	}
	auto const slots = buffers * maximum;
	if (slots > std::numeric_limits<std::size_t>::max() / sizeof(Scalar)) {
		return std::unexpected(Error::ResourceLimit);
	}
	return slots * sizeof(Scalar);
}

template <NlftFftScalar Scalar>
[[nodiscard]] auto make_workspace(
		NlftPlan const& plan,
		graph::implementation::NativeFloatingEnvironment const& environment)
		-> std::expected<std::shared_ptr<NlftWorkspace<Scalar>>, Error> {
	auto const lane_bytes = maximum_lane_bytes<Scalar>(plan);
	if (!lane_bytes) {
		return std::unexpected(lane_bytes.error());
	}
	if (*lane_bytes > plan.requested_workspace_bytes()) {
		return std::unexpected(Error::ResourceLimit);
	}
	// Coefficients and exclusive FFT lanes acquire independent RAII leases from
	// the same admitted antichain bound. Starting at zero makes telemetry
	// describe live admitted budgets rather than restating the plan's
	// conservative formula.
	auto workspace = NlftWorkspace<Scalar>::create(
			{.max_resident_bytes = plan.requested_workspace_bytes()}, environment);
	if (!workspace) {
		return std::unexpected(map_workspace_failure(workspace.error().kind));
	}
	return std::make_shared<NlftWorkspace<Scalar>>(std::move(*workspace));
}

template <graph::GraphExecutor Executor,
          graph::GraphObserver Observer,
          NlftFftScalar Scalar,
          typename Function>
	requires ExpectedResult<std::invoke_result_t<
							 std::decay_t<Function>&,
							 typename NlftWorkspace<Scalar>::LaneLease&>> &&
	         std::same_as<
							 Error,
							 typename ExpectedTraits<std::remove_cvref_t<std::invoke_result_t<
									 std::decay_t<Function>&,
									 typename NlftWorkspace<Scalar>::LaneLease&>>>::error_type>
[[nodiscard]] auto submit_workspace_leaf(
		graph::GraphContext<Executor, Observer> const& context,
		std::shared_ptr<NlftWorkspace<Scalar>> const& workspace,
		graph::NodeId node,
		graph::SemanticNode semantic,
		graph::GraphEventMetrics metrics,
		NlftLaneRequest request,
		Function&& function) {
	using Body = std::invoke_result_t<std::decay_t<Function>&,
	                                  typename NlftWorkspace<Scalar>::LaneLease&>;
	using Value = typename ExpectedTraits<std::remove_cvref_t<Body>>::value_type;
	using Result = graph::NodeResult<Value, Error>;

	auto preparation_failure =
			std::make_shared<std::optional<graph::InfrastructureFailure>>();
	auto activity = context.begin_activity();
	context.observe(graph::GraphEventKind::task_submit, node, semantic,
	                graph::GraphEventOutcome::none, std::nullopt, metrics);
	auto continuation =
			[context, workspace, node, semantic, metrics, preparation_failure,
			 activity = std::move(activity),
			 function = std::decay_t<Function>{std::forward<Function>(function)}](
					typename NlftWorkspace<Scalar>::Admission admitted) mutable
			-> Result {
		static_cast<void>(workspace);
		[[maybe_unused]] auto activity_completion = std::move(activity);
		if (*preparation_failure) {
			context.observe(graph::GraphEventKind::task_finish, node, semantic,
			                graph::GraphEventOutcome::infrastructure_failure,
			                std::nullopt, metrics);
			return std::unexpected(
					graph::IndexedFailure<Error>{node, std::move(**preparation_failure)});
		}
		if (!admitted) {
			if (admitted.error().kind == NlftWorkspaceFailureKind::BackendFailure) {
				context.observe(graph::GraphEventKind::task_finish, node, semantic,
				                graph::GraphEventOutcome::infrastructure_failure,
				                std::nullopt, metrics);
				return std::unexpected(graph::IndexedFailure<Error>{
						node,
						graph::InfrastructureFailure{
								.kind =
										graph::InfrastructureFailureKind::unexpected_exception}});
			}
			context.observe(graph::GraphEventKind::task_finish, node, semantic,
			                graph::GraphEventOutcome::body_failure, std::nullopt,
			                metrics);
			return std::unexpected(graph::IndexedFailure<Error>{
					node, map_workspace_failure(admitted.error().kind)});
		}

		auto lease = std::move(*admitted);
		context.observe(graph::GraphEventKind::task_start, node, semantic,
		                graph::GraphEventOutcome::none, std::nullopt, metrics);
		auto environment =
				graph::implementation::FloatingEnvironmentScope{context.environment()};
		if (!environment.ready()) {
			context.observe(graph::GraphEventKind::task_finish, node, semantic,
			                graph::GraphEventOutcome::infrastructure_failure,
			                std::nullopt, metrics);
			return std::unexpected(
					graph::IndexedFailure<Error>{node, *environment.failure()});
		}

		try {
			auto body = std::invoke(function, lease);
			auto result = [&]() -> Result {
				if (!body) {
					return std::unexpected(
							graph::IndexedFailure<Error>{node, std::move(body.error())});
				}
				if constexpr (std::is_void_v<Value>) {
					return {};
				} else {
					return Result{std::move(*body)};
				}
			}();
			auto const restored = environment.restore();
			if (!restored && result) {
				context.observe(graph::GraphEventKind::task_finish, node, semantic,
				                graph::GraphEventOutcome::infrastructure_failure,
				                std::nullopt, metrics);
				return std::unexpected(graph::IndexedFailure<Error>{
						node, graph::implementation::restore_failure(environment)});
			}
			context.observe(graph::GraphEventKind::task_finish, node, semantic,
			                result ? graph::GraphEventOutcome::success
			                       : graph::GraphEventOutcome::body_failure,
			                std::nullopt, metrics);
			return result;
		} catch (...) {
			auto failure = graph::implementation::classify_current_exception();
			if (!environment.restore()) {
				failure = graph::implementation::restore_failure(environment);
			}
			context.observe(graph::GraphEventKind::task_finish, node, semantic,
			                graph::GraphEventOutcome::infrastructure_failure,
			                std::nullopt, metrics);
			return std::unexpected(
					graph::IndexedFailure<Error>{node, std::move(failure)});
		}
	};

	auto admission = [&]() {
		try {
			return workspace->acquire(std::move(request));
		} catch (...) {
			*preparation_failure =
					graph::implementation::classify_current_exception();
			return hpx::make_ready_future(typename NlftWorkspace<Scalar>::Admission{
					std::unexpected(NlftWorkspaceFailure{
							.kind = NlftWorkspaceFailureKind::BackendFailure})});
		}
	}();
	return hpx::dataflow(context.executor(),
	                     hpx::unwrapping(std::move(continuation)),
	                     std::move(admission));
}

template <graph::GraphExecutor Executor,
          graph::GraphObserver Observer,
          NlftFftScalar Scalar,
          typename Predecessor,
          typename Function>
	requires ExpectedResult<std::invoke_result_t<
							 std::decay_t<Function>&,
							 Predecessor&&,
							 typename NlftWorkspace<Scalar>::LaneLease&>> &&
	         std::same_as<
							 Error,
							 typename ExpectedTraits<std::remove_cvref_t<std::invoke_result_t<
									 std::decay_t<Function>&,
									 Predecessor&&,
									 typename NlftWorkspace<Scalar>::LaneLease&>>>::error_type>
[[nodiscard]] auto dataflow_workspace_leaf(
		graph::GraphContext<Executor, Observer> const& context,
		std::shared_ptr<NlftWorkspace<Scalar>> const& workspace,
		graph::NodeId node,
		graph::SemanticNode semantic,
		graph::GraphEventMetrics metrics,
		NlftLaneRequest request,
		graph::IndexedNodeTask<Predecessor, Error> predecessor,
		Function&& function) {
	using Body = std::invoke_result_t<std::decay_t<Function>&, Predecessor&&,
	                                  typename NlftWorkspace<Scalar>::LaneLease&>;
	using Value = typename ExpectedTraits<std::remove_cvref_t<Body>>::value_type;
	using Result = graph::NodeResult<Value, Error>;
	auto const predecessor_node = predecessor.node;
	auto activity = context.begin_activity();
	context.observe(graph::GraphEventKind::edge, node, semantic,
	                graph::GraphEventOutcome::none, predecessor_node);
	auto continuation =
			[context, workspace, node, predecessor_node, semantic, metrics,
			 activity = std::move(activity), request = std::move(request),
			 function = std::decay_t<Function>{std::forward<Function>(function)}](
					graph::NodeTask<Predecessor, Error> completed) mutable
			-> graph::NodeTask<Value, Error> {
		[[maybe_unused]] auto activity_completion = std::move(activity);
		auto ready = [&]() -> graph::NodeResult<Predecessor, Error> {
			try {
				return completed.get();
			} catch (...) {
				return std::unexpected(graph::IndexedFailure<Error>{
						predecessor_node,
						graph::implementation::classify_current_exception()});
			}
		}();
		if (!ready) {
			context.observe(graph::GraphEventKind::task_skip, node, semantic,
			                graph::GraphEventOutcome::dependency_failure,
			                predecessor_node);
			return hpx::make_ready_future(
					Result{std::unexpected(std::move(ready.error()))});
		}
		return submit_workspace_leaf<Executor, Observer, Scalar>(
				context, workspace, node, semantic, metrics, std::move(request),
				[function = std::move(function), value = std::move(*ready)](
						typename NlftWorkspace<Scalar>::LaneLease& lease) mutable -> Body {
					return std::invoke(function, std::move(value), lease);
				});
	};
	auto nested = hpx::dataflow(context.executor(), std::move(continuation),
	                            std::move(predecessor.task));
	return graph::NodeTask<Value, Error>{std::move(nested)};
}

struct NoopLeafCleanup final {
	constexpr auto operator()() const noexcept -> void {}
};

template <NlftFftScalar Scalar, typename Value>
struct ResidentFinalizer final {
	std::size_t retained_bytes{};

	[[nodiscard]] auto operator()(
			std::shared_ptr<CoefficientLease<Scalar>> budget,
			Value&& value) const noexcept -> ResidentValue<Scalar, Value> {
		budget->shrink_to(retained_bytes);
		auto residence = std::move(*budget);
		budget.reset();
		return {.residence = std::move(residence), .value = std::move(value)};
	}
};

template <graph::GraphExecutor Executor,
          graph::GraphObserver Observer,
          NlftFftScalar Scalar,
          typename Function,
          typename Finalizer,
          typename Cleanup = NoopLeafCleanup>
	requires ExpectedResult<std::invoke_result_t<
							 std::decay_t<Function>&,
							 typename NlftWorkspace<Scalar>::LaneLease&,
							 std::shared_ptr<CoefficientLease<Scalar>> const&>> &&
	         std::same_as<
							 Error,
							 typename ExpectedTraits<std::remove_cvref_t<std::invoke_result_t<
									 std::decay_t<Function>&,
									 typename NlftWorkspace<Scalar>::LaneLease&,
									 std::shared_ptr<CoefficientLease<Scalar>> const&>>>::
									 error_type> &&
	         std::invocable<std::decay_t<Cleanup>&> &&
	         std::is_nothrow_invocable_v<std::decay_t<Cleanup>&>
[[nodiscard]] auto submit_budgeted_workspace_leaf(
		graph::GraphContext<Executor, Observer> const& context,
		std::shared_ptr<NlftWorkspace<Scalar>> const& workspace,
		graph::NodeId node,
		graph::SemanticNode semantic,
		graph::GraphEventMetrics metrics,
		NlftLaneRequest request,
		std::size_t budget_slots,
		Function&& function,
		Finalizer&& finalizer,
		Cleanup&& cleanup = {}) {
	using Body =
			std::invoke_result_t<std::decay_t<Function>&,
			                     typename NlftWorkspace<Scalar>::LaneLease&,
			                     std::shared_ptr<CoefficientLease<Scalar>> const&>;
	using BodyValue =
			typename ExpectedTraits<std::remove_cvref_t<Body>>::value_type;
	using Value = std::invoke_result_t<std::decay_t<Finalizer>&,
	                                   std::shared_ptr<CoefficientLease<Scalar>>,
	                                   BodyValue&&>;
	using Result = graph::NodeResult<Value, Error>;
	static_assert(
			std::is_nothrow_invocable_r_v<Value, std::decay_t<Finalizer>&,
			                              std::shared_ptr<CoefficientLease<Scalar>>,
			                              BodyValue&&>);

	auto preparation_failure =
			std::make_shared<std::optional<graph::InfrastructureFailure>>();
	auto activity = context.begin_activity();
	context.observe(graph::GraphEventKind::task_submit, node, semantic,
	                graph::GraphEventOutcome::none, std::nullopt, metrics);
	auto continuation =
			[context, workspace, node, semantic, metrics, budget_slots,
			 preparation_failure, activity = std::move(activity),
			 function = std::optional<std::decay_t<Function>>{
					 std::in_place, std::forward<Function>(function)},
			 finalizer = std::decay_t<Finalizer>{std::forward<Finalizer>(finalizer)},
			 cleanup = std::decay_t<Cleanup>{std::forward<Cleanup>(cleanup)}](
					typename NlftWorkspace<Scalar>::Admission admitted) mutable
			-> Result {
		[[maybe_unused]] auto activity_completion = std::move(activity);
		auto cleaned = false;
		auto finish_cleanup = [&function, &cleanup, &cleaned]() noexcept {
			if (!std::exchange(cleaned, true)) {
				std::invoke(cleanup);
				// HPX may publish readiness before destroying its callable. Release
				// the body's coefficient owners before ending graph activity.
				function.reset();
			}
		};
		if (*preparation_failure) {
			context.observe(graph::GraphEventKind::task_finish, node, semantic,
			                graph::GraphEventOutcome::infrastructure_failure,
			                std::nullopt, metrics);
			finish_cleanup();
			return std::unexpected(
					graph::IndexedFailure<Error>{node, std::move(**preparation_failure)});
		}
		if (!admitted) {
			if (admitted.error().kind == NlftWorkspaceFailureKind::BackendFailure) {
				context.observe(graph::GraphEventKind::task_finish, node, semantic,
				                graph::GraphEventOutcome::infrastructure_failure,
				                std::nullopt, metrics);
				finish_cleanup();
				return std::unexpected(graph::IndexedFailure<Error>{
						node,
						graph::InfrastructureFailure{
								.kind =
										graph::InfrastructureFailureKind::unexpected_exception}});
			}
			context.observe(graph::GraphEventKind::task_finish, node, semantic,
			                graph::GraphEventOutcome::body_failure, std::nullopt,
			                metrics);
			finish_cleanup();
			return std::unexpected(graph::IndexedFailure<Error>{
					node, map_workspace_failure(admitted.error().kind)});
		}

		auto lane = std::move(*admitted);
		auto admitted_budget = reserve_coefficient_slots(workspace, budget_slots);
		if (!admitted_budget) {
			context.observe(graph::GraphEventKind::task_finish, node, semantic,
			                graph::GraphEventOutcome::body_failure, std::nullopt,
			                metrics);
			finish_cleanup();
			return std::unexpected(
					graph::IndexedFailure<Error>{node, admitted_budget.error()});
		}
		auto budget = std::shared_ptr<CoefficientLease<Scalar>>{};
		try {
			budget = std::make_shared<CoefficientLease<Scalar>>(
					std::move(*admitted_budget));
		} catch (std::bad_alloc const&) {
			context.observe(graph::GraphEventKind::task_finish, node, semantic,
			                graph::GraphEventOutcome::body_failure, std::nullopt,
			                metrics);
			finish_cleanup();
			return std::unexpected(
					graph::IndexedFailure<Error>{node, Error::ResourceLimit});
		} catch (...) {
			context.observe(graph::GraphEventKind::task_finish, node, semantic,
			                graph::GraphEventOutcome::infrastructure_failure,
			                std::nullopt, metrics);
			finish_cleanup();
			return std::unexpected(graph::IndexedFailure<Error>{
					node, graph::implementation::classify_current_exception()});
		}

		context.observe(graph::GraphEventKind::task_start, node, semantic,
		                graph::GraphEventOutcome::none, std::nullopt, metrics);
		auto environment =
				graph::implementation::FloatingEnvironmentScope{context.environment()};
		if (!environment.ready()) {
			context.observe(graph::GraphEventKind::task_finish, node, semantic,
			                graph::GraphEventOutcome::infrastructure_failure,
			                std::nullopt, metrics);
			finish_cleanup();
			budget.reset();
			return std::unexpected(
					graph::IndexedFailure<Error>{node, *environment.failure()});
		}

		try {
			auto body = std::invoke(*function, lane, budget);
			auto const restored = environment.restore();
			if (!body) {
				auto error = std::move(body.error());
				context.observe(graph::GraphEventKind::task_finish, node, semantic,
				                graph::GraphEventOutcome::body_failure, std::nullopt,
				                metrics);
				finish_cleanup();
				budget.reset();
				return std::unexpected(
						graph::IndexedFailure<Error>{node, std::move(error)});
			}
			if (!restored) {
				context.observe(graph::GraphEventKind::task_finish, node, semantic,
				                graph::GraphEventOutcome::infrastructure_failure,
				                std::nullopt, metrics);
				finish_cleanup();
				budget.reset();
				return std::unexpected(graph::IndexedFailure<Error>{
						node, graph::implementation::restore_failure(environment)});
			}
			context.observe(graph::GraphEventKind::task_finish, node, semantic,
			                graph::GraphEventOutcome::success, std::nullopt, metrics);
			finish_cleanup();
			return Result{
					std::invoke(finalizer, std::move(budget), std::move(*body))};
		} catch (...) {
			auto failure = graph::implementation::classify_current_exception();
			if (!environment.restore()) {
				failure = graph::implementation::restore_failure(environment);
			}
			context.observe(graph::GraphEventKind::task_finish, node, semantic,
			                graph::GraphEventOutcome::infrastructure_failure,
			                std::nullopt, metrics);
			finish_cleanup();
			budget.reset();
			return std::unexpected(
					graph::IndexedFailure<Error>{node, std::move(failure)});
		}
	};

	auto admission = [&]() {
		try {
			return workspace->acquire(std::move(request));
		} catch (...) {
			*preparation_failure =
					graph::implementation::classify_current_exception();
			return hpx::make_ready_future(typename NlftWorkspace<Scalar>::Admission{
					std::unexpected(NlftWorkspaceFailure{
							.kind = NlftWorkspaceFailureKind::BackendFailure})});
		}
	}();
	return hpx::dataflow(context.executor(),
	                     hpx::unwrapping(std::move(continuation)),
	                     std::move(admission));
}

template <graph::GraphExecutor Executor,
          graph::GraphObserver Observer,
          NlftFftScalar Scalar,
          typename Function,
          typename Finalizer,
          typename Cleanup = NoopLeafCleanup>
	requires ExpectedResult<std::invoke_result_t<
							 std::decay_t<Function>&,
							 std::shared_ptr<CoefficientLease<Scalar>> const&>> &&
	         std::same_as<
							 Error,
							 typename ExpectedTraits<std::remove_cvref_t<std::invoke_result_t<
									 std::decay_t<Function>&,
									 std::shared_ptr<CoefficientLease<Scalar>> const&>>>::
									 error_type> &&
	         std::invocable<std::decay_t<Cleanup>&> &&
	         std::is_nothrow_invocable_v<std::decay_t<Cleanup>&>
[[nodiscard]] auto submit_budgeted_leaf(
		graph::GraphContext<Executor, Observer> const& context,
		std::shared_ptr<NlftWorkspace<Scalar>> const& workspace,
		graph::NodeId node,
		graph::SemanticNode semantic,
		graph::GraphEventMetrics metrics,
		std::size_t budget_slots,
		Function&& function,
		Finalizer&& finalizer,
		Cleanup&& cleanup = {}) {
	using Body =
			std::invoke_result_t<std::decay_t<Function>&,
			                     std::shared_ptr<CoefficientLease<Scalar>> const&>;
	using BodyValue =
			typename ExpectedTraits<std::remove_cvref_t<Body>>::value_type;
	using Value = std::invoke_result_t<std::decay_t<Finalizer>&,
	                                   std::shared_ptr<CoefficientLease<Scalar>>,
	                                   BodyValue&&>;
	using Result = graph::NodeResult<Value, Error>;
	static_assert(
			std::is_nothrow_invocable_r_v<Value, std::decay_t<Finalizer>&,
			                              std::shared_ptr<CoefficientLease<Scalar>>,
			                              BodyValue&&>);

	auto activity = context.begin_activity();
	context.observe(graph::GraphEventKind::task_submit, node, semantic,
	                graph::GraphEventOutcome::none, std::nullopt, metrics);
	auto admission = context.gate().acquire(0);
	auto operation =
			[context, workspace, node, semantic, metrics, budget_slots,
			 activity = std::move(activity),
			 function = std::optional<std::decay_t<Function>>{
					 std::in_place, std::forward<Function>(function)},
			 finalizer = std::decay_t<Finalizer>{std::forward<Finalizer>(finalizer)},
			 cleanup = std::decay_t<Cleanup>{std::forward<Cleanup>(cleanup)}](
					graph::AsyncWeightedGate::Admission admitted) mutable -> Result {
		[[maybe_unused]] auto activity_completion = std::move(activity);
		auto cleaned = false;
		auto finish_cleanup = [&function, &cleanup, &cleaned]() noexcept {
			if (!std::exchange(cleaned, true)) {
				std::invoke(cleanup);
				// Destroy captured coefficient owners on success and failure alike;
				// moving the body alone would not require its captures to release.
				function.reset();
			}
		};
		if (!admitted) {
			context.observe(graph::GraphEventKind::task_finish, node, semantic,
			                graph::GraphEventOutcome::infrastructure_failure,
			                std::nullopt, metrics);
			finish_cleanup();
			return std::unexpected(
					graph::IndexedFailure<Error>{node, std::move(admitted.error())});
		}

		auto transient = std::move(*admitted);
		auto admitted_budget = reserve_coefficient_slots(workspace, budget_slots);
		if (!admitted_budget) {
			context.observe(graph::GraphEventKind::task_finish, node, semantic,
			                graph::GraphEventOutcome::body_failure, std::nullopt,
			                metrics);
			finish_cleanup();
			transient.release();
			return std::unexpected(
					graph::IndexedFailure<Error>{node, admitted_budget.error()});
		}
		auto budget = std::shared_ptr<CoefficientLease<Scalar>>{};
		try {
			budget = std::make_shared<CoefficientLease<Scalar>>(
					std::move(*admitted_budget));
		} catch (std::bad_alloc const&) {
			context.observe(graph::GraphEventKind::task_finish, node, semantic,
			                graph::GraphEventOutcome::body_failure, std::nullopt,
			                metrics);
			finish_cleanup();
			transient.release();
			return std::unexpected(
					graph::IndexedFailure<Error>{node, Error::ResourceLimit});
		} catch (...) {
			context.observe(graph::GraphEventKind::task_finish, node, semantic,
			                graph::GraphEventOutcome::infrastructure_failure,
			                std::nullopt, metrics);
			finish_cleanup();
			transient.release();
			return std::unexpected(graph::IndexedFailure<Error>{
					node, graph::implementation::classify_current_exception()});
		}

		context.observe(graph::GraphEventKind::task_start, node, semantic,
		                graph::GraphEventOutcome::none, std::nullopt, metrics);
		auto environment =
				graph::implementation::FloatingEnvironmentScope{context.environment()};
		if (!environment.ready()) {
			context.observe(graph::GraphEventKind::task_finish, node, semantic,
			                graph::GraphEventOutcome::infrastructure_failure,
			                std::nullopt, metrics);
			finish_cleanup();
			budget.reset();
			transient.release();
			return std::unexpected(
					graph::IndexedFailure<Error>{node, *environment.failure()});
		}

		try {
			auto body = std::invoke(*function, budget);
			auto const restored = environment.restore();
			if (!body) {
				auto error = std::move(body.error());
				context.observe(graph::GraphEventKind::task_finish, node, semantic,
				                graph::GraphEventOutcome::body_failure, std::nullopt,
				                metrics);
				finish_cleanup();
				budget.reset();
				transient.release();
				return std::unexpected(
						graph::IndexedFailure<Error>{node, std::move(error)});
			}
			if (!restored) {
				context.observe(graph::GraphEventKind::task_finish, node, semantic,
				                graph::GraphEventOutcome::infrastructure_failure,
				                std::nullopt, metrics);
				finish_cleanup();
				budget.reset();
				transient.release();
				return std::unexpected(graph::IndexedFailure<Error>{
						node, graph::implementation::restore_failure(environment)});
			}
			context.observe(graph::GraphEventKind::task_finish, node, semantic,
			                graph::GraphEventOutcome::success, std::nullopt, metrics);
			finish_cleanup();
			auto result =
					Result{std::invoke(finalizer, std::move(budget), std::move(*body))};
			transient.release();
			return result;
		} catch (...) {
			auto failure = graph::implementation::classify_current_exception();
			if (!environment.restore()) {
				failure = graph::implementation::restore_failure(environment);
			}
			context.observe(graph::GraphEventKind::task_finish, node, semantic,
			                graph::GraphEventOutcome::infrastructure_failure,
			                std::nullopt, metrics);
			finish_cleanup();
			budget.reset();
			transient.release();
			return std::unexpected(
					graph::IndexedFailure<Error>{node, std::move(failure)});
		}
	};

	return hpx::dataflow(context.executor(),
	                     hpx::unwrapping(std::move(operation)),
	                     std::move(admission));
}

template <graph::GraphExecutor Executor,
          graph::GraphObserver Observer,
          NlftFftScalar Scalar,
          typename Predecessor,
          typename Function,
          typename Finalizer,
          typename Cleanup = NoopLeafCleanup>
	requires ExpectedResult<std::invoke_result_t<
							 std::decay_t<Function>&,
							 Predecessor&&,
							 typename NlftWorkspace<Scalar>::LaneLease&,
							 std::shared_ptr<CoefficientLease<Scalar>> const&>> &&
	         std::same_as<
							 Error,
							 typename ExpectedTraits<std::remove_cvref_t<std::invoke_result_t<
									 std::decay_t<Function>&,
									 Predecessor&&,
									 typename NlftWorkspace<Scalar>::LaneLease&,
									 std::shared_ptr<CoefficientLease<Scalar>> const&>>>::
									 error_type> &&
	         std::invocable<std::decay_t<Cleanup>&> &&
	         std::is_nothrow_invocable_v<std::decay_t<Cleanup>&>
[[nodiscard]] auto dataflow_budgeted_workspace_leaf(
		graph::GraphContext<Executor, Observer> const& context,
		std::shared_ptr<NlftWorkspace<Scalar>> const& workspace,
		graph::NodeId node,
		graph::SemanticNode semantic,
		graph::GraphEventMetrics metrics,
		NlftLaneRequest request,
		std::size_t budget_slots,
		graph::IndexedNodeTask<Predecessor, Error> predecessor,
		Function&& function,
		Finalizer&& finalizer,
		Cleanup&& cleanup = {}) {
	using Body =
			std::invoke_result_t<std::decay_t<Function>&, Predecessor&&,
			                     typename NlftWorkspace<Scalar>::LaneLease&,
			                     std::shared_ptr<CoefficientLease<Scalar>> const&>;
	using BodyValue =
			typename ExpectedTraits<std::remove_cvref_t<Body>>::value_type;
	using Value = std::invoke_result_t<std::decay_t<Finalizer>&,
	                                   std::shared_ptr<CoefficientLease<Scalar>>,
	                                   BodyValue&&>;
	using Result = graph::NodeResult<Value, Error>;
	auto const predecessor_node = predecessor.node;
	auto activity = context.begin_activity();
	context.observe(graph::GraphEventKind::edge, node, semantic,
	                graph::GraphEventOutcome::none, predecessor_node);
	auto continuation =
			[context, workspace, node, predecessor_node, semantic, metrics,
			 budget_slots, activity = std::move(activity),
			 request = std::move(request),
			 function = std::decay_t<Function>{std::forward<Function>(function)},
			 finalizer = std::decay_t<Finalizer>{std::forward<Finalizer>(finalizer)},
			 cleanup = std::decay_t<Cleanup>{std::forward<Cleanup>(cleanup)}](
					graph::NodeTask<Predecessor, Error> completed) mutable
			-> graph::NodeTask<Value, Error> {
		[[maybe_unused]] auto activity_completion = std::move(activity);
		auto ready = [&]() -> graph::NodeResult<Predecessor, Error> {
			try {
				return completed.get();
			} catch (...) {
				return std::unexpected(graph::IndexedFailure<Error>{
						predecessor_node,
						graph::implementation::classify_current_exception()});
			}
		}();
		if (!ready) {
			context.observe(graph::GraphEventKind::task_skip, node, semantic,
			                graph::GraphEventOutcome::dependency_failure,
			                predecessor_node);
			std::invoke(cleanup);
			return hpx::make_ready_future(
					Result{std::unexpected(std::move(ready.error()))});
		}

		auto state = std::shared_ptr<std::optional<Predecessor>>{};
		try {
			state = std::make_shared<std::optional<Predecessor>>(std::in_place,
			                                                     std::move(*ready));
		} catch (...) {
			context.observe(graph::GraphEventKind::task_submit, node, semantic,
			                graph::GraphEventOutcome::none, std::nullopt, metrics);
			context.observe(graph::GraphEventKind::task_finish, node, semantic,
			                graph::GraphEventOutcome::infrastructure_failure,
			                std::nullopt, metrics);
			std::invoke(cleanup);
			return hpx::make_ready_future(
					Result{std::unexpected(graph::IndexedFailure<Error>{
							node, graph::implementation::classify_current_exception()})});
		}

		auto clear = [state, cleanup = std::move(cleanup)]() mutable noexcept {
			state->reset();
			std::invoke(cleanup);
		};
		return submit_budgeted_workspace_leaf<Executor, Observer, Scalar>(
				context, workspace, node, semantic, metrics, std::move(request),
				budget_slots,
				[state, function = std::move(function)](
						typename NlftWorkspace<Scalar>::LaneLease& lane,
						std::shared_ptr<CoefficientLease<Scalar>> const& budget) mutable
						-> Body {
					return std::invoke(function, std::move(**state), lane, budget);
				},
				std::move(finalizer), std::move(clear));
	};
	auto nested = hpx::dataflow(context.executor(), std::move(continuation),
	                            std::move(predecessor.task));
	return graph::NodeTask<Value, Error>{std::move(nested)};
}

template <NlftFftScalar Scalar>
[[nodiscard]] auto finalize_forward(ScatteringPair<Scalar> result,
                                    std::optional<int> delay)
		-> ForwardResult<Scalar> {
	if (delay) {
		auto shifted = result.b.try_shift(*delay);
		if (!shifted) {
			return std::unexpected(map_error(shifted.error()));
		}
	}
	if (!finite_polynomial(result.a) || !finite_polynomial(result.b)) {
		return std::unexpected(Error::InvalidInput);
	}
	return result;
}

template <NlftFftScalar Scalar>
[[nodiscard]] auto finalize_forward(
		ResidentValue<Scalar, ScatteringPair<Scalar>> result,
		std::optional<int> delay)
		-> std::expected<ResidentValue<Scalar, ScatteringPair<Scalar>>, Error> {
	auto finalized = finalize_forward(std::move(result.value), delay);
	if (!finalized) {
		return std::unexpected(finalized.error());
	}
	return ResidentValue<Scalar, ScatteringPair<Scalar>>{
			.residence = std::move(result.residence), .value = std::move(*finalized)};
}

template <NlftFftScalar Scalar, typename Lane>
[[nodiscard]] auto serial_forward(
		std::span<Scalar const> reflection_coefficients,
		std::size_t begin,
		std::size_t count,
		Lane& lane) -> std::expected<ScatteringPair<Scalar>, Error> {
	using real_type = real_t<Scalar>;
	if (count == 1) {
		auto const coefficient = reflection_coefficients[begin];
		auto const inverse_norm = inverse_scattering_norm(coefficient);
		if (!inverse_norm) {
			return std::unexpected(Error::InvalidInput);
		}
		return ScatteringPair<Scalar>{
				.a = Laurent<Scalar>({Scalar{*inverse_norm, real_type{0}}}),
				.b = Laurent<Scalar>({coefficient * *inverse_norm},
				                     static_cast<int>(begin))};
	}

	auto const left_count = count / 2U;
	auto const right_count = count - left_count;
	auto left = serial_forward(reflection_coefficients, begin, left_count, lane);
	if (!left) {
		return std::unexpected(left.error());
	}
	auto right = serial_forward(reflection_coefficients, begin + left_count,
	                            right_count, lane);
	if (!right) {
		return std::unexpected(right.error());
	}
	auto inputs =
			std::array<Laurent<Scalar>, 4>{std::move(left->a), std::move(left->b),
			                               std::move(right->a), std::move(right->b)};
	auto const first = -static_cast<int>(count - 1U);
	auto const last = static_cast<int>(begin + count - 1U);
	auto composed = structured_convolution<ForwardCompose>(
			lane, inputs,
			CroppedOutputSupport{
					.outputs =
							std::array{OutputWindow{first, 0, 0},
							           OutputWindow{static_cast<int>(begin), last, 0}}});
	if (!composed) {
		return std::unexpected(map_error(composed.error()));
	}
	return ScatteringPair<Scalar>{.a = std::move(composed->outputs[0]),
	                              .b = std::move(composed->outputs[1])};
}

template <NlftFftScalar Scalar>
struct InverseAuxiliary final {
	Laurent<Scalar> xi;
	Laurent<Scalar> eta;
};

// The caller owns the reflection destination and every input/output buffer.
// Keep recursion, source retirement and workspace accounting at the call sites.
template <NlftFftScalar Scalar>
[[nodiscard]] auto factor_inverse_singleton(Scalar a00,
                                            Scalar b00,
                                            Scalar& reflection)
		-> std::expected<InverseAuxiliary<Scalar>, Error> {
	using real_type = real_t<Scalar>;
	if (a00 == Scalar{}) {
		return std::unexpected(Error::InvalidInput);
	}
	auto const coefficient = b00 / a00;
	if (!finite_scalar(coefficient)) {
		return std::unexpected(Error::InvalidInput);
	}
	auto const inverse_norm = inverse_scattering_norm(coefficient);
	if (!inverse_norm) {
		return std::unexpected(Error::InvalidInput);
	}
	reflection = coefficient;
	return InverseAuxiliary<Scalar>{
			.xi = Laurent<Scalar>({coefficient * *inverse_norm}),
			.eta = Laurent<Scalar>({Scalar{*inverse_norm, real_type{0}}})};
}

template <NlftFftScalar Scalar, typename Lane>
[[nodiscard]] auto compose_inverse_midpoint(
		Lane& lane,
		std::array<LaurentCoefficientView<Scalar>, 4> const& inputs,
		std::size_t upper_count,
		std::size_t lower_count)
		-> std::expected<StructuredConvolutionResult<Scalar>, Error> {
	auto midpoint = structured_convolution<InverseMidpoint>(
			lane, inputs,
			CroppedOutputSupport{
					.outputs =
							std::array{OutputWindow{0, static_cast<int>(lower_count - 1U), 0},
							           OutputWindow{0, static_cast<int>(lower_count - 1U),
							                        -static_cast<int>(upper_count)}}});
	if (!midpoint) {
		return std::unexpected(map_error(midpoint.error()));
	}
	return std::move(*midpoint);
}

template <NlftFftScalar Scalar, typename Lane>
[[nodiscard]] auto compose_inverse_output(
		Lane& lane,
		std::array<Laurent<Scalar>, 4> const& inputs,
		std::size_t count) -> std::expected<InverseAuxiliary<Scalar>, Error> {
	auto output = structured_convolution<InverseOutput>(
			lane, inputs,
			CroppedOutputSupport{
					.outputs =
							std::array{OutputWindow{0, static_cast<int>(count - 1U), 0},
							           OutputWindow{0, static_cast<int>(count - 1U), 0}}});
	if (!output) {
		return std::unexpected(map_error(output.error()));
	}
	return InverseAuxiliary<Scalar>{.xi = std::move(output->outputs[0]),
	                                .eta = std::move(output->outputs[1])};
}

template <NlftFftScalar Scalar>
using ResidentInverseAuxiliary =
		ResidentValue<Scalar, InverseAuxiliary<Scalar>>;

template <NlftFftScalar Scalar>
struct MidpointState final {
	ResidentInverseAuxiliary<Scalar> upper;
	InverseProblem<Scalar> lower;
};

template <NlftFftScalar Scalar, typename Lane>
[[nodiscard]] auto serial_inverse(InverseProblem<Scalar> problem,
                                  std::vector<Scalar>& gamma,
                                  std::size_t begin,
                                  bool omit_output,
                                  Lane& lane)
		-> std::expected<InverseAuxiliary<Scalar>, Error> {
	auto source = std::optional<InverseProblem<Scalar>>{std::move(problem)};
	auto const count = source->a_star.size();
	if (count == 1) {
		return factor_inverse_singleton(source->a_star.coeffs_dense().front(),
		                                source->b.coeffs_dense().front(),
		                                gamma[begin]);
	}

	auto const upper_count = count - count / 2U;
	auto const lower_count = count / 2U;
	auto upper_problem = prefix(*source, upper_count);
	if (!upper_problem) {
		return std::unexpected(upper_problem.error());
	}
	auto upper =
			serial_inverse(std::move(*upper_problem), gamma, begin, false, lane);
	if (!upper) {
		return std::unexpected(upper.error());
	}

	auto upper_eta = LaurentCoefficientView<Scalar>::borrowed(upper->eta);
	auto upper_xi = LaurentCoefficientView<Scalar>::borrowed(upper->xi);
	if (!upper_eta || !upper_xi) {
		return std::unexpected(Error::InvalidInput);
	}
	auto midpoint_inputs = std::array<LaurentCoefficientView<Scalar>, 4>{
			std::move(*upper_eta), std::move(*upper_xi), source->a_star, source->b};
	auto lower_problem = [&]() -> std::expected<InverseProblem<Scalar>, Error> {
		auto midpoint = compose_inverse_midpoint(lane, midpoint_inputs, upper_count,
		                                         lower_count);
		if (!midpoint) {
			return std::unexpected(midpoint.error());
		}
		return make_inverse_problem(std::move(midpoint->outputs[0]),
		                            std::move(midpoint->outputs[1]));
	}();
	// Eq. 39 owns the lower input now; the original source is obsolete before
	// the strict lower-recursion dependency begins.
	source.reset();
	if (!lower_problem) {
		return std::unexpected(lower_problem.error());
	}
	auto lower = serial_inverse(std::move(*lower_problem), gamma,
	                            begin + upper_count, false, lane);
	if (!lower) {
		return std::unexpected(lower.error());
	}
	if (omit_output) {
		return lower;
	}

	auto output_inputs = std::array<Laurent<Scalar>, 4>{
			std::move(upper->eta), std::move(upper->xi), std::move(lower->xi),
			std::move(lower->eta)};
	return compose_inverse_output(lane, output_inputs, count);
}

template <graph::GraphExecutor Executor,
          graph::GraphObserver Observer,
          NlftFftScalar Scalar>
[[nodiscard]] QSP_UTILS_EXPORT auto submit_forward_subtree(
		graph::GraphContext<Executor, Observer> const& context,
		std::shared_ptr<NlftWorkspace<Scalar>> const& workspace,
		PlanNodeIndex const& index,
		std::shared_ptr<ForwardCoefficientSource<Scalar> const> const& source,
		std::size_t begin,
		std::size_t count,
		PlanNodePlacement const& placement,
		std::optional<int> root_delay = std::nullopt)
		-> graph::IndexedNodeTask<ResidentValue<Scalar, ScatteringPair<Scalar>>,
		                          Error> {
	if (auto const* serial = index.find(NodeKind::ForwardSerial, begin, count);
	    serial != nullptr) {
		auto const id = node_id(*serial, placement);
		auto const budget_slots = forward_serial_coefficient_slots(count);
		auto const retained_slots = checked_slot_product(count, 2U);
		if (!budget_slots || !retained_slots) {
			return body_failure_task<ResidentValue<Scalar, ScatteringPair<Scalar>>>(
					id, Error::ResourceLimit);
		}
		auto const retained_bytes = coefficient_bytes<Scalar>(*retained_slots);
		if (!retained_bytes) {
			return body_failure_task<ResidentValue<Scalar, ScatteringPair<Scalar>>>(
					id, retained_bytes.error());
		}
		auto finalizer = ResidentFinalizer<Scalar, ScatteringPair<Scalar>>{
				.retained_bytes = *retained_bytes};
		auto source_holder = std::shared_ptr<std::optional<
				std::shared_ptr<ForwardCoefficientSource<Scalar> const>>>{};
		try {
			source_holder = std::make_shared<std::optional<
					std::shared_ptr<ForwardCoefficientSource<Scalar> const>>>(
					std::in_place, source);
		} catch (...) {
			return body_failure_task<ResidentValue<Scalar, ScatteringPair<Scalar>>>(
					id, map_current_exception());
		}
		auto release_source = [source_holder]() noexcept {
			source_holder->reset();
		};
		if (serial->fft_length == 0) {
			auto task = submit_budgeted_leaf(
					context, workspace, id, graph::SemanticNode::nlft_forward,
					node_metrics(*serial), *budget_slots,
					[source_holder, begin,
					 root_delay](std::shared_ptr<CoefficientLease<Scalar>> const&)
							-> std::expected<ScatteringPair<Scalar>, Error> {
						using real_type = real_t<Scalar>;
						auto const& source_view = source_holder->value();
						auto const coefficient = (*source_view->coefficients)[begin];
						auto const inverse_norm = inverse_scattering_norm(coefficient);
						if (!inverse_norm) {
							return std::unexpected(Error::InvalidInput);
						}
						return finalize_forward(
								ScatteringPair<Scalar>{
										.a = Laurent<Scalar>({Scalar{*inverse_norm, real_type{0}}}),
										.b = Laurent<Scalar>({coefficient * *inverse_norm},
										                     static_cast<int>(begin))},
								root_delay);
					},
					finalizer, release_source);
			return {id, std::move(task)};
		}
		auto task = submit_budgeted_workspace_leaf<Executor, Observer, Scalar>(
				context, workspace, id, graph::SemanticNode::nlft_forward,
				node_metrics(*serial), lane_request(*serial), *budget_slots,
				[source_holder, begin, count, root_delay](
						typename NlftWorkspace<Scalar>::LaneLease& lane,
						std::shared_ptr<CoefficientLease<Scalar>> const&)
						-> std::expected<ScatteringPair<Scalar>, Error> {
					auto const& source_view = source_holder->value();
					auto result = serial_forward<Scalar>(
							std::span<Scalar const>{*source_view->coefficients}, begin, count,
							lane);
					if (!result) {
						return std::unexpected(result.error());
					}
					return finalize_forward(std::move(*result), root_delay);
				},
				finalizer, std::move(release_source));
		return {id, std::move(task)};
	}

	auto const left_count = count / 2U;
	auto const right_count = count - left_count;
	auto const* join_node = index.find(NodeKind::ForwardJoin, begin, count);
	auto const* merge_node = index.find(NodeKind::ForwardMerge, begin, count);
	if (join_node == nullptr || merge_node == nullptr) {
		return body_failure_task<ResidentValue<Scalar, ScatteringPair<Scalar>>>(
				{.stage = graph::StageId::validation, .index = begin},
				Error::InvalidInput);
	}
	auto siblings = std::vector<graph::IndexedNodeTask<
			ResidentValue<Scalar, ScatteringPair<Scalar>>, Error>>{};
	siblings.reserve(2U);
	auto merge_request = lane_request(*merge_node);
	auto left = submit_forward_subtree(context, workspace, index, source, begin,
	                                   left_count, placement);
	siblings.push_back(std::move(left));
	auto right =
			submit_forward_subtree(context, workspace, index, source,
			                       begin + left_count, right_count, placement);
	siblings.push_back(std::move(right));
	auto joined = graph::join_indexed(context, node_id(*join_node, placement),
	                                  graph::SemanticNode::nlft_forward_join,
	                                  std::move(siblings));
	auto predecessor = graph::IndexedNodeTask<
			std::vector<ResidentValue<Scalar, ScatteringPair<Scalar>>>, Error>{
			node_id(*join_node, placement), std::move(joined)};
	auto const merge_id = node_id(*merge_node, placement);
	auto const merge_slots = checked_slot_product(count, 2U);
	if (!merge_slots) {
		return body_failure_task<ResidentValue<Scalar, ScatteringPair<Scalar>>>(
				merge_id, merge_slots.error());
	}
	auto const retained_bytes = coefficient_bytes<Scalar>(*merge_slots);
	if (!retained_bytes) {
		return body_failure_task<ResidentValue<Scalar, ScatteringPair<Scalar>>>(
				merge_id, retained_bytes.error());
	}
	auto merged = dataflow_budgeted_workspace_leaf<Executor, Observer, Scalar>(
			context, workspace, merge_id, graph::SemanticNode::nlft_forward,
			node_metrics(*merge_node), std::move(merge_request), *merge_slots,
			std::move(predecessor),
			[begin, count, root_delay](
					std::vector<ResidentValue<Scalar, ScatteringPair<Scalar>>>&& children,
					typename NlftWorkspace<Scalar>::LaneLease& lane,
					std::shared_ptr<CoefficientLease<Scalar>> const&)
					-> std::expected<ScatteringPair<Scalar>, Error> {
				if (children.size() != 2U) {
					return std::unexpected(Error::InvalidInput);
				}
				auto inputs = std::array<Laurent<Scalar>, 4>{
						std::move(children[0].value.a), std::move(children[0].value.b),
						std::move(children[1].value.a), std::move(children[1].value.b)};
				auto composed = structured_convolution<ForwardCompose>(
						lane, inputs,
						CroppedOutputSupport{
								.outputs = std::array{
										OutputWindow{-static_cast<int>(count - 1U), 0, 0},
										OutputWindow{static_cast<int>(begin),
										             static_cast<int>(begin + count - 1U), 0}}});
				if (!composed) {
					return std::unexpected(map_error(composed.error()));
				}
				return finalize_forward(
						ScatteringPair<Scalar>{.a = std::move(composed->outputs[0]),
						                       .b = std::move(composed->outputs[1])},
						root_delay);
			},
			ResidentFinalizer<Scalar, ScatteringPair<Scalar>>{.retained_bytes =
			                                                      *retained_bytes});
	return {merge_id, std::move(merged)};
}

template <graph::GraphExecutor Executor,
          graph::GraphObserver Observer,
          NlftFftScalar Scalar>
[[nodiscard]] QSP_UTILS_EXPORT auto submit_inverse_subtree(
		graph::GraphContext<Executor, Observer> const& context,
		std::shared_ptr<NlftWorkspace<Scalar>> const& workspace,
		std::shared_ptr<PlanNodeIndex const> const& index,
		std::shared_ptr<std::vector<Scalar>> const& gamma,
		InverseProblem<Scalar> problem,
		std::size_t begin,
		bool omit_output,
		graph::SemanticNode serial_semantic,
		PlanNodePlacement const& placement)
		-> graph::IndexedNodeTask<ResidentInverseAuxiliary<Scalar>, Error> {
	auto const count = problem.a_star.size();
	auto const serial_kind =
			omit_output ? NodeKind::GammaSerial : NodeKind::InverseSerial;
	if (auto const* serial = index->find(serial_kind, begin, count);
	    serial != nullptr) {
		auto const id = node_id(*serial, placement);
		auto const budget_slots = omit_output
		                              ? gamma_serial_coefficient_slots(count)
		                              : inverse_serial_coefficient_slots(count);
		auto const retained_slots =
				inverse_serial_retained_slots(count, omit_output);
		if (!budget_slots || !retained_slots) {
			return body_failure_task<ResidentInverseAuxiliary<Scalar>>(
					id, Error::ResourceLimit);
		}
		auto const retained_bytes = coefficient_bytes<Scalar>(*retained_slots);
		if (!retained_bytes) {
			return body_failure_task<ResidentInverseAuxiliary<Scalar>>(
					id, retained_bytes.error());
		}
		auto source_residence = std::move(problem.residence);
		auto release_source = [source_residence =
		                           std::move(source_residence)]() mutable noexcept {
			source_residence.reset();
		};
		auto finalizer = ResidentFinalizer<Scalar, InverseAuxiliary<Scalar>>{
				.retained_bytes = *retained_bytes};
		if (serial->fft_length == 0) {
			auto task = submit_budgeted_leaf(
					context, workspace, id, serial_semantic, node_metrics(*serial),
					*budget_slots,
					[problem = std::move(problem), gamma,
					 begin](std::shared_ptr<CoefficientLease<Scalar>> const&) mutable
							-> std::expected<InverseAuxiliary<Scalar>, Error> {
						auto source =
								std::optional<InverseProblem<Scalar>>{std::move(problem)};
						auto result = factor_inverse_singleton(
								source->a_star.coeffs_dense().front(),
								source->b.coeffs_dense().front(), (*gamma)[begin]);
						if (!result) {
							return std::unexpected(result.error());
						}
						source.reset();
						return result;
					},
					finalizer, std::move(release_source));
			return {id, std::move(task)};
		}
		auto task = submit_budgeted_workspace_leaf<Executor, Observer, Scalar>(
				context, workspace, id, serial_semantic, node_metrics(*serial),
				lane_request(*serial), *budget_slots,
				[problem = std::move(problem), gamma, begin, omit_output](
						typename NlftWorkspace<Scalar>::LaneLease& lane,
						std::shared_ptr<CoefficientLease<Scalar>> const&) mutable
						-> std::expected<InverseAuxiliary<Scalar>, Error> {
					return serial_inverse(std::move(problem), *gamma, begin, omit_output,
					                      lane);
				},
				finalizer, std::move(release_source));
		return {id, std::move(task)};
	}

	auto const upper_count = count - count / 2U;
	auto const lower_count = count / 2U;
	auto const lower_begin = begin + upper_count;
	auto const* midpoint_node =
			index->find(NodeKind::InverseMidpoint, begin, count);
	auto const* dispatch_node =
			index->find(NodeKind::InverseLowerDispatch, begin, count);
	auto const lower_endpoints =
			index->full_inverse_endpoints(lower_begin, lower_count);
	auto const* output_node =
			omit_output ? nullptr
			            : index->find(NodeKind::InverseOutput, begin, count);
	if (midpoint_node == nullptr || dispatch_node == nullptr ||
	    !lower_endpoints || (!omit_output && output_node == nullptr)) {
		return body_failure_task<ResidentInverseAuxiliary<Scalar>>(
				{.stage = graph::StageId::validation, .index = begin},
				Error::InvalidInput);
	}
	auto upper_problem = prefix(problem, upper_count);
	if (!upper_problem) {
		return body_failure_task<ResidentInverseAuxiliary<Scalar>>(
				{.stage = graph::StageId::validation, .index = begin},
				upper_problem.error());
	}
	// One retained accounting owner covers the original input through Eq. 39.
	// The upper view borrows that lifetime without creating another release path.
	auto source_residence = std::move(problem.residence);
	upper_problem->residence.reset();
	auto midpoint_request = lane_request(*midpoint_node);
	auto output_request =
			omit_output ? std::optional<NlftLaneRequest>{}
			            : std::optional<NlftLaneRequest>{lane_request(*output_node)};
	auto upper = submit_inverse_subtree(
			context, workspace, index, gamma, std::move(*upper_problem), begin, false,
			graph::SemanticNode::nlft_inverse_upper, placement);
	auto const midpoint_id = node_id(*midpoint_node, placement);
	auto const dispatch_id = node_id(*dispatch_node, placement);
	auto const lower_entry_id = node_id(*lower_endpoints->entry, placement);
	auto const terminal_id = omit_output
	                             ? node_id(*lower_endpoints->terminal, placement)
	                             : node_id(*output_node, placement);
	auto const midpoint_slots = checked_slot_product(lower_count, 2U);
	if (!midpoint_slots) {
		return body_failure_task<ResidentInverseAuxiliary<Scalar>>(
				midpoint_id, midpoint_slots.error());
	}
	auto release_source = [source_residence =
	                           std::move(source_residence)]() mutable noexcept {
		source_residence.reset();
	};
	auto midpoint = dataflow_budgeted_workspace_leaf<Executor, Observer, Scalar>(
			context, workspace, midpoint_id,
			graph::SemanticNode::nlft_inverse_midpoint, node_metrics(*midpoint_node),
			std::move(midpoint_request), *midpoint_slots, std::move(upper),
			[problem = std::move(problem), lower_count, upper_count](
					ResidentInverseAuxiliary<Scalar>&& upper_result,
					typename NlftWorkspace<Scalar>::LaneLease& lane,
					std::shared_ptr<CoefficientLease<Scalar>> const& residence) mutable
					-> std::expected<MidpointState<Scalar>, Error> {
				auto source = std::optional<InverseProblem<Scalar>>{std::move(problem)};
				auto upper_eta =
						LaurentCoefficientView<Scalar>::borrowed(upper_result.value.eta);
				auto upper_xi =
						LaurentCoefficientView<Scalar>::borrowed(upper_result.value.xi);
				if (!upper_eta || !upper_xi) {
					return std::unexpected(Error::InvalidInput);
				}
				auto inputs = std::array<LaurentCoefficientView<Scalar>, 4>{
						std::move(*upper_eta), std::move(*upper_xi), source->a_star,
						source->b};
				auto composed =
						compose_inverse_midpoint(lane, inputs, upper_count, lower_count);
				if (!composed) {
					return std::unexpected(composed.error());
				}
				auto lower = make_inverse_problem(std::move(composed->outputs[0]),
				                                  std::move(composed->outputs[1]));
				if (!lower) {
					return std::unexpected(lower.error());
				}
				lower->residence = residence;
				// The moved lower problem now owns Eq. 39's outputs, so retire the
				// original a-star/b storage before lower submission.
				source.reset();
				return MidpointState<Scalar>{.upper = std::move(upper_result),
				                             .lower = std::move(*lower)};
			},
			[](std::shared_ptr<CoefficientLease<Scalar>> residence,
			   MidpointState<Scalar>&& state) noexcept -> MidpointState<Scalar> {
				residence.reset();
				return std::move(state);
			},
			std::move(release_source));
	auto midpoint_task = graph::IndexedNodeTask<MidpointState<Scalar>, Error>{
			midpoint_id, std::move(midpoint)};
	auto continued = graph::dataflow_subgraph(
			context, dispatch_id, graph::SemanticNode::nlft_inverse_lower,
			std::move(midpoint_task),
			[context, workspace, index, gamma, count, lower_begin, lower_entry_id,
			 midpoint_id, output_node, output_request = std::move(output_request),
			 omit_output, placement](MidpointState<Scalar>&& state) mutable
					-> graph::NodeTask<ResidentInverseAuxiliary<Scalar>, Error> {
				if (omit_output) {
					context.observe(graph::GraphEventKind::edge, lower_entry_id,
					                graph::SemanticNode::nlft_inverse_lower,
					                graph::GraphEventOutcome::none, midpoint_id);
					return std::move(
							submit_inverse_subtree(context, workspace, index, gamma,
							                       std::move(state.lower), lower_begin, false,
							                       graph::SemanticNode::nlft_inverse_lower,
							                       placement)
									.task);
				}
				auto upper_for_output =
						std::make_shared<std::optional<ResidentInverseAuxiliary<Scalar>>>(
								std::in_place, std::move(state.upper));
				context.observe(graph::GraphEventKind::edge, lower_entry_id,
				                graph::SemanticNode::nlft_inverse_lower,
				                graph::GraphEventOutcome::none, midpoint_id);
				auto lower = submit_inverse_subtree(
						context, workspace, index, gamma, std::move(state.lower),
						lower_begin, false, graph::SemanticNode::nlft_inverse_lower,
						placement);
				auto const output_slots = checked_slot_product(count, 2U);
				if (!output_slots) {
					upper_for_output->reset();
					return std::move(
							body_failure_task<ResidentInverseAuxiliary<Scalar>>(
									node_id(*output_node, placement), output_slots.error())
									.task);
				}
				auto const output_bytes = coefficient_bytes<Scalar>(*output_slots);
				if (!output_bytes) {
					upper_for_output->reset();
					return std::move(
							body_failure_task<ResidentInverseAuxiliary<Scalar>>(
									node_id(*output_node, placement), output_bytes.error())
									.task);
				}
				auto release_upper = [upper_for_output]() noexcept {
					upper_for_output->reset();
				};
				auto output =
						dataflow_budgeted_workspace_leaf<Executor, Observer, Scalar>(
								context, workspace, node_id(*output_node, placement),
								graph::SemanticNode::nlft_inverse_output,
								node_metrics(*output_node), std::move(*output_request),
								*output_slots, std::move(lower),
								[upper_for_output, count](
										ResidentInverseAuxiliary<Scalar>&& lower_result,
										typename NlftWorkspace<Scalar>::LaneLease& lane,
										std::shared_ptr<CoefficientLease<Scalar>> const&)
										-> std::expected<InverseAuxiliary<Scalar>, Error> {
									auto inputs = std::array<Laurent<Scalar>, 4>{
											std::move((*upper_for_output)->value.eta),
											std::move((*upper_for_output)->value.xi),
											std::move(lower_result.value.xi),
											std::move(lower_result.value.eta)};
									return compose_inverse_output(lane, inputs, count);
								},
								ResidentFinalizer<Scalar, InverseAuxiliary<Scalar>>{
										.retained_bytes = *output_bytes},
								std::move(release_upper));
				return output;
			});
	return {terminal_id, std::move(continued)};
}

struct NlftPublication {
	[[nodiscard]] static constexpr auto quiescence_failure_root(
			graph::NodeId,
			graph::NodeId recorded) noexcept -> graph::NodeId {
		return recorded;
	}

	[[nodiscard]] auto failure(graph::NodeId,
	                           graph::InfrastructureFailure cause) const noexcept
			-> Error {
		return map_infrastructure_failure(cause.kind);
	}

	[[nodiscard]] auto failure(graph::NodeId, Error cause) const noexcept
			-> Error {
		return cause;
	}

	[[nodiscard]] auto failure(graph::IndexedFailure<Error> cause) const noexcept
			-> Error {
		if (auto const* body = cause.body_error(); body != nullptr) {
			return *body;
		}
		return map_infrastructure_failure(cause.infrastructure_error()->kind);
	}

	template <typename Result>
	auto after_drain(Result&) const noexcept -> void {}
};

template <typename Result>
using RootSealState = graph::publication::RootState<Result, NlftPublication>;

template <typename Result>
using PendingRootSeal =
		graph::publication::PendingRootSeal<Result, NlftPublication>;

template <typename Result,
          graph::GraphExecutor Executor,
          graph::GraphObserver Observer>
[[nodiscard]] auto make_root_seal(
		graph::GraphContext<Executor, Observer> const& context,
		graph::NodeId fallback_root) -> PendingRootSeal<Result> {
	static_assert(std::same_as<typename Result::error_type, Error>);
	return graph::publication::make_root_seal<Result>(context, fallback_root,
	                                                  NlftPublication{});
}

using RootContinuationRegistration =
		graph::publication::RootContinuationRegistration;

template <typename Value,
          graph::GraphExecutor Executor,
          graph::GraphObserver Observer,
          typename Registration = RootContinuationRegistration>
auto bind_graph_root(
		graph::GraphContext<Executor, Observer> const&,
		graph::IndexedNodeTask<Value, Error> root,
		std::shared_ptr<RootSealState<std::expected<Value, Error>>> const& state,
		std::shared_ptr<graph::publication::ConstructionGuard> const& construction,
		Registration registration = {}) -> void {
	graph::publication::bind_root(
			std::move(root), state, construction,
			graph::publication::ValueProjection<Value, Error>{},
			std::move(registration));
}

template <NlftFftScalar Scalar, typename Value>
struct ResidentRootProjection final : graph::publication::NoRootRelease {
	[[nodiscard]] auto operator()(ResidentValue<Scalar, Value> ready) const
			-> std::expected<Value, Error> {
		// The residence owner dies here, before the common binder records success.
		return std::move(ready.value);
	}
};

template <NlftFftScalar Scalar,
          typename Value,
          graph::GraphExecutor Executor,
          graph::GraphObserver Observer>
auto bind_graph_root(
		graph::GraphContext<Executor, Observer> const&,
		graph::IndexedNodeTask<ResidentValue<Scalar, Value>, Error> root,
		std::shared_ptr<RootSealState<std::expected<Value, Error>>> const& state,
		std::shared_ptr<graph::publication::ConstructionGuard> const& construction)
		-> void {
	graph::publication::bind_root(std::move(root), state, construction,
	                              ResidentRootProjection<Scalar, Value>{});
}

template <NlftFftScalar Scalar>
struct InverseRootProjection final {
	std::shared_ptr<std::vector<Scalar>> gamma;

	[[nodiscard]] auto operator()(ResidentInverseAuxiliary<Scalar> ready) const
			-> InverseResult<Scalar> {
		auto factorization =
				Factorization<Scalar>{.reflection_coefficients = std::move(*gamma),
				                      .xi = std::move(ready.value.xi),
				                      .eta = std::move(ready.value.eta)};
		if (!finite_inverse_state(factorization)) {
			return std::unexpected(Error::InvalidInput);
		}
		return factorization;
	}

	auto release() noexcept -> void {
		// Moving the vector alone does not release its aliasing accounting owner.
		gamma.reset();
	}
};

template <NlftFftScalar Scalar,
          graph::GraphExecutor Executor,
          graph::GraphObserver Observer>
auto bind_inverse_root(
		graph::GraphContext<Executor, Observer> const&,
		graph::IndexedNodeTask<ResidentInverseAuxiliary<Scalar>, Error> root,
		std::shared_ptr<std::vector<Scalar>> gamma,
		std::shared_ptr<RootSealState<InverseResult<Scalar>>> const& state,
		std::shared_ptr<graph::publication::ConstructionGuard> const& construction)
		-> void {
	graph::publication::bind_root(
			std::move(root), state, construction,
			InverseRootProjection<Scalar>{.gamma = std::move(gamma)});
}

template <typename Value,
          graph::GraphExecutor Executor,
          graph::GraphObserver Observer>
[[nodiscard]] auto project_graph_root(
		graph::GraphContext<Executor, Observer> const& context,
		graph::IndexedNodeTask<Value, Error> root)
		-> hpx::future<std::expected<Value, Error>> {
	using Result = std::expected<Value, Error>;
	auto const root_node = root.node;
	auto seal = make_root_seal<Result>(context, root_node);
	try {
		bind_graph_root(context, std::move(root), seal.state, seal.construction);
	} catch (...) {
		seal.record_failure(root_node, map_current_exception());
	}
	return std::move(seal.public_result);
}

template <NlftFftScalar Scalar,
          typename Value,
          graph::GraphExecutor Executor,
          graph::GraphObserver Observer>
[[nodiscard]] auto project_graph_root(
		graph::GraphContext<Executor, Observer> const& context,
		graph::IndexedNodeTask<ResidentValue<Scalar, Value>, Error> root)
		-> hpx::future<std::expected<Value, Error>> {
	using Result = std::expected<Value, Error>;
	auto const root_node = root.node;
	auto seal = make_root_seal<Result>(context, root_node);
	try {
		bind_graph_root(context, std::move(root), seal.state, seal.construction);
	} catch (...) {
		seal.record_failure(root_node, map_current_exception());
	}
	return std::move(seal.public_result);
}

template <NlftFftScalar Scalar,
          graph::GraphExecutor Executor,
          graph::GraphObserver Observer>
[[nodiscard]] auto project_inverse_root(
		graph::GraphContext<Executor, Observer> const& context,
		graph::IndexedNodeTask<ResidentInverseAuxiliary<Scalar>, Error> root,
		std::shared_ptr<std::vector<Scalar>> gamma)
		-> hpx::future<InverseResult<Scalar>> {
	auto const root_node = root.node;
	auto seal = make_root_seal<InverseResult<Scalar>>(context, root_node);
	try {
		bind_inverse_root(context, std::move(root), std::move(gamma), seal.state,
		                  seal.construction);
	} catch (...) {
		seal.record_failure(root_node, map_current_exception());
	}
	return std::move(seal.public_result);
}

template <NlftFftScalar Scalar>
struct ForwardGraphSubmission final {
	graph::IndexedNodeTask<ResidentValue<Scalar, ScatteringPair<Scalar>>, Error>
			root;
	NlftPlan plan;
	std::shared_ptr<NlftWorkspace<Scalar>> workspace;
};

template <NlftFftScalar Scalar>
struct InverseGraphSubmission final {
	graph::IndexedNodeTask<ResidentInverseAuxiliary<Scalar>, Error> root;
	NlftPlan plan;
	std::shared_ptr<NlftWorkspace<Scalar>> workspace;
	std::shared_ptr<std::vector<Scalar>> reflection_coefficients;
};

template <graph::GraphExecutor Executor,
          graph::GraphObserver Observer,
          NlftFftScalar Scalar>
[[nodiscard]] QSP_UTILS_EXPORT auto submit_forward_graph(
		graph::GraphContext<Executor, Observer> const& context,
		NlftPlan plan,
		std::shared_ptr<std::vector<Scalar> const> reflection_coefficients,
		std::size_t source_slots,
		int offset,
		PlanNodePlacement placement)
		-> std::expected<ForwardGraphSubmission<Scalar>, Error> {
	if (plan.operation() != PlanOperation::Forward ||
	    reflection_coefficients == nullptr ||
	    plan.coefficient_count() != reflection_coefficients->size() ||
	    source_slots < reflection_coefficients->size() ||
	    plan.b_support().first != offset || !placement.admits(plan)) {
		return std::unexpected(Error::InvalidInput);
	}
	auto workspace = make_workspace<Scalar>(plan, context.environment());
	if (!workspace) {
		return std::unexpected(workspace.error());
	}
	auto source_residence = reserve_coefficient_slots(*workspace, source_slots);
	if (!source_residence) {
		return std::unexpected(source_residence.error());
	}
	auto source = std::make_shared<ForwardCoefficientSource<Scalar> const>(
			ForwardCoefficientSource<Scalar>{
					.residence = std::move(*source_residence),
					.coefficients = std::move(reflection_coefficients)});
	auto const index = PlanNodeIndex::create(plan.nodes());
	auto root =
			submit_forward_subtree(context, *workspace, index, source, 0,
			                       source->coefficients->size(), placement, offset);
	return ForwardGraphSubmission<Scalar>{.root = std::move(root),
	                                      .plan = std::move(plan),
	                                      .workspace = std::move(*workspace)};
}

template <graph::GraphExecutor Executor,
          graph::GraphObserver Observer,
          NlftFftScalar Scalar>
[[nodiscard]] QSP_UTILS_EXPORT auto submit_forward_graph(
		graph::GraphContext<Executor, Observer> const& context,
		NlftPlan plan,
		std::shared_ptr<std::vector<Scalar> const> reflection_coefficients,
		std::size_t source_slots,
		int offset) -> std::expected<ForwardGraphSubmission<Scalar>, Error> {
	auto placement = PlanNodePlacement::create(plan);
	if (!placement) {
		return std::unexpected(placement.error());
	}
	return submit_forward_graph(context, std::move(plan),
	                            std::move(reflection_coefficients), source_slots,
	                            offset, std::move(*placement));
}

template <graph::GraphExecutor Executor,
          graph::GraphObserver Observer,
          NlftFftScalar Scalar>
[[nodiscard]] QSP_UTILS_EXPORT auto submit_forward_graph(
		graph::GraphContext<Executor, Observer> const& context,
		NlftPlan plan,
		std::vector<Scalar> reflection_coefficients,
		int offset,
		PlanNodePlacement placement)
		-> std::expected<ForwardGraphSubmission<Scalar>, Error> {
	auto coefficients = std::make_shared<std::vector<Scalar> const>(
			std::move(reflection_coefficients));
	auto const source_slots = coefficients->capacity();
	return submit_forward_graph(context, std::move(plan), std::move(coefficients),
	                            source_slots, offset, std::move(placement));
}

template <graph::GraphExecutor Executor,
          graph::GraphObserver Observer,
          NlftFftScalar Scalar>
[[nodiscard]] QSP_UTILS_EXPORT auto submit_forward_graph(
		graph::GraphContext<Executor, Observer> const& context,
		NlftPlan plan,
		std::vector<Scalar> reflection_coefficients,
		int offset) -> std::expected<ForwardGraphSubmission<Scalar>, Error> {
	auto placement = PlanNodePlacement::create(plan);
	if (!placement) {
		return std::unexpected(placement.error());
	}
	return submit_forward_graph(context, std::move(plan),
	                            std::move(reflection_coefficients), offset,
	                            std::move(*placement));
}

template <graph::GraphExecutor Executor,
          graph::GraphObserver Observer,
          NlftFftScalar Scalar>
[[nodiscard]] QSP_UTILS_EXPORT auto submit_inverse_graph(
		graph::GraphContext<Executor, Observer> const& context,
		NlftPlan plan,
		InverseProblem<Scalar> problem,
		bool omit_output,
		PlanNodePlacement placement)
		-> std::expected<InverseGraphSubmission<Scalar>, Error> {
	auto const expected_operation =
			omit_output ? PlanOperation::Gamma : PlanOperation::Inverse;
	if (plan.operation() != expected_operation ||
	    problem.a_star.size() != problem.b.size() || problem.a_star.size() == 0 ||
	    plan.coefficient_count() != problem.a_star.size() ||
	    problem.a_star.allocated_range() !=
	        std::pair{0, static_cast<int>(problem.a_star.size() - 1U)} ||
	    problem.b.allocated_range() != problem.a_star.allocated_range() ||
	    !placement.admits(plan)) {
		return std::unexpected(Error::InvalidInput);
	}
	auto workspace = make_workspace<Scalar>(plan, context.environment());
	if (!workspace) {
		return std::unexpected(workspace.error());
	}
	auto input_residence =
			reserve_pair_coefficients(*workspace, problem.a_star.size());
	if (!input_residence) {
		return std::unexpected(input_residence.error());
	}
	problem.residence =
			std::make_shared<CoefficientLease<Scalar>>(std::move(*input_residence));
	auto index = std::make_shared<PlanNodeIndex const>(
			PlanNodeIndex::create(plan.nodes()));
	auto gamma_residence =
			reserve_coefficient_slots(*workspace, plan.coefficient_count());
	if (!gamma_residence) {
		return std::unexpected(gamma_residence.error());
	}
	auto gamma = std::vector<Scalar>(plan.coefficient_count());
	auto gamma_owner = std::make_shared<GammaStorage<Scalar>>(
			GammaStorage<Scalar>{.residence = std::move(*gamma_residence),
			                     .coefficients = std::move(gamma)});
	auto reflection_coefficients = std::shared_ptr<std::vector<Scalar>>{
			gamma_owner, std::addressof(gamma_owner->coefficients)};
	auto root = submit_inverse_subtree(
			context, *workspace, index, reflection_coefficients, std::move(problem),
			0, omit_output, graph::SemanticNode::nlft_inverse_upper, placement);
	return InverseGraphSubmission<Scalar>{
			.root = std::move(root),
			.plan = std::move(plan),
			.workspace = std::move(*workspace),
			.reflection_coefficients = std::move(reflection_coefficients)};
}

template <graph::GraphExecutor Executor,
          graph::GraphObserver Observer,
          NlftFftScalar Scalar>
[[nodiscard]] QSP_UTILS_EXPORT auto submit_inverse_graph(
		graph::GraphContext<Executor, Observer> const& context,
		NlftPlan plan,
		InverseProblem<Scalar> problem,
		bool omit_output = false)
		-> std::expected<InverseGraphSubmission<Scalar>, Error> {
	auto placement = PlanNodePlacement::create(plan);
	if (!placement) {
		return std::unexpected(placement.error());
	}
	return submit_inverse_graph(context, std::move(plan), std::move(problem),
	                            omit_output, std::move(*placement));
}

template <graph::GraphExecutor Executor,
          graph::GraphObserver Observer,
          NlftFftScalar Scalar>
[[nodiscard]] QSP_UTILS_EXPORT auto submit_inverse_graph(
		graph::GraphContext<Executor, Observer> const& context,
		NlftPlan plan,
		Laurent<Scalar> a,
		Laurent<Scalar> b,
		bool omit_output,
		PlanNodePlacement placement)
		-> std::expected<InverseGraphSubmission<Scalar>, Error> {
	if (a.size() != b.size() || a.size() <= 0 ||
	    plan.coefficient_count() != static_cast<std::size_t>(a.size()) ||
	    plan.a_support() !=
	        Support{a.allocated_range().first, a.allocated_range().second} ||
	    plan.b_support() !=
	        Support{b.allocated_range().first, b.allocated_range().second}) {
		return std::unexpected(Error::InvalidInput);
	}
	auto a_star = conjugate_owned(std::move(a));
	if (!a_star) {
		return std::unexpected(a_star.error());
	}
	auto problem = make_inverse_problem(std::move(*a_star), std::move(b));
	if (!problem) {
		return std::unexpected(problem.error());
	}
	return submit_inverse_graph(context, std::move(plan), std::move(*problem),
	                            omit_output, std::move(placement));
}

template <graph::GraphExecutor Executor,
          graph::GraphObserver Observer,
          NlftFftScalar Scalar>
[[nodiscard]] QSP_UTILS_EXPORT auto submit_inverse_graph(
		graph::GraphContext<Executor, Observer> const& context,
		NlftPlan plan,
		Laurent<Scalar> a,
		Laurent<Scalar> b,
		bool omit_output = false)
		-> std::expected<InverseGraphSubmission<Scalar>, Error> {
	auto placement = PlanNodePlacement::create(plan);
	if (!placement) {
		return std::unexpected(placement.error());
	}
	return submit_inverse_graph(context, std::move(plan), std::move(a),
	                            std::move(b), omit_output, std::move(*placement));
}

template <graph::GraphExecutor Executor>
[[nodiscard]] auto executor_worker_count(Executor const& executor) noexcept
		-> std::size_t {
	if constexpr (std::same_as<Executor, graph::ScheduledExecutor>) {
		return std::max(std::size_t{1},
		                executor.sched().get_thread_pool()->get_os_thread_count());
	}
	return 1;
}

}  // namespace nlft_graph_implementation

}  // namespace qsp_tools::nlft::details
/** @endcond */

/** @cond INTERNAL */
#define QUEST_QSVT_NLFT_DECLARE_ALIASES 1
#ifndef QUEST_QSVT_NLFT_DEFINING_KERNELS
#define QUEST_QSVT_NLFT_KERNELS(Scalar)                                       \
	extern template auto conjugate_owned<Scalar>(Laurent<Scalar>)               \
			-> std::expected<Laurent<Scalar>, Error>;                               \
	extern template auto make_inverse_problem<Scalar>(Laurent<Scalar>,          \
	                                                  Laurent<Scalar>)          \
			-> std::expected<InverseProblem<Scalar>, Error>;                        \
	extern template auto borrow_inverse_problem_rebased<Scalar>(                \
			Laurent<Scalar> const&, Laurent<Scalar> const&)                         \
			-> std::expected<InverseProblem<Scalar>, Error>;
#endif
#ifndef QUEST_QSVT_NLFT_DEFINING_SUBTREE_FWD
#define QUEST_QSVT_NLFT_SUBTREE_FWD(Exec, Obs, Scalar)                        \
	extern template auto submit_forward_subtree<Exec, Obs, Scalar>(             \
			graph::GraphContext<Exec, Obs> const&,                                  \
			std::shared_ptr<NlftWorkspace<Scalar>> const&,                          \
			PlanNodeIndex const&,                                                   \
			std::shared_ptr<ForwardCoefficientSource<Scalar> const> const&,         \
			std::size_t,                                                            \
			std::size_t,                                                            \
			PlanNodePlacement const&,                                               \
			std::optional<int>)                                                     \
			-> graph::IndexedNodeTask<ResidentValue<Scalar, ScatteringPair<Scalar>>, \
			                          Error>;
#endif
#ifndef QUEST_QSVT_NLFT_DEFINING_SUBTREE_INV
#define QUEST_QSVT_NLFT_SUBTREE_INV(Exec, Obs, Scalar)                        \
	extern template auto submit_inverse_subtree<Exec, Obs, Scalar>(             \
			graph::GraphContext<Exec, Obs> const&,                                  \
			std::shared_ptr<NlftWorkspace<Scalar>> const&,                          \
			std::shared_ptr<PlanNodeIndex const> const&,                            \
			std::shared_ptr<std::vector<Scalar>> const&,                            \
			InverseProblem<Scalar>,                                                 \
			std::size_t,                                                            \
			bool,                                                                   \
			graph::SemanticNode,                                                    \
			PlanNodePlacement const&)                                               \
			-> graph::IndexedNodeTask<ResidentInverseAuxiliary<Scalar>, Error>;
#endif
#ifndef QUEST_QSVT_NLFT_DEFINING_GRAPH_FWD
#define QUEST_QSVT_NLFT_GRAPH_FWD(Exec, Obs, Scalar)                          \
	extern template auto submit_forward_graph<Exec, Obs, Scalar>(               \
			graph::GraphContext<Exec, Obs> const&,                                  \
			NlftPlan,                                                               \
			std::shared_ptr<std::vector<Scalar> const>,                             \
			std::size_t,                                                            \
			int,                                                                    \
			PlanNodePlacement) -> std::expected<ForwardGraphSubmission<Scalar>, Error>; \
	extern template auto submit_forward_graph<Exec, Obs, Scalar>(               \
			graph::GraphContext<Exec, Obs> const&,                                  \
			NlftPlan,                                                               \
			std::shared_ptr<std::vector<Scalar> const>,                             \
			std::size_t,                                                            \
			int) -> std::expected<ForwardGraphSubmission<Scalar>, Error>;           \
	extern template auto submit_forward_graph<Exec, Obs, Scalar>(               \
			graph::GraphContext<Exec, Obs> const&,                                  \
			NlftPlan,                                                               \
			std::vector<Scalar>,                                                    \
			int,                                                                    \
			PlanNodePlacement) -> std::expected<ForwardGraphSubmission<Scalar>, Error>; \
	extern template auto submit_forward_graph<Exec, Obs, Scalar>(               \
			graph::GraphContext<Exec, Obs> const&,                                  \
			NlftPlan,                                                               \
			std::vector<Scalar>,                                                    \
			int) -> std::expected<ForwardGraphSubmission<Scalar>, Error>;
#endif
#ifndef QUEST_QSVT_NLFT_DEFINING_GRAPH_INV
#define QUEST_QSVT_NLFT_GRAPH_INV(Exec, Obs, Scalar)                          \
	extern template auto submit_inverse_graph<Exec, Obs, Scalar>(               \
			graph::GraphContext<Exec, Obs> const&,                                  \
			NlftPlan,                                                               \
			InverseProblem<Scalar>,                                                 \
			bool,                                                                   \
			PlanNodePlacement) -> std::expected<InverseGraphSubmission<Scalar>, Error>; \
	extern template auto submit_inverse_graph<Exec, Obs, Scalar>(               \
			graph::GraphContext<Exec, Obs> const&,                                  \
			NlftPlan,                                                               \
			InverseProblem<Scalar>,                                                 \
			bool) -> std::expected<InverseGraphSubmission<Scalar>, Error>;          \
	extern template auto submit_inverse_graph<Exec, Obs, Scalar>(               \
			graph::GraphContext<Exec, Obs> const&,                                  \
			NlftPlan,                                                               \
			Laurent<Scalar>,                                                        \
			Laurent<Scalar>,                                                        \
			bool,                                                                   \
			PlanNodePlacement) -> std::expected<InverseGraphSubmission<Scalar>, Error>; \
	extern template auto submit_inverse_graph<Exec, Obs, Scalar>(               \
			graph::GraphContext<Exec, Obs> const&,                                  \
			NlftPlan,                                                               \
			Laurent<Scalar>,                                                        \
			Laurent<Scalar>,                                                        \
			bool) -> std::expected<InverseGraphSubmission<Scalar>, Error>;
#endif
#include "detail/nlft_instantiations.inc"
#undef QUEST_QSVT_NLFT_DECLARE_ALIASES
#undef QUEST_QSVT_NLFT_KERNELS
#undef QUEST_QSVT_NLFT_SUBTREE_FWD
#undef QUEST_QSVT_NLFT_SUBTREE_INV
#undef QUEST_QSVT_NLFT_GRAPH_FWD
#undef QUEST_QSVT_NLFT_GRAPH_INV
/** @endcond */

namespace qsp_tools::nlft {

/** @cond INTERNAL */
namespace details::nlft_graph_implementation {

template <graph::GraphExecutor Executor, NlftFftScalar Scalar>
[[nodiscard]] QSP_UTILS_EXPORT auto submit_planned_forward_root(
		Executor executor,
		NlftPlan plan,
		std::shared_ptr<std::vector<Scalar> const> reflection_coefficients,
		std::size_t source_slots,
		int offset) -> hpx::future<ForwardResult<Scalar>> {
	using Result = ForwardResult<Scalar>;
	auto const root = graph::RootDescriptor{
			.domain = std::uint64_t{0x4e4c4654465744ULL},
			.instance = reflection_coefficients->size(),
			.attempt = 0,
			.route = static_cast<std::uint64_t>(static_cast<std::int64_t>(offset))};
	auto const workers = executor_worker_count(executor);
	auto context = graph::make_graph_context(
			std::move(executor), root, workers, workers,
			graph::GraphOptions{.transient_workspace_capacity = 0});
	if (!context) {
		return hpx::make_ready_future(Result{
				std::unexpected(map_infrastructure_failure(context.error().kind))});
	}
	auto const validation =
			graph::NodeId{.stage = graph::StageId::validation, .index = 0};
	auto seal = make_root_seal<Result>(*context, validation);
	auto failure_root = validation;
	try {
		auto submitted = submit_forward_graph(*context, std::move(plan),
		                                      std::move(reflection_coefficients),
		                                      source_slots, offset);
		if (!submitted) {
			seal.record_failure(validation, submitted.error(),
			                    graph::GraphEventOutcome::body_failure);
			return std::move(seal.public_result);
		}
		failure_root = submitted->root.node;
		bind_graph_root(*context, std::move(submitted->root), seal.state,
		                seal.construction);
	} catch (...) {
		seal.record_failure(failure_root, map_current_exception(),
		                    graph::GraphEventOutcome::infrastructure_failure);
	}
	return std::move(seal.public_result);
}

template <graph::GraphExecutor Executor, NlftFftScalar Scalar>
[[nodiscard]] QSP_UTILS_EXPORT auto submit_planned_inverse_root(
		Executor executor,
		NlftPlan plan,
		InverseProblem<Scalar> problem)
		-> hpx::future<InverseResult<Scalar>> {
	using Result = InverseResult<Scalar>;
	auto const root = graph::RootDescriptor{
			.domain = std::uint64_t{0x4e4c4654494e56ULL},
			.instance = plan.coefficient_count(),
			.attempt = 0,
			.route = static_cast<std::uint64_t>(
					static_cast<std::int64_t>(plan.b_support().first))};
	auto const workers = executor_worker_count(executor);
	auto context = graph::make_graph_context(
			std::move(executor), root, workers, workers,
			graph::GraphOptions{.transient_workspace_capacity = 0});
	if (!context) {
		return hpx::make_ready_future(Result{
				std::unexpected(map_infrastructure_failure(context.error().kind))});
	}
	auto const validation =
			graph::NodeId{.stage = graph::StageId::validation, .index = 0};
	auto seal = make_root_seal<Result>(*context, validation);
	auto failure_root = validation;
	try {
		auto submitted =
				submit_inverse_graph(*context, std::move(plan), std::move(problem));
		if (!submitted) {
			seal.record_failure(validation, submitted.error(),
			                    graph::GraphEventOutcome::body_failure);
			return std::move(seal.public_result);
		}
		failure_root = submitted->root.node;
		bind_inverse_root(*context, std::move(submitted->root),
		                  std::move(submitted->reflection_coefficients), seal.state,
		                  seal.construction);
	} catch (...) {
		seal.record_failure(failure_root, map_current_exception(),
		                    graph::GraphEventOutcome::infrastructure_failure);
	}
	return std::move(seal.public_result);
}

}  // namespace details::nlft_graph_implementation
/** @endcond */

/**
 * Submit one owned forward NLFT to a caller-owned executor.
 *
 * A scheduled executor must remain valid until the returned future is ready.
 */
template <details::graph::GraphExecutor Executor, details::NlftFftScalar Scalar>
[[nodiscard]] QSP_UTILS_EXPORT auto submit_forward_transform(
		Executor executor,
		std::vector<Scalar> reflection_coefficients,
		int offset = 0,
		Options options = {}) -> hpx::future<ForwardResult<Scalar>> {
	using namespace details::nlft_graph_implementation;
	using Result = ForwardResult<Scalar>;
	return protect_async_root<Result>(
			[executor = std::move(executor),
			 reflection_coefficients = std::move(reflection_coefficients), offset,
			 options]() mutable -> hpx::future<Result> {
				if (reflection_coefficients.empty() ||
				    reflection_coefficients.size() >
				        static_cast<std::size_t>(std::numeric_limits<int>::max()) ||
				    !std::ranges::all_of(reflection_coefficients,
				                         details::finite_scalar<Scalar>)) {
					return hpx::make_ready_future(
							Result{std::unexpected(Error::InvalidInput)});
				}
				auto coefficients = std::make_shared<std::vector<Scalar> const>(
						std::move(reflection_coefficients));
				auto plan = details::make_forward_plan(
						coefficients->size(), offset, sizeof(Scalar),
						{.max_work = options.max_work,
						 .max_resident_bytes = options.max_resident_bytes},
						coefficients->capacity());
				if (!plan) {
					return hpx::make_ready_future(
							Result{std::unexpected(map_plan_failure(plan.error()))});
				}
				auto const source_slots = coefficients->capacity();
				return submit_planned_forward_root(
						std::move(executor), std::move(*plan), std::move(coefficients),
						source_slots, offset);
			});
}

/**
 * Submit one owned inverse NLFT to a caller-owned executor.
 *
 * A scheduled executor must remain valid until the returned future is ready.
 */
template <details::graph::GraphExecutor Executor, details::NlftFftScalar Scalar>
[[nodiscard]] QSP_UTILS_EXPORT auto submit_inverse_transform(
		Executor executor,
		Laurent<Scalar> a,
		Laurent<Scalar> b,
		Options options = {})
		-> hpx::future<InverseResult<Scalar>> {
	using namespace details::nlft_graph_implementation;
	using Result = InverseResult<Scalar>;
	return protect_async_root<Result>([executor = std::move(executor),
	                                   a = std::move(a), b = std::move(b),
	                                   options]() mutable -> hpx::future<Result> {
		if (a.size() != b.size()) {
			return hpx::make_ready_future(
					Result{std::unexpected(Error::SizeMismatch)});
		}
		if (a.size() <= 0 || !details::finite_polynomial(a) ||
		    !details::finite_polynomial(b)) {
			return hpx::make_ready_future(
					Result{std::unexpected(Error::InvalidInput)});
		}
		auto const count = static_cast<std::size_t>(a.size());
		auto plan = details::make_inverse_plan(
				count, a.offset(), b.offset(), sizeof(Scalar),
				{.max_work = options.max_work,
				 .max_resident_bytes = options.max_resident_bytes});
		if (!plan) {
			return hpx::make_ready_future(
					Result{std::unexpected(map_plan_failure(plan.error()))});
		}
		auto a_star = details::conjugate_owned(std::move(a));
		if (!a_star) {
			return hpx::make_ready_future(Result{std::unexpected(a_star.error())});
		}
		auto problem =
				details::make_inverse_problem(std::move(*a_star), std::move(b));
		if (!problem) {
			return hpx::make_ready_future(Result{std::unexpected(problem.error())});
		}
		return submit_planned_inverse_root(std::move(executor), std::move(*plan),
		                                   std::move(*problem));
	});
}

template <details::graph::GraphExecutor Executor, details::NlftFftScalar Scalar>
[[nodiscard]] QSP_UTILS_EXPORT auto forward_transform(
		Executor executor,
		std::vector<Scalar> reflection_coefficients,
		int offset = 0,
		Options options = {}) -> hpx::future<ForwardResult<Scalar>> {
	return submit_forward_transform(
			std::move(executor), std::move(reflection_coefficients), offset, options);
}

template <details::graph::GraphExecutor Executor, details::NlftFftScalar Scalar>
[[nodiscard]] QSP_UTILS_EXPORT auto inverse_transform(Executor executor,
                                                      Laurent<Scalar> a,
                                                      Laurent<Scalar> b,
                                                      Options options = {})
		-> hpx::future<InverseResult<Scalar>> {
	return submit_inverse_transform(std::move(executor), std::move(a),
	                                std::move(b), options);
}

template <details::NlftFftScalar Scalar>
[[nodiscard]] QSP_UTILS_EXPORT auto forward_transform(
		std::vector<Scalar> const& reflection_coefficients,
		int offset = 0) -> ForwardResult<Scalar> {
	return details::translate_resource_exceptions([&]() -> ForwardResult<Scalar> {
		using namespace details::nlft_graph_implementation;
		using Result = ForwardResult<Scalar>;
		if (reflection_coefficients.empty() ||
		    reflection_coefficients.size() >
		        static_cast<std::size_t>(std::numeric_limits<int>::max()) ||
		    !std::ranges::all_of(reflection_coefficients,
		                         details::finite_scalar<Scalar>)) {
			return std::unexpected(Error::InvalidInput);
		}
		auto plan = details::make_forward_plan(reflection_coefficients.size(),
		                                       offset, sizeof(Scalar));
		if (!plan) {
			return std::unexpected(map_plan_failure(plan.error()));
		}
		auto coefficients = borrow_reflection_coefficients(reflection_coefficients);
		return protect_async_root<Result>([&]() mutable {
						 return submit_planned_forward_root(
								 hpx::execution::sequenced_executor{}, std::move(*plan),
								 std::move(coefficients), reflection_coefficients.size(),
								 offset);
					 })
		    .get();
	});
}

template <details::NlftFftScalar Scalar>
[[nodiscard]] QSP_UTILS_EXPORT auto inverse_transform(Laurent<Scalar> const& a,
                                                      Laurent<Scalar> const& b)
		-> InverseResult<Scalar> {
	return details::translate_resource_exceptions([&]() -> InverseResult<Scalar> {
		using namespace details::nlft_graph_implementation;
		using Result = InverseResult<Scalar>;
		if (a.size() != b.size()) {
			return std::unexpected(Error::SizeMismatch);
		}
		if (a.size() <= 0 || !details::finite_polynomial(a) ||
		    !details::finite_polynomial(b)) {
			return std::unexpected(Error::InvalidInput);
		}
		auto plan =
				details::make_inverse_plan(static_cast<std::size_t>(a.size()),
				                           a.offset(), b.offset(), sizeof(Scalar));
		if (!plan) {
			return std::unexpected(map_plan_failure(plan.error()));
		}
		auto a_star = a.conjugate();
		auto problem = details::borrow_inverse_problem_rebased(a_star, b);
		if (!problem) {
			return std::unexpected(problem.error());
		}
		return protect_async_root<Result>([&]() mutable {
						 return submit_planned_inverse_root(
								 hpx::execution::sequenced_executor{}, std::move(*plan),
								 std::move(*problem));
					 })
		    .get();
	});
}

}  // namespace qsp_tools::nlft

/** @cond INTERNAL */
#ifndef QUEST_QSVT_NLFT_DEFINING_ENTRY_FWD
#define QUEST_QSVT_NLFT_ROOT_FWD(Exec, Scalar)                                \
	extern template auto submit_planned_forward_root<Exec, Scalar>(             \
			Exec,                                                                   \
			NlftPlan,                                                               \
			std::shared_ptr<std::vector<Scalar> const>,                             \
			std::size_t,                                                            \
			int) -> hpx::future<ForwardResult<Scalar>>;
#define QUEST_QSVT_NLFT_ENTRY_FWD(Exec, Scalar)                               \
	extern template auto submit_forward_transform<Exec, Scalar>(                \
			Exec, std::vector<Scalar>, int, Options)                                \
			-> hpx::future<ForwardResult<Scalar>>;                                  \
	extern template auto forward_transform<Exec, Scalar>(                       \
			Exec, std::vector<Scalar>, int, Options)                                \
			-> hpx::future<ForwardResult<Scalar>>;
#endif
#ifndef QUEST_QSVT_NLFT_DEFINING_ENTRY_INV
#define QUEST_QSVT_NLFT_ROOT_INV(Exec, Scalar)                                \
	extern template auto submit_planned_inverse_root<Exec, Scalar>(             \
			Exec, NlftPlan, InverseProblem<Scalar>)                                 \
			-> hpx::future<InverseResult<Scalar>>;
#define QUEST_QSVT_NLFT_ENTRY_INV(Exec, Scalar)                               \
	extern template auto submit_inverse_transform<Exec, Scalar>(                \
			Exec, Laurent<Scalar>, Laurent<Scalar>, Options)                        \
			-> hpx::future<InverseResult<Scalar>>;                                  \
	extern template auto inverse_transform<Exec, Scalar>(                       \
			Exec, Laurent<Scalar>, Laurent<Scalar>, Options)                        \
			-> hpx::future<InverseResult<Scalar>>;
#endif
#include "detail/nlft_instantiations.inc"
#undef QUEST_QSVT_NLFT_ROOT_FWD
#undef QUEST_QSVT_NLFT_ENTRY_FWD
#undef QUEST_QSVT_NLFT_ROOT_INV
#undef QUEST_QSVT_NLFT_ENTRY_INV
namespace qsp_tools::nlft {
#ifndef QUEST_QSVT_NLFT_DEFINING_ENTRY_FWD
extern template auto forward_transform<details::instantiations::ComplexDouble>(
		std::vector<details::instantiations::ComplexDouble> const&, int)
		-> ForwardResult<details::instantiations::ComplexDouble>;
#endif
#ifndef QUEST_QSVT_NLFT_DEFINING_ENTRY_INV
extern template auto inverse_transform<details::instantiations::ComplexDouble>(
		Laurent<details::instantiations::ComplexDouble> const&,
		Laurent<details::instantiations::ComplexDouble> const&)
		-> InverseResult<details::instantiations::ComplexDouble>;
#endif
}  // namespace qsp_tools::nlft
/** @endcond */
