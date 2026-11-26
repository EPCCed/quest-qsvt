#include <fmt/format.h>
#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <stdexcept>
#include "native_contract.hpp"
#include "native_normalization.hpp"
namespace test::approximation_bench {
auto parse_scalar(std::string const& text) -> double {
	char* end{};
	errno = 0;
	auto value = std::strtod(text.c_str(), &end);
	if (end == text.c_str() || *end != '\0' || !std::isfinite(value) ||
	    errno == ERANGE)
		throw std::invalid_argument{"invalid finite native scalar"};
	return value;
}
auto scalar_text(double value) -> std::string {
	return fmt::format("{:a}", value);
}
auto fixture(Request const& request) -> Construction {
	auto result = Construction{};
	auto rounding = NativeNearestRounding{};
	if (!rounding.admitted()) {
		result.failure = Failure{"materialization", "rounding_mode_failure", 0, {}};
		return result;
	}
	if (request.raw_coefficients.size() > request.max_coefficients) {
		result.failure =
				Failure{"materialization", "resource_limit", 0,
				        Resource{"coefficients", request.raw_coefficients.size(),
				                 request.max_coefficients}};
		return result;
	}
	result.coefficients.resize(request.raw_coefficients.size());
	std::ranges::transform(request.raw_coefficients, result.coefficients.begin(),
	                       [scale = request.output_scale](auto const& text) {
													 return parse_scalar(text) * scale;
												 });
	while (result.coefficients.size() > 1 && result.coefficients.back() == 0.0)
		result.coefficients.pop_back();
	if (!rounding.restore())
		result.failure = Failure{"materialization", "rounding_mode_failure", 0, {}};
	return result;
}
auto metadata(Request const& request) -> Row {
	if (!normalization_consistent(request))
		throw std::invalid_argument{"output scale disagrees with native normalization"};
	auto row = Row{};
	row.case_id = request.case_id;
	row.candidate_id = request.candidate_id;
	row.name = request.name;
	row.method = request.method;
	row.route = request.route;
	row.executor = request.executor;
	row.mode = request.mode;
	row.request_sha256 = request.request_sha256;
	row.effective_workers = request.workers;
	row.output_scale_native = scalar_text(request.output_scale);
	row.normalization_native = scalar_text(request.normalization);
	row.strict_slack_native = scalar_text(request.strict_slack);
	row.required_margin_native =
			scalar_text(request.required_contractivity_margin);
	return row;
}
}  // namespace test::approximation_bench
