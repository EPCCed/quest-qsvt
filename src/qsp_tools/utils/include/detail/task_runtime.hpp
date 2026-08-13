#pragma once

#include <cstddef>
#include <memory>
#include <type_traits>

#include "qsp_utils_export.hpp"

/** @cond INTERNAL */
namespace qsp_tools::detail::task_runtime {

using session_callback = void (*)(void*) noexcept;
using indexed_callback = void (*)(void*, std::size_t) noexcept;
using block_callback = void (*)(void*, std::size_t, std::size_t) noexcept;

QSP_UTILS_EXPORT auto run_session(void* context,
                                  session_callback callback) noexcept -> void;

QSP_UTILS_EXPORT auto run_pair(void* context,
                               indexed_callback callback) noexcept -> void;

QSP_UTILS_EXPORT auto for_each_block(std::size_t count,
                                     std::size_t minimum_grain,
                                     void* context,
                                     block_callback callback) noexcept -> void;

[[nodiscard]] QSP_UTILS_EXPORT auto uses_openmp() noexcept -> bool;

template <typename Callback>
	requires std::is_nothrow_invocable_v<Callback&>
auto run_session(Callback& callback) noexcept -> void {
	run_session(
			static_cast<void*>(std::addressof(callback)),
			[](void* context) noexcept { (*static_cast<Callback*>(context))(); });
}

template <typename Callback>
	requires std::is_nothrow_invocable_v<Callback&, std::size_t>
auto run_pair(Callback& callback) noexcept -> void {
	run_pair(static_cast<void*>(std::addressof(callback)),
	         [](void* context, std::size_t index) noexcept {
						 (*static_cast<Callback*>(context))(index);
					 });
}

template <typename Callback>
	requires std::is_nothrow_invocable_v<Callback&, std::size_t, std::size_t>
auto for_each_block(std::size_t count,
                    std::size_t minimum_grain,
                    Callback& callback) noexcept -> void {
	for_each_block(
			count, minimum_grain, static_cast<void*>(std::addressof(callback)),
			[](void* context, std::size_t begin, std::size_t end) noexcept {
				(*static_cast<Callback*>(context))(begin, end);
			});
}

}  // namespace qsp_tools::detail::task_runtime
/** @endcond */
