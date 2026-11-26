#include "trial.hpp"
#include "trial_fault_probe.hpp"

#include <catch2/catch_test_macros.hpp>
#include <hpx/futures/traits/future_access.hpp>
#include <hpx/manage_runtime.hpp>
#include <hpx/modules/resource_partitioner.hpp>
#include <hpx/runtime_local/run_as_hpx_thread.hpp>

#include <atomic>
#include <chrono>
#include <future>
#include <memory>
#include <new>
#include <optional>

namespace trial = hpx_feature_trial;
namespace {
using namespace std::chrono_literals;
struct Control final {
	bool fail_after_launch{};
	bool await_started_body{};
	bool hold_body{};
	std::promise<void> launched;
	std::promise<void> first_body;
	std::shared_future<void> first_body_ready = first_body.get_future().share();
	std::promise<void> release;
	std::shared_future<void> released = release.get_future().share();
	std::atomic<std::size_t> started{};
	std::atomic<std::size_t> completed{};
	std::shared_ptr<void> ownership;
	std::promise<void> completion_entered;
	std::shared_future<void> completion_ready = completion_entered.get_future().share();
	std::promise<void> release_completion;
	std::shared_future<void> completion_released = release_completion.get_future().share();
	std::optional<bool> idle_while_receiver_held;
};
auto* active = static_cast<Control*>(nullptr);

struct Owner final {
	std::promise<void>& released;
	~Owner() { released.set_value(); }
};
struct Published final {
	bool injected_exception{};
	bool value{};
	std::size_t completed{};
	bool ownership_released{};
};
class Runtime final {
 public:
	Runtime() {
		auto params = hpx::init_params{};
		params.mode = hpx::runtime_mode::local;
		params.cfg = {"hpx.os_threads=1", "hpx.scheduler=local-priority-fifo",
		              "hpx.use_process_mask!=1"};
		REQUIRE(owner_.start(0, nullptr, params));
	}
	~Runtime() { static_cast<void>(owner_.stop()); }
 private:
	hpx::manage_runtime owner_;
};
}  // namespace

namespace hpx_feature_trial::fault_probe {
auto take_ownership() -> std::shared_ptr<void> {
	return std::move(active->ownership);
}
void enter_block() {
	if (active->started.fetch_add(1) == 0) active->first_body.set_value();
	// This native wait deliberately blocks the OS worker before entering any
	// numerical floating-environment scope. It is a test scheduling gate only.
	if (active->hold_body) active->released.wait();
}
void leave_block() noexcept { active->completed.fetch_add(1); }
void after_bulk_launch() {
	if (active->await_started_body) active->first_body_ready.wait();
	active->launched.set_value();
	if (active->fail_after_launch) throw std::bad_alloc{};
}
void after_sender_launch(hpx::future<Result> const& future) {
	active->first_body_ready.wait();
	// Borrow the shared state only while registering. The callback owns no
	// future or trial state; it holds make_future's real receiver after ready
	// publication and before that receiver releases its operation state.
	hpx::traits::future_access<hpx::future<Result>>::get_shared_state(future)
			->set_on_completed([control = active] {
				control->completion_entered.set_value();
				control->completion_released.wait();
			});
	active->release.set_value();
}
void before_sender_drain(hpx::shared_future<void> const& idle) {
	active->completion_ready.wait();
	active->idle_while_receiver_held = idle.is_ready();
	// Release the callback before returning to the drain or any assertion,
	// including on the intentionally broken implementation.
	active->release_completion.set_value();
}
}  // namespace hpx_feature_trial::fault_probe

TEST_CASE("Bulk publication drains accepted work and releases its owner after bookkeeping failure",
          "[hpx-feature-fault]") {
	auto runtime = Runtime{};
	auto executor = hpx::run_as_hpx_thread([] {
		return trial::graph::make_scheduled_executor(
				hpx::resource::get_thread_pool("default"));
	});
	auto control = Control{};
	auto queued = false;
	SECTION("every accepted body is queued behind a blocked worker") {
		control.fail_after_launch = true;
		queued = true;
	}
	SECTION("a body has started but remains outside the numerical scope") {
		control.fail_after_launch = true;
		control.await_started_body = true;
		control.hold_body = true;
	}
	SECTION("successful completion releases detached operation captures") {
		control.hold_body = true;
	}
	auto owner_released = std::promise<void>{};
	auto owner_ready = owner_released.get_future();
	control.ownership = std::shared_ptr<Owner>{new Owner{owner_released}};
	auto ownership = std::weak_ptr<void>{control.ownership};
	active = &control;
	auto blocker_started = std::promise<void>{};
	auto blocker_ready = blocker_started.get_future();
	auto blocker = hpx::future<void>{};
	if (queued) {
		blocker = hpx::async(executor, [&] {
			blocker_started.set_value();
			control.released.wait();
		});
		auto const ready = blocker_ready.wait_for(5s) == std::future_status::ready;
		if (!ready) control.release.set_value();
		REQUIRE(ready);
	}
	auto launched = control.launched.get_future();
	auto published = std::async(std::launch::async, [&] {
		auto snapshot = Published{};
		try {
			auto result = trial::run(trial::Mode::bulk, executor,
			                         trial::Values(32'768, {0.125, 0.25}));
			snapshot.value = result.has_value();
		} catch (std::bad_alloc const&) {
			snapshot.injected_exception = true;
		}
		// Observe at the public/exception boundary, before the test releases or
		// waits for anything else. Later cleanup must not hide premature return.
		snapshot.completed = control.completed.load();
		snapshot.ownership_released = ownership.expired();
		return snapshot;
	});
	auto const accepted = launched.wait_for(5s) == std::future_status::ready;
	CHECK(accepted);
	if (accepted) {
		CHECK(published.wait_for(50ms) == std::future_status::timeout);
		if (queued) CHECK(control.started.load() == 0);
		if (control.await_started_body) CHECK(control.started.load() > 0);
	}
	// Always release before a fatal assertion or get(), including the RED.
	control.release.set_value();
	if (blocker.valid()) blocker.get();
	auto const result = published.get();
	CHECK(result.injected_exception == control.fail_after_launch);
	CHECK(result.value == !control.fail_after_launch);
	CHECK(result.completed == 8);
	CHECK(result.ownership_released);
	// Drain the deliberately broken implementation before runtime teardown.
	// This cleanup cannot change the readiness/snapshot assertions above.
	control.ownership.reset();
	REQUIRE(owner_ready.wait_for(5s) == std::future_status::ready);
	CHECK(control.completed.load() == 8);
	active = nullptr;
}

TEST_CASE("Sender publication drains receiver captures after future readiness",
          "[hpx-feature-fault][hpx-feature-sender-lifetime]") {
	auto runtime = Runtime{};
	auto executor = hpx::run_as_hpx_thread([] {
		return trial::graph::make_scheduled_executor(
				hpx::resource::get_thread_pool("default"));
	});
	auto control = Control{};
	control.hold_body = true;
	auto owner_released = std::promise<void>{};
	auto owner_ready = owner_released.get_future();
	control.ownership = std::shared_ptr<Owner>{new Owner{owner_released}};
	auto ownership = std::weak_ptr<void>{control.ownership};
	active = &control;
	auto result = trial::run(trial::Mode::sender, executor,
	                         trial::Values(32'768, {0.125, 0.25}));
	// These observations are at the synchronous return boundary. The drain
	// snapshot above was taken while the receiver was deterministically held.
	auto const completed_at_return = control.completed.load();
	auto const ownership_released_at_return = ownership.expired();
	CHECK(control.idle_while_receiver_held == false);
	CHECK(result.has_value());
	CHECK(completed_at_return == 8);
	CHECK(ownership_released_at_return);
	// The RED implementation can return before receiver destruction. Drain it
	// before runtime teardown without changing the return-boundary snapshots.
	control.ownership.reset();
	owner_ready.wait();
	active = nullptr;
}
