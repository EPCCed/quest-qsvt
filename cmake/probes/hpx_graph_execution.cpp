#include <hpx/manage_runtime.hpp>
#include <hpx/modules/async_combinators.hpp>
#include <hpx/modules/async_local.hpp>
#include <hpx/modules/executors.hpp>
#include <hpx/modules/futures.hpp>
#include <hpx/modules/resource_partitioner.hpp>
#include <hpx/modules/runtime_local.hpp>

#include <concepts>
#include <cstddef>
#include <utility>

namespace execution = hpx::execution;
namespace hpx_experimental = hpx::execution::experimental;

using scheduler_type = hpx_experimental::thread_pool_scheduler;
using scheduled_executor_type =
		hpx_experimental::scheduler_executor<scheduler_type>;

template <class Executor>
using async_result =
		decltype(hpx::async(std::declval<Executor>(), []() noexcept {}));

static_assert(std::copy_constructible<execution::sequenced_executor>);
static_assert(std::copy_constructible<scheduled_executor_type>);
static_assert(
		hpx::traits::is_two_way_executor_v<execution::sequenced_executor>);
static_assert(hpx::traits::is_two_way_executor_v<scheduled_executor_type>);
static_assert(std::same_as<async_result<execution::sequenced_executor>,
                           hpx::future<void>>);
static_assert(
		std::same_as<async_result<scheduled_executor_type>, hpx::future<void>>);

int main(int argc, char** argv) {
	auto left = hpx::async(execution::sequenced_executor{},
	                       []() noexcept { return std::size_t{1}; });
	auto right = hpx::async(execution::sequenced_executor{},
	                        []() noexcept { return std::size_t{2}; });
	auto joined = hpx::when_all(std::move(left), std::move(right));
	auto sum = hpx::dataflow(
			execution::sequenced_executor{}, hpx::unwrapping([](auto values) {
				return hpx::get<0>(values).get() + hpx::get<1>(values).get();
			}),
			std::move(joined));
	if (sum.get() != 3U) {
		return 1;
	}

	// This block is compile/link evidence only; try_compile never runs it.
	if (argc == 0) {
		hpx::manage_runtime runtime;
		hpx::init_params params;
		params.mode = hpx::runtime_mode::local;
		if (!runtime.start(argc, argv, params)) {
			return 2;
		}
		auto executor = hpx::run_as_hpx_thread([] {
			auto& pool = hpx::resource::get_thread_pool("default");
			return scheduled_executor_type{scheduler_type{&pool, hpx::launch::async}};
		});
		static_cast<void>(executor);
		return runtime.stop();
	}
	return 0;
}
