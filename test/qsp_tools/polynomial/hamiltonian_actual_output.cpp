#include <qsp_approximation_hamiltonian.hpp>
#include <qsp_approximation_synthesis.hpp>

#include <fmt/format.h>

#include <algorithm>
#include <cctype>
#include <string_view>

namespace app = qsp_tools::approximation;
namespace solvers = qsp_tools::solvers;

template <typename Values>
void print_values(Values const& values) {
	fmt::print("[");
	auto first = true;
	for (auto value : values) {
		fmt::print("{}\"{:a}\"", first ? "" : ",", value);
		first = false;
	}
	fmt::print("]");
}

auto export_action(double physical_time, bool& first) -> bool {
	auto options =
			app::FixedDegreeOptions<double>{.degree = 12,
			                                .physical_domain = {-2, 2},
			                                .normalization = 2,
			                                .strict_slack = 0.125,
			                                .parity = app::ParityRequirement::even};
	auto cosine_request = app::FixedDegreeRequest<double>::create(options);
	options.parity = app::ParityRequirement::odd;
	auto sine_request = app::FixedDegreeRequest<double>::create(options);
	if (!cosine_request || !sine_request)
		return false;
	auto executor = qsp_tools::execution::SequencedExecutor{};
	auto cosine = app::approximate(executor, app::JacobiAnger<double>{},
	                               app::HamiltonianCosine<double>{physical_time},
	                               *cosine_request);
	auto sine = app::approximate(executor, app::JacobiAnger<double>{},
	                             app::HamiltonianSine<double>{physical_time},
	                             *sine_request);
	if (!cosine || !sine)
		return false;
	auto cosine_phases = solvers::run_approximation_qsp(executor, *cosine);
	auto sine_phases = solvers::run_approximation_qsp(executor, *sine);
	if (!cosine_phases.synthesis || !cosine_phases.synthesis->numerical ||
	    !sine_phases.synthesis || !sine_phases.synthesis->numerical)
		return false;
	fmt::print(
			"{}{{\"physical_time\":\"{:a}\",\"alpha\":\"0x1p+1\","
			"\"output_scale\":\"{:a}\",\"degree\":12,\"cosine_coefficients\":",
			first ? "" : ",", physical_time, cosine->output_scale());
	first = false;
	print_values(cosine->coefficients());
	fmt::print(",\"sine_coefficients\":");
	print_values(sine->coefficients());
	fmt::print(
			",\"action_input\":{{\"case_id\":\"production-{}\","
			"\"candidate_id\":\"jacobi_anger_fixed\",\"executor\":\"sequenced\","
			"\"physical_time\":{},\"effective_time\":{},\"encoding_alpha\":2,"
			"\"output_scale\":{},\"normalized_accuracy_threshold\":1e-6,"
			"\"cosine_phases\":",
			physical_time < 0 ? "negative" : "positive", physical_time,
			2 * physical_time, cosine->output_scale());
	print_values(cosine_phases.synthesis->numerical->phases.values());
	fmt::print(",\"sine_phases\":");
	print_values(sine_phases.synthesis->numerical->phases.values());
	fmt::print("}}}}");
	return true;
}

template <app::JacobiAngerTail Bound>
auto export_tails(bool& first) -> bool {
	auto prototype = app::FixedDegreeRequest<double>::create({.degree = 0});
	if (!prototype)
		return false;
	for (auto time : {1.0, 4.0, 16.0, 64.0, 128.0}) {
		auto selection = app::select_jacobi_anger_degree<Bound>(
				app::HamiltonianCosine<double>{time}, *prototype,
				{.tolerance = 1e-6, .max_degree = 256});
		if (!selection)
			return false;
		fmt::print(
				"{}{{\"bound\":\"{}\",\"effective_time\":\"{:a}\","
				"\"degree\":{},\"log_tail_estimate\":\"{:a}\"}}",
				first ? "" : ",",
				Bound == app::JacobiAngerTail::kapteyn ? "kapteyn" : "factorial", time,
				selection->request.degree(), selection->log_tail_estimate);
		first = false;
	}
	return true;
}

auto main(int argc, char** argv) -> int {
	if (argc != 2)
		return 2;
	auto source = std::string_view{argv[1]};
	if (source.size() != 40 || !std::ranges::all_of(source, [](unsigned char c) {
				return std::isxdigit(c) != 0;
			}))
		return 2;
	fmt::print(
			"{{\"source_commit\":\"{}\",\"classification\":"
			"\"actual installed API coefficients and phases; numerical "
			"observations\","
			"\"records\":[",
			source);
	auto first = true;
	if (!export_action(-0.5, first) || !export_action(0.5, first))
		return 1;
	fmt::print("],\"tails\":[");
	first = true;
	if (!export_tails<app::JacobiAngerTail::factorial>(first) ||
	    !export_tails<app::JacobiAngerTail::kapteyn>(first))
		return 1;
	fmt::print("]}}\n");
	return 0;
}
