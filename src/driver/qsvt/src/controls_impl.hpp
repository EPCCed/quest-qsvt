#pragma once

#include "detail.hpp"

namespace qsvt::driver::impl::control_detail {

using PipelineResult = driver_common::qsp_solvers::PipelineResult<double>;

[[nodiscard]] inline auto catalog_attempt(inverse_family const& family,
                                          std::size_t retry_tier)
		-> driver_common::QspCatalogAttempt {
	auto const families = inverse_catalog::families();
	auto const found = std::ranges::find_if(families, [&](auto const& candidate) {
		return candidate.id == family.id;
	});
	return {
			.catalog_index = static_cast<std::size_t>(
					std::ranges::distance(families.begin(), found)),
			.retry_tier = retry_tier,
	};
}

template <typename Execution>
[[nodiscard]] auto run_control_pipeline(
		Execution& execution,
		driver_common::PolyVariant polynomial,
		std::optional<driver_common::QspCatalogAttempt> catalog = std::nullopt)
		-> std::expected<PipelineResult, std::string> {
	return std::visit(
			[&]<typename Polynomial>(
					Polynomial&& value) -> std::expected<PipelineResult, std::string> {
				auto request =
						driver_common::qsp_solvers::make_polynomial_control_request(
								std::forward<Polynomial>(value));
				if (!request) {
					return PipelineResult{std::unexpected(std::move(request.error()))};
				}
				return execution.run(std::move(*request), catalog);
			},
			std::move(polynomial));
}

template <typename Execution>
[[nodiscard]] auto run_phase_pipeline(
		Execution& execution,
		driver_common::PolyVariant polynomial,
		std::optional<driver_common::QspCatalogAttempt> catalog = std::nullopt)
		-> std::expected<PipelineResult, std::string> {
	return std::visit(
			[&]<typename Polynomial>(
					Polynomial&& value) -> std::expected<PipelineResult, std::string> {
				auto request =
						driver_common::qsp_solvers::make_polynomial_phase_request(
								std::forward<Polynomial>(value));
				if (!request) {
					return PipelineResult{std::unexpected(std::move(request.error()))};
				}
				return execution.run(std::move(*request), catalog);
			},
			std::move(polynomial));
}

template <typename Execution>
[[nodiscard]] auto solve_controls(
		Execution& execution,
		driver_common::PolyVariant const& poly_variant,
		std::optional<driver_common::QspCatalogAttempt> catalog = std::nullopt)
		-> std::expected<GQSPControlSequence, std::string> {
	auto solver_variant =
			driver_common::make_gqsp_solver_polynomial(poly_variant);
	auto invoked =
			run_control_pipeline(execution, std::move(solver_variant), catalog);
	if (!invoked) {
		return std::unexpected(fmt::format(
				"QSP execution infrastructure failed: {}", invoked.error()));
	}
	auto report_expected = std::move(*invoked);
	if (!report_expected) {
		auto const code = report_expected.error().code();
		spdlog::error("QSP phase solver failed: {}",
		              driver_common::qsp_failure_to_string(code));
		if (code == driver_common::qsp_solvers::PipelineFailureCode::
		                non_contractive_target) {
			auto diagnostic_variant =
					driver_common::make_gqsp_solver_polynomial(poly_variant);
			auto analytic_target =
					driver_common::make_analytic_target_polynomial(diagnostic_variant);
			if (analytic_target) {
				driver_common::PolyVariant analytic_variant{*analytic_target};
				if (auto diag =
				        driver_common::estimate_unit_circle_sup_norm(analytic_variant);
				    diag) {
					spdlog::error(
							"Estimated unit-circle sup norm ||P||_inf = {:.12g} "
							"(eta = 1 - ||P||_inf = {:.12g})",
							diag->sup_norm, diag->eta);
				}
			} else if (auto diag = driver_common::estimate_unit_circle_sup_norm(
										 diagnostic_variant);
			           diag) {
				spdlog::error(
						"Estimated unit-circle sup norm ||P||_inf = {:.12g} "
						"(eta = 1 - ||P||_inf = {:.12g})",
						diag->sup_norm, diag->eta);
			}
			spdlog::error(
					"The generalized NLFT solver requires strict contractivity of the "
					"analytic GQSP polynomial on the unit circle (||P||_inf < 1). "
					"Rescale coefficients or provide explicit phases.");
		}
		return std::unexpected(std::string{"Generalized phase solving failed"});
	}

	auto outcome = std::move(*report_expected).into_outcome();
	auto* control_outcome =
			std::get_if<driver_common::qsp_solvers::ControlPipelineOutcome<double>>(
					&outcome);
	if (control_outcome == nullptr) {
		return std::unexpected("QSP pipeline returned the wrong route outcome");
	}
	if (control_outcome->controls.gates.empty()) {
		return std::unexpected("Computed generalized control sequence is empty");
	}
	return std::move(control_outcome->controls);
}

template <typename Execution>
[[nodiscard]] auto solve_route_controls(Execution& execution,
                                        PolynomialRouteInfo const& route)
		-> std::expected<GQSPControlSequence, std::string> {
	return solve_controls(execution, route.original_variant);
}

template <typename Execution>
[[nodiscard]] auto solve_inverse_controls(Execution& execution,
                                          inverse_selection const& selection)
		-> std::expected<GQSPControlSequence, std::string> {
	return driver_common::detail::with_inverse_catalog_retry<GQSPControlSequence>(
			selection,
			{
					.relaxed_after = "NLFT synthesis failure",
					.retry_prefix = "NLFT synthesis failed",
					.exhausted_prefix = "Generalized phase solving failed",
			},
			[&](inverse_family const& family, std::size_t retry_tier) {
				return solve_controls(
						execution,
						driver_common::PolyVariant{
								driver_common::make_inverse_chebyshev_polynomial(family)},
						catalog_attempt(family, retry_tier));
			});
}

template <typename Execution>
[[nodiscard]] auto solve_classic_payload_from_variant(
		Execution& execution,
		driver_common::PolyVariant const& poly_variant,
		std::optional<driver_common::QspCatalogAttempt> catalog = std::nullopt)
		-> std::expected<ClassicPayload, std::string> {
	auto invoked = run_phase_pipeline(execution, poly_variant, catalog);
	if (!invoked) {
		return std::unexpected(fmt::format(
				"QSP execution infrastructure failed: {}", invoked.error()));
	}
	auto report_expected = std::move(*invoked);
	if (!report_expected) {
		auto const code = report_expected.error().code();
		spdlog::error("Classic QSP angle synthesis failed: {}",
		              driver_common::qsp_failure_to_string(code));
		if (code == driver_common::qsp_solvers::PipelineFailureCode::
		                non_contractive_target) {
			if (auto diag =
			        driver_common::estimate_unit_circle_sup_norm(poly_variant);
			    diag) {
				spdlog::error(
						"Estimated unit-circle sup norm ||B||_inf = {:.12g} "
						"(eta = 1 - ||B||_inf = {:.12g})",
						diag->sup_norm, diag->eta);
			}
		}
		return std::unexpected(std::string{"Classic angle synthesis failed"});
	}
	auto outcome = std::move(*report_expected).into_outcome();
	auto* phase_outcome =
			std::get_if<driver_common::qsp_solvers::PhasePipelineOutcome<double>>(
					&outcome);
	if (phase_outcome == nullptr) {
		return std::unexpected("QSP pipeline returned the wrong route outcome");
	}
	return ClassicPayload{
			.phases = std::move(phase_outcome->phases),
	};
}

template <typename Execution>
[[nodiscard]] auto classic_inverse_payload(Execution& execution,
                                           inverse_selection const& selection)
		-> std::expected<ClassicPayload, std::string> {
	return driver_common::detail::with_inverse_catalog_retry<ClassicPayload>(
			selection,
			{
					.relaxed_after = "classic NLFT synthesis failure",
					.retry_prefix = "Classic NLFT synthesis failed",
					.exhausted_prefix = "Classic phase solving failed",
			},
			[&](inverse_family const& family, std::size_t retry_tier) {
				return solve_classic_payload_from_variant(
						execution,
						driver_common::PolyVariant{
								driver_common::make_inverse_chebyshev_polynomial(family)},
						catalog_attempt(family, retry_tier));
			});
}

}  // namespace qsvt::driver::impl::control_detail
