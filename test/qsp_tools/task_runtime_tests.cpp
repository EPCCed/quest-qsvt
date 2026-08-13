#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <cfenv>
#include <concepts>
#include <cstddef>
#include <thread>
#include <type_traits>
#include <utility>

#ifdef _OPENMP
#include <omp.h>
#endif

#include "detail/task_runtime.hpp"

namespace task_runtime = qsp_tools::detail::task_runtime;

namespace {

struct ThrowingIndexCallback {
	auto operator()(std::size_t) -> void {}
};

struct ThrowingBlockCallback {
	auto operator()(std::size_t, std::size_t) -> void {}
};

struct ThrowingSessionCallback {
	auto operator()() -> void {}
};

template <typename Callback>
concept accepts_run_session = requires(Callback& callback) {
	{ task_runtime::run_session(callback) } -> std::same_as<void>;
};

template <typename Callback>
concept accepts_run_pair = requires(Callback& callback) {
	{ task_runtime::run_pair(callback) } -> std::same_as<void>;
};

template <typename Callback>
concept accepts_for_each_block = requires(Callback& callback) {
	{ task_runtime::for_each_block(1, 1, callback) } -> std::same_as<void>;
};

static_assert(!accepts_run_session<ThrowingSessionCallback>);
static_assert(!accepts_run_pair<ThrowingIndexCallback>);
static_assert(!accepts_for_each_block<ThrowingBlockCallback>);

#ifdef _OPENMP
class ScopedOpenmpSettings final {
 public:
	explicit ScopedOpenmpSettings(int threads) noexcept
			: dynamic_{omp_get_dynamic()}, threads_{omp_get_max_threads()} {
		omp_set_dynamic(0);
		omp_set_num_threads(threads);
	}

	ScopedOpenmpSettings(ScopedOpenmpSettings const&) = delete;
	auto operator=(ScopedOpenmpSettings const&) -> ScopedOpenmpSettings& = delete;

	~ScopedOpenmpSettings() {
		omp_set_num_threads(threads_);
		omp_set_dynamic(dynamic_);
	}

 private:
	int dynamic_;
	int threads_;
};
#else
class ScopedOpenmpSettings final {
 public:
	explicit ScopedOpenmpSettings(int) noexcept {}
};
#endif

class ScopedRounding final {
 public:
	explicit ScopedRounding(int mode) : previous_{std::fegetround()} {
		REQUIRE(previous_ != -1);
		REQUIRE(std::fesetround(mode) == 0);
	}

	ScopedRounding(ScopedRounding const&) = delete;
	auto operator=(ScopedRounding const&) -> ScopedRounding& = delete;

	~ScopedRounding() { static_cast<void>(std::fesetround(previous_)); }

 private:
	int previous_;
};

}  // namespace

TEST_CASE("Task runtime exposes the configured backend",
          "[unit][qsp][task-runtime][backend]") {
#ifdef _OPENMP
	CHECK(task_runtime::uses_openmp());
#else
	CHECK_FALSE(task_runtime::uses_openmp());
#endif
}

TEST_CASE("Task runtime invokes one synchronous session callback",
          "[unit][qsp][task-runtime][session]") {
	auto settings = ScopedOpenmpSettings{4};
	auto calls = std::atomic_uint{};
	auto completed = std::atomic_bool{};
	auto callback = [&]() noexcept {
		calls.fetch_add(1U, std::memory_order_relaxed);
		completed.store(true, std::memory_order_release);
	};

	task_runtime::run_session(callback);

	CHECK(calls.load(std::memory_order_relaxed) == 1U);
	CHECK(completed.load(std::memory_order_acquire));
}

TEST_CASE("Task session taskgroups reuse its one active team",
          "[unit][qsp][task-runtime][session][openmp][nested]") {
	auto settings = ScopedOpenmpSettings{4};
	auto session_calls = std::atomic_uint{};
	auto pair_visits = std::array<std::atomic_uint, 2>{};
	auto block_visits = std::array<std::atomic_uint, 32>{};
#ifdef _OPENMP
	auto session_level = std::atomic_int{};
	auto task_level = std::atomic_int{};
#endif
	auto session = [&]() noexcept {
		session_calls.fetch_add(1U, std::memory_order_relaxed);
#ifdef _OPENMP
		session_level.store(omp_get_level(), std::memory_order_relaxed);
#endif
		auto pair = [&](std::size_t index) noexcept {
			pair_visits[index].fetch_add(1U, std::memory_order_relaxed);
#ifdef _OPENMP
			task_level.store(omp_get_level(), std::memory_order_relaxed);
#endif
		};
		task_runtime::run_pair(pair);
		auto blocks = [&](std::size_t begin, std::size_t end) noexcept {
#ifdef _OPENMP
			task_level.store(omp_get_level(), std::memory_order_relaxed);
#endif
			for (auto index = begin; index < end; ++index) {
				block_visits[index].fetch_add(1U, std::memory_order_relaxed);
			}
		};
		task_runtime::for_each_block(block_visits.size(), 2, blocks);
	};

	task_runtime::run_session(session);

	CHECK(session_calls.load(std::memory_order_relaxed) == 1U);
	CHECK(pair_visits[0].load(std::memory_order_relaxed) == 1U);
	CHECK(pair_visits[1].load(std::memory_order_relaxed) == 1U);
	for (auto const& visit : block_visits) {
		CHECK(visit.load(std::memory_order_relaxed) == 1U);
	}
#ifdef _OPENMP
	CHECK(session_level.load(std::memory_order_relaxed) == 1);
	CHECK(task_level.load(std::memory_order_relaxed) == 1);
#endif
}

TEST_CASE("Task session invoked in an existing team creates no nested region",
          "[unit][qsp][task-runtime][session][openmp][existing-team]") {
#ifdef _OPENMP
	auto settings = ScopedOpenmpSettings{2};
	auto session_level = std::atomic_int{};
	auto task_levels = std::array<int, 2>{};
	auto session = [&]() noexcept {
		session_level.store(omp_get_level(), std::memory_order_relaxed);
		auto pair = [&](std::size_t index) noexcept {
			task_levels[index] = omp_get_level();
		};
		task_runtime::run_pair(pair);
	};
#pragma omp parallel num_threads(2) default(none) shared(session)
	{
#pragma omp single
		{
			task_runtime::run_session(session);
		}
	}
	CHECK(session_level.load(std::memory_order_relaxed) == 1);
	CHECK(task_levels == std::array<int, 2>{1, 1});
#else
	auto calls = std::atomic_uint{};
	auto session = [&]() noexcept {
		calls.fetch_add(1U, std::memory_order_relaxed);
	};
	task_runtime::run_session(session);
	CHECK(calls.load(std::memory_order_relaxed) == 1U);
#endif
}

TEST_CASE("One-thread task session reuses its lexical OpenMP region",
          "[unit][qsp][task-runtime][session][openmp][serialized]") {
	auto settings = ScopedOpenmpSettings{1};
#ifdef _OPENMP
	auto nested_session_level = std::atomic_int{};
	auto pair_levels = std::array<std::atomic_int, 2>{};
	auto block_level = std::atomic_int{};
	auto session = [&]() noexcept {
		auto nested_session = [&]() noexcept {
			nested_session_level.store(omp_get_level(), std::memory_order_relaxed);
		};
		task_runtime::run_session(nested_session);

		auto pair = [&](std::size_t index) noexcept {
			pair_levels[index].store(omp_get_level(), std::memory_order_relaxed);
		};
		task_runtime::run_pair(pair);

		auto blocks = [&](std::size_t, std::size_t) noexcept {
			block_level.store(omp_get_level(), std::memory_order_relaxed);
		};
		task_runtime::for_each_block(8, 2, blocks);
	};

	task_runtime::run_session(session);

	CHECK(nested_session_level.load(std::memory_order_relaxed) == 1);
	CHECK(pair_levels[0].load(std::memory_order_relaxed) == 1);
	CHECK(pair_levels[1].load(std::memory_order_relaxed) == 1);
	CHECK(block_level.load(std::memory_order_relaxed) == 1);
#else
	auto calls = std::atomic_uint{};
	auto session = [&]() noexcept {
		auto nested_session = [&]() noexcept {
			calls.fetch_add(1U, std::memory_order_relaxed);
		};
		task_runtime::run_session(nested_session);
		auto pair = [&](std::size_t) noexcept {
			calls.fetch_add(1U, std::memory_order_relaxed);
		};
		task_runtime::run_pair(pair);
		auto blocks = [&](std::size_t, std::size_t) noexcept {
			calls.fetch_add(1U, std::memory_order_relaxed);
		};
		task_runtime::for_each_block(8, 2, blocks);
	};
	task_runtime::run_session(session);
	CHECK(calls.load(std::memory_order_relaxed) == 7U);
#endif
}

TEST_CASE("Task runtime uses fixed block boundaries",
          "[unit][qsp][task-runtime][blocks]") {
	auto settings = ScopedOpenmpSettings{1};
	auto blocks = std::array<std::pair<std::size_t, std::size_t>, 4>{};
	auto block_count = std::atomic_uint{};
	auto callback = [&](std::size_t begin, std::size_t end) noexcept {
		auto const slot = block_count.fetch_add(1U, std::memory_order_relaxed);
		blocks[slot] = {begin, end};
	};

	task_runtime::for_each_block(17, 3, callback);

	CHECK(block_count.load(std::memory_order_relaxed) == 4U);
#ifdef _OPENMP
	std::sort(blocks.begin(), blocks.end());
#endif
	CHECK(blocks == std::array{std::pair{std::size_t{0}, std::size_t{5}},
	                           std::pair{std::size_t{5}, std::size_t{9}},
	                           std::pair{std::size_t{9}, std::size_t{13}},
	                           std::pair{std::size_t{13}, std::size_t{17}}});

#ifdef _OPENMP
	auto pair_visits = std::array<std::atomic_uint, 2>{};
	auto pair_callback = [&](std::size_t index) noexcept {
		pair_visits[index].fetch_add(1U, std::memory_order_relaxed);
	};
	task_runtime::run_pair(pair_callback);
	CHECK(pair_visits[0].load(std::memory_order_relaxed) == 1U);
	CHECK(pair_visits[1].load(std::memory_order_relaxed) == 1U);
#else
	auto pair_order = std::array<std::size_t, 2>{2, 2};
	auto next = std::size_t{};
	auto pair_callback = [&](std::size_t index) noexcept {
		pair_order[next++] = index;
	};
	task_runtime::run_pair(pair_callback);
	CHECK(pair_order == std::array<std::size_t, 2>{0, 1});
#endif
}

TEST_CASE("Task runtime treats an empty range as a no-op",
          "[unit][qsp][task-runtime][blocks][empty]") {
	auto calls = std::atomic_uint{};
	auto callback = [&](std::size_t, std::size_t) noexcept {
		calls.fetch_add(1U, std::memory_order_relaxed);
	};

	task_runtime::for_each_block(0, 1, callback);

	CHECK(calls.load(std::memory_order_relaxed) == 0U);
}

TEST_CASE("Task runtime visits every fixed slot once at each thread count",
          "[unit][qsp][task-runtime][threads]") {
#ifdef _OPENMP
	constexpr auto thread_cases =
			std::array{std::pair{1, 4U}, std::pair{2, 8U}, std::pair{4, 16U}};
#else
	constexpr auto thread_cases = std::array{std::pair{1, 4U}};
#endif
	for (auto const [threads, expected_blocks] : thread_cases) {
		auto settings = ScopedOpenmpSettings{threads};
		constexpr auto count = std::size_t{97};
		auto visits = std::array<std::atomic_uint, count>{};
		auto values = std::array<std::size_t, count>{};
		auto block_calls = std::atomic_uint{};
		auto callback = [&](std::size_t begin, std::size_t end) noexcept {
			block_calls.fetch_add(1U, std::memory_order_relaxed);
			for (auto index = begin; index < end; ++index) {
				visits[index].fetch_add(1U, std::memory_order_relaxed);
				values[index] = (index * 7U) + 5U;
			}
		};

		task_runtime::for_each_block(count, 3, callback);

		CHECK(block_calls.load(std::memory_order_relaxed) == expected_blocks);
		for (auto index = std::size_t{}; index < count; ++index) {
			CHECK(visits[index].load(std::memory_order_relaxed) == 1U);
			CHECK(values[index] == (index * 7U) + 5U);
		}

		auto pair_visits = std::array<std::atomic_uint, 2>{};
		auto pair_callback = [&](std::size_t index) noexcept {
			pair_visits[index].fetch_add(1U, std::memory_order_relaxed);
		};
		task_runtime::run_pair(pair_callback);
		CHECK(pair_visits[0].load(std::memory_order_relaxed) == 1U);
		CHECK(pair_visits[1].load(std::memory_order_relaxed) == 1U);
	}
}

TEST_CASE("Task runtime reuses an existing OpenMP team",
          "[unit][qsp][task-runtime][openmp][nested]") {
#ifdef _OPENMP
	auto settings = ScopedOpenmpSettings{2};
	auto levels = std::array<int, 2>{};
	auto team_sizes = std::array<int, 2>{};
	auto callback = [&](std::size_t index) noexcept {
		levels[index] = omp_get_level();
		team_sizes[index] = omp_get_num_threads();
	};
#pragma omp parallel num_threads(2) default(none) shared(callback)
	{
#pragma omp single
		{
			task_runtime::run_pair(callback);
		}
	}
	CHECK(levels == std::array<int, 2>{1, 1});
	CHECK(team_sizes == std::array<int, 2>{2, 2});
#else
	auto visits = std::array<unsigned int, 2>{};
	auto callback = [&](std::size_t index) noexcept { ++visits[index]; };
	task_runtime::run_pair(callback);
	CHECK(visits == std::array<unsigned int, 2>{1U, 1U});
#endif
}

TEST_CASE("Task runtime supports concurrent synchronous callers",
          "[unit][qsp][task-runtime][concurrent]") {
	constexpr auto count = std::size_t{64};
	auto first = std::array<std::atomic_uint, count>{};
	auto second = std::array<std::atomic_uint, count>{};
	auto run = [](auto& visits) {
		auto callback = [&](std::size_t begin, std::size_t end) noexcept {
			for (auto index = begin; index < end; ++index) {
				visits[index].fetch_add(1U, std::memory_order_relaxed);
			}
		};
		task_runtime::for_each_block(count, 2, callback);
	};

	auto first_caller = std::jthread{[&] { run(first); }};
	auto second_caller = std::jthread{[&] { run(second); }};
	first_caller.join();
	second_caller.join();

	for (auto index = std::size_t{}; index < count; ++index) {
		CHECK(first[index].load(std::memory_order_relaxed) == 1U);
		CHECK(second[index].load(std::memory_order_relaxed) == 1U);
	}
}

TEST_CASE("Task runtime joins and restores each task floating environment",
          "[unit][qsp][task-runtime][fenv][join]") {
	auto settings = ScopedOpenmpSettings{4};
	auto rounding_seen = std::array<std::atomic_int, 2>{};
	auto completed = std::array<std::atomic_bool, 2>{};
	auto rounding = ScopedRounding{FE_DOWNWARD};
	auto callback = [&](std::size_t index) noexcept {
		rounding_seen[index].store(std::fegetround(), std::memory_order_relaxed);
		static_cast<void>(std::fesetround(FE_UPWARD));
		completed[index].store(true, std::memory_order_release);
	};

	task_runtime::run_pair(callback);

	CHECK(completed[0].load(std::memory_order_acquire));
	CHECK(completed[1].load(std::memory_order_acquire));
	CHECK(rounding_seen[0].load(std::memory_order_relaxed) == FE_DOWNWARD);
	CHECK(rounding_seen[1].load(std::memory_order_relaxed) == FE_DOWNWARD);
	CHECK(std::fegetround() == FE_DOWNWARD);
}
