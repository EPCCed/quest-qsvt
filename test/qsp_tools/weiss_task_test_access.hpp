#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <new>
#include <stdexcept>
#include <utility>

#include "weiss.hpp"

namespace qsp_tools::weiss::task_fixture {

enum class Event : std::size_t {
	InterpolationValidation = details::interpolation_validation_stage,
	InterpolationDemodulation = details::interpolation_demodulation_stage,
	Logarithm = details::logarithm_stage,
	Exponential = details::exponential_stage,
	ResidualCoefficient = details::residual_coefficient_stage,
	ResidualRounding,
};

enum class Failure : std::uint8_t {
	None,
	BadAlloc,
	LengthError,
	NonFiniteInput,
	NumericalInstability,
	DirectedRoundingFailure,
	OutwardArithmeticFailure,
};

using Hook = Failure (*)(Event, std::size_t) noexcept;
inline auto active_hook = std::atomic<Hook>{nullptr};

inline auto set_hook(Hook hook) noexcept -> void {
	active_hook.store(hook, std::memory_order_release);
}

template <bool Tasking>
struct ExecutionPolicy {
	[[nodiscard]] static constexpr auto pointwise_route_is_tasked(
			std::size_t) noexcept -> bool {
		return Tasking;
	}

	[[nodiscard]] static constexpr auto residual_route_is_tasked(
			std::size_t) noexcept -> bool {
		return Tasking;
	}

	template <std::size_t Stage, typename Result, typename Operation>
	static auto capture(Result& slot,
	                    std::size_t index,
	                    Operation&& operation) noexcept -> void {
		try {
			auto const hook = active_hook.load(std::memory_order_acquire);
			auto const failure = hook == nullptr
			                         ? Failure::None
			                         : hook(static_cast<Event>(Stage), index);
			switch (failure) {
				case Failure::None:
					break;
				case Failure::BadAlloc:
					throw std::bad_alloc{};
				case Failure::LengthError:
					throw std::length_error{"injected Weiss length error"};
				case Failure::NonFiniteInput:
					slot = std::unexpected(WeissError::NonFiniteInput);
					return;
				case Failure::NumericalInstability:
					slot = std::unexpected(WeissError::NumericalInstability);
					return;
				case Failure::DirectedRoundingFailure:
					slot = std::unexpected(WeissError::DirectedRoundingFailure);
					return;
				case Failure::OutwardArithmeticFailure:
					slot = std::unexpected(WeissError::OutwardArithmeticFailure);
					return;
			}
			slot = std::invoke(std::forward<Operation>(operation));
		} catch (std::bad_alloc const&) {
			slot = std::unexpected(WeissError::AllocationFailure);
		} catch (std::length_error const&) {
			slot = std::unexpected(WeissError::ResourceOverflow);
		}
	}

	template <std::size_t>
	static auto interval_guard_ready(std::size_t index) noexcept -> void {
		auto const hook = active_hook.load(std::memory_order_acquire);
		if (hook != nullptr) {
			static_cast<void>(hook(Event::ResidualRounding, index));
		}
	}
};

template <bool Tasking>
struct ProductionCaptureExecutionPolicy {
	[[nodiscard]] static constexpr auto pointwise_route_is_tasked(
			std::size_t) noexcept -> bool {
		return Tasking;
	}

	template <std::size_t Stage, typename Result, typename Operation>
	static auto capture(Result& slot,
	                    std::size_t index,
	                    Operation&& operation) noexcept -> void {
		auto injected_operation = [&]() -> Result {
			auto const hook = active_hook.load(std::memory_order_acquire);
			auto const failure = hook == nullptr
			                         ? Failure::None
			                         : hook(static_cast<Event>(Stage), index);
			switch (failure) {
				case Failure::None:
					break;
				case Failure::BadAlloc:
					throw std::bad_alloc{};
				case Failure::LengthError:
					throw std::length_error{"injected Weiss length error"};
				case Failure::NonFiniteInput:
					return std::unexpected(WeissError::NonFiniteInput);
				case Failure::NumericalInstability:
					return std::unexpected(WeissError::NumericalInstability);
				case Failure::DirectedRoundingFailure:
					return std::unexpected(WeissError::DirectedRoundingFailure);
				case Failure::OutwardArithmeticFailure:
					return std::unexpected(WeissError::OutwardArithmeticFailure);
			}
			return std::invoke(std::forward<Operation>(operation));
		};
		details::task_execution_policy::template capture<Stage>(slot, index,
		                                                        injected_operation);
	}
};

inline constexpr auto pointwise_task_cutoff = details::pointwise_task_cutoff;
inline constexpr auto pointwise_block_grain = details::pointwise_block_grain;
inline constexpr auto residual_pair_task_cutoff =
		details::residual_pair_task_cutoff;

using status_slot = details::indexed_task_status;
template <complex_number Scalar>
using residual_slot = details::residual_coefficient_result<real_t<Scalar>>;

[[nodiscard]] constexpr auto pointwise_route_is_tasked(
		std::size_t count) noexcept -> bool {
	return details::task_execution_policy::pointwise_route_is_tasked(count);
}

[[nodiscard]] constexpr auto residual_route_is_tasked(
		std::size_t pair_operations) noexcept -> bool {
	return details::task_execution_policy::residual_route_is_tasked(
			pair_operations);
}

template <complex_number Scalar>
[[nodiscard]] auto modeled_workspace_bytes(std::size_t grid,
                                           std::size_t degree,
                                           std::size_t b_size)
		-> std::expected<std::size_t, WeissError> {
	return details::modeled_workspace_bytes<Scalar>(grid, degree, b_size);
}

template <Event Stage, bool Tasking>
	requires(Stage == Event::Logarithm || Stage == Event::Exponential)
[[nodiscard]] auto pointwise_stage(std::size_t count)
		-> std::expected<void, WeissError> {
	auto slots = std::vector<status_slot>(count);
	auto operation = [](std::size_t) -> status_slot { return {}; };
	auto session = [&]() noexcept {
		details::run_pointwise<ProductionCaptureExecutionPolicy<Tasking>,
		                       static_cast<std::size_t>(Stage)>(count, slots,
		                                                        operation);
	};
	qsp_tools::detail::task_runtime::run_session(session);
	if (auto failure = details::first_indexed_failure(slots)) {
		return std::unexpected(*failure);
	}
	return {};
}

template <bool Tasking, complex_number Scalar>
[[nodiscard]] auto interpolate(Eigen::VectorX<Scalar> const& points,
                               real_t<Scalar> rho = real_t<Scalar>{1},
                               real_t<Scalar> theta0 = real_t<Scalar>{})
		-> std::expected<polynomial::Laurent<Scalar>, WeissError> {
	using Result = std::expected<polynomial::Laurent<Scalar>, WeissError>;
	auto result = std::optional<Result>{};
	auto session = [&]() noexcept {
		result.emplace(details::translate_resource_exceptions([&]() -> Result {
			return details::laurent_interpolation_impl<Scalar,
			                                           ExecutionPolicy<Tasking>>(
					points, rho, theta0);
		}));
	};
	qsp_tools::detail::task_runtime::run_session(session);
	return std::move(*result);
}

template <bool Tasking, complex_number Scalar>
[[nodiscard]] auto residual(polynomial::Laurent<Scalar> const& a,
                            polynomial::Laurent<Scalar> const& b)
		-> std::expected<real_t<Scalar>, WeissError> {
	using Result = std::expected<real_t<Scalar>, WeissError>;
	auto result = std::optional<Result>{};
	auto session = [&]() noexcept {
		result.emplace(details::translate_resource_exceptions([&]() -> Result {
			return details::coefficient_l1_residual_upper_bound_impl<
					Scalar, ExecutionPolicy<Tasking>>(a, b);
		}));
	};
	qsp_tools::detail::task_runtime::run_session(session);
	return std::move(*result);
}

}  // namespace qsp_tools::weiss::task_fixture
