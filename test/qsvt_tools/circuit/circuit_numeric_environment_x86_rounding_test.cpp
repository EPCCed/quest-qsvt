#include "numeric_environment.hpp"

#include <cfenv>
#include <cstdint>

#if defined(__SSE__)
#include <xmmintrin.h>
#endif

namespace {

#if defined(__SSE__)
auto read_x87_control_word() noexcept -> std::uint16_t {
	std::uint16_t value{};
	__asm__ volatile("fnstcw %0" : "=m"(value));
	return value;
}

class FpEnvironmentGuard final {
 public:
	FpEnvironmentGuard() noexcept
			: original_control_{_mm_getcsr()},
				captured_{std::fegetenv(&original_) == 0} {}

	~FpEnvironmentGuard() {
		if (captured_) {
			static_cast<void>(std::fesetenv(&original_));
		}
		_mm_setcsr(original_control_);
	}

	FpEnvironmentGuard(FpEnvironmentGuard const&) = delete;
	auto operator=(FpEnvironmentGuard const&) -> FpEnvironmentGuard& = delete;

 private:
	std::fenv_t original_{};
	unsigned int original_control_{};
	bool captured_{};
};
#endif

}  // namespace

auto main() -> int {
#if defined(__SSE__)
	FpEnvironmentGuard const restore_on_exit;
	if (std::fesetround(FE_TONEAREST) != 0) {
		return 1;
	}
	constexpr auto x87_rounding_mask = std::uint16_t{3U << 10U};
	if ((read_x87_control_word() & x87_rounding_mask) != 0U) {
		return 2;
	}

	constexpr auto exception_masks = std::uint32_t{0x3fU << 7U};
	constexpr auto unsupported_modes = std::uint32_t{(1U << 15U) | (1U << 6U)};
	constexpr auto mxcsr_rounding_mask = std::uint32_t{3U << 13U};
	auto const supported = (_mm_getcsr() | exception_masks) &
	                       ~(unsupported_modes | mxcsr_rounding_mask);
	constexpr auto downward_in_mxcsr_only = std::uint32_t{1U << 13U};
	auto const mutated = supported | downward_in_mxcsr_only;
	_mm_setcsr(mutated);
	if ((read_x87_control_word() & x87_rounding_mask) != 0U) {
		return 3;
	}

	auto const result = qsvt_tools::circuit::capture_numeric_environment();
	if (result || result.error() != qsvt_tools::circuit::NumericEnvironmentIssue::
	                                    unsupported_control_state) {
		return 4;
	}
	if (_mm_getcsr() != mutated) {
		return 5;
	}
	if ((read_x87_control_word() & x87_rounding_mask) != 0U) {
		return 6;
	}
	return 0;
#else
	return 77;
#endif
}
