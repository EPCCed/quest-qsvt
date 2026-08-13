#include "detail/task_runtime.hpp"

#include <algorithm>
#include <cfenv>
#include <cstddef>
#include <limits>

#ifdef _OPENMP
#include <omp.h>
#endif

namespace qsp_tools::detail::task_runtime {
namespace {

class FloatingEnvironmentGuard final {
 public:
	FloatingEnvironmentGuard(std::fenv_t const& required,
	                         bool has_required) noexcept
			: saved_{std::fegetenv(&original_) == 0} {
		if (has_required) {
			static_cast<void>(std::fesetenv(&required));
		}
	}

	FloatingEnvironmentGuard(FloatingEnvironmentGuard const&) = delete;
	auto operator=(FloatingEnvironmentGuard const&)
			-> FloatingEnvironmentGuard& = delete;

	~FloatingEnvironmentGuard() {
		if (saved_) {
			static_cast<void>(std::fesetenv(&original_));
		}
	}

 private:
	std::fenv_t original_{};
	bool saved_{};
};

auto invoke_index(std::fenv_t const& environment,
                  bool has_environment,
                  void* context,
                  indexed_callback callback,
                  std::size_t index) noexcept -> void {
	auto guard = FloatingEnvironmentGuard{environment, has_environment};
	callback(context, index);
}

auto invoke_session(std::fenv_t const& environment,
                    bool has_environment,
                    void* context,
                    session_callback callback) noexcept -> void {
	auto guard = FloatingEnvironmentGuard{environment, has_environment};
	callback(context);
}

auto invoke_block(std::fenv_t const& environment,
                  bool has_environment,
                  void* context,
                  block_callback callback,
                  std::size_t begin,
                  std::size_t end) noexcept -> void {
	auto guard = FloatingEnvironmentGuard{environment, has_environment};
	callback(context, begin, end);
}

[[nodiscard]] auto maximum_task_count() noexcept -> std::size_t {
#ifdef _OPENMP
	auto const runtime_threads = omp_get_max_threads();
	auto const threads = runtime_threads > 0
	                         ? static_cast<std::size_t>(runtime_threads)
	                         : std::size_t{1};
#else
	constexpr auto threads = std::size_t{1};
#endif
	constexpr auto multiplier = std::size_t{4};
	if (threads > std::numeric_limits<std::size_t>::max() / multiplier) {
		return std::numeric_limits<std::size_t>::max();
	}
	return threads * multiplier;
}

[[nodiscard]] auto block_count(std::size_t count,
                               std::size_t minimum_grain) noexcept
		-> std::size_t {
	if (count == 0) {
		return 0;
	}
	auto const grain = std::max(minimum_grain, std::size_t{1});
	auto const grain_limited = std::max(count / grain, std::size_t{1});
	return std::min(grain_limited, maximum_task_count());
}

[[nodiscard]] auto block_begin(std::size_t block,
                               std::size_t count,
                               std::size_t blocks) noexcept -> std::size_t {
	auto const width = count / blocks;
	auto const remainder = count % blocks;
	return (block * width) + std::min(block, remainder);
}

#ifdef _OPENMP
auto submit_pair(std::fenv_t const& environment,
                 bool has_environment,
                 void* context,
                 indexed_callback callback) noexcept -> void {
#pragma omp taskgroup
	{
		for (auto index = std::size_t{}; index < 2; ++index) {
#pragma omp task default(none) firstprivate(index) \
		shared(environment, has_environment, context, callback)
			{
				invoke_index(environment, has_environment, context, callback, index);
			}
		}
	}
}

auto submit_blocks(std::size_t count,
                   std::size_t blocks,
                   std::fenv_t const& environment,
                   bool has_environment,
                   void* context,
                   block_callback callback) noexcept -> void {
#pragma omp taskgroup
	{
		for (auto block = std::size_t{}; block < blocks; ++block) {
			auto const begin = block_begin(block, count, blocks);
			auto const end = block_begin(block + 1, count, blocks);
#pragma omp task default(none) firstprivate(begin, end) \
		shared(environment, has_environment, context, callback)
			{
				invoke_block(environment, has_environment, context, callback, begin,
				             end);
			}
		}
	}
}
#endif

}  // namespace

auto run_session(void* context, session_callback callback) noexcept -> void {
	if (callback == nullptr) {
		return;
	}
	auto environment = std::fenv_t{};
	auto const has_environment = std::fegetenv(&environment) == 0;
#ifdef _OPENMP
	if (omp_in_parallel() != 0) {
		invoke_session(environment, has_environment, context, callback);
		return;
	}
#pragma omp parallel default(none) \
		shared(environment, has_environment, context, callback)
	{
#pragma omp single
		{
			invoke_session(environment, has_environment, context, callback);
		}
	}
#else
	invoke_session(environment, has_environment, context, callback);
#endif
}

auto run_pair(void* context, indexed_callback callback) noexcept -> void {
	if (callback == nullptr) {
		return;
	}
	auto environment = std::fenv_t{};
	auto const has_environment = std::fegetenv(&environment) == 0;
#ifdef _OPENMP
	if (omp_in_parallel() != 0) {
		submit_pair(environment, has_environment, context, callback);
		return;
	}
	auto session = [&]() noexcept {
		submit_pair(environment, has_environment, context, callback);
	};
	run_session(session);
#else
	for (auto index = std::size_t{}; index < 2; ++index) {
		invoke_index(environment, has_environment, context, callback, index);
	}
#endif
}

auto for_each_block(std::size_t count,
                    std::size_t minimum_grain,
                    void* context,
                    block_callback callback) noexcept -> void {
	if (count == 0 || callback == nullptr) {
		return;
	}
	auto const blocks = block_count(count, minimum_grain);
	auto environment = std::fenv_t{};
	auto const has_environment = std::fegetenv(&environment) == 0;
#ifdef _OPENMP
	if (omp_in_parallel() != 0) {
		submit_blocks(count, blocks, environment, has_environment, context,
		              callback);
		return;
	}
	auto session = [&]() noexcept {
		submit_blocks(count, blocks, environment, has_environment, context,
		              callback);
	};
	run_session(session);
#else
	for (auto block = std::size_t{}; block < blocks; ++block) {
		auto const begin = block_begin(block, count, blocks);
		auto const end = block_begin(block + 1, count, blocks);
		invoke_block(environment, has_environment, context, callback, begin, end);
	}
#endif
}

auto uses_openmp() noexcept -> bool {
#ifdef _OPENMP
	return true;
#else
	return false;
#endif
}

}  // namespace qsp_tools::detail::task_runtime
