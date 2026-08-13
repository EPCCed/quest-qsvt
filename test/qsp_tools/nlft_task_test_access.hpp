#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <new>
#include <stdexcept>
#include <utility>

#include "nlft.hpp"

namespace qsp_tools::nlft::task_fixture {

enum class Event : std::size_t {
	ForwardRecursion = details::forward_recursion_stage,
	ForwardProduct = details::forward_product_stage,
	InverseInputProduct = details::inverse_input_product_stage,
	InverseOutputProduct = details::inverse_output_product_stage,
};

enum class Failure : std::uint8_t {
	None,
	BadAlloc,
	LengthError,
	InvalidInput,
};

using Hook = Failure (*)(Event, std::size_t) noexcept;
inline auto active_hook = std::atomic<Hook>{nullptr};
inline auto capture_delegations = std::atomic_uint{};

inline auto set_hook(Hook hook) noexcept -> void {
	active_hook.store(hook, std::memory_order_release);
}

inline auto reset_capture_delegations() noexcept -> void {
	capture_delegations.store(0U, std::memory_order_release);
}

[[nodiscard]] inline auto capture_delegation_count() noexcept -> unsigned {
	return capture_delegations.load(std::memory_order_acquire);
}

template <bool Tasking>
struct ExecutionPolicy {
	static constexpr bool tasking_enabled = Tasking;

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
					throw std::length_error{"injected NLFT length error"};
				case Failure::InvalidInput:
					return std::unexpected(details::task_invalid_error<Result>());
			}
			return std::invoke(std::forward<Operation>(operation));
		};
		capture_delegations.fetch_add(1U, std::memory_order_relaxed);
		details::task_execution_policy::template capture<Stage>(slot, index,
		                                                        injected_operation);
	}
};

template <bool Tasking, complex_number Scalar>
[[nodiscard]] auto forward(std::vector<Scalar> const& gamma, int offset = 0)
		-> ForwardResult<Scalar> {
	auto const count = static_cast<int>(gamma.size());
	auto result =
			details::forward_transform_impl<Scalar, ExecutionPolicy<Tasking>>(
					gamma, 0, count);
	if (!result) {
		return std::unexpected(result.error());
	}
	auto const degree = count - 1;
	auto a = result->a_poly.truncate(-degree, 0);
	auto canonical_b = result->b_poly.truncate(0, degree);
	auto b =
			Laurent<Scalar>{canonical_b.coeffs_dense(), offset, canonical_b.params()};
	return ForwardState<Scalar>{.a_poly = std::move(a), .b_poly = std::move(b)};
}

template <bool Tasking, complex_number Scalar>
[[nodiscard]] auto inverse(Laurent<Scalar> const& a, Laurent<Scalar> const& b)
		-> InverseResult<Scalar> {
	auto canonical_b = Laurent<Scalar>{b.coeffs_dense(), 0, b.params()};
	return details::inverse_transform_impl<Scalar, ExecutionPolicy<Tasking>>(
			a.conjugate(), canonical_b);
}

}  // namespace qsp_tools::nlft::task_fixture
