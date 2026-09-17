#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>

#if !defined(QUEST_QSVT_BENCH_API_0_3)
#include <hpx/manage_runtime.hpp>
#include <hpx/modules/executors.hpp>
#include <hpx/modules/resource_partitioner.hpp>
#include <hpx/runtime_local/run_as_hpx_thread.hpp>
#include <hpx/runtime_local/runtime_local_fwd.hpp>
#include <hpx/runtime_local/thread_pool_helpers.hpp>

#include "detail/graph_execution.hpp"
#endif
#include "nlft_bench_contract.hpp"

namespace test::nlft_bench {

struct ExecutorCapabilities {
	bool hpx = false;
	std::uint32_t worker_capacity = 1;
};

[[nodiscard]] inline auto validate_executor(
		ExecutorEvidence const& evidence,
		ExecutorCapabilities const capabilities)
		-> std::expected<void, std::string> {
	if (evidence.kind == "sequenced") {
		if (evidence.requested_workers || evidence.effective_workers != 1 ||
		    evidence.scheduler || evidence.pool || evidence.hpx_version) {
			return std::unexpected("sequenced executor evidence is inconsistent");
		}
		return {};
	}
	if (evidence.kind == "hpx") {
		if (!capabilities.hpx) {
			return std::unexpected("HPX executor requires an HPX-routed build");
		}
		if (!evidence.requested_workers || evidence.effective_workers < 2 ||
		    evidence.effective_workers != *evidence.requested_workers ||
		    !evidence.scheduler || !evidence.pool || !evidence.hpx_version) {
			return std::unexpected("HPX executor evidence is inconsistent");
		}
		if (*evidence.scheduler != "local-priority-fifo" ||
		    *evidence.pool != "default") {
			return std::unexpected("HPX scheduler or pool policy is unsupported");
		}
		if (capabilities.worker_capacity < evidence.effective_workers) {
			return std::unexpected(
					"effective HPX worker capacity is below the request");
		}
		return {};
	}
	return std::unexpected("executor kind is unsupported by this harness");
}

/** Caller-owned executor/runtime pair for one native benchmark process. */
class ExecutorOwner final {
 public:
#if defined(QUEST_QSVT_BENCH_API_0_3)
	struct SequencedExecutor final {};
	using Executor = SequencedExecutor;
#else
	using SequencedExecutor = hpx::execution::sequenced_executor;
	using ScheduledExecutor =
			qsp_tools::detail::graph_execution::ScheduledExecutor;
	using Executor = std::variant<SequencedExecutor, ScheduledExecutor>;
#endif

	static constexpr auto scheduler_name =
			std::string_view{"local-priority-fifo"};
	static constexpr auto pool_name = std::string_view{"default"};

	[[nodiscard]] static auto create(ExecutorEvidence const& evidence)
			-> std::expected<std::unique_ptr<ExecutorOwner>, std::string> {
		auto const capacity = evidence.requested_workers.value_or(1);
		auto valid = validate_executor(evidence, {.hpx =
#if defined(QUEST_QSVT_BENCH_API_0_3)
		                                                   false,
#else
		                                                   true,
#endif
		                                          .worker_capacity = capacity});
		if (!valid) {
			return std::unexpected(valid.error());
		}

		try {
			auto owner = std::unique_ptr<ExecutorOwner>{new ExecutorOwner{}};
			owner->observed_workers_ = evidence.effective_workers;
			if (evidence.kind == "sequenced") {
				return owner;
			}
#if !defined(QUEST_QSVT_BENCH_API_0_3)
			owner->runtime_ = std::make_unique<hpx::manage_runtime>();
			auto parameters = hpx::init_params{};
			parameters.mode = hpx::runtime_mode::local;
			parameters.cfg = {
					"hpx.os_threads=" + std::to_string(evidence.effective_workers),
					"hpx.scheduler=" + std::string{scheduler_name}};
#if !defined(__APPLE__)
			parameters.cfg.emplace_back("hpx.use_process_mask!=1");
#endif
			if (!owner->runtime_->start(0, nullptr, parameters)) {
				owner->runtime_.reset();
				return std::unexpected("HPX runtime failed to start");
			}
			owner->started_ = true;

			// HPX stores non-void results in an optional. A closed variant avoids
			// the Clang/libstdc++ constraint cycle triggered by nesting an
			// expected whose value is a scheduler-detecting executor.
			using ScheduledStartResult =
					std::variant<ScheduledExecutor, std::string>;
			auto scheduled = hpx::run_as_hpx_thread(
					[expected = static_cast<std::size_t>(evidence.effective_workers)]()
							-> ScheduledStartResult {
						if (hpx::resource::get_num_thread_pools() != 1) {
							return ScheduledStartResult{
									std::in_place_type<std::string>,
									"HPX runtime exposed an unexpected pool count"};
						}
						auto& pool = hpx::resource::get_thread_pool(std::string{pool_name});
						if (pool.get_os_thread_count() != expected ||
				        hpx::get_num_worker_threads() != expected) {
							return ScheduledStartResult{
									std::in_place_type<std::string>,
									"HPX runtime worker count disagrees with run evidence"};
						}
						return ScheduledStartResult{
								std::in_place_type<ScheduledExecutor>,
								qsp_tools::detail::graph_execution::make_scheduled_executor(
										pool)};
					});
			if (auto* error = std::get_if<std::string>(&scheduled);
			    error != nullptr) {
				auto message = std::move(*error);
				static_cast<void>(owner->finish());
				return std::unexpected(std::move(message));
			}
			owner->executor_.template emplace<ScheduledExecutor>(
					std::move(std::get<ScheduledExecutor>(scheduled)));
			return owner;
#else
			return std::unexpected("API 0.3 supports only sequenced execution");
#endif
		} catch (...) {
			return std::unexpected("HPX runtime initialization failed");
		}
	}

	ExecutorOwner(ExecutorOwner const&) = delete;
	auto operator=(ExecutorOwner const&) -> ExecutorOwner& = delete;
	~ExecutorOwner() noexcept { static_cast<void>(finish()); }

	template <typename Function>
	[[nodiscard]] decltype(auto) visit(Function&& function) const {
#if defined(QUEST_QSVT_BENCH_API_0_3)
		return std::invoke(std::forward<Function>(function), executor_);
#else
		return std::visit(
				[&](auto const& executor) -> decltype(auto) {
					return std::invoke(std::forward<Function>(function), executor);
				},
				executor_);
#endif
	}

	[[nodiscard]] auto observed_workers() const noexcept -> std::uint32_t {
		return observed_workers_;
	}

	[[nodiscard]] auto finish() noexcept -> std::expected<void, std::string> {
#if defined(QUEST_QSVT_BENCH_API_0_3)
		return {};
#else
		if (!started_) {
			return {};
		}
		try {
			executor_.template emplace<SequencedExecutor>();
			if (runtime_->stop() != 0) {
				return std::unexpected("HPX runtime failed to stop");
			}
			started_ = false;
			runtime_.reset();
			return {};
		} catch (...) {
			return std::unexpected("HPX runtime shutdown failed");
		}
#endif
	}

 private:
	ExecutorOwner() = default;

	Executor executor_{SequencedExecutor{}};
#if !defined(QUEST_QSVT_BENCH_API_0_3)
	std::unique_ptr<hpx::manage_runtime> runtime_;
#endif
	std::uint32_t observed_workers_{1};
	bool started_{};
};

}  // namespace test::nlft_bench
