#include "solver_test_support.hpp"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <variant>

#include "pennylane_inverse_catalog.hpp"

using namespace qsp_tools;
using namespace qsp_tools::solvers;
using namespace test::qsp_solvers;

TEST_CASE("Default pipeline policies admit the degree-3883 inverse family",
          "[unit][qsp][pipeline][inverse-catalog][resource]") {
	auto const* family =
			utils::reader::inverse::PennylaneInverseCatalog::find(1000, 0.01);
	REQUIRE(family != nullptr);
	REQUIRE(family->degree == 3883);

	auto result = run_phase(chebyshev_poly(family->chebyshev_coefficients));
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
			result ? nullptr : std::get_if<weiss::Error>(&result.error().cause());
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
	                                  : static_cast<int>(*weiss_failure)));
	REQUIRE(result.has_value());
	auto const* outcome = phase_outcome(*result);
	REQUIRE(outcome != nullptr);
	auto const& completion = result->reflection().completion;
	auto const& resources = completion.resources();
	constexpr auto former_default_max_work = std::size_t{1} << 30U;
	constexpr auto former_single_solver_tolerance = 1.0e-12;
	CHECK(completion.termination() == weiss::Termination::CertifiedResidual);
	CHECK(completion.residual().upper_bound() <=
	      result->options().completion_tolerance);
	auto const reconstruction =
			result->reflection().direct_certificate.reconstruction_upper_bound();
	REQUIRE(reconstruction.has_value());
	// The direct binary64 interval recurrences rigorously enclose the exact
	// stored objects. Their fixed acceptance budget is distinct from the former
	// single solver tolerance; every actual upper bound remains report evidence.
	CHECK(*reconstruction > former_single_solver_tolerance);
	CHECK(*reconstruction <=
	      result->options().gamma_reconstruction_tolerance);
	auto const gamma_response =
			result->reflection().direct_certificate.response_upper_bound();
	CHECK(gamma_response > former_single_solver_tolerance);
	CHECK(gamma_response <= result->options().gamma_response_tolerance);
	auto const phase_response =
			outcome->evidence.exported_phase_certificate.response_upper_bound();
	CHECK(phase_response > former_single_solver_tolerance);
	CHECK(phase_response <= result->options().phase_response_tolerance);
	REQUIRE(outcome->phases.values().size() == 3884U);
	CHECK(resources.work() > former_default_max_work);
	CHECK(resources.work() <= result->options().completion.max_work);
	CHECK(result->reflection().direct_certificate.plan().work() <=
	      result->options().direct_certificate.max_work);
	CHECK(outcome->evidence.exported_phase_certificate.plan().work() <=
	      result->options().direct_certificate.max_work);
}

TEST_CASE(
		"Unified pipeline certifies every Pennylane inverse family within defaults",
		"[.][unit][qsp][pipeline][inverse-catalog][resources]") {
	auto const defaults = Options{};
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
		auto const& completion = result->reflection().completion;
		auto const& resources = completion.resources();
		CHECK(completion.termination() == weiss::Termination::CertifiedResidual);
		CHECK(completion.residual().upper_bound() <= defaults.completion_tolerance);
		CHECK(resources.iterations() <= defaults.completion.max_iterations);
		CHECK(resources.peak_grid_size() <= defaults.completion.max_grid_size);
		CHECK(resources.peak_workspace_bytes() <=
		      defaults.completion.max_workspace_bytes);
		CHECK(resources.work() <= defaults.completion.max_work);
		CHECK(result->reflection().nlft.logical_work <= defaults.nlft.max_work);
		CHECK(result->reflection().nlft.admitted_workspace_bytes <=
		      defaults.nlft.max_resident_bytes);
		CHECK(result->reflection().direct_certificate.plan().work() <=
		      defaults.direct_certificate.max_work);
		CHECK(outcome->evidence.exported_phase_certificate.plan().work() <=
		      defaults.direct_certificate.max_work);
	}
}

TEST_CASE("Default pipeline certifies the maximum Pennylane inverse family",
          "[.][unit][qsp][pipeline][inverse-catalog][resources][maximum]") {
	auto const* family =
			utils::reader::inverse::PennylaneInverseCatalog::find(1500, 0.001);
	REQUIRE(family != nullptr);
	REQUIRE(family->degree == 8105);
	auto const defaults = Options{};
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
			result ? nullptr : std::get_if<weiss::Error>(&result.error().cause());
	INFO("weiss_failure=" << (maximum_weiss_failure == nullptr
	                                  ? -1
	                                  : static_cast<int>(*maximum_weiss_failure)));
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
	CHECK(result->reflection().completion.termination() ==
	      weiss::Termination::CertifiedResidual);
	CHECK(result->reflection().completion.residual().upper_bound() <=
	      defaults.completion_tolerance);
	CHECK(outcome->evidence.exported_phase_certificate.response_upper_bound() <=
	      defaults.phase_response_tolerance);
	CHECK(result->reflection().completion.resources().work() <=
	      defaults.completion.max_work);
	CHECK(result->reflection().nlft.logical_work <= defaults.nlft.max_work);
	CHECK(outcome->evidence.exported_phase_certificate.plan().work() <=
	      defaults.direct_certificate.max_work);
}
