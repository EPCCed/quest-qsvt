#include "fft_lifecycle.hpp"

namespace utils::transform::fft_lifecycle {

auto process_mutex() noexcept -> std::mutex& {
	static auto mutex = std::mutex{};
	return mutex;
}

}  // namespace utils::transform::fft_lifecycle
