#include "detail.hpp"

namespace qsvt::driver::impl {
namespace {
auto require_multiplication_compatible(PolynomialRouteInfo const& route)
		-> std::expected<void, std::string> {
	if (route.multiplication_compatible) {
		return {};
	}
	if (route.multiplication_incompatibility.has_value()) {
		return std::unexpected(*route.multiplication_incompatibility);
	}
	if (!route.monomial.has_value()) {
		return std::unexpected(
				"Multiplication routing requires a polynomial payload convertible "
				"to non-negative monomial support");
	}
	if (route.parity == qsvt_tools::GQSVTParity::None) {
		return std::unexpected(
				"Multiplication routing requires a polynomial payload with definite "
				"odd or even parity in non-negative monomial support");
	}
	return std::unexpected(
			"Multiplication routing requires a polynomial with non-negative "
			"monomial support");
}

[[nodiscard]] auto catalog_attempt(inverse_family const& family,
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
}  // namespace

template <typename Execution>
auto inverse_gqsvt_spec_impl(Execution& execution,
                             inverse_selection const& selection,
                             OperatorInput const& operator_input,
                             qsvt_tools::GQSVTStrategy requested_strategy)
		-> std::expected<GQSVTSpec, DriverError> {
	auto encoding = load_projected_unitary_encoding(operator_input.matrix,
	                                                operator_input.factory);
	if (!encoding) {
		return std::unexpected(encoding.error());
	}

	auto polynomial_route =
			classify_polynomial_route(driver_common::make_inverse_polynomial_payload(
					selection.families.front().get()));
	if (!polynomial_route) {
		return std::unexpected(polynomial_route.error());
	}

	auto const postselection = solve_postselection(polynomial_route->parity);
	if (!postselection) {
		return std::unexpected(postselection.error());
	}

	auto const build_original_route =
			[&](qsvt_tools::GQSVTStrategy original_strategy)
			-> std::expected<GQSVTSpec, DriverError> {
		auto controls = solve_inverse_controls(execution, selection);
		if (!controls) {
			return std::unexpected(controls.error());
		}
		auto admitted = make_direct_controls(std::move(*controls));
		if (!admitted) {
			return std::unexpected(admitted.error());
		}
		return build_gqsvt_spec(*encoding, *admitted, *postselection,
		                        original_strategy);
	};

	auto const multiplication_requested =
			requested_strategy == qsvt_tools::GQSVTStrategy::Multiplication;
	if (multiplication_requested) {
		auto compatible = require_multiplication_compatible(*polynomial_route);
		if (!compatible) {
			return std::unexpected(compatible.error());
		}
	}
	auto const multiplication_candidate =
			multiplication_requested ||
			(requested_strategy == qsvt_tools::GQSVTStrategy::Auto &&
			 polynomial_route->multiplication_compatible &&
			 *postselection != qsvt_tools::GQSVTPostselection::None);
	if (multiplication_candidate) {
		if (!polynomial_route->monomial.has_value()) {
			if (multiplication_requested) {
				return std::unexpected(
						"Multiplication routing requires a polynomial payload convertible "
						"to non-negative monomial support");
			}
			spdlog::warn(
					"Falling back to hermitianized generalized routing because "
					"multiplication preprocessing requires a monomial conversion");
			return build_original_route(qsvt_tools::GQSVTStrategy::Auto);
		}

		auto reduced_poly = compress_polynomial_by_parity(
				*polynomial_route->monomial, postselection_to_parity(*postselection));
		if (reduced_poly) {
			auto reduced_controls = driver_common::detail::with_inverse_catalog_retry<
					GQSPControlSequence>(
					selection,
					{
							.initial_error =
									"reduced multiplication polynomial could not be synthesized",
							.relaxed_after = "multiplication-route NLFT synthesis failure",
							.retry_prefix = "Multiplication-route NLFT synthesis failed",
							.exhausted_prefix = "",
					},
					[&, postselection](inverse_family const& family,
					                   std::size_t retry_tier)
							-> std::expected<GQSPControlSequence, std::string> {
						auto family_route = classify_polynomial_route(
								driver_common::make_inverse_polynomial_payload(family));
						if (!family_route || !family_route->monomial.has_value()) {
							return std::unexpected(family_route
																				 ? "inverse family lost monomial form"
																				 : family_route.error());
						}

						auto family_reduced = compress_polynomial_by_parity(
								*family_route->monomial,
								postselection_to_parity(*postselection));
						if (!family_reduced) {
							return std::unexpected(family_reduced.error());
						}

						return solve_controls(execution,
						                      driver_common::PolyVariant{*family_reduced},
						                      catalog_attempt(family, retry_tier));
					});
			if (reduced_controls) {
				auto multiplication_controls = make_multiplication_controls(
						std::move(*reduced_controls), *postselection);
				if (!multiplication_controls) {
					return std::unexpected(multiplication_controls.error());
				}
				return build_gqsvt_spec(
						*encoding, *multiplication_controls, *postselection,
						multiplication_requested ? qsvt_tools::GQSVTStrategy::Multiplication
						                         : qsvt_tools::GQSVTStrategy::Auto);
			}

			if (multiplication_requested) {
				return std::unexpected(reduced_controls.error());
			}
			spdlog::warn(
					"Falling back to hermitianized generalized routing after "
					"multiplication synthesis failed: {}",
					reduced_controls.error());
		} else if (multiplication_requested) {
			return std::unexpected(reduced_poly.error());
		} else {
			spdlog::warn(
					"Falling back to hermitianized generalized routing because "
					"multiplication preprocessing is incompatible: {}",
					reduced_poly.error());
		}

		return build_original_route(qsvt_tools::GQSVTStrategy::Auto);
	}

	if (multiplication_requested) {
		return std::unexpected(
				"Multiplication routing requires a polynomial payload with definite "
				"odd or even parity in non-negative monomial support");
	}
	return build_original_route(requested_strategy);
}

auto inverse_gqsvt_spec(driver_common::QspExecutionOwner& execution,
                        inverse_selection const& selection,
                        OperatorInput const& operator_input,
                        qsvt_tools::GQSVTStrategy requested_strategy)
		-> std::expected<GQSVTSpec, DriverError> {
	auto observed = UnprofiledQspExecution{
			execution, driver_common::qsp_graph::NoopObserver{}};
	return inverse_gqsvt_spec_impl(observed, selection, operator_input,
	                               requested_strategy);
}

auto inverse_gqsvt_spec(UnprofiledQspExecution& execution,
                        inverse_selection const& selection,
                        OperatorInput const& operator_input,
                        qsvt_tools::GQSVTStrategy requested_strategy)
		-> std::expected<GQSVTSpec, DriverError> {
	return inverse_gqsvt_spec_impl(execution, selection, operator_input,
	                               requested_strategy);
}

#if defined(QUEST_QSVT_ENABLE_CALIPER_PROFILING)
auto inverse_gqsvt_spec(ProfiledQspExecution& execution,
                        inverse_selection const& selection,
                        OperatorInput const& operator_input,
                        qsvt_tools::GQSVTStrategy requested_strategy)
		-> std::expected<GQSVTSpec, DriverError> {
	return inverse_gqsvt_spec_impl(execution, selection, operator_input,
	                               requested_strategy);
}
#endif

auto build_gqsvt_spec(ProjectedUnitaryEncoding const& encoding,
                      qsvt_tools::GQSVTControls const& controls,
                      qsvt_tools::GQSVTPostselection postselection,
                      qsvt_tools::GQSVTStrategy strategy)
		-> std::expected<GQSVTSpec, DriverError> {
	auto transform = qsvt_tools::create_gqsvt_transform(encoding, controls,
	                                                    postselection, strategy);
	if (!transform) {
		return std::unexpected(transform.error());
	}
	return GQSVTSpec{
			.transform = std::move(*transform),
			.presentation_gate_count = controls.sequence().gates.size(),
	};
}

auto build_qsvt_spec(OperatorInput const& operator_input,
                     ClassicPayload const& payload,
                     WorkflowMode workflow,
                     PostselectionMode requested_postselection)
		-> std::expected<QSVTSpec, DriverError> {
	// A degree-d Wx response has d + 1 phases.
	if (workflow == WorkflowMode::Solve && phase_count_of(payload) % 2 != 0) {
		return std::unexpected(
				"Solve workflow requires odd-degree classic reciprocal phases; use "
				"'embedded' for even-degree transforms");
	}
	if (resolve_classic_postselection(requested_postselection) !=
	    qsvt_tools::GQSVTPostselection::None) {
		return std::unexpected(
				"Classic QSVT does not support odd or even postselection");
	}
	auto encoding = load_projected_unitary_encoding(operator_input.matrix,
	                                                operator_input.factory);
	if (!encoding) {
		return std::unexpected(encoding.error());
	}
	auto transform = std::visit(
			[&](auto const& phases) {
				return qsvt_tools::create_qsvt_transform(*encoding, phases);
			},
			payload.phases);
	if (!transform) {
		return std::unexpected(transform.error());
	}
	return QSVTSpec{
			.transform = std::move(*transform),
			.presentation_phase_count = phase_count_of(payload),
	};
}

auto embedded_postselection(PostselectionMode requested,
                            qsvt_tools::GQSVTParity parity)
		-> std::expected<qsvt_tools::GQSVTPostselection, std::string> {
	if (requested == PostselectionMode::Auto) {
		return parity_to_postselection(parity);
	}
	auto const resolved = to_library_postselection(requested);
	auto const requested_parity = postselection_to_parity(resolved);
	if (parity != qsvt_tools::GQSVTParity::None &&
	    requested_parity != qsvt_tools::GQSVTParity::None &&
	    requested_parity != parity) {
		return std::unexpected(fmt::format(
				"Requested {} postselection, but the polynomial payload has {} parity",
				gqsvt_postselection_label(resolved), gqsvt_parity_label(parity)));
	}
	return resolved;
}

auto solve_postselection(qsvt_tools::GQSVTParity parity)
		-> std::expected<qsvt_tools::GQSVTPostselection, std::string> {
	if (parity != qsvt_tools::GQSVTParity::Odd) {
		return std::unexpected(
				"Solve workflow only supports definite-odd polynomial payloads; use "
				"'embedded' for even or parity-mixed transforms");
	}
	return qsvt_tools::GQSVTPostselection::Odd;
}

auto make_gqsp_spec(json_gqsp_angles const& input,
                    OperatorInput const& operator_input,
                    WorkflowMode workflow,
                    PostselectionMode requested_postselection,
                    qsvt_tools::GQSVTStrategy requested_strategy)
		-> std::expected<GQSVTSpec, DriverError> {
	auto encoding = load_projected_unitary_encoding(operator_input.matrix,
	                                                operator_input.factory);
	if (!encoding) {
		return std::unexpected(encoding.error());
	}

	if (input.phi.size() != input.psi.size() || input.phi.empty()) {
		return std::unexpected(
				"GQSP phase arrays phi and psi must be equal and non-empty");
	}

	auto const postselection =
			workflow == WorkflowMode::Solve
	        ? solve_postselection(qsvt_tools::GQSVTParity::Odd)
	        : std::expected<qsvt_tools::GQSVTPostselection, std::string>{
								requested_postselection == PostselectionMode::Auto
	                  ? qsvt_tools::GQSVTPostselection::None
	                  : to_library_postselection(requested_postselection)};
	if (!postselection) {
		return std::unexpected(postselection.error());
	}

	auto const controls =
			driver_common::qsp_solvers::make_gqsp_control_sequence<double>(input.psi,
			                                                               input.phi);
	if (!controls) {
		return std::unexpected(
				"Failed to construct generalized control sequence from phi/psi "
				"payload");
	}
	auto admitted = qsvt_tools::GQSVTControls::direct(*controls);
	if (!admitted) {
		return std::unexpected(
				"Explicit generalized controls violate the Ni convention");
	}
	return build_gqsvt_spec(*encoding, *admitted, *postselection,
	                        requested_strategy);
}

template <typename Execution>
auto polynomial_gqsvt_spec_impl(Execution& execution,
                                json_poly const& input,
                                OperatorInput const& operator_input,
                                WorkflowMode workflow,
                                PostselectionMode requested_postselection,
                                qsvt_tools::GQSVTStrategy requested_strategy)
		-> std::expected<GQSVTSpec, DriverError> {
	auto polynomial_route = classify_polynomial_route(input);
	if (!polynomial_route) {
		return std::unexpected(polynomial_route.error());
	}

	auto const postselection =
			workflow == WorkflowMode::Solve
	        ? solve_postselection(polynomial_route->parity)
	        : embedded_postselection(requested_postselection,
	                                 polynomial_route->parity);
	if (!postselection) {
		return std::unexpected(postselection.error());
	}

	auto const multiplication_requested =
			requested_strategy == qsvt_tools::GQSVTStrategy::Multiplication;
	if (multiplication_requested) {
		auto compatible = require_multiplication_compatible(*polynomial_route);
		if (!compatible) {
			return std::unexpected(compatible.error());
		}
	}

	auto encoding = load_projected_unitary_encoding(operator_input.matrix,
	                                                operator_input.factory);
	if (!encoding) {
		return std::unexpected(encoding.error());
	}

	auto const build_original_route =
			[&](qsvt_tools::GQSVTStrategy original_strategy)
			-> std::expected<GQSVTSpec, DriverError> {
		auto controls = solve_route_controls(execution, *polynomial_route);
		if (!controls) {
			return std::unexpected(controls.error());
		}
		auto admitted = make_direct_controls(std::move(*controls));
		if (!admitted) {
			return std::unexpected(admitted.error());
		}
		return build_gqsvt_spec(*encoding, *admitted, *postselection,
		                        original_strategy);
	};

	auto const multiplication_candidate =
			multiplication_requested ||
			(requested_strategy == qsvt_tools::GQSVTStrategy::Auto &&
			 polynomial_route->multiplication_compatible &&
			 *postselection != qsvt_tools::GQSVTPostselection::None);
	if (multiplication_candidate) {
		if (!polynomial_route->monomial.has_value()) {
			if (multiplication_requested) {
				return std::unexpected(
						"Multiplication routing requires a polynomial payload convertible "
						"to non-negative monomial support");
			}
			spdlog::warn(
					"Falling back to hermitianized generalized routing because "
					"multiplication preprocessing requires a monomial conversion");
			return build_original_route(qsvt_tools::GQSVTStrategy::Auto);
		}

		auto reduced_poly = compress_polynomial_by_parity(
				*polynomial_route->monomial, postselection_to_parity(*postselection));
		if (reduced_poly) {
			auto reduced_controls =
					solve_controls(execution, driver_common::PolyVariant{*reduced_poly});
			if (reduced_controls) {
				auto multiplication_controls = make_multiplication_controls(
						std::move(*reduced_controls), *postselection);
				if (!multiplication_controls) {
					return std::unexpected(multiplication_controls.error());
				}
				return build_gqsvt_spec(
						*encoding, *multiplication_controls, *postselection,
						multiplication_requested ? qsvt_tools::GQSVTStrategy::Multiplication
						                         : qsvt_tools::GQSVTStrategy::Auto);
			}
			if (multiplication_requested) {
				return std::unexpected(reduced_controls.error());
			}
			spdlog::warn(
					"Falling back to hermitianized generalized routing after "
					"multiplication synthesis failed: {}",
					reduced_controls.error());
		} else if (multiplication_requested) {
			return std::unexpected(reduced_poly.error());
		} else {
			spdlog::warn(
					"Falling back to hermitianized generalized routing because "
					"multiplication preprocessing is incompatible: {}",
					reduced_poly.error());
		}

		return build_original_route(qsvt_tools::GQSVTStrategy::Auto);
	}

	if (multiplication_requested) {
		return std::unexpected(
				"Multiplication routing requires a polynomial payload with definite "
				"odd or even parity in non-negative monomial support");
	}
	return build_original_route(requested_strategy);
}

auto polynomial_gqsvt_spec(driver_common::QspExecutionOwner& execution,
                           json_poly const& input,
                           OperatorInput const& operator_input,
                           WorkflowMode workflow,
                           PostselectionMode requested_postselection,
                           qsvt_tools::GQSVTStrategy requested_strategy)
		-> std::expected<GQSVTSpec, DriverError> {
	auto observed = UnprofiledQspExecution{
			execution, driver_common::qsp_graph::NoopObserver{}};
	return polynomial_gqsvt_spec_impl(observed, input, operator_input, workflow,
	                                  requested_postselection,
	                                  requested_strategy);
}

template <typename Execution>
auto make_gqsvt_spec_impl(Execution& execution,
                          json_input const& input,
                          OperatorInput const& operator_input,
                          WorkflowMode workflow,
                          PostselectionMode requested_postselection,
                          qsvt_tools::GQSVTStrategy requested_strategy)
		-> std::expected<GQSVTSpec, DriverError> {
	return std::visit(
			[&](auto const& payload) -> std::expected<GQSVTSpec, DriverError> {
				using T = std::decay_t<decltype(payload)>;
				if constexpr (std::is_same_v<T, json_qsp_symmetric> ||
				              std::is_same_v<T, json_qsp_laurent>) {
					return std::unexpected(
							"Generalized QSVT does not accept classic QSP angle JSON; use "
							"--method classic or supply GQSP angles.");
				} else if constexpr (std::is_same_v<T, json_gqsp_angles>) {
					return make_gqsp_spec(payload, operator_input, workflow,
					                      requested_postselection, requested_strategy);
				} else if constexpr (std::is_same_v<T, json_poly>) {
					return polynomial_gqsvt_spec_impl(execution, payload, operator_input,
					                                  workflow, requested_postselection,
					                                  requested_strategy);
				} else {
					static_assert(always_false_v<T>,
					              "Unhandled generalized payload type");
				}
			},
			input);
}

auto make_gqsvt_spec(driver_common::QspExecutionOwner& execution,
                     json_input const& input,
                     OperatorInput const& operator_input,
                     WorkflowMode workflow,
                     PostselectionMode requested_postselection,
                     qsvt_tools::GQSVTStrategy requested_strategy)
		-> std::expected<GQSVTSpec, DriverError> {
	auto observed = UnprofiledQspExecution{
			execution, driver_common::qsp_graph::NoopObserver{}};
	return make_gqsvt_spec_impl(observed, input, operator_input, workflow,
	                            requested_postselection, requested_strategy);
}

auto make_gqsvt_spec(UnprofiledQspExecution& execution,
                     json_input const& input,
                     OperatorInput const& operator_input,
                     WorkflowMode workflow,
                     PostselectionMode requested_postselection,
                     qsvt_tools::GQSVTStrategy requested_strategy)
		-> std::expected<GQSVTSpec, DriverError> {
	return make_gqsvt_spec_impl(execution, input, operator_input, workflow,
	                            requested_postselection, requested_strategy);
}

#if defined(QUEST_QSVT_ENABLE_CALIPER_PROFILING)
auto make_gqsvt_spec(ProfiledQspExecution& execution,
                     json_input const& input,
                     OperatorInput const& operator_input,
                     WorkflowMode workflow,
                     PostselectionMode requested_postselection,
                     qsvt_tools::GQSVTStrategy requested_strategy)
		-> std::expected<GQSVTSpec, DriverError> {
	return make_gqsvt_spec_impl(execution, input, operator_input, workflow,
	                            requested_postselection, requested_strategy);
}
#endif

template <typename Execution>
auto resolve_classic_payload_impl(Execution& execution, json_input const& input)
		-> std::expected<ClassicPayload, std::string> {
	return std::visit(
			[&](auto const& payload) -> std::expected<ClassicPayload, std::string> {
				using T = std::decay_t<decltype(payload)>;
				if constexpr (std::is_same_v<T, json_qsp_symmetric> ||
				              std::is_same_v<T, json_qsp_laurent>) {
					return ClassicPayload{
							.phases = payload,
					};
				} else if constexpr (std::is_same_v<T, json_gqsp_angles>) {
					return std::unexpected(
							"Classic QSVT does not accept GQSP angle JSON; pass QSP angles "
							"or a compatible polynomial.");
				} else if constexpr (std::is_same_v<T, json_poly>) {
					auto poly_variant =
							driver_common::make_polynomial_variant(payload, true);
					if (!poly_variant) {
						return std::unexpected(poly_variant.error());
					}
					return solve_classic_payload_from_variant(execution, *poly_variant);
				} else {
					static_assert(always_false_v<T>, "Unhandled classic payload type");
				}
			},
			input);
}

auto resolve_classic_payload(driver_common::QspExecutionOwner& execution,
                             json_input const& input)
		-> std::expected<ClassicPayload, std::string> {
	auto observed = UnprofiledQspExecution{
			execution, driver_common::qsp_graph::NoopObserver{}};
	return resolve_classic_payload_impl(observed, input);
}

auto resolve_classic_payload(UnprofiledQspExecution& execution,
                             json_input const& input)
		-> std::expected<ClassicPayload, std::string> {
	return resolve_classic_payload_impl(execution, input);
}

#if defined(QUEST_QSVT_ENABLE_CALIPER_PROFILING)
auto resolve_classic_payload(ProfiledQspExecution& execution,
                             json_input const& input)
		-> std::expected<ClassicPayload, std::string> {
	return resolve_classic_payload_impl(execution, input);
}
#endif

auto validate_solve_polynomial(driver_common::PolyVariant const& poly)
		-> std::expected<void, std::string> {
	return std::visit(
			[](auto const& variant_poly) -> std::expected<void, std::string> {
				auto cheb_res =
						variant_poly
								.template convert_to<qsp_tools::polynomial::Basis::Chebyshev>();
				if (!cheb_res) {
					return std::unexpected(
							"Solve workflow could not convert the polynomial payload to "
							"Chebyshev basis");
				}

				auto const cheb = cheb_res->trimmed();
				double const coeff_tol = 1e-9;
				std::optional<int> parity;
				for (int degree = 0; degree < cheb.size(); ++degree) {
					auto const coeff = cheb.coeffs_dense()(degree);
					if (std::abs(std::imag(coeff)) > coeff_tol) {
						return std::unexpected(
								"Solve workflow only supports real odd reciprocal-style "
								"polynomial payloads");
					}
					if (std::abs(coeff) <= coeff_tol) {
						continue;
					}

					int const degree_parity = degree & 1;
					if (!parity) {
						parity = degree_parity;
						continue;
					}
					if (*parity != degree_parity) {
						return std::unexpected(
								"Solve workflow only supports definite-odd polynomial "
								"payloads; use 'embedded' for even or parity-mixed transforms");
					}
				}

				if (!parity || *parity != 1) {
					return std::unexpected(
							"Solve workflow only supports definite-odd polynomial payloads; "
							"use 'embedded' for even or parity-mixed transforms");
				}
				return {};
			},
			poly);
}

auto validate_solve_payload(json_input const& input)
		-> std::expected<void, std::string> {
	return std::visit(
			[](auto const& payload) -> std::expected<void, std::string> {
				using T = std::decay_t<decltype(payload)>;
				if constexpr (std::is_same_v<T, json_poly>) {
					auto poly_variant =
							driver_common::make_polynomial_variant(payload, true);
					if (!poly_variant) {
						return std::unexpected(poly_variant.error());
					}
					return validate_solve_polynomial(*poly_variant);
				}
				return {};
			},
			input);
}

auto resolve_inverse_selection(SolveMatrixInfo const& info,
                               CliConfig const& config)
		-> std::expected<inverse_selection, std::string> {
	return driver_common::select_inverse_catalog(info.condition_number,
	                                             config.inverse_max_error);
}

auto resolve_solve_scale(CliConfig const& config, inverse_family const* family)
		-> std::expected<SolveScale, std::string> {
	SolveScale scale{};
	if (family != nullptr) {
		if (config.has_transform_scale) {
			spdlog::warn(
					"Ignoring --transform-scale because omitted --qsp uses the selected "
					"Pennylane inverse family reciprocal scale");
		}
		scale.reciprocal_scale = family->reciprocal_scale;
		scale.uses_catalog_inverse = true;
	} else {
		scale.reciprocal_scale = config.transform_scale;
	}

	if (!std::isfinite(scale.reciprocal_scale) ||
	    std::abs(scale.reciprocal_scale) <= 1e-15) {
		return std::unexpected(
				"Solve workflow requires a non-zero finite transform scale");
	}
	return scale;
}
}  // namespace qsvt::driver::impl
