#include "solver_test_support.hpp"

#include <hpx/modules/executors.hpp>

#include <expected>
#include <utility>

namespace test::qsp_solvers {

auto run_control(Laurent polynomial, Options options) -> ControlResult {
	auto request = qsp_tools::solvers::make_polynomial_control_request(
			std::move(polynomial), std::move(options));
	if (!request) {
		return std::unexpected(std::move(request.error()));
	}
	return qsp_tools::solvers::run_qsp(hpx::execution::sequenced_executor{},
	                                   std::move(*request));
}

}  // namespace test::qsp_solvers
