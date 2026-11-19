#include "solver_test_support.hpp"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <variant>

#include "pennylane_inverse_catalog.hpp"

using namespace qsp_tools;
using namespace qsp_tools::solvers;
using namespace test::qsp_solvers;

namespace {
auto selected_certificate_options() -> Options {
	auto options = Options{};
	options.analysis.phase_certificate = true;
	options.analysis.reflection_certificate = true;
	return options;
}
auto const& reflection(PhaseSynthesisResult<Real> const& result) {
	REQUIRE(result.analysis.reflection_certificate);
	REQUIRE(result.analysis.reflection_certificate->has_value());
	return result.analysis.reflection_certificate->value();
}
auto const& phases(PhaseSynthesisResult<Real> const& result) {
	REQUIRE(result.analysis.phase_certificate);
	REQUIRE(result.analysis.phase_certificate->has_value());
	return result.analysis.phase_certificate->value().report();
}
}  // namespace

TEST_CASE(
		"Selected certificates fit default resources for the degree-3883 inverse "
		"family",
		"[unit][qsp][pipeline][inverse-catalog][resource]") {
	auto const* family =
			utils::reader::inverse::PennylaneInverseCatalog::find(1000, 0.01);
	REQUIRE(family != nullptr);
	REQUIRE(family->degree == 3883);

	auto const defaults = selected_certificate_options();
	auto result =
			run_phase(chebyshev_poly(family->chebyshev_coefficients), defaults);
	INFO("family=" << family->id);
	INFO("failure_code=" << (result ? -1
	                                : static_cast<int>(result.error().code())));
	INFO("failure_stage=" << (result ? -1
	                                 : static_cast<int>(
																				 result.error().location().stage)));
	INFO("failure_index=" << (result ? 0U : result.error().location().index));
	auto const* tolerance_failure =
			result ? nullptr
			       : std::get_if<PipelineToleranceFailure<Real>>(
									 &result.error().cause());
	auto const* weiss_failure =
			result ? nullptr
			       : std::get_if<PipelineCompletionFailure<Real>>(
									 &result.error().cause());
	INFO("tolerance_kind=" << (tolerance_failure == nullptr
																 ? -1
																 : static_cast<int>(tolerance_failure->kind)));
	INFO("certified_upper_bound=" << (tolerance_failure == nullptr
																				? -1.0
																				: tolerance_failure->upper_bound));
	INFO("configured_tolerance="
	     << (tolerance_failure == nullptr ? -1.0 : tolerance_failure->tolerance));
	INFO("weiss_failure=" << (weiss_failure == nullptr
																? -1
																: static_cast<int>(weiss_failure->cause)));
	REQUIRE(result.has_value());
	auto const* outcome = phase_outcome(*result);
	REQUIRE(outcome != nullptr);
	auto const& completion = reflection(*result).completion();
	auto const& resources = completion.resources();
	constexpr auto former_single_solver_tolerance = 1.0e-12;
	CHECK(completion.termination() == weiss::Termination::CertifiedResidual);
	CHECK(completion.admission().gap_lower_bound() >=
	      defaults.required_contractivity_margin);
	CHECK(completion.residual().upper_bound() <= defaults.completion_tolerance);
	auto const reconstruction =
			reflection(*result).report().reconstruction_upper_bound();
	REQUIRE(reconstruction.has_value());
	// The direct binary64 interval recurrences rigorously enclose the exact
	// stored objects. Their fixed acceptance budget is distinct from the former
	// single solver tolerance; every actual upper bound remains report evidence.
	CHECK(*reconstruction > former_single_solver_tolerance);
	CHECK(*reconstruction <= 1e-11);
	auto const gamma_response =
			reflection(*result).report().response_upper_bound();
	CHECK(gamma_response > former_single_solver_tolerance);
	CHECK(gamma_response <= 1e-11);
	auto const phase_response = phases(*result).response_upper_bound();
	CHECK(phase_response > former_single_solver_tolerance);
	CHECK(phase_response <= 1e-11);
	REQUIRE(outcome->phases.values().size() == 3884U);
	CHECK(resources.work() <= defaults.completion.max_work);
	CHECK(reflection(*result).report().plan().work() <=
	      defaults.analysis.direct_certificate.max_work);
	CHECK(phases(*result).plan().work() <=
	      defaults.analysis.direct_certificate.max_work);
}

TEST_CASE(
		"Selected analysis certifies every Pennylane inverse family within default "
		"resources",
		"[.][unit][qsp][pipeline][inverse-catalog][resources]") {
	auto const defaults = selected_certificate_options();
	for (auto const& family :
	     utils::reader::inverse::PennylaneInverseCatalog::families()) {
		INFO("family=" << family.id);
		INFO("degree=" << family.degree);
		auto result =
				run_phase(chebyshev_poly(family.chebyshev_coefficients), defaults);
		INFO("failure_code=" << (result ? -1
		                                : static_cast<int>(result.error().code())));
		INFO("failure_stage=" << (result ? -1
		                                 : static_cast<int>(
																					 result.error().location().stage)));
		INFO("failure_index=" << (result ? 0U : result.error().location().index));
		auto const* tolerance_failure =
				result ? nullptr
				       : std::get_if<PipelineToleranceFailure<Real>>(
										 &result.error().cause());
		INFO(
				"tolerance_kind=" << (tolerance_failure == nullptr
																	? -1
																	: static_cast<int>(tolerance_failure->kind)));
		INFO("certified_upper_bound=" << (tolerance_failure == nullptr
																					? -1.0
																					: tolerance_failure->upper_bound));
		INFO("configured_tolerance=" << (tolerance_failure == nullptr
																				 ? -1.0
																				 : tolerance_failure->tolerance));
		REQUIRE(result.has_value());
		auto const* outcome = phase_outcome(*result);
		REQUIRE(outcome != nullptr);
		auto const& completion = reflection(*result).completion();
		auto const& resources = completion.resources();
		CHECK(completion.termination() == weiss::Termination::CertifiedResidual);
		CHECK(completion.residual().upper_bound() <= defaults.completion_tolerance);
		CHECK(resources.iterations() <= defaults.completion.max_iterations);
		CHECK(resources.peak_grid_size() <= defaults.completion.max_grid_size);
		CHECK(resources.peak_workspace_bytes() <=
		      defaults.completion.max_workspace_bytes);
		CHECK(resources.work() <= defaults.completion.max_work);
		CHECK(outcome->facts.inverse.logical_work <= defaults.nlft.max_work);
		CHECK(outcome->facts.inverse.admitted_workspace_bytes <=
		      defaults.nlft.max_resident_bytes);
		CHECK(reflection(*result).report().plan().work() <=
		      defaults.analysis.direct_certificate.max_work);
		CHECK(phases(*result).plan().work() <=
		      defaults.analysis.direct_certificate.max_work);
	}
}

TEST_CASE("Selected analysis certifies the maximum Pennylane inverse family",
          "[.][unit][qsp][pipeline][inverse-catalog][resources][maximum]") {
	auto const* family =
			utils::reader::inverse::PennylaneInverseCatalog::find(1500, 0.001);
	REQUIRE(family != nullptr);
	REQUIRE(family->degree == 8105);
	auto const defaults = selected_certificate_options();
	CHECK(defaults.completion_tolerance == 2.0e-12);
	auto result =
			run_phase(chebyshev_poly(family->chebyshev_coefficients), defaults);
	INFO("family=" << family->id);
	INFO("failure_code=" << (result ? -1
	                                : static_cast<int>(result.error().code())));
	INFO("failure_stage=" << (result ? -1
	                                 : static_cast<int>(
																				 result.error().location().stage)));
	INFO("failure_index=" << (result ? 0U : result.error().location().index));
	auto const* tolerance_failure =
			result ? nullptr
			       : std::get_if<PipelineToleranceFailure<Real>>(
									 &result.error().cause());
	INFO("tolerance_kind=" << (tolerance_failure == nullptr
																 ? -1
																 : static_cast<int>(tolerance_failure->kind)));
	INFO("certified_upper_bound=" << (tolerance_failure == nullptr
																				? -1.0
																				: tolerance_failure->upper_bound));
	INFO("configured_tolerance="
	     << (tolerance_failure == nullptr ? -1.0 : tolerance_failure->tolerance));
	auto const* maximum_weiss_failure =
			result ? nullptr
			       : std::get_if<PipelineCompletionFailure<Real>>(
									 &result.error().cause());
	INFO("weiss_failure=" << (maximum_weiss_failure == nullptr
																? -1
																: static_cast<int>(
																			maximum_weiss_failure->cause)));
	INFO("direct_response_bound="
	     << (tolerance_failure == nullptr ||
	                 !tolerance_failure->direct_report.has_value()
							 ? -1.0
							 : tolerance_failure->direct_report->response_upper_bound()));
	REQUIRE(result.has_value());
	auto const* outcome = phase_outcome(*result);
	REQUIRE(outcome != nullptr);
	CHECK(outcome->phases.values().size() ==
	      static_cast<std::size_t>(family->degree) + 1U);
	CHECK(reflection(*result).completion().termination() ==
	      weiss::Termination::CertifiedResidual);
	CHECK(reflection(*result).completion().residual().upper_bound() <=
	      defaults.completion_tolerance);
	CHECK(phases(*result).response_upper_bound() <= 1e-11);
	CHECK(reflection(*result).completion().resources().work() <=
	      defaults.completion.max_work);
	CHECK(outcome->facts.inverse.logical_work <= defaults.nlft.max_work);
	CHECK(phases(*result).plan().work() <=
	      defaults.analysis.direct_certificate.max_work);
}
