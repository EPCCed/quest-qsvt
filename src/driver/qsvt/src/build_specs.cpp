#include "detail.hpp"

namespace qsvt::driver::impl {

auto inverse_gqsvt_spec(inverse_selection const& selection,
                        OperatorInput const& operator_input,
                        qsvt_tools::GQSVTStrategy requested_strategy)
		-> std::expected<GQSVTSpec, std::string> {
	auto runtime_encoding = load_runtime_block_encoding(operator_input);
	if (!runtime_encoding) {
		return std::unexpected(runtime_encoding.error());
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

	auto strategy = resolve_generalized_strategy(
			requested_strategy, is_projected_hermitian(*runtime_encoding),
			polynomial_route->multiplication_compatible, *postselection);
	if (!strategy) {
		return std::unexpected(strategy.error());
	}

	auto const build_original_route =
			[&](qsvt_tools::GQSVTStrategy original_strategy)
			-> std::expected<GQSVTSpec, std::string> {
		auto controls = solve_inverse_controls(selection);
		if (!controls) {
			return std::unexpected(controls.error());
		}
		auto admitted = make_direct_controls(std::move(*controls));
		if (!admitted) {
			return std::unexpected(admitted.error());
		}
		return build_gqsvt_spec(operator_input.matrix,
		                        capture_block_encoding_factory(*runtime_encoding),
		                        *admitted, *postselection, original_strategy);
	};

	if (*strategy == qsvt_tools::GQSVTStrategy::Multiplication) {
		if (!polynomial_route->monomial.has_value()) {
			if (requested_strategy != qsvt_tools::GQSVTStrategy::Auto) {
				return std::unexpected(
						"Multiplication routing requires a polynomial payload convertible "
						"to non-negative monomial support");
			}
			spdlog::warn(
					"Falling back to hermitianized generalized routing because "
					"multiplication preprocessing requires a monomial conversion");
			return build_original_route(qsvt_tools::GQSVTStrategy::Hermitianized);
		}

		auto reduced_poly = compress_polynomial_by_parity(
				*polynomial_route->monomial, postselection_to_parity(*postselection));
		if (reduced_poly) {
			auto reduced_controls = driver_common::detail::with_inverse_catalog_retry<
					std::vector<Eigen::Matrix2cd>>(
					selection,
					{
							.initial_error =
									"reduced multiplication polynomial could not be synthesized",
							.relaxed_after = "multiplication-route NLFT synthesis failure",
							.retry_prefix = "Multiplication-route NLFT synthesis failed",
							.exhausted_prefix = "",
					},
					[postselection](inverse_family const& family)
							-> std::expected<std::vector<Eigen::Matrix2cd>, std::string> {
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

						return solve_controls(driver_common::PolyVariant{*family_reduced});
					});
			if (reduced_controls) {
				auto typed_controls = make_multiplication_controls(
						std::move(*reduced_controls), *postselection);
				if (!typed_controls) {
					return std::unexpected(typed_controls.error());
				}
				return build_gqsvt_spec(
						operator_input.matrix,
						capture_block_encoding_factory(*runtime_encoding), *typed_controls,
						*postselection, qsvt_tools::GQSVTStrategy::Multiplication);
			}

			if (requested_strategy != qsvt_tools::GQSVTStrategy::Auto) {
				return std::unexpected(reduced_controls.error());
			}
			spdlog::warn(
					"Falling back to hermitianized generalized routing after "
					"multiplication synthesis failed: {}",
					reduced_controls.error());
		} else if (requested_strategy != qsvt_tools::GQSVTStrategy::Auto) {
			return std::unexpected(reduced_poly.error());
		} else {
			spdlog::warn(
					"Falling back to hermitianized generalized routing because "
					"multiplication preprocessing is incompatible: {}",
					reduced_poly.error());
		}

		return build_original_route(qsvt_tools::GQSVTStrategy::Hermitianized);
	}

	return build_original_route(*strategy);
}

auto build_gqsvt_spec(Eigen::MatrixXcd const& matrix,
                      BlockEncodingFactory block_encoding_factory,
                      qsvt_tools::GQSVTControls const& controls,
                      qsvt_tools::GQSVTPostselection postselection,
                      qsvt_tools::GQSVTStrategy strategy)
		-> std::expected<GQSVTSpec, std::string> {
	auto encoding =
			load_projected_unitary_encoding(matrix, block_encoding_factory);
	if (!encoding) {
		return std::unexpected(encoding.error());
	}
	auto circuit = qsvt_tools::create_gqsvt_circuit(*encoding, controls,
	                                                postselection, strategy);
	if (!circuit) {
		return std::unexpected("Failed to build generalized QSVT circuit");
	}
	auto const& layout_opt = circuit->gqsvt_layout();
	if (!layout_opt.has_value()) {
		return std::unexpected(
				"Generalized QSVT circuit was built without layout metadata");
	}
	auto const layout = *layout_opt;
	return GQSVTSpec{
			.circuit = std::move(*circuit),
			.strategy = layout.strategy,
			.postselection = postselection,
			.parity = layout.parity,
			.control_gate_count = controls.sequence().gates.size(),
			.total_qubits = layout.total_qubits(),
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
	if (parity == qsvt_tools::GQSVTParity::Even) {
		return std::unexpected(
				"Solve workflow requires an odd generalized transform; even "
				"postselection is not supported");
	}
	return qsvt_tools::GQSVTPostselection::Odd;
}

auto resolve_generalized_strategy(
		qsvt_tools::GQSVTStrategy requested_strategy,
		bool projected_hermitian,
		bool multiplication_compatible,
		qsvt_tools::GQSVTPostselection resolved_postselection)
		-> std::expected<qsvt_tools::GQSVTStrategy, std::string> {
	using enum qsvt_tools::GQSVTStrategy;
	switch (requested_strategy) {
		case Auto:
			if (projected_hermitian &&
			    resolved_postselection == qsvt_tools::GQSVTPostselection::None) {
				return DirectHermitian;
			}
			if (multiplication_compatible &&
			    resolved_postselection != qsvt_tools::GQSVTPostselection::None) {
				return Multiplication;
			}
			return Hermitianized;
		case DirectHermitian:
			if (!projected_hermitian) {
				return std::unexpected(
						"Direct Hermitian generalized QSVT requires a projected-Hermitian "
						"block encoding");
			}
			if (resolved_postselection != qsvt_tools::GQSVTPostselection::None) {
				return std::unexpected(
						"Direct Hermitian generalized QSVT does not support odd or "
						"even postselection");
			}
			return DirectHermitian;
		case Hermitianized:
			return Hermitianized;
		case Multiplication:
			if (!multiplication_compatible) {
				return std::unexpected(
						"Multiplication generalized QSVT requires a polynomial payload "
						"with definite odd or even parity in non-negative monomial "
						"support");
			}
			if (resolved_postselection == qsvt_tools::GQSVTPostselection::None) {
				return std::unexpected(
						"Multiplication generalized QSVT requires odd or even "
						"postselection");
			}
			return Multiplication;
	}
	return std::unexpected("Unsupported generalized QSVT strategy");
}

auto make_gqsp_spec(json_gqsp_angles const& input,
                    OperatorInput const& operator_input,
                    WorkflowMode workflow,
                    PostselectionMode requested_postselection,
                    qsvt_tools::GQSVTStrategy requested_strategy)
		-> std::expected<GQSVTSpec, std::string> {
	auto runtime_encoding = load_runtime_block_encoding(operator_input);
	if (!runtime_encoding) {
		return std::unexpected(runtime_encoding.error());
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

	auto strategy = resolve_generalized_strategy(
			requested_strategy, is_projected_hermitian(*runtime_encoding), false,
			*postselection);
	if (!strategy) {
		return std::unexpected(strategy.error());
	}

	auto const controls =
			driver_common::qsp_solvers::make_gqsp_control_sequence<double>(input.psi,
	                                                                   input.phi);
	if (!controls) {
		return std::unexpected(
				"Failed to construct generalized control sequence from phi/psi "
				"payload");
	}
	auto admitted = qsvt_tools::GQSVTControls::direct(std::move(*controls));
	if (!admitted) {
		return std::unexpected(
				"Explicit generalized controls violate the Ni convention");
	}
	return build_gqsvt_spec(operator_input.matrix,
	                        capture_block_encoding_factory(*runtime_encoding),
	                        *admitted, *postselection, *strategy);
}

auto polynomial_gqsvt_spec(json_poly const& input,
                           OperatorInput const& operator_input,
                           WorkflowMode workflow,
                           PostselectionMode requested_postselection,
                           qsvt_tools::GQSVTStrategy requested_strategy)
		-> std::expected<GQSVTSpec, std::string> {
	auto runtime_encoding = load_runtime_block_encoding(operator_input);
	if (!runtime_encoding) {
		return std::unexpected(runtime_encoding.error());
	}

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

	auto strategy = resolve_generalized_strategy(
			requested_strategy, is_projected_hermitian(*runtime_encoding),
			polynomial_route->multiplication_compatible, *postselection);
	if (!strategy) {
		return std::unexpected(strategy.error());
	}

	auto const build_original_route =
			[&](qsvt_tools::GQSVTStrategy original_strategy)
			-> std::expected<GQSVTSpec, std::string> {
		auto controls = solve_route_controls(*polynomial_route);
		if (!controls) {
			return std::unexpected(controls.error());
		}
		auto admitted = make_direct_controls(std::move(*controls));
		if (!admitted) {
			return std::unexpected(admitted.error());
		}
		return build_gqsvt_spec(operator_input.matrix,
		                        capture_block_encoding_factory(*runtime_encoding),
		                        *admitted, *postselection, original_strategy);
	};

	if (*strategy == qsvt_tools::GQSVTStrategy::Multiplication) {
		if (!polynomial_route->monomial.has_value()) {
			if (requested_strategy != qsvt_tools::GQSVTStrategy::Auto) {
				return std::unexpected(
						"Multiplication routing requires a polynomial payload convertible "
						"to non-negative monomial support");
			}
			spdlog::warn(
					"Falling back to hermitianized generalized routing because "
					"multiplication preprocessing requires a monomial conversion");
			return build_original_route(qsvt_tools::GQSVTStrategy::Hermitianized);
		}

		auto reduced_poly = compress_polynomial_by_parity(
				*polynomial_route->monomial, postselection_to_parity(*postselection));
		if (reduced_poly) {
			auto reduced_controls =
					solve_controls(driver_common::PolyVariant{*reduced_poly});
			if (reduced_controls) {
				auto typed_controls = make_multiplication_controls(
						std::move(*reduced_controls), *postselection);
				if (!typed_controls) {
					return std::unexpected(typed_controls.error());
				}
				return build_gqsvt_spec(
						operator_input.matrix,
						capture_block_encoding_factory(*runtime_encoding), *typed_controls,
						*postselection, qsvt_tools::GQSVTStrategy::Multiplication);
			}
			if (requested_strategy != qsvt_tools::GQSVTStrategy::Auto) {
				return std::unexpected(reduced_controls.error());
			}
			spdlog::warn(
					"Falling back to hermitianized generalized routing after "
					"multiplication synthesis failed: {}",
					reduced_controls.error());
		} else if (requested_strategy != qsvt_tools::GQSVTStrategy::Auto) {
			return std::unexpected(reduced_poly.error());
		} else {
			spdlog::warn(
					"Falling back to hermitianized generalized routing because "
					"multiplication preprocessing is incompatible: {}",
					reduced_poly.error());
		}

		return build_original_route(qsvt_tools::GQSVTStrategy::Hermitianized);
	}

	return build_original_route(*strategy);
}

auto make_gqsvt_spec(json_input const& input,
                     OperatorInput const& operator_input,
                     WorkflowMode workflow,
                     PostselectionMode requested_postselection,
                     qsvt_tools::GQSVTStrategy requested_strategy)
		-> std::expected<GQSVTSpec, std::string> {
	return std::visit(
			[&](auto const& payload) -> std::expected<GQSVTSpec, std::string> {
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
					return polynomial_gqsvt_spec(payload, operator_input, workflow,
			                                 requested_postselection,
			                                 requested_strategy);
				} else {
					static_assert(always_false_v<T>,
			                  "Unhandled generalized payload type");
				}
			},
			input);
}

auto resolve_classic_payload(json_input const& input)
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
					return solve_classic_payload_from_variant(*poly_variant);
				} else {
					static_assert(always_false_v<T>, "Unhandled classic payload type");
				}
			},
			input);
}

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
