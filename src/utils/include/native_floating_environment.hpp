#pragma once

#include <cfenv>
#include <cstdint>
#include <optional>

#if defined(__SSE__)
#include <xmmintrin.h>
#endif

/** @cond INTERNAL */
namespace utils::floating_point {

/** Complete thread-local floating-point environment used by numerical roots. */
class NativeFloatingEnvironment final {
 public:
	[[nodiscard]] static auto capture() noexcept
			-> std::optional<NativeFloatingEnvironment> {
		auto result = NativeFloatingEnvironment{};
		if (std::fegetenv(&result.standard_) != 0) {
			return std::nullopt;
		}
#if defined(__SSE__)
		result.mxcsr_ = _mm_getcsr();
#endif
#if defined(__aarch64__)
		asm volatile("mrs %0, fpcr" : "=r"(result.fpcr_));
		asm volatile("mrs %0, fpsr" : "=r"(result.fpsr_));
#endif
		return result;
	}

	[[nodiscard]] auto install() const noexcept -> bool {
		if (std::fesetenv(&standard_) != 0) {
			return false;
		}
#if defined(__SSE__)
		_mm_setcsr(mxcsr_);
#endif
#if defined(__aarch64__)
		asm volatile("msr fpcr, %0" : : "r"(fpcr_));
		asm volatile("msr fpsr, %0" : : "r"(fpsr_));
		asm volatile("isb");
#endif
		return true;
	}

 private:
	std::fenv_t standard_{};
#if defined(__SSE__)
	unsigned int mxcsr_{};
#endif
#if defined(__aarch64__)
	std::uint64_t fpcr_{};
	std::uint64_t fpsr_{};
#endif
};

}  // namespace utils::floating_point
/** @endcond */
