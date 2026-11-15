#include "admission.hpp"

#include <polynomial.hpp>
#include <qsp_approximation_synthesis.hpp>
#include <qsp_executor.hpp>
#include <qsp_solver.hpp>

#include <hpx/manage_runtime.hpp>
#include <hpx/modules/resource_partitioner.hpp>
#include <hpx/runtime_local/run_as_hpx_thread.hpp>
#include <hpx/runtime_local/runtime_local_fwd.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <concepts>
#include <expected>
#include <numeric>
#include <ranges>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>

namespace qsp_execution = qsp_tools::execution;
namespace qsp_solvers = qsp_tools::solvers;
namespace qsp_approximation = qsp_tools::approximation;

namespace {

static_assert(qsp_execution::QSPExecutor<qsp_execution::SequencedExecutor>);
static_assert(qsp_execution::QSPExecutor<qsp_execution::ScheduledExecutor>);
static_assert(std::copy_constructible<qsp_execution::ScheduledExecutor>);
static_assert(!std::is_polymorphic_v<qsp_execution::ScheduledExecutor>);

// A consumer-owned numerical constructor, deliberately limited to degree one.
// It evaluates the supplied target and reports only finite-sample observations.
struct EndpointLine final {
	static constexpr std::string_view name = "consumer_endpoint_line";
	template <typename Executor, typename Function>
	auto operator()(Executor const& executor,
	                Function const& function,
	                qsp_approximation::FixedDegreeRequest<double> const& request)
			const -> std::expected<qsp_approximation::NumericalConstruction<double>,
			                       qsp_approximation::Failure> {
		return hpx::dataflow(
							 executor,
							 [&]() -> std::expected<
												 qsp_approximation::NumericalConstruction<double>,
												 qsp_approximation::Failure> {
								 if (request.degree() != 1 ||
								     request.fitting_set().size() != 1) {
									 return std::unexpected(qsp_approximation::Failure{
											 .code = qsp_approximation::FailureCode::
													 unsupported_request});
								 }
								 auto const& map = request.domain_map();
								 auto const left = function(map.domain().lower_unchecked());
								 auto const right = function(map.domain().upper_unchecked());
								 auto coefficients = Eigen::VectorXd(2);
								 coefficients << (left + right) / 2.0, (right - left) / 2.0;
								 auto const& fitting = request.fitting_set().front();
								 auto const samples =
										 std::array{fitting.lower_unchecked(),
										            std::midpoint(fitting.lower_unchecked(),
										                          fitting.upper_unchecked()),
										            fitting.upper_unchecked()};
								 auto const error = std::ranges::max(
										 samples | std::views::transform([&](double x) {
											 return std::abs(
													 qsp_tools::chebyshev::evaluate_chebyshev(
															 coefficients, map.standard_argument(x)) -
													 function(x));
										 }));
								 return qsp_approximation::NumericalConstruction<double>{
										 .coefficients = std::move(coefficients),
										 .sampled_maximum =
												 qsp_approximation::SampledMaximum<double>{
														 error, samples.size()}};
							 })
		    .get();
	}
};

[[nodiscard]] auto run_small_approximation(
		qsp_execution::QSPExecutor auto executor) -> bool {
	auto request = qsp_approximation::FixedDegreeRequest<double>::create(
			{.degree = 1, .parity = qsp_approximation::ParityRequirement::odd});
	if (!request) {
		return false;
	}
	auto function = [](double x) { return 0.25 * x; };
	static_assert(
			!qsp_tools::remez::CertifyingRemezFunction<decltype(function), double>);
	auto approximation = qsp_approximation::approximate(executor, EndpointLine{},
	                                                    function, *request);
	if (!approximation || approximation->error().uniform_upper_bound ||
	    !approximation->error().sampled_maximum) {
		return false;
	}
	auto result =
			qsp_solvers::run_approximation_qsp(std::move(executor), *approximation);
	if (!result.synthesis || !result.approximation ||
	    result.approximation->error().uniform_upper_bound) {
		return false;
	}
	auto const* outcome = std::get_if<qsp_solvers::PhasePipelineOutcome<double>>(
			&result.synthesis->outcome());
	return outcome != nullptr && !outcome->phases.values().empty();
}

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
	    !qsp_admission_consumer::phases(qsp_execution::SequencedExecutor{}) ||
	    !qsp_admission_consumer::controls(qsp_execution::SequencedExecutor{}) ||
	    !run_small_approximation(qsp_execution::SequencedExecutor{}) ||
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
		return run_small_pipeline(executor) &&
		               qsp_admission_consumer::phases(executor) &&
		               qsp_admission_consumer::controls(executor) &&
		               run_small_approximation(std::move(executor))
							 ? 0
							 : 3;
	}();

	auto const stopped = runtime.stop();
	if (status != 0) {
		return status;
	}
	return stopped == 0 && hpx::get_runtime_ptr() == nullptr ? 0 : 4;
}
