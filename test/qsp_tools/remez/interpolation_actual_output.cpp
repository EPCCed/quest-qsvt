#include <qsp_approximation_interpolation.hpp>

#include <fmt/format.h>

#include <algorithm>
#include <cctype>
#include <string_view>

namespace app = qsp_tools::approximation;

template <app::InterpolationGrid Grid>
auto export_grid(bool& first) -> bool {
	for (auto degree : {0, 8, 9, 16}) {
		auto request = app::FixedDegreeRequest<double>::create(
				{.degree = degree, .physical_domain = {2, 6}, .normalization = 2,
				 .strict_slack = 0.125, .parity = app::ParityRequirement::even});
		if (!request) return false;
		auto method = app::FftChebyshev<Grid, double>{};
		auto result = app::approximate(hpx::execution::sequenced_executor{}, method,
			[](double x) { return std::cos((x - 4) / 2) + 0.125; }, *request);
		if (!result) return false;
		fmt::print("{}{{\"method\":\"{}\",\"degree\":{},"
		           "\"map_center\":\"{:a}\",\"map_scale\":\"{:a}\","
		           "\"output_scale\":\"{:a}\",\"coefficients\":[",
		           first ? "" : ",", result->method(), degree,
		           result->domain_map().center(), result->domain_map().scale(),
		           result->output_scale());
		first = false;
		for (Eigen::Index k = 0; k < result->coefficients().size(); ++k)
			fmt::print("{}\"{:a}\"", k == 0 ? "" : ",", result->coefficients()[k]);
		fmt::print("]}}");
	}
	return true;
}

auto main(int argc, char** argv) -> int {
	if (argc != 2) return 2;
	auto source = std::string_view{argv[1]};
	if (source.size() != 40 || !std::ranges::all_of(source, [](unsigned char c) {
		    return std::isxdigit(c) != 0;
	    })) return 2;
	fmt::print("{{\"source_commit\":\"{}\",\"classification\":"
	           "\"actual installed API coefficients; numerical observations\","
	           "\"target\":\"cos((x-4)/2)+1/8\",\"records\":[", source);
	auto first = true;
	if (!export_grid<app::InterpolationGrid::extrema>(first) ||
	    !export_grid<app::InterpolationGrid::roots>(first)) return 1;
	fmt::print("]}}\n");
	return 0;
}
