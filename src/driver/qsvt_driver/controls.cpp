module;

#include "config/eigen.hpp"

#include <complex>
#include <expected>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include <Eigen/Dense>
#include <fmt/format.h>
#include <spdlog/spdlog.h>

module qsvt.driver;

import :detail;

namespace qsvt::driver::impl {

auto constant_controls(
		driver_common::PolyVariant const& poly_variant)
		-> std::expected<std::optional<std::vector<Eigen::Matrix2cd>>, std::string> {
	auto constant_target = constant_target_from_variant(poly_variant);
	if (!constant_target) {
		return std::optional<std::vector<Eigen::Matrix2cd>>{};
	}

	std::complex<double> const constant = *constant_target;
	double const magnitude_sq = std::norm(constant);
	if (!std::isfinite(magnitude_sq) || magnitude_sq > 1.0 + 1e-12) {
		return std::unexpected(fmt::format(
				"Constant generalized polynomial must satisfy |c| <= 1, got |c| = {:.12g}",
				std::abs(constant)));
	}

	double const off_diagonal =
			std::sqrt(std::max(0.0, 1.0 - magnitude_sq));
	Eigen::Matrix2cd gate;
	gate << constant, off_diagonal, off_diagonal, -std::conj(constant);
	return std::optional<std::vector<Eigen::Matrix2cd>>{
			std::vector<Eigen::Matrix2cd>{gate}};
}

auto solve_controls(
		driver_common::PolyVariant const& poly_variant)
		-> std::expected<std::vector<Eigen::Matrix2cd>, std::string> {
	auto constant = constant_controls(poly_variant);
	if (!constant) {
		return std::unexpected(constant.error());
	}
	if (constant->has_value()) {
		return **constant;
	}

	auto solver_variant = driver_common::make_gqsp_solver_polynomial(poly_variant);
	driver_common::qsp_solvers::NLFTSolver<driver_common::ComplexScalar> solver{};
	auto controls_expected = std::visit(
			[&solver](auto const& poly_val) {
				return solver.find_gqsp_control_gates(poly_val);
			},
			solver_variant);
	if (!controls_expected) {
		auto const err = controls_expected.error();
		spdlog::error("QSP phase solver failed: {}",
		              driver_common::qsp_error_to_string(err));
		if (err == driver_common::qsp_solvers::QSPError::
				          InvalidPolynomialNonContractive) {
			auto analytic_target =
					driver_common::make_analytic_target_polynomial(solver_variant);
			if (analytic_target) {
				driver_common::PolyVariant analytic_variant{*analytic_target};
				if (auto diag =
						        driver_common::estimate_unit_circle_sup_norm(
								        analytic_variant);
				    diag) {
					spdlog::error(
							"Estimated unit-circle sup norm ||P||_inf = {:.12g} "
							"(eta = 1 - ||P||_inf = {:.12g})",
							diag->sup_norm, diag->eta);
				}
			} else if (auto diag =
					           driver_common::estimate_unit_circle_sup_norm(
							       solver_variant);
			           diag) {
				spdlog::error(
						"Estimated unit-circle sup norm ||P||_inf = {:.12g} "
						"(eta = 1 - ||P||_inf = {:.12g})",
						diag->sup_norm, diag->eta);
			}
			spdlog::error(
					"The generalized NLFT solver requires strict contractivity of the analytic GQSP polynomial on the unit circle (||P||_inf < 1). "
					"Rescale coefficients or provide explicit phases.");
		}
		return std::unexpected(std::string{"Generalized phase solving failed"});
	}

	auto const& controls = controls_expected.value();
	if (controls.gates.empty()) {
		return std::unexpected("Computed generalized control sequence is empty");
	}
	return controls.gates;
}

auto solve_route_controls(
		PolynomialRouteInfo const& route)
		-> std::expected<std::vector<Eigen::Matrix2cd>, std::string> {
	return solve_controls(route.original_variant);
}

auto solve_inverse_controls(
		inverse_selection const& selection)
		-> std::expected<std::vector<Eigen::Matrix2cd>, std::string> {
	return driver_common::detail::with_inverse_catalog_retry<
			std::vector<Eigen::Matrix2cd>>(
			selection,
			{
					.relaxed_after = "NLFT synthesis failure",
					.retry_prefix = "NLFT synthesis failed",
					.exhausted_prefix = "Generalized phase solving failed",
			},
			[](inverse_family const& family) {
				return solve_controls(
						driver_common::PolyVariant{
								driver_common::make_inverse_chebyshev_polynomial(family)});
			});
}

auto solve_classic_payload_from_variant(driver_common::PolyVariant const& poly_variant)
		-> std::expected<ClassicPayload, std::string> {
	driver_common::qsp_solvers::NLFTSolver<driver_common::ComplexScalar> solver{};
	auto phases_expected = std::visit(
			[&solver](auto const& poly_val) {
				return solver.find_qsp_angles(poly_val);
			},
			poly_variant);
	if (!phases_expected) {
		auto const err = phases_expected.error();
		spdlog::error("Classic QSP angle synthesis failed: {}",
		              driver_common::qsp_error_to_string(err));
		if (err == driver_common::qsp_solvers::QSPError::
				          InvalidPolynomialNonContractive) {
			if (auto diag =
					        driver_common::estimate_unit_circle_sup_norm(
									poly_variant);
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
			.phases = std::move(phases_expected->angles),
			.lambda = 0.0,
	};
}

auto classic_inverse_payload(
		inverse_selection const& selection)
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
