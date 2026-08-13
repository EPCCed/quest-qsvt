#pragma once

#include "remez.hpp"

namespace qsp_tools::remez::detail {
template <critical_point::interval_real Real>
struct RemezReportInputs {
	RemezPolynomial<Real> polynomial;
	std::vector<AlternationWitness<Real>> alternation;
	Real lower_bound;
	Real upper_bound;
	RemezTermination termination;
	std::optional<RemezProofKind> proof_kind;
	std::size_t iterations;
	RemezWork work;
	std::optional<critical_point::RootIsolationReport<Real>> root_isolation;
	RemezConfig<Real> config;
};

/** @brief Shared private implementation behind the fixed compiled endpoints. */
template <critical_point::interval_real Real, typename ReportFactory>
[[nodiscard]] auto run_remez_impl(
		CertifiedRemezTarget<Real> const& target,
		int degree,
		critical_point::interval_t<Real> const& domain,
		RemezConfig<Real> const& config,
		ReportFactory& report_factory)
		-> std::expected<RemezReport<Real>, RemezFailure> {
	auto make_report =
			[&report_factory](RemezPolynomial<Real> polynomial,
	                      std::vector<AlternationWitness<Real>> alternation,
	                      Real lower_bound, Real upper_bound,
	                      RemezTermination termination,
	                      std::optional<RemezProofKind> proof_kind,
	                      std::size_t iterations, RemezWork work,
	                      std::optional<critical_point::RootIsolationReport<Real>>
	                          root_isolation,
	                      RemezConfig<Real> report_config)
			-> std::expected<RemezReport<Real>, RemezFailure> {
		return std::invoke(
				report_factory,
				RemezReportInputs<Real>{
						std::move(polynomial), std::move(alternation), lower_bound,
						upper_bound, termination, proof_kind, iterations, work,
						std::move(root_isolation), std::move(report_config)});
	};
	auto resources = detail::admit_alternation_system<Real>(degree, config);
	if (!resources) {
		return std::unexpected(resources.error());
	}
	auto domain_map = detail::RemezDomainMap<Real>::create(domain);
	if (!domain_map) {
		return std::unexpected(domain_map.error());
	}
	auto initial_references =
			detail::initial_references(resources->reference_count, *domain_map);
	if (!initial_references) {
		return std::unexpected(initial_references.error());
	}
	auto references = std::move(*initial_references);
	auto point_evaluations = std::size_t{};
	auto interval_evaluations = std::size_t{};

	for (std::size_t iteration = 1; iteration <= config.max_iterations();
	     ++iteration) {
		auto iterate = detail::solve_alternation_system_mapped(
				target, degree, *domain_map, references, config);
		if (!iterate) {
			return std::unexpected(iterate.error());
		}
		point_evaluations += references.size();
		auto const polynomial = iterate->polynomial();
		auto error = [target,
		              polynomial]<typename Scalar>(Scalar const& point) -> Scalar {
			return Scalar{target.evaluate_unchecked(point) -
			              polynomial.evaluate(point)};
		};
		auto derivatives = critical_point::make_interval_derivatives<1, 2>(error);
		auto first_derivative = [&](critical_point::interval_t<Real> const& value)
				-> critical_point::ContractorEvaluation<Real> {
			return derivatives.template evaluate<1>(value).transform_error(
					detail::derivative_error);
		};
		auto second_derivative = [&](critical_point::interval_t<Real> const& value)
				-> critical_point::ContractorEvaluation<Real> {
			return derivatives.template evaluate<2>(value).transform_error(
					detail::derivative_error);
		};
		auto const midpoint = critical_point::qi::midpoint(domain);
		auto const midpoint_interval =
				critical_point::interval_t<Real>::point(midpoint);
		auto midpoint_error =
				detail::interval_value<Real>(error, midpoint_interval);
		auto midpoint_first = derivatives.template evaluate<1>(midpoint_interval);
		auto whole_second = derivatives.template evaluate<2>(domain);
		interval_evaluations += 3;
		if (!midpoint_error) {
			return std::unexpected(midpoint_error.error());
		}
		if (!midpoint_first || !whole_second) {
			if (config.verbose()) {
				spdlog::info(
						"Remez Taylor derivative failure: e'(mid)={}, "
						"e''(domain)={}",
						midpoint_first ? -1 : static_cast<int>(midpoint_first.error()),
						whole_second ? -1 : static_cast<int>(whole_second.error()));
			}
			auto const derivative_failure =
					!midpoint_first ? midpoint_first.error() : whole_second.error();
			return std::unexpected(
					detail::root_failure(detail::derivative_error(derivative_failure)));
		}
		auto taylor_upper = [&]() -> std::expected<Real, RemezFailure> {
			auto rounding = critical_point::qi::scoped_rounding::create();
			if (!rounding) {
				return std::unexpected(RemezFailure::DirectedRoundingFailure);
			}
			auto const displacement = domain - midpoint;
			auto const image = *midpoint_error + (*midpoint_first * displacement) +
			                   Real{0.5} * (*whole_second *
			                                critical_point::qi::square(displacement));
			auto const upper = std::max(std::abs(image.lower_unchecked()),
			                            std::abs(image.upper_unchecked()));
			if (!std::isfinite(upper)) {
				return std::unexpected(RemezFailure::InvalidIntervalEnclosure);
			}
			return upper;
		}();
		if (!taylor_upper) {
			return std::unexpected(taylor_upper.error());
		}
		if (config.verbose()) {
			spdlog::info(
					"Remez Taylor bound: e(mid)=[{},{}], e'(mid)=[{},{}], "
					"e''(domain)=[{},{}], U={}",
					midpoint_error->lower_unchecked(), midpoint_error->upper_unchecked(),
					midpoint_first->lower_unchecked(), midpoint_first->upper_unchecked(),
					whole_second->lower_unchecked(), whole_second->upper_unchecked(),
					*taylor_upper);
		}
		auto taylor_gap =
				RemezGapCertificate<Real>::create(Real{}, *taylor_upper, config);
		if (!taylor_gap) {
			return std::unexpected(taylor_gap.error());
		}
		if (taylor_gap->certified()) {
			return make_report(
					polynomial, {}, Real{}, *taylor_upper, RemezTermination::Certified,
					RemezProofKind::ExactZeroGlobalBound, iteration,
					RemezWork{iteration, point_evaluations, interval_evaluations},
					std::nullopt, config);
		}
		auto roots = critical_point::isolate_roots<Real>(
				domain, first_derivative, second_derivative, config.root_isolation());
		if (!roots) {
			if (config.verbose()) {
				spdlog::info("Remez stationary isolation failed: {}",
				             static_cast<int>(roots.error()));
			}
			return std::unexpected(detail::root_failure(roots.error()));
		}
		auto evidence =
				detail::collect_global_evidence(error, domain, *roots, config);
		if (!evidence) {
			return std::unexpected(evidence.error());
		}
		point_evaluations += evidence->point_evaluations;
		interval_evaluations += evidence->interval_evaluations;
		auto alternation = detail::reference_witnesses(
				error, references, point_evaluations, interval_evaluations);
		if (!alternation) {
			return std::unexpected(alternation.error());
		}
		auto const has_alternation = detail::strict_alternation<Real>(*alternation);
		auto lower = Real{};
		if (has_alternation) {
			lower = std::ranges::min(*alternation, {},
			                         &AlternationWitness<Real>::magnitude_lower_bound)
			            .magnitude_lower_bound();
		}
		auto const upper = evidence->upper_bound;
		if (!std::isfinite(lower) || !std::isfinite(upper) || lower > upper) {
			return std::unexpected(RemezFailure::ArithmeticInvariantFailure);
		}
		auto gap_certificate =
				RemezGapCertificate<Real>::create(lower, upper, config);
		auto exact_zero_gap = RemezGapCertificate<Real>::create(
				Real{}, evidence->whole_domain_upper, config);
		if (!gap_certificate || !exact_zero_gap) {
			return std::unexpected(!gap_certificate ? gap_certificate.error()
			                                        : exact_zero_gap.error());
		}
		auto const root_complete =
				roots->termination() == critical_point::IsolationTermination::Complete;
		auto const exact_zero = root_complete && exact_zero_gap->certified();
		auto const ordinary_certified =
				root_complete && has_alternation &&
				alternation->size() == resources->reference_count &&
				gap_certificate->certified();
		if (exact_zero || ordinary_certified) {
			auto proof = exact_zero ? RemezProofKind::ExactZeroGlobalBound
			                        : RemezProofKind::StrictAlternation;
			auto proof_points = exact_zero ? std::vector<AlternationWitness<Real>>{}
			                               : std::move(*alternation);
			auto proof_lower = exact_zero ? Real{} : lower;
			auto proof_upper = exact_zero ? evidence->whole_domain_upper : upper;
			return make_report(
					polynomial, std::move(proof_points), proof_lower, proof_upper,
					RemezTermination::Certified, proof, iteration,
					RemezWork{iteration, point_evaluations, interval_evaluations},
					std::move(*roots), config);
		}
		if (iteration == config.max_iterations()) {
			auto const termination =
					root_complete ? RemezTermination::IterationLimit
												: RemezTermination::StationaryIsolationIncomplete;
			return make_report(
					polynomial,
					has_alternation ? std::move(*alternation)
													: std::vector<AlternationWitness<Real>>{},
					lower, upper, termination, std::nullopt, iteration,
					RemezWork{iteration, point_evaluations, interval_evaluations},
					std::move(*roots), config);
		}

		auto exchange_sample =
				detail::strongest_candidate<Real>(evidence->candidates);
		if (!exchange_sample) {
			return make_report(
					polynomial, {}, lower, upper,
					root_complete ? RemezTermination::InsufficientAlternation
												: RemezTermination::StationaryIsolationIncomplete,
					std::nullopt, iteration,
					RemezWork{iteration, point_evaluations, interval_evaluations},
					std::move(*roots), config);
		}
		if (!has_alternation) {
			auto exchanged = first_exchange<Real>(
					references, exchange_sample->point(), references.size());
			if (!exchanged) {
				return make_report(
						polynomial, {}, lower, upper,
						root_complete ? RemezTermination::InsufficientAlternation
													: RemezTermination::StationaryIsolationIncomplete,
						std::nullopt, iteration,
						RemezWork{iteration, point_evaluations, interval_evaluations},
						std::move(*roots), config);
			}
			references = std::move(*exchanged);
			continue;
		}
		auto candidates = std::move(evidence->candidates);
		candidates.insert(candidates.end(), alternation->begin(),
		                  alternation->end());
		auto exchanged = exchange_alternation<Real>(candidates, *exchange_sample,
		                                            references.size());
		if (!exchanged) {
			return make_report(
					polynomial, std::move(*alternation), lower, upper,
					root_complete ? RemezTermination::InsufficientAlternation
												: RemezTermination::StationaryIsolationIncomplete,
					std::nullopt, iteration,
					RemezWork{iteration, point_evaluations, interval_evaluations},
					std::move(*roots), config);
		}
		references = *exchanged |
		             std::views::transform(&AlternationWitness<Real>::point) |
		             std::ranges::to<std::vector<Real>>();
		if (config.verbose()) {
			spdlog::info("Remez exchange {}: L={}, U={}, gap={}", iteration, lower,
			             upper, gap_certificate->gap_upper_bound());
		}
	}
	return std::unexpected(RemezFailure::ArithmeticInvariantFailure);
}
}  // namespace qsp_tools::remez::detail
