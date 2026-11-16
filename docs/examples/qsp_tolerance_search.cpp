#include <qsp_approximation_search.hpp>

#include <hpx/modules/executors.hpp>

#include <variant>

int main() {
	namespace approximation = qsp_tools::approximation;
	auto request = approximation::ToleranceRequest<double>::create(
			{.construction = {.degree = 0},
			 .criterion = {.tolerance = 1e-10},
			 .limits = {.max_degree = 2},
			 .retention = approximation::CandidateRetention::last_complete});
	if (!request) {
		return 1;
	}
	auto target = []<typename Scalar>(Scalar const& x) -> Scalar {
		return x / Scalar{4};
	};
	auto result = approximation::approximate_tolerance(
			hpx::execution::sequenced_executor{},
			approximation::CertifiedRemez<double>{}, target, *request);
	if (!result.result || result.failure || !result.accepted_error) {
		return 2;
	}
	auto const* bound = std::get_if<approximation::UniformUpperBound<double>>(
			&*result.accepted_error);
	return bound != nullptr && bound->value <= request->criterion().tolerance &&
	               result.result->requested_degree() == 1
						 ? 0
						 : 3;
}
