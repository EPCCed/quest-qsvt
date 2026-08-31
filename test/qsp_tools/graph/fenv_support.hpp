#pragma once

#include "test_support.hpp"

#include <atomic>
#include <cfenv>
#include <memory>
#include <optional>
#include <utility>

#if defined(__SSE__)
#include <xmmintrin.h>
#endif

namespace qsp_graph_test {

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

class RestoreFailureScope final {
 public:
	explicit RestoreFailureScope(
			graph::implementation::NativeFloatingEnvironment const&) noexcept {}

	[[nodiscard]] constexpr auto ready() const noexcept -> bool { return true; }
	[[nodiscard]] auto failure() const noexcept
			-> std::optional<graph::InfrastructureFailure> const& {
		return failure_;
	}
	[[nodiscard]] constexpr auto restore() noexcept -> bool { return false; }

 private:
	std::optional<graph::InfrastructureFailure> failure_;
};

struct FenvObservation final {
	int rounding{};
	int flags{};
#if defined(__SSE__)
	unsigned int mxcsr{};
#endif
	auto operator==(FenvObservation const&) const -> bool = default;
};

[[nodiscard]] inline auto observe_fenv() noexcept -> FenvObservation {
	return {
			.rounding = std::fegetround(),
			.flags = std::fetestexcept(FE_ALL_EXCEPT),
#if defined(__SSE__)
			.mxcsr = _mm_getcsr(),
#endif
	};
}

inline auto perturb_fenv() noexcept -> void {
	static_cast<void>(std::fesetround(FE_TOWARDZERO));
	static_cast<void>(std::feraiseexcept(FE_OVERFLOW));
#if defined(__SSE__)
	constexpr auto flush_to_zero = 1U << 15U;
	_mm_setcsr(_mm_getcsr() ^ flush_to_zero);
#endif
}

class PerturbingObserver final {
 public:
	explicit PerturbingObserver(
			std::shared_ptr<std::atomic_size_t> calls) noexcept
			: calls_{std::move(calls)} {}

	auto operator()(graph::GraphEvent) noexcept -> void {
		calls_->fetch_add(1, std::memory_order_relaxed);
		perturb_fenv();
	}

 private:
	std::shared_ptr<std::atomic_size_t> calls_;
};

static_assert(graph::GraphObserver<PerturbingObserver>);

}  // namespace qsp_graph_test
