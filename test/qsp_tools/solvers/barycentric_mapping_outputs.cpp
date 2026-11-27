#include <qsp_approximation_barycentric.hpp>

#include <fmt/format.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <limits>
#include <string_view>

namespace app = qsp_tools::approximation;

auto main(int argc, char** argv) -> int {
	if (argc != 2)
		return 2;
	auto source = std::string_view{argv[1]};
	if (source.size() != 40 || !std::ranges::all_of(source, [](unsigned char c) {
				return std::isxdigit(c) != 0;
			}))
		return 2;
	fmt::print("{{\"source_commit\":\"{}\",\"classification\":"
	           "\"actual installed API affine-map observations\",\"records\":[", source);
	auto const epsilon = std::numeric_limits<double>::epsilon();
	auto first = true;
	for (auto domain : {std::array{1.0, 1 + 3 * epsilon}, std::array{2.0, 6.0}}) {
		auto request = app::FixedDegreeRequest<double>::create(
				{.degree = 1, .physical_domain = {domain[0], domain[1]}});
		if (!request)
			return 1;
		auto method = app::BarycentricRemez<double>{};
		method.options.initial_references = {-1, -1.0 / 3, 1};
		method.options.sampling_nodes = 3;
		method.options.optimizer_tolerance = 0.26;
		auto const& map = request->domain_map();
		auto calls = std::size_t{};
		auto result = app::approximate(hpx::execution::sequenced_executor{}, method,
				[&](double x) { ++calls; return (x - map.center()) / map.scale(); }, *request);
		fmt::print("{}{{\"lower\":\"{:a}\",\"upper\":\"{:a}\","
		           "\"map_center\":\"{:a}\",\"map_scale\":\"{:a}\","
		           "\"upper_standard\":\"{:a}\",\"target_calls\":{},\"accepted\":{}",
		           first ? "" : ",", domain[0], domain[1], map.center(), map.scale(),
		           map.standard_argument(domain[1]), calls, result.has_value());
		first = false;
		if (!result) {
			fmt::print(",\"unsupported_request\":{}}}",
			           result.error().code == app::FailureCode::unsupported_request);
			continue;
		}
		if (!result->error().sampled_maximum)
			return 1;
		fmt::print(",\"method\":\"{}\",\"sampled_maximum\":\"{:a}\",\"coefficients\":[",
		           result->method(), result->error().sampled_maximum->value);
		for (Eigen::Index k = 0; k < result->coefficients().size(); ++k)
			fmt::print("{}\"{:a}\"", k == 0 ? "" : ",", result->coefficients()[k]);
		fmt::print("],\"observations\":[");
		auto initial = true;
		for (double physical : {domain[0], map.center(), domain[1]}) {
			auto const target = (physical - map.center()) / map.scale();
			auto const value = result->evaluate(physical);
			fmt::print("{}{{\"physical\":\"{:a}\",\"target\":\"{:a}\","
			           "\"value\":\"{:a}\",\"absolute_residual\":\"{:a}\"}}",
			           initial ? "" : ",", physical, target, value, std::abs(value - target));
			initial = false;
		}
		fmt::print("]}}");
	}
	fmt::print("]}}\n");
	return 0;
}
