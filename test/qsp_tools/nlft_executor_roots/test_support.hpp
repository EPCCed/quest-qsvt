#pragma once

#include <catch2/catch_test_macros.hpp>

#include <cfenv>
#include <complex>
#include <cstddef>
#include <memory>
#include <mutex>
#include <optional>
#include <ranges>
#include <span>
#include <utility>
#include <vector>

#if defined(__SSE__)
#include <xmmintrin.h>
#endif

#include "detail/graph_execution.hpp"
#include "detail/nlft_plan.hpp"
#include "nlft.hpp"

namespace nlft_executor_root_test {

namespace graph = qsp_tools::detail::graph_execution;
namespace nlft = qsp_tools::nlft;
namespace nlft_detail = qsp_tools::nlft::details;

using Scalar = std::complex<double>;

struct ObserverState final {
	std::mutex mutex;
	std::vector<graph::GraphEvent> events;
};

class RecordingObserver final {
 public:
	explicit RecordingObserver(std::shared_ptr<ObserverState> state) noexcept
			: state_{std::move(state)} {}

	auto operator()(graph::GraphEvent event) noexcept -> void {
		auto lock = std::scoped_lock{state_->mutex};
		state_->events.push_back(event);
	}

 private:
	std::shared_ptr<ObserverState> state_;
};

[[nodiscard]] inline auto snapshot(
		std::shared_ptr<ObserverState> const& state)
		-> std::vector<graph::GraphEvent> {
	auto lock = std::scoped_lock{state->mutex};
	return state->events;
}

[[nodiscard]] inline auto event_position(
		std::span<graph::GraphEvent const> events,
		graph::GraphEventKind kind,
		graph::NodeId subject,
		graph::SemanticNode semantic) -> std::optional<std::size_t> {
	auto const found = std::ranges::find_if(events, [&](auto const& event) {
		return event.kind == kind && event.subject == subject &&
		       event.semantic == semantic;
	});
	if (found == events.end()) {
		return std::nullopt;
	}
	return static_cast<std::size_t>(std::ranges::distance(events.begin(), found));
}

[[nodiscard]] inline auto canonical_dependencies(
		std::vector<nlft_detail::Dependency> dependencies)
		-> std::vector<nlft_detail::Dependency> {
	std::ranges::sort(dependencies, [](auto const& left, auto const& right) {
		return std::pair{left.predecessor, left.successor} <
		       std::pair{right.predecessor, right.successor};
	});
	return dependencies;
}

[[nodiscard]] inline auto input(std::size_t count) -> std::vector<Scalar> {
	auto values = std::vector<Scalar>(count);
	for (auto index = std::size_t{}; index < count; ++index) {
		auto const real = static_cast<double>((7U * index) % 19U) - 9.0;
		auto const imaginary = static_cast<double>((11U * index) % 23U) - 11.0;
		values[index] = Scalar{real * 1e-4, imaginary * 1e-4};
	}
	return values;
}

template <typename Actual, typename Expected>
auto check_polynomial_exact(Actual const& actual, Expected const& expected)
		-> void {
	REQUIRE(actual.offset() == expected.offset());
	REQUIRE(actual.size() == expected.size());
	CHECK(
			(actual.coeffs_dense().array() == expected.coeffs_dense().array()).all());
}

template <typename Actual, typename Expected>
auto check_forward_exact(Actual const& actual, Expected const& expected) -> void {
	REQUIRE(actual.has_value() == expected.has_value());
	if (!expected) {
		CHECK(actual.error() == expected.error());
		return;
	}
	check_polynomial_exact(actual->a, expected->a);
	check_polynomial_exact(actual->b, expected->b);
}

template <typename Actual, typename Expected>
auto check_inverse_exact(Actual const& actual, Expected const& expected) -> void {
	REQUIRE(actual.has_value() == expected.has_value());
	if (!expected) {
		CHECK(actual.error() == expected.error());
		return;
	}
	CHECK(actual->reflection_coefficients == expected->reflection_coefficients);
	check_polynomial_exact(actual->xi, expected->xi);
	check_polynomial_exact(actual->eta, expected->eta);
}

class FloatingEnvironmentOwner final {
 public:
	FloatingEnvironmentOwner() : valid_{std::fegetenv(&environment_) == 0} {
#if defined(__SSE__)
		mxcsr_ = _mm_getcsr();
#endif
	}
	FloatingEnvironmentOwner(FloatingEnvironmentOwner const&) = delete;
	auto operator=(FloatingEnvironmentOwner const&)
			-> FloatingEnvironmentOwner& = delete;
	~FloatingEnvironmentOwner() {
		if (valid_) {
			static_cast<void>(std::fesetenv(&environment_));
		}
#if defined(__SSE__)
		_mm_setcsr(mxcsr_);
#endif
	}

 private:
	std::fenv_t environment_{};
	bool valid_{};
#if defined(__SSE__)
	unsigned int mxcsr_{};
#endif
};

}  // namespace nlft_executor_root_test
