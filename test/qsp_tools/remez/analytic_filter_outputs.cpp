#include <qsp_approximation_filters.hpp>
#include <qsp_executor.hpp>

#include <fmt/format.h>
#include <hpx/manage_runtime.hpp>
#include <hpx/modules/resource_partitioner.hpp>
#include <hpx/runtime_local/run_as_hpx_thread.hpp>

#include <string_view>

namespace app = qsp_tools::approximation;
namespace execution = qsp_tools::execution;

namespace {
template <typename Executor, typename Strategy, typename Target>
auto emit(Executor executor,
          std::string_view execution_name,
          std::string_view case_name,
          Strategy strategy,
          Target target,
          app::FixedDegreeOptions<double> options) -> bool {
	auto request = app::FixedDegreeRequest<double>::create(options);
	if (!request)
		return false;
	auto source = app::approximate(executor, strategy, target, *request);
	if (!source)
		return false;
	auto width = 0.0, gap = 0.0, transition = 0.0, smoothing = 0.0;
	if constexpr (requires { target.half_width; })
		width = target.half_width;
	if constexpr (requires { target.gap; })
		gap = target.gap;
	if constexpr (requires { target.transition_width; })
		transition = target.transition_width;
	if constexpr (requires { strategy.smoothing; })
		smoothing = strategy.smoothing;
	fmt::print(
			"{{\"case\":\"{}\",\"executor\":\"{}\",\"method\":\"{}\","
			"\"degree\":{},\"map_center\":\"{:a}\",\"map_radius\":\"{:a}\","
			"\"center\":\"{:a}\",\"half_width\":\"{:a}\",\"gap\":\"{:a}\","
			"\"transition_width\":\"{:a}\",\"smoothing\":\"{:a}\","
			"\"scale\":\"{:a}\",\"coefficients\":[",
			case_name, execution_name, source->method(), request->degree(),
			source->domain_map().center(), source->domain_map().scale(),
			target.center, width, gap, transition, smoothing, source->output_scale());
	for (Eigen::Index j = 0; j < source->coefficients().size(); ++j)
		fmt::print("{}\"{:a}\"", j == 0 ? "" : ",", source->coefficients()[j]);
	fmt::print("],\"fitting_set\":[");
	for (std::size_t j = 0; j < source->fitting_set().size(); ++j)
		fmt::print("{}[\"{:a}\",\"{:a}\"]", j == 0 ? "" : ",",
		           source->fitting_set()[j].lower_unchecked(),
		           source->fitting_set()[j].upper_unchecked());
	fmt::print("]}}\n");
	return true;
}

template <execution::QSPExecutor Executor>
auto capture(Executor executor, std::string_view execution_name) -> bool {
	auto sign =
			app::FixedDegreeOptions<double>{.degree = 7,
			                                .fitting_set = {{-1, -0.25}, {0.25, 1}},
			                                .strict_slack = 0.0625,
			                                .parity = app::ParityRequirement::odd};
	auto window = app::FixedDegreeOptions<double>{
			.degree = 4,
			.fitting_set = {{-1, -0.625}, {-0.375, 0.375}, {0.625, 1}},
			.strict_slack = 0.0625,
			.parity = app::ParityRequirement::even};
	auto isolated = app::FixedDegreeOptions<double>{
			.degree = 2,
			.fitting_set = {{-1, -0.125}, {0, 0}, {0.125, 1}},
			.strict_slack = 0.0625,
			.parity = app::ParityRequirement::even};
	auto shifted_window = app::FixedDegreeOptions<double>{
			.degree = 4,
			.physical_domain = {2, 6},
			.fitting_set = {{2, 3.09375}, {3.40625, 5.59375}, {5.90625, 6}},
			.strict_slack = 0.0625};
	auto shifted_isolated = app::FixedDegreeOptions<double>{
			.degree = 2,
			.physical_domain = {2, 6},
			.fitting_set = {{2, 4.25}, {4.5, 4.5}, {4.75, 6}},
			.strict_slack = 0.0625};
	auto narrow = app::FixedDegreeOptions<double>{
			.degree = 4,
			.fitting_set = {{-1, -0.015625}, {0, 0}, {0.015625, 1}},
			.strict_slack = 0.0625,
			.parity = app::ParityRequirement::even};
	return emit(executor, execution_name, "erf_sign",
	            app::ErfSign<double>{.smoothing = 2},
	            app::SignTarget<double>{.transition_width = 0.5}, sign) &&
	       emit(executor, execution_name, "gaussian_sign",
	            app::GaussianSign<double>{.smoothing = 2},
	            app::SignTarget<double>{.transition_width = 0.5}, sign) &&
	       emit(executor, execution_name, "erf_window",
	            app::ErfWindow<double>{.smoothing = 2},
	            app::WindowTarget<double>{.half_width = 0.5,
	                                      .transition_width = 0.25},
	            window) &&
	       emit(executor, execution_name, "gaussian_window",
	            app::GaussianWindow<double>{.smoothing = 2},
	            app::WindowTarget<double>{.half_width = 0.5,
	                                      .transition_width = 0.25},
	            window) &&
	       emit(executor, execution_name, "isolated",
	            app::LinTongIsolated<double>{},
	            app::IsolatedTarget<double>{.gap = 0.125}, isolated) &&
	       emit(
						 executor, execution_name, "shifted_erf_window",
						 app::ErfWindow<double>{.smoothing = 2},
						 app::WindowTarget<double>{
								 .center = 4.5, .half_width = 1.25, .transition_width = 0.3125},
						 shifted_window) &&
	       emit(
						 executor, execution_name, "shifted_gaussian_window",
						 app::GaussianWindow<double>{.smoothing = 2},
						 app::WindowTarget<double>{
								 .center = 4.5, .half_width = 1.25, .transition_width = 0.3125},
						 shifted_window) &&
	       emit(executor, execution_name, "shifted_isolated",
	            app::LinTongIsolated<double>{},
	            app::IsolatedTarget<double>{.center = 4.5, .gap = 0.25},
	            shifted_isolated) &&
	       emit(executor, execution_name, "narrow_isolated",
	            app::LinTongIsolated<double>{},
	            app::IsolatedTarget<double>{.gap = 0.015625}, narrow);
}
}  // namespace

int main() {
	if (!capture(execution::SequencedExecutor{}, "sequenced"))
		return 1;
	auto runtime = hpx::manage_runtime{};
	auto parameters = hpx::init_params{};
	parameters.mode = hpx::runtime_mode::local;
	parameters.cfg = {"hpx.os_threads=1", "hpx.scheduler=local-priority-fifo"};
#if !defined(__APPLE__)
	parameters.cfg.emplace_back("hpx.use_process_mask!=1");
#endif
	if (!runtime.start(0, nullptr, parameters))
		return 2;
	auto const success = [&] {
		auto executor = hpx::run_as_hpx_thread([] {
			return execution::make_scheduled_executor(
					hpx::resource::get_thread_pool("default"));
		});
		return capture(executor, "hpx");
	}();
	auto const stopped = runtime.stop();
	return success && stopped == 0 ? 0 : 3;
}
