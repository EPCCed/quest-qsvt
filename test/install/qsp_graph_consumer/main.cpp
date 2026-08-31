#include <quest_qsvt/qsp_tools/polynomial.hpp>
#include <quest_qsvt/qsp_tools/qsp_executor.hpp>
#include <quest_qsvt/qsp_tools/qsp_solver.hpp>

#include <hpx/manage_runtime.hpp>
#include <hpx/modules/resource_partitioner.hpp>
#include <hpx/runtime_local/run_as_hpx_thread.hpp>
#include <hpx/runtime_local/runtime_local_fwd.hpp>

#include <complex>
#include <concepts>
#include <type_traits>
#include <utility>
#include <variant>

namespace qsp_execution = qsp_tools::execution;
namespace qsp_solvers = qsp_tools::solvers;

namespace {

static_assert(qsp_execution::QSPExecutor<qsp_execution::SequencedExecutor>);
static_assert(qsp_execution::QSPExecutor<qsp_execution::ScheduledExecutor>);
static_assert(std::copy_constructible<qsp_execution::ScheduledExecutor>);
static_assert(!std::is_polymorphic_v<qsp_execution::ScheduledExecutor>);

[[nodiscard]] auto run_small_pipeline(qsp_execution::QSPExecutor auto executor)
		-> bool {
	using Scalar = std::complex<double>;
	auto request = qsp_solvers::make_polynomial_phase_request(
			qsp_tools::polynomial::Chebyshev<Scalar>{
					{Scalar{0.0, 0.0}, Scalar{0.5, 0.0}}, 0});
	if (!request) {
		return false;
	}
	auto result = qsp_solvers::run_qsp(std::move(executor), std::move(*request));
	if (!result) {
		return false;
	}
	auto const* outcome = std::get_if<qsp_solvers::PhasePipelineOutcome<double>>(
			&result->outcome());
	return outcome != nullptr && !outcome->phases.values().empty();
}

}  // namespace

int main() {
	if (hpx::get_runtime_ptr() != nullptr ||
	    !run_small_pipeline(qsp_execution::SequencedExecutor{}) ||
	    hpx::get_runtime_ptr() != nullptr) {
		return 1;
	}

	hpx::manage_runtime runtime;
	auto parameters = hpx::init_params{};
	parameters.mode = hpx::runtime_mode::local;
	parameters.cfg = {"hpx.os_threads=2", "hpx.scheduler=local-priority-fifo"};
#if !defined(__APPLE__)
	parameters.cfg.emplace_back("hpx.use_process_mask!=1");
#endif
	if (!runtime.start(0, nullptr, parameters)) {
		return 2;
	}

	auto const status = [&]() -> int {
		auto executor = hpx::run_as_hpx_thread([] {
			auto& pool = hpx::resource::get_thread_pool("default");
			return qsp_execution::make_scheduled_executor(pool);
		});
		return run_small_pipeline(std::move(executor)) ? 0 : 3;
	}();

	auto const stopped = runtime.stop();
	if (status != 0) {
		return status;
	}
	return stopped == 0 && hpx::get_runtime_ptr() == nullptr ? 0 : 4;
}
