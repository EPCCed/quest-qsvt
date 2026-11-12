#include "admission.hpp"

#include <qsp_solver.hpp>

#include <complex>
#include <type_traits>
#include <utility>
#include <variant>

namespace {
using namespace qsp_tools;
using namespace qsp_tools::solvers;
using Scalar = std::complex<double>;
static_assert(!std::is_copy_assignable_v<AdmittedSynthesisTarget<double>>);
static_assert(!std::is_move_assignable_v<AdmittedSynthesisTarget<double>>);

auto check(execution::QSPExecutor auto executor) -> bool {
	auto options = PipelineOptions<double>{};
	options.required_contractivity_margin = 0.5;
	auto request = make_polynomial_phase_request(
			polynomial::Chebyshev<Scalar>{{Scalar{}, Scalar{0.5, 0.0}}, 0}, options);
	if (!request)
		return false;
	auto admitted = admit_qsp(executor, std::move(*request));
	if (!admitted || admitted->route() != PipelineRoute::phases ||
	    !admitted->covers_margin(0.5) || admitted->gap_lower_bound() != 0.5 ||
	    admitted->norm_enclosure().work().adaptive_work_units() != 0 ||
	    admitted->norm_enclosure().center() != Scalar{} ||
	    admitted->norm_enclosure().radius() != 1.0)
		return false;
	auto shared = *admitted;
	auto reuse = make_admitted_phase_request(shared, options);
	if (!reuse || &reuse->target().polynomial() != &admitted->polynomial())
		return false;
	auto result = run_qsp(std::move(executor), std::move(*reuse));
	if (!result)
		return false;
	auto const* outcome =
			std::get_if<PhasePipelineOutcome<double>>(&result->outcome());
	return outcome && !outcome->phases.values().empty() &&
	       result->reflection().completion.admission().gap_lower_bound() ==
	           shared.gap_lower_bound();
}
}  // namespace

namespace qsp_admission_consumer {
auto phases(qsp_tools::execution::SequencedExecutor executor) -> bool {
	return check(std::move(executor));
}
auto phases(qsp_tools::execution::ScheduledExecutor executor) -> bool {
	return check(std::move(executor));
}
}  // namespace qsp_admission_consumer
