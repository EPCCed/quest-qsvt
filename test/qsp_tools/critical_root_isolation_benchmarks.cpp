#include <critical_points/root_isolation.hpp>

#include "critical_root_isolation_telemetry.hpp"

#include <fmt/format.h>
#include <catch2/benchmark/catch_benchmark.hpp>
#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <expected>
#include <functional>
#include <string_view>
#include <vector>

namespace {

namespace critical = qsp_tools::critical_point;
namespace qi = quest_qsvt::intervals;
using interval_type = qi::interval<double>;
using evaluation = std::expected<interval_type, critical::CriticalPointError>;

struct Workload final {
	std::string_view name;
	interval_type domain;
	std::function<evaluation(interval_type const&)> function;
	std::function<evaluation(interval_type const&)> derivative;
	critical::RootIsolationConfig<double> config;
};

auto make_config(critical::RootIsolationOptions<double> options)
		-> critical::RootIsolationConfig<double> {
	auto config = critical::RootIsolationConfig<double>::create(options);
	REQUIRE(config);
	return *config;
}

auto workloads() -> std::vector<Workload> {
	auto root_free = [](interval_type const& x) -> evaluation {
		return qi::square(x) + 1.0;
	};
	auto split = [](interval_type const& x) -> evaluation {
		return qi::square(x) - 1.0;
	};
	auto repeated = [](interval_type const& x) -> evaluation {
		return qi::square(x);
	};
	auto quadratic_derivative = [](interval_type const& x) -> evaluation {
		return 2.0 * x;
	};
	auto flat = [](interval_type const& x) -> evaluation {
		return qi::square(qi::square(x));
	};
	auto flat_derivative = [](interval_type const& x) -> evaluation {
		return 4.0 * qi::cube(x);
	};
	constexpr auto close_left = 0.125;
	constexpr auto close_right = 0.12500001;
	auto close = [=](interval_type const& x) -> evaluation {
		return (x - close_left) * (x - close_right);
	};
	auto close_derivative = [=](interval_type const& x) -> evaluation {
		return 2.0 * x - (close_left + close_right);
	};
	auto const repeated_config = make_config({.target_width = 1e-6,
	                                          .max_work_items = 128,
	                                          .max_depth = 32,
	                                          .max_iterations = 32,
	                                          .max_queue_size = 128});
	auto const close_config = make_config({.target_width = 1e-9,
	                                       .max_work_items = 512,
	                                       .max_depth = 64,
	                                       .max_iterations = 64,
	                                       .max_queue_size = 512});

	return {{"root_free",
	         interval_type{-2.0, 2.0},
	         root_free,
	         quadratic_derivative,
	         {}},
	        {"split", interval_type{-2.0, 2.0}, split, quadratic_derivative, {}},
	        {"repeated", interval_type{-1.0, 1.0}, repeated, quadratic_derivative,
	         repeated_config},
	        {"flat", interval_type{-1.0, 1.0}, flat, flat_derivative,
	         repeated_config},
	        {"close", interval_type{0.124, 0.126}, close, close_derivative,
	         close_config}};
}

}  // namespace

TEST_CASE("root-isolation workloads report counter and runtime telemetry",
          "[benchmark][critical_point][root_isolation][telemetry]") {
	using clock = std::chrono::steady_clock;

	for (auto const& workload : workloads()) {
		auto const started = clock::now();
		auto report =
				critical::isolate_roots<double>(workload.domain, workload.function,
		                                    workload.derivative, workload.config);
		auto const elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(
				clock::now() - started);
		REQUIRE(report);
		fmt::print("{}\n",
		           critical::test_support::format_root_isolation_telemetry(
									 critical::test_support::make_root_isolation_telemetry(
											 workload.name, *report, elapsed)));

		BENCHMARK(fmt::format("root isolation {}", workload.name)) {
			return critical::isolate_roots<double>(workload.domain, workload.function,
			                                       workload.derivative,
			                                       workload.config);
		};
	}
}
