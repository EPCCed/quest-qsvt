#include "qsp_execution.hpp"

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <memory>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>
#include <variant>

#if defined(__linux__)
#include <sched.h>
#endif

#include <hpx/manage_runtime.hpp>
#include <hpx/modules/resource_partitioner.hpp>
#include <hpx/runtime_local/run_as_hpx_thread.hpp>
#include <hpx/runtime_local/runtime_local_fwd.hpp>
#include <hpx/runtime_local/thread_pool_helpers.hpp>

namespace qsvt::cli_driver {
namespace {

constexpr auto scheduler_name = std::string_view{"local-priority-fifo"};
constexpr auto pool_name = std::string_view{"default"};

[[nodiscard]] constexpr auto is_decimal_digit(char value) noexcept -> bool {
	return value >= '0' && value <= '9';
}

[[nodiscard]] auto validate_evidence(QspWorkerEvidence const& evidence)
		-> std::expected<void, std::string> {
	if (evidence.available == 0) {
		return std::unexpected("QSP worker availability must be greater than zero");
	}
	if (evidence.effective == 0 || evidence.effective > evidence.available) {
		return std::unexpected(
				"QSP worker evidence has an invalid effective worker count");
	}

	auto const expected = evidence.distributed
	                          ? std::size_t{1}
	                          : evidence.requested.value_or(evidence.available);
	if ((evidence.distributed && evidence.requested.value_or(1) != 1) ||
	    evidence.effective != expected) {
		return std::unexpected("QSP worker evidence is inconsistent with policy");
	}
	return {};
}

[[nodiscard]] auto stop_runtime(hpx::manage_runtime& runtime) noexcept
		-> std::expected<void, std::string> {
	try {
		if (runtime.stop() != 0) {
			return std::unexpected("HPX runtime failed to stop");
		}
		return {};
	} catch (...) {
		return std::unexpected("HPX runtime shutdown failed");
	}
}

}  // namespace

auto parse_qsp_worker_request(std::string_view input)
		-> std::expected<QspWorkerRequest, std::string> {
	if (input == "auto") {
		return QspWorkerRequest{std::nullopt};
	}
	if (input.empty() || !std::ranges::all_of(input, [](char value) {
				return is_decimal_digit(value);
			})) {
		return std::unexpected(
				"QSP workers must be 'auto' or a positive base-10 integer");
	}

	auto value = std::size_t{};
	auto const [end, error] =
			std::from_chars(input.data(), input.data() + input.size(), value, 10);
	if (error == std::errc::result_out_of_range) {
		return std::unexpected("QSP worker count exceeds std::size_t");
	}
	if (error != std::errc{} || end != input.data() + input.size()) {
		return std::unexpected(
				"QSP workers must be 'auto' or a positive base-10 integer");
	}
	if (value == 0) {
		return std::unexpected("QSP worker count must be greater than zero");
	}
	return QspWorkerRequest{value};
}

auto resolve_qsp_worker_request(QspWorkerRequest request,
                                std::size_t available,
                                bool distributed)
		-> std::expected<QspWorkerEvidence, std::string> {
	auto const normalized_available = std::max(std::size_t{1}, available);
	if (request && *request == 0) {
		return std::unexpected("QSP worker count must be greater than zero");
	}
	if (request && *request > normalized_available) {
		return std::unexpected(
				"Requested QSP workers exceed available processing units");
	}
	if (distributed && request.value_or(1) != 1) {
		return std::unexpected(
				"Parallel QSP synthesis is unavailable with distributed QuEST "
				"execution");
	}

	return QspWorkerEvidence{
			.requested = request,
			.available = normalized_available,
			.effective =
					distributed ? std::size_t{1} : request.value_or(normalized_available),
			.distributed = distributed,
	};
}

auto qsp_available_worker_count() noexcept -> std::size_t {
#if defined(__linux__)
	auto process_mask = cpu_set_t{};
	if (sched_getaffinity(0, sizeof(process_mask), &process_mask) == 0) {
		auto const count = CPU_COUNT(&process_mask);
		if (count > 0) {
			return static_cast<std::size_t>(count);
		}
	}
#endif
	auto const count = std::thread::hardware_concurrency();
	return std::max(std::size_t{1}, static_cast<std::size_t>(count));
}

QspExecutionOwner::QspExecutionOwner(QspWorkerEvidence evidence) noexcept
		: evidence_{std::move(evidence)} {}

auto QspExecutionOwner::create(QspWorkerEvidence evidence)
		-> std::expected<QspExecutionOwner, std::string> {
	auto valid = validate_evidence(evidence);
	if (!valid) {
		return std::unexpected(std::move(valid.error()));
	}
	return QspExecutionOwner{std::move(evidence)};
}

QspExecutionOwner::QspExecutionOwner(QspExecutionOwner&& other) noexcept
		: evidence_{std::move(other.evidence_)},
			executor_{std::move(other.executor_)},
			runtime_{std::move(other.runtime_)},
			ready_{std::exchange(other.ready_, false)},
			started_{std::exchange(other.started_, false)},
			finished_{std::exchange(other.finished_, true)} {
	other.executor_.template emplace<SequencedExecutor>();
}

auto QspExecutionOwner::operator=(QspExecutionOwner&& other) noexcept
		-> QspExecutionOwner& {
	if (this == &other) {
		return *this;
	}
	static_cast<void>(finish());
	evidence_ = std::move(other.evidence_);
	executor_ = std::move(other.executor_);
	runtime_ = std::move(other.runtime_);
	ready_ = std::exchange(other.ready_, false);
	started_ = std::exchange(other.started_, false);
	finished_ = std::exchange(other.finished_, true);
	other.executor_.template emplace<SequencedExecutor>();
	return *this;
}

QspExecutionOwner::~QspExecutionOwner() noexcept {
	static_cast<void>(finish());
}

auto QspExecutionOwner::ensure_started() -> std::expected<void, std::string> {
	if (finished_) {
		return std::unexpected("QSP execution owner has already finished");
	}
	if (ready_) {
		return {};
	}
	if (evidence_.effective == 1) {
		ready_ = true;
		return {};
	}

	try {
		runtime_ = std::make_unique<hpx::manage_runtime>();
		auto parameters = hpx::init_params{};
		parameters.mode = hpx::runtime_mode::local;
		parameters.cfg = {
				"hpx.os_threads=" + std::to_string(evidence_.effective),
				"hpx.scheduler=" + std::string{scheduler_name},
		};
#if defined(__linux__)
		parameters.cfg.emplace_back("hpx.use_process_mask!=1");
#endif
		if (!runtime_->start(0, nullptr, parameters)) {
			runtime_.reset();
			finished_ = true;
			return std::unexpected("HPX runtime failed to start");
		}
		started_ = true;

		// HPX stores non-void results in an optional. Keeping std::expected out
		// of that layer avoids a Clang/libstdc++ constraint cycle through the
		// scheduled executor's scheduler-detecting constructor.
		using ScheduledStartResult =
				std::variant<ScheduledExecutor, std::string>;
		auto scheduled = hpx::run_as_hpx_thread(
				[expected = evidence_.effective]()
						-> ScheduledStartResult {
					if (hpx::resource::get_num_thread_pools() != 1) {
						return ScheduledStartResult{
								std::in_place_type<std::string>,
								"HPX runtime exposed an unexpected pool count"};
					}
					auto& pool = hpx::resource::get_thread_pool(std::string{pool_name});
					if (pool.get_os_thread_count() != expected ||
					    hpx::resource::get_num_threads() != expected ||
					    hpx::get_num_worker_threads() != expected) {
						return ScheduledStartResult{
								std::in_place_type<std::string>,
								"HPX runtime worker count disagrees with QSP worker policy"};
					}
					return ScheduledStartResult{
							std::in_place_type<ScheduledExecutor>,
							qsp_tools::detail::graph_execution::make_scheduled_executor(pool)};
				});
		if (auto* error = std::get_if<std::string>(&scheduled); error != nullptr) {
			auto message = std::move(*error);
			static_cast<void>(stop_runtime(*runtime_));
			started_ = false;
			runtime_.reset();
			finished_ = true;
			return std::unexpected(std::move(message));
		}

		executor_.template emplace<ScheduledExecutor>(
				std::move(std::get<ScheduledExecutor>(scheduled)));
		ready_ = true;
		return {};
	} catch (...) {
		if (started_ && runtime_) {
			static_cast<void>(stop_runtime(*runtime_));
		}
		executor_.template emplace<SequencedExecutor>();
		ready_ = false;
		started_ = false;
		runtime_.reset();
		finished_ = true;
		return std::unexpected("HPX runtime initialization failed");
	}
}

auto QspExecutionOwner::started() const noexcept -> bool {
	return started_;
}

auto QspExecutionOwner::evidence() const noexcept -> QspWorkerEvidence const& {
	return evidence_;
}

auto QspExecutionOwner::scheduled() const noexcept -> bool {
	return evidence_.effective > 1U;
}

auto QspExecutionOwner::scheduler_policy() const noexcept -> std::string_view {
	return scheduled() ? scheduler_name : std::string_view{"inline-deferred"};
}

auto QspExecutionOwner::scheduler_pool() const noexcept -> std::string_view {
	return scheduled() ? pool_name : std::string_view{"inline"};
}

auto QspExecutionOwner::finish() noexcept -> std::expected<void, std::string> {
	if (finished_) {
		return {};
	}

	// The scheduled executor retains its pool, so release it before stopping HPX.
	executor_.template emplace<SequencedExecutor>();
	ready_ = false;
	finished_ = true;
	if (!started_ || !runtime_) {
		started_ = false;
		runtime_.reset();
		return {};
	}

	auto stopped = stop_runtime(*runtime_);
	started_ = false;
	runtime_.reset();
	return stopped;
}

}  // namespace qsvt::cli_driver
