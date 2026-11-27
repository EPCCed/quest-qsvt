#include <qsp_approximation_constrained.hpp>

#include <fmt/format.h>

#include <algorithm>
#include <cctype>
#include <string_view>

namespace app = qsp_tools::approximation;

template <app::ConstrainedMethod Method>
auto export_cases(bool& first) -> bool {
	auto method = app::ConstrainedMinimax<Method>{};
	method.options.global_bound = 0.75;
	method.options.sampling_nodes = 5;
	method.options.separation_nodes = 129;
	for (auto id : {std::string_view{"inverse"}, std::string_view{"soft_peak"},
	                std::string_view{"physical_singleton"},
	                std::string_view{"cosine_constant"},
	                std::string_view{"colliding_singletons"},
	                std::string_view{"bounded_sign"}}) {
		method.options.global_bound = id == "bounded_sign" ? 0.5 : 0.75;
		method.options.sampling_nodes = id == "bounded_sign" ? 129 : 5;
		auto options = app::FixedDegreeOptions<double>{};
		options.degree = id == "inverse"        ? 1
		                 : id == "soft_peak"    ? 2
		                 : id == "bounded_sign" ? 3
		                                        : 0;
		options.strict_slack = id == "colliding_singletons"              ? 0
		                       : id == "inverse" || id == "bounded_sign" ? 0.5
		                                                                 : 0.25;
		options.parity = id == "inverse" || id == "bounded_sign"
		                     ? app::ParityRequirement::odd
		                     : app::ParityRequirement::even;
		if (id == "inverse" || id == "bounded_sign")
			options.fitting_set = {{-1, -0.5}, {0.5, 1}};
		if (id == "soft_peak")
			options.fitting_set = {{-1, -0.5}, {0, 0}, {0.5, 1}};
		if (id == "physical_singleton") {
			options.physical_domain = {-1, 0};
			options.fitting_set = {{-1, -0.2}, {-0.1, -0.1}};
		}
		if (id == "colliding_singletons") {
			options.physical_domain = {-1, 0};
			options.fitting_set = {{-0x1p-56, -0x1p-56}, {0, 0}};
		}
		auto request = app::FixedDegreeRequest<double>::create(options);
		if (!request)
			return false;
		auto target = [id](double x) {
			if (id == "inverse")
				return 1 / x;
			if (id == "soft_peak")
				return x == 0 ? 1.0 : 0.0;
			if (id == "physical_singleton")
				return x == -0.1 ? 1.0 : 0.0;
			if (id == "colliding_singletons")
				return x == 0 ? 0.5 : 0.0;
			if (id == "bounded_sign")
				return x < 0 ? -1.0 : 1.0;
			return std::cos(x);
		};
		auto result = app::approximate(hpx::execution::sequenced_executor{}, method,
		                               target, *request);
		if (!result || !result->error().sampled_maximum ||
		    result->error().uniform_upper_bound || result->error().minimax_gap)
			return false;
		fmt::print(
				"{}{{\"case\":\"{}\",\"method\":\"{}\",\"degree\":{},"
				"\"precision_digits\":{},\"map_center\":\"{:a}\",\"map_scale\":\"{:a}"
				"\","
				"\"output_scale\":\"{:a}\",\"normalization\":\"{:a}\",\"strict_slack\":"
				"\"{:a}\",\"global_bound\":\"{:a}\","
				"\"sampled_fitting_error\":\"{:a}\",\"fitting_samples\":{},\"fitting_"
				"set\":[",
				first ? "" : ",", id, result->method(), result->requested_degree(),
				result->precision_digits(), result->domain_map().center(),
				result->domain_map().scale(), result->output_scale(),
				options.normalization, options.strict_slack,
				method.options.global_bound, result->error().sampled_maximum->value,
				result->error().sampled_maximum->samples);
		first = false;
		for (std::size_t j = 0; j < result->fitting_set().size(); ++j)
			fmt::print("{}[\"{:a}\",\"{:a}\"]", j == 0 ? "" : ",",
			           result->fitting_set()[j].lower_unchecked(),
			           result->fitting_set()[j].upper_unchecked());
		fmt::print("],\"coefficients\":[");
		for (Eigen::Index k = 0; k < result->coefficients().size(); ++k)
			fmt::print("{}\"{:a}\"", k == 0 ? "" : ",", result->coefficients()[k]);
		fmt::print("]}}");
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
			"\"actual installed API coefficients; numerical "
			"observations\",\"records\":[",
			source);
	auto first = true;
	if (!export_cases<app::ConstrainedMethod::simplex>(first) ||
	    !export_cases<app::ConstrainedMethod::active_set>(first))
		return 1;
	fmt::print("]}}\n");
	return 0;
}
