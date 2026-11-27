#include "admission.hpp"
#include "analytic_filters.hpp"
#include "reciprocals.hpp"

#include <polynomial.hpp>
#include <qsp_approximation_synthesis.hpp>
#include <qsp_executor.hpp>
#include <qsp_solver.hpp>

#include <fmt/format.h>

#include <hpx/manage_runtime.hpp>
#include <hpx/modules/resource_partitioner.hpp>
#include <hpx/runtime_local/run_as_hpx_thread.hpp>
#include <hpx/runtime_local/runtime_local_fwd.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <concepts>
#include <cstdio>
#include <expected>
#include <numeric>
#include <ranges>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace qsp_execution = qsp_tools::execution;
namespace qsp_solvers = qsp_tools::solvers;
namespace qsp_approximation = qsp_tools::approximation;

namespace {

auto checked(bool passed, std::string_view label) -> bool {
	if (!passed)
		fmt::print(stderr, "QSP installed consumer failed: {}\n", label);
	return passed;
}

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
	return result.synthesis->numerical &&
	       !result.synthesis->numerical->phases.values().empty();
}

[[nodiscard]] auto run_small_pipeline(qsp_execution::QSPExecutor auto executor)
		-> bool {
	using Scalar = std::complex<double>;
	using Dispatch = qsp_execution::BlockDispatch;
	auto baseline = std::vector<double>{};
	for (auto dispatch :
	     {Dispatch::individual, Dispatch::bulk, Dispatch::chunked}) {
		auto options = qsp_solvers::PipelineOptions<double>{};
		options.completion.block_execution = {dispatch, 2};
		options.retention.source = true;
		options.retention.completion = true;
		auto polynomial = qsp_tools::polynomial::Chebyshev<Scalar>{
				{Scalar{0.0, 0.0}, Scalar{0.5, 0.0}}, 0};
		auto request =
				qsp_solvers::make_polynomial_phase_request(polynomial, options);
		if (!request)
			return false;
		auto result = qsp_solvers::run_qsp(executor, std::move(*request));
		if (!result || !result->numerical || result->execution_failure ||
		    !result->retained || !result->retained->completion)
			return false;
		auto const& values = result->numerical->phases.values();
		if (values.empty())
			return false;
		if (baseline.empty())
			baseline.assign(values.begin(), values.end());
		else if (!std::ranges::equal(values, baseline))
			return false;

		// A later resource rejection preserves the completed Weiss artifact.
		options.nlft.max_resident_bytes = 1;
		auto limited =
				qsp_solvers::make_polynomial_phase_request(polynomial, options);
		if (!limited)
			return false;
		auto failed = qsp_solvers::run_qsp(executor, std::move(*limited));
		if (failed || failed.error().location().stage !=
		                  qsp_solvers::PipelineStage::inverse_nlft)
			return false;
		auto evidence = failed.error().available_evidence();
		if (!evidence || !evidence->source || !evidence->completion ||
		    evidence->completion->resources().work() !=
		        result->retained->completion->resources().work())
			return false;
		if (!(evidence->completion->factor().coeffs_dense().array() ==
		      result->retained->completion->factor().coeffs_dense().array())
		         .all())
			return false;
		options.completion.block_execution.blocks_per_chunk = 0;
		if (qsp_solvers::make_polynomial_phase_request(polynomial, options))
			return false;
	}
	return true;
}

}  // namespace

int main() {
	if (!checked(hpx::get_runtime_ptr() == nullptr, "initial runtime absence") ||
	    !checked(run_small_pipeline(qsp_execution::SequencedExecutor{}),
	             "sequenced phase pipeline") ||
	    !checked(qsp_admission_consumer::phases(qsp_execution::SequencedExecutor{}),
	             "sequenced phase admission") ||
	    !checked(qsp_admission_consumer::controls(qsp_execution::SequencedExecutor{}),
	             "sequenced control admission") ||
	    !checked(qsp_filter_consumer::verify(qsp_execution::SequencedExecutor{}),
	             "sequenced analytic filters") ||
	    !checked(qsp_reciprocal_consumer::verify(qsp_execution::SequencedExecutor{}),
	             "sequenced reciprocal methods") ||
	    !checked(run_small_approximation(qsp_execution::SequencedExecutor{}),
	             "sequenced approximation") ||
	    !checked(hpx::get_runtime_ptr() == nullptr, "sequenced runtime absence")) {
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
		return checked(run_small_pipeline(executor), "scheduled phase pipeline") &&
		               checked(qsp_admission_consumer::phases(executor),
		                       "scheduled phase admission") &&
		               checked(qsp_admission_consumer::controls(executor),
		                       "scheduled control admission") &&
		               checked(qsp_filter_consumer::verify(executor),
		                       "scheduled analytic filters") &&
		               checked(qsp_reciprocal_consumer::verify(executor),
		                       "scheduled reciprocal methods") &&
		               checked(run_small_approximation(std::move(executor)),
		                       "scheduled approximation")
							 ? 0
							 : 3;
	}();

	auto const stopped = runtime.stop();
	if (status != 0) {
		return status;
	}
	return stopped == 0 && hpx::get_runtime_ptr() == nullptr ? 0 : 4;
}
