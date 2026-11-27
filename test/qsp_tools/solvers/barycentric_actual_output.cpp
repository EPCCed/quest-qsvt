#include <qsp_approximation_barycentric.hpp>

#include <fmt/format.h>

#include <algorithm>
#include <cctype>
#include <cmath>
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
	           "\"actual installed API coefficients; numerical observations\","
	           "\"records\":[", source);
	auto first = true;
	for (auto target : {std::string_view{"sine"}, std::string_view{"cosine"}}) {
		for (auto degree : {1, 4}) {
			auto request = app::FixedDegreeRequest<double>::create(
					{.degree = degree,
					 .physical_domain = {2, 6},
					 .normalization = 2,
					 .strict_slack = 0.0625});
			if (!request)
				return 1;
			auto result = app::approximate(hpx::execution::sequenced_executor{},
			    app::BarycentricRemez<double>{}, [=](double x) {
				    auto const standard = (x - 4) / 2;
				    return target == "sine" ? std::sin(standard) : std::cos(standard);
			    }, *request);
			if (!result)
				return 1;
			fmt::print("{}{{\"method\":\"{}\",\"target\":\"{}\",\"degree\":{},"
			           "\"map_center\":\"{:a}\",\"map_scale\":\"{:a}\","
			           "\"output_scale\":\"{:a}\",\"coefficients\":[",
			           first ? "" : ",", result->method(), target, degree,
			           result->domain_map().center(), result->domain_map().scale(),
			           result->output_scale());
			first = false;
			for (Eigen::Index k = 0; k < result->coefficients().size(); ++k)
				fmt::print("{}\"{:a}\"", k == 0 ? "" : ",", result->coefficients()[k]);
			fmt::print("]}}");
		}
	}
	fmt::print("]}}\n");
	return 0;
}
