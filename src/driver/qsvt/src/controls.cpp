#include "detail.hpp"

namespace qsvt::driver::impl {

auto solve_controls(driver_common::PolyVariant const& poly_variant)
		-> std::expected<GQSPControlSequence, std::string> {
	auto solver_variant =
			driver_common::make_gqsp_solver_polynomial(poly_variant);
	driver_common::qsp_solvers::NLFTSolver<driver_common::ComplexScalar> solver{};
	auto report_expected = std::visit(
			[&solver](auto const& poly_val) {
				return solver.synthesize_controls(poly_val);
			},
			solver_variant);
	if (!report_expected) {
		auto const err = report_expected.error();
		spdlog::error("QSP phase solver failed: {}",
		              driver_common::qsp_error_to_string(err));
		if (err == driver_common::qsp_solvers::SynthesisError::
		               InvalidPolynomialNonContractive) {
			auto analytic_target =
					driver_common::make_analytic_target_polynomial(solver_variant);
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
										 solver_variant);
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

	if (report_expected->controls().gates.empty()) {
		return std::unexpected("Computed generalized control sequence is empty");
	}
	return std::move(report_expected).value().into_controls();
}

auto solve_route_controls(PolynomialRouteInfo const& route)
		-> std::expected<GQSPControlSequence, std::string> {
	return solve_controls(route.original_variant);
}

auto solve_inverse_controls(inverse_selection const& selection)
		-> std::expected<GQSPControlSequence, std::string> {
	return driver_common::detail::with_inverse_catalog_retry<GQSPControlSequence>(
			selection,
			{
					.relaxed_after = "NLFT synthesis failure",
					.retry_prefix = "NLFT synthesis failed",
					.exhausted_prefix = "Generalized phase solving failed",
			},
			[](inverse_family const& family) {
				return solve_controls(driver_common::PolyVariant{
						driver_common::make_inverse_chebyshev_polynomial(family)});
			});
}

auto solve_classic_payload_from_variant(
		driver_common::PolyVariant const& poly_variant)
		-> std::expected<ClassicPayload, std::string> {
	driver_common::qsp_solvers::NLFTSolver<driver_common::ComplexScalar> solver{};
	auto report_expected = std::visit(
			[&solver](auto const& poly_val) {
				return solver.synthesize_phases(poly_val);
			},
			poly_variant);
	if (!report_expected) {
		auto const err = report_expected.error();
		spdlog::error("Classic QSP angle synthesis failed: {}",
		              driver_common::qsp_error_to_string(err));
		if (err == driver_common::qsp_solvers::SynthesisError::
		               InvalidPolynomialNonContractive) {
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
	return ClassicPayload{
			.phases = std::move(report_expected).value().into_phases(),
	};
}

auto classic_inverse_payload(inverse_selection const& selection)
		-> std::expected<ClassicPayload, std::string> {
	return driver_common::detail::with_inverse_catalog_retry<ClassicPayload>(
			selection,
			{
					.relaxed_after = "classic NLFT synthesis failure",
					.retry_prefix = "Classic NLFT synthesis failed",
					.exhausted_prefix = "Classic phase solving failed",
			},
			[](inverse_family const& family) {
				return solve_classic_payload_from_variant(driver_common::PolyVariant{
						driver_common::make_inverse_chebyshev_polynomial(family)});
			});
}
}  // namespace qsvt::driver::impl
