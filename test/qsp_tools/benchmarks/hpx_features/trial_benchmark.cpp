#include "trial.hpp"

#include <hpx/manage_runtime.hpp>
#include <hpx/modules/resource_partitioner.hpp>
#include <hpx/runtime_local/run_as_hpx_thread.hpp>
#include <fmt/format.h>

#include <algorithm>
#include <array>
#include <bit>
#include <charconv>
#include <chrono>
#include <cmath>
#include <fstream>
#include <string_view>
#include <sys/resource.h>

namespace trial = hpx_feature_trial;
namespace {
class Runtime final {
 public:
	explicit Runtime(std::size_t workers) {
		auto params = hpx::init_params{};
		params.mode = hpx::runtime_mode::local;
		params.cfg = {fmt::format("hpx.os_threads={}", workers),
		              "hpx.scheduler=local-priority-fifo", "hpx.use_process_mask!=1"};
		started_ = owner_.start(0, nullptr, params);
	}
	~Runtime() { if (started_) static_cast<void>(owner_.stop()); }
	[[nodiscard]] auto started() const noexcept -> bool { return started_; }
 private:
	hpx::manage_runtime owner_;
	bool started_{};
};
auto integer(char const* text) -> std::size_t {
	auto view = std::string_view{text};
	auto result = std::size_t{};
	auto parsed = std::from_chars(view.data(), view.data() + view.size(), result);
	if (parsed.ec != std::errc{} || parsed.ptr != view.data() + view.size())
		throw std::invalid_argument{"invalid integer"};
	return result;
}
}

// Input is little-endian IEEE754: N analytic complex values, then N independent
// polynomial-factor oracle values; each complex value is two f64 components.
auto main(int argc, char** argv) -> int {
	static_assert(std::endian::native == std::endian::little);
	if (argc != 6) return 1;
	auto const mode_index = integer(argv[1]);
	auto const workers = integer(argv[2]);
	auto const grid = integer(argv[3]);
	auto const operation = std::string_view{argv[5]};
	constexpr auto names = std::array{"individual", "bulk", "chunk_default", "chunk_sized", "sender"};
	if (mode_index >= names.size() || workers < 1 || workers > 4 || grid == 0 || grid > 1'048'576)
		return 1;
	auto input = trial::Values(grid);
	auto expected = trial::Values(grid);
	auto file = std::ifstream{argv[4], std::ios::binary};
	for (auto* values : {&input, &expected}) {
		for (auto& value : *values) {
			auto components = std::array<double, 2>{};
			file.read(reinterpret_cast<char*>(components.data()), sizeof(components));
			value = {components[0], components[1]};
		}
	}
	if (!file || file.peek() != std::char_traits<char>::eof()) return 1;
	auto runtime = Runtime{workers};
	if (!runtime.started()) return 1;
	auto executor = hpx::run_as_hpx_thread([] {
		return trial::graph::make_scheduled_executor(hpx::resource::get_thread_pool("default"));
	});
	if (executor.sched().get_thread_pool()->get_os_thread_count() != workers) return 1;
	auto const mode = static_cast<trial::Mode>(mode_index);
	auto const validate = [&](trial::Result const& result) {
		if (!result || result->size() != grid) throw std::runtime_error{"trial failed"};
		auto error = 0.0;
		for (auto index = std::size_t{}; index < grid; ++index) {
			auto const difference = std::abs((*result)[index] - expected[index]);
			if (!std::isfinite(difference)) throw std::runtime_error{"nonfinite oracle difference"};
			error = std::max(error, difference);
		}
		if (!std::isfinite(error) || error > 5e-15) throw std::runtime_error{"independent oracle mismatch"};
		return error;
	};
	if (operation == "control") {
		fmt::print("{{\"operation\":\"control\",\"grid\":{},\"workers\":{}}}\n", grid, workers);
		return 0;
	}
	if (operation == "profile") {
		auto observed = trial::profile(mode, executor, input);
		auto const error = validate(observed.result);
		fmt::print("{{\"mode\":\"{}\",\"workers\":{},\"grid\":{},\"max_error\":{},\"blocks\":[",
		           names[mode_index], workers, grid, error);
		for (auto index = std::size_t{}; index < observed.blocks.size(); ++index) {
			auto const& block = observed.blocks[index];
			fmt::print("{}{{\"begin\":{},\"end\":{},\"duration_ns\":{},\"thread_id\":{},\"rounding\":{},\"restored\":{}}}",
			           index ? "," : "", block.block.begin, block.block.end,
			           block.end_ns - block.begin_ns, block.thread_id,
			           block.observed_rounding,
			           block.worker_environment_restored ? (*block.worker_environment_restored ? "true" : "false") : "null");
		}
		fmt::print("]}}\n");
		return 0;
	}
	if (operation != "timing") return 1;
	static_cast<void>(validate(trial::run(mode, executor, input))); // one warmup
	auto durations = std::array<std::int64_t, 5>{};
	auto error = 0.0;
	for (auto& duration : durations) {
		auto const start = std::chrono::steady_clock::now();
		auto result = trial::run(mode, executor, input);
		auto const stop = std::chrono::steady_clock::now();
		duration = std::chrono::duration_cast<std::chrono::nanoseconds>(stop - start).count();
		error = std::max(error, validate(result)); // outside measured interval
	}
	auto usage = rusage{};
	if (getrusage(RUSAGE_SELF, &usage) != 0) return 1;
	fmt::print("{{\"mode\":\"{}\",\"workers\":{},\"grid\":{},\"warmups\":1,\"samples_ns\":[{},{},{},{},{}],\"max_error\":{},\"process_peak_rss_kib\":{}}}\n",
	           names[mode_index], workers, grid, durations[0], durations[1], durations[2],
	           durations[3], durations[4], error, usage.ru_maxrss);
	return 0;
}
