#pragma once

#include <algorithm>
#include <chrono>
#include <concepts>
#include <cstdint>
#include <exception>
#include <expected>
#include <functional>
#include <optional>
#include <type_traits>
#include <utility>
#include <vector>

namespace test::nlft_bench {

template <typename Result, typename Metrics>
struct MeasuredOperation {
	std::vector<std::uint64_t> duration_samples_ns;
	Result last_result;
	Metrics metrics;
};

struct SteadyNow {
	[[nodiscard]] auto operator()() const noexcept
			-> std::chrono::steady_clock::time_point {
		return std::chrono::steady_clock::now();
	}
};

template <typename Execute, typename Validate, typename Now = SteadyNow>
	requires std::invocable<Execute&> && std::invocable<Now&>
[[nodiscard]] auto measure_operation(std::uint32_t warmup_count,
                                     std::uint32_t sample_count,
                                     Execute&& execute,
                                     Validate&& validate,
                                     Now&& now = {}) {
	using execution_type = std::remove_cvref_t<std::invoke_result_t<Execute&>>;
	using result_type = typename execution_type::value_type;
	using error_type = typename execution_type::error_type;
	using validation_type =
			std::remove_cvref_t<std::invoke_result_t<Validate&, result_type const&>>;
	using metrics_type = typename validation_type::value_type;
	using series_type = MeasuredOperation<result_type, metrics_type>;

	static_assert(std::same_as<typename validation_type::error_type, error_type>);
	static_assert(std::same_as<std::remove_cvref_t<std::invoke_result_t<Now&>>,
	                           std::chrono::steady_clock::time_point>);

	auto check = [&](result_type const& result) {
		return std::invoke(validate, result);
	};
	for (auto index = std::uint32_t{0}; index < warmup_count; ++index) {
		auto warmup = std::invoke(execute);
		if (!warmup) {
			return std::expected<series_type, error_type>{
					std::unexpected(std::move(warmup.error()))};
		}
		auto checked = check(*warmup);
		if (!checked) {
			return std::expected<series_type, error_type>{
					std::unexpected(std::move(checked.error()))};
		}
	}

	auto samples = std::vector<std::uint64_t>{};
	samples.reserve(sample_count);
	auto last = std::optional<result_type>{};
	auto last_metrics = std::optional<metrics_type>{};
	for (auto index = std::uint32_t{0}; index < sample_count; ++index) {
		auto const start = std::invoke(now);
		auto measured = std::invoke(execute);
		auto const stop = std::invoke(now);
		if (!measured) {
			return std::expected<series_type, error_type>{
					std::unexpected(std::move(measured.error()))};
		}
		auto checked = check(*measured);
		if (!checked) {
			return std::expected<series_type, error_type>{
					std::unexpected(std::move(checked.error()))};
		}
		auto const elapsed =
				std::chrono::duration_cast<std::chrono::nanoseconds>(stop - start)
						.count();
		samples.push_back(
				static_cast<std::uint64_t>(std::max<std::int64_t>(elapsed, 1)));
		last.emplace(std::move(*measured));
		last_metrics.emplace(std::move(*checked));
	}

	// The CLI contract rejects zero samples before reaching this typed helper.
	if (!last || !last_metrics) {
		std::terminate();
	}
	return std::expected<series_type, error_type>{
			series_type{.duration_samples_ns = std::move(samples),
	                .last_result = std::move(*last),
	                .metrics = std::move(*last_metrics)}};
}

}  // namespace test::nlft_bench
