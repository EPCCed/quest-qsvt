#pragma once

#include <qsp_solver.hpp>

#include <hpx/manage_runtime.hpp>
#include <hpx/modules/resource_partitioner.hpp>
#include <hpx/runtime_local/run_as_hpx_thread.hpp>

#include <complex>
#include <stdexcept>
#include <utility>

namespace qsp_pipeline_test {

using Real = double;
using Scalar = std::complex<Real>;
using Polynomial = qsp_tools::polynomial::Chebyshev<Scalar>;
using Options = qsp_tools::solvers::PipelineOptions<Real>;
using Result = qsp_tools::solvers::PipelineResult<Real>;

struct CertifiedConstant final {
	template <typename Value>
	[[nodiscard]] auto operator()(Value const&) const -> Value {
		return Value{0.25};
	}
};

/// Owns a single-threaded local HPX runtime for the duration of a test.
class RuntimeOwner final {
 public:
	RuntimeOwner() {
		auto parameters = hpx::init_params{};
		parameters.mode = hpx::runtime_mode::local;
		parameters.cfg = {"hpx.os_threads=1", "hpx.scheduler=local-priority-fifo"};
#if !defined(__APPLE__)
		parameters.cfg.emplace_back("hpx.use_process_mask!=1");
#endif
		if (!runtime_.start(0, nullptr, parameters))
			throw std::runtime_error{"test HPX runtime did not start"};
	}
	RuntimeOwner(RuntimeOwner const&) = delete;
	auto operator=(RuntimeOwner const&) -> RuntimeOwner& = delete;
	~RuntimeOwner() { static_cast<void>(runtime_.stop()); }

 private:
	hpx::manage_runtime runtime_;
};

/// Runs `check` with the sequenced executor or an HPX scheduled executor.
template <typename Check>
auto with_executor(bool scheduled, Check check) -> void {
	if (!scheduled) {
		check(qsp_tools::execution::SequencedExecutor{});
		return;
	}
	auto runtime = RuntimeOwner{};
	auto executor = hpx::run_as_hpx_thread([] {
		return qsp_tools::execution::make_scheduled_executor(
				hpx::resource::get_thread_pool("default"));
	});
	check(std::move(executor));
}

}  // namespace qsp_pipeline_test
