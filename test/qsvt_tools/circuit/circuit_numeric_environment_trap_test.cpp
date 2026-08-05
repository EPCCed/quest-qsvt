#include "numeric_environment.hpp"

#include <array>
#include <cstdint>

#if defined(__SSE__)
#include <xmmintrin.h>
#endif

namespace {

#if defined(__SSE__)
auto read_fp_control_register() noexcept -> std::uint64_t {
	return _mm_getcsr();
}

void write_fp_control_register(std::uint64_t value) noexcept {
	_mm_setcsr(static_cast<unsigned int>(value));
}

constexpr auto supported_control_state(std::uint64_t value) noexcept
		-> std::uint64_t {
	constexpr auto exception_masks = std::uint64_t{0x3fU << 7U};
	constexpr auto unsupported_modes =
			std::uint64_t{(1U << 15U) | (1U << 6U) | (3U << 13U)};
	return (value | exception_masks) & ~unsupported_modes;
}

constexpr auto trap_enable_bits =
		std::array{std::uint64_t{1U << 8U},  std::uint64_t{1U << 7U},
               std::uint64_t{1U << 9U},  std::uint64_t{1U << 10U},
               std::uint64_t{1U << 11U}, std::uint64_t{1U << 12U}};

constexpr auto enable_trap(std::uint64_t value, std::uint64_t bit) noexcept
		-> std::uint64_t {
	return value & ~bit;
}
#elif defined(__aarch64__) && (defined(__GNUC__) || defined(__clang__))
auto read_fp_control_register() noexcept -> std::uint64_t {
	std::uint64_t value{};
	__asm__ volatile("mrs %0, fpcr" : "=r"(value));
	return value;
}

void write_fp_control_register(std::uint64_t value) noexcept {
	__asm__ volatile("msr fpcr, %0" : : "r"(value) : "memory");
	__asm__ volatile("isb" : : : "memory");
}

constexpr auto unsupported_control =
		std::uint64_t{(1U << 24U) | (0x1fU << 8U) | (1U << 15U)};

constexpr auto supported_control_state(std::uint64_t value) noexcept
		-> std::uint64_t {
	return value & ~unsupported_control;
}

constexpr auto trap_enable_bits =
		std::array{std::uint64_t{1U << 15U}, std::uint64_t{1U << 8U},
               std::uint64_t{1U << 9U},  std::uint64_t{1U << 10U},
               std::uint64_t{1U << 11U}, std::uint64_t{1U << 12U}};

constexpr auto enable_trap(std::uint64_t value, std::uint64_t bit) noexcept
		-> std::uint64_t {
	return value | bit;
}
#endif

#if defined(__SSE__) || \
		(defined(__aarch64__) && (defined(__GNUC__) || defined(__clang__)))
class FpControlRegisterGuard final {
 public:
	FpControlRegisterGuard() noexcept : original_{read_fp_control_register()} {}
	~FpControlRegisterGuard() { write_fp_control_register(original_); }

	FpControlRegisterGuard(FpControlRegisterGuard const&) = delete;
	auto operator=(FpControlRegisterGuard const&)
			-> FpControlRegisterGuard& = delete;

 private:
	std::uint64_t original_;
};
#endif

}  // namespace

auto main() -> int {
#if defined(__SSE__) || \
		(defined(__aarch64__) && (defined(__GNUC__) || defined(__clang__)))
	FpControlRegisterGuard const restore_on_exit;
	auto const supported = supported_control_state(read_fp_control_register());
	write_fp_control_register(supported);
	auto const observed_supported = read_fp_control_register();
	auto writable_traps = std::size_t{};

	for (auto const bit : trap_enable_bits) {
		write_fp_control_register(observed_supported);
		auto const requested = enable_trap(observed_supported, bit);
		write_fp_control_register(requested);
		auto const mutated = read_fp_control_register();
#if defined(__SSE__)
		if ((mutated & bit) != 0U) {
			continue;
		}
#else
		if ((mutated & bit) == 0U) {
			continue;
		}
#endif
		++writable_traps;

		auto const result = qsvt_tools::circuit::capture_numeric_environment();
		if (result || result.error() !=
		                  qsvt_tools::circuit::NumericEnvironmentIssue::
		                      unsupported_control_state) {
			return 3;
		}
		if (read_fp_control_register() != mutated) {
			return 4;
		}
	}
	return writable_traps == 0U ? 77 : 0;
#else
	return 77;
#endif
}
