#include <qsp_approximation_reciprocal.hpp>
#include <qsp_executor.hpp>

#include <fmt/format.h>
#include <hpx/manage_runtime.hpp>
#include <hpx/modules/resource_partitioner.hpp>
#include <hpx/runtime_local/run_as_hpx_thread.hpp>

#include <string_view>

namespace app = qsp_tools::approximation;
namespace execution = qsp_tools::execution;

namespace {
template <typename Executor, typename Strategy>
auto emit(Executor executor,
          std::string_view execution_name,
          std::string_view case_name,
          Strategy strategy,
          int degree,
          double gap,
          double radius,
          double normalization,
          double strict_slack = 0.0625) -> bool {
	auto request = app::FixedDegreeRequest<double>::create(
			{.degree = degree,
			 .physical_domain = {-radius, radius},
			 .fitting_set = {{-radius, -gap}, {gap, radius}},
			 .normalization = normalization,
			 .strict_slack = strict_slack,
			 .parity = app::ParityRequirement::odd});
	if (!request)
		return false;
	auto source = app::approximate(
			executor, strategy, app::ReciprocalTarget<double>{.gap = gap}, *request);
	if (!source)
		return false;
	auto window_degree = 0;
	auto smoothing = 0.0;
	if constexpr (requires { strategy.window_degree; }) {
		window_degree = strategy.window_degree;
		smoothing = strategy.smoothing;
	}
	fmt::print(
			"{{\"case\":\"{}\",\"executor\":\"{}\",\"method\":\"{}\","
			"\"degree\":{},\"precision_digits\":{},\"map_center\":\"{:a}\","
			"\"map_radius\":\"{:a}\",\"gap\":\"{:a}\",\"window_degree\":{},"
			"\"smoothing\":\"{:a}\",\"normalization\":\"{:a}\","
			"\"strict_slack\":\"{:a}\",\"scale\":\"{:a}\",\"coefficients\":[",
			case_name, execution_name, source->method(), request->degree(),
			source->producing_precision().digits, source->domain_map().center(),
			source->domain_map().scale(), gap, window_degree, smoothing,
			source->request().options().normalization,
			source->request().options().strict_slack, source->output_scale());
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
auto capture(Executor executor, std::string_view name) -> bool {
	return emit(executor, name, "explicit_half",
	            app::SunderhaufReciprocal<double>{}, 3, 0.5, 1, 4) &&
	       emit(executor, name, "window_half",
	            app::WindowedInverse<double>{.window_degree = 4, .smoothing = 2},
	            7, 0.5, 1, 4) &&
	       emit(executor, name, "explicit_narrow",
	            app::SunderhaufReciprocal<double>{}, 31, 0.015625, 1, 256) &&
	       emit(executor, name, "window_narrow",
	            app::WindowedInverse<double>{.window_degree = 8, .smoothing = 8},
	            31, 0.015625, 1, 256) &&
	       emit(executor, name, "explicit_physical",
	            app::SunderhaufReciprocal<double>{}, 7, 0.3, 1.3, 8) &&
	       emit(
						 executor, name, "window_physical",
						 app::WindowedInverse<double>{.window_degree = 4, .smoothing = 2.3},
						 7, 0.3, 1.3, 8) &&
	       emit(executor, name, "explicit_large_radius",
	            app::SunderhaufReciprocal<double>{}, 1, 0.5, 0x1p1023, 1, 0.5) &&
	       emit(executor, name, "explicit_small_radius",
	            app::SunderhaufReciprocal<double>{}, 3, 7 * 0x1.4p-1024 / 8,
	            0x1.4p-1024, 0x1p1023, 0.5);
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
