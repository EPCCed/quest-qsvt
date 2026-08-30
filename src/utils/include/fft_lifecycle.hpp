#pragma once

#include <concepts>
#include <exception>
#include <functional>
#include <mutex>
#include <stdexcept>
#include <type_traits>
#include <utility>

#include "native_floating_environment.hpp"
#include "utilities_export.hpp"

/** @cond INTERNAL */
namespace utils::transform::fft_lifecycle {

/**
 * @brief Process-local lock for stock Eigen/FFTW plan lifecycle operations.
 *
 * FFTW planning and plan destruction share process-global state. Every
 * project FFT path uses this one out-of-line authority while constructing,
 * first-executing, or destroying a local `Eigen::FFT` engine. Prepared NLFT
 * lanes execute exclusively without retaining this lock.
 */
[[nodiscard]] UTILITIES_EXPORT auto process_mutex() noexcept -> std::mutex&;

/**
 * Invoke one FFT plan lifecycle operation without changing the submitting
 * thread's native floating-point environment.
 *
 * Stock FFTW planning and destruction may change rounding-control or sticky
 * status state. Numerical execution belongs to the graph's separately scoped
 * environment; construction, discarded warm-up transforms, and destruction do
 * not. The process lock is released before the submitting environment is
 * restored.
 */
template <typename Function>
	requires std::invocable<Function> &&
           std::same_as<std::invoke_result_t<Function>, void>
auto with_process_plan_lifecycle(
		floating_point::NativeFloatingEnvironment const& requested_environment,
		Function&& function) -> void {
	auto ambient_environment =
			floating_point::NativeFloatingEnvironment::capture();
	if (!ambient_environment) {
		throw std::runtime_error{
				"failed to capture floating environment for FFT plan lifecycle"};
	}

	auto failure = std::exception_ptr{};
	{
		auto lock = std::scoped_lock{process_mutex()};
		try {
			if (!requested_environment.install()) {
				throw std::runtime_error{
						"failed to install floating environment for FFT plan lifecycle"};
			}
			std::invoke(std::forward<Function>(function));
		} catch (...) {
			failure = std::current_exception();
		}
	}

	if (!ambient_environment->install()) {
		throw std::runtime_error{
				"failed to restore floating environment after FFT plan lifecycle"};
	}
	if (failure != nullptr) {
		std::rethrow_exception(failure);
	}
}

}  // namespace utils::transform::fft_lifecycle
/** @endcond */
