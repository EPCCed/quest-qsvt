#include <error_analysis.hpp>
#include <gqsvt.hpp>
#include <standard_qsvt.hpp>

#include "circuit/numeric_bounds.hpp"
#include "standard_premise_classifier.hpp"

#include <algorithm>
#include <array>
#include <boost/multiprecision/cpp_int.hpp>
#include <cmath>
#include <complex>
#include <Eigen/SVD>
#include <expected>
#include <limits>
#include <string>
#include <utility>

namespace qsvt_tools::analysis {
namespace {

[[nodiscard]] auto valid_error(double value) noexcept -> bool {
	return std::isfinite(value) && value >= 0.0;
}

[[nodiscard]] auto checked_add(double left, double right)
		-> std::expected<double, GuaranteeError> {
	auto const result = left + right;
	if (!std::isfinite(result)) {
		return std::unexpected(GuaranteeError::ArithmeticOverflow);
	}
	return result;
}

[[nodiscard]] auto checked_multiply(double left, double right)
		-> std::expected<double, GuaranteeError> {
	auto const result = left * right;
	if (!std::isfinite(result)) {
		return std::unexpected(GuaranteeError::ArithmeticOverflow);
	}
	return result;
}

[[nodiscard]] auto standard_robustness_fits(double block_error,
                                           double alpha,
                                           std::size_t degree) -> bool {
	using boost::multiprecision::cpp_int;
	auto const components = [](double value) {
		auto exponent = 0;
		auto const fraction = std::frexp(value, &exponent);
		constexpr auto digits = std::numeric_limits<double>::digits;
		return std::pair{cpp_int{std::ldexp(fraction, digits)}, exponent - digits};
	};
	auto const [error_significand, error_exponent] = components(block_error);
	auto const [alpha_significand, alpha_exponent] = components(alpha);
	auto const [maximum_significand, maximum_exponent] =
			components(std::numeric_limits<double>::max());

	// Compare 16*d^2*error <= DBL_MAX^2*alpha exactly. This rare overflow
	// boundary needs only integers whose sizes are bounded by the scalar and
	// size_t ranges; it does not depend on a wider floating-point type.
	auto requested = cpp_int{cpp_int{degree} * degree * error_significand};
	auto maximum =
			cpp_int{maximum_significand * maximum_significand * alpha_significand};
	auto const requested_exponent = error_exponent + 4;
	auto const limit_exponent = 2 * maximum_exponent + alpha_exponent;
	auto const common_exponent = std::min(requested_exponent, limit_exponent);
	requested <<= requested_exponent - common_exponent;
	maximum <<= limit_exponent - common_exponent;
	return requested <= maximum;
}

[[nodiscard]] auto standard_robustness(double block_error,
                                      double alpha,
                                      std::size_t degree)
		-> std::expected<double, GuaranteeError> {
	if (degree == 0U || block_error == 0.0) {
		return 0.0;
	}

	// Keep the ratio near one and restore its binary scale only after the
	// square root and degree factor. The unscaled ratio need not fit in double.
	auto error_exponent = 0;
	auto alpha_exponent = 0;
	auto const error_fraction = std::frexp(block_error, &error_exponent);
	auto const alpha_fraction = std::frexp(alpha, &alpha_exponent);
	auto exponent = error_exponent - alpha_exponent;
	auto const infinity = std::numeric_limits<double>::infinity();
	auto ratio = error_fraction / alpha_fraction;
	// These residuals involve normal, bounded significands, so their signs
	// survive rounding. Correct only downward rounding, preserving exact cases.
	if (std::fma(-ratio, alpha_fraction, error_fraction) > 0.0) {
		ratio = std::nextafter(ratio, infinity);
	}
	if (exponent % 2 != 0) {
		ratio *= 2.0;
		--exponent;
	}
	auto root = std::sqrt(ratio);
	if (std::fma(-root, root, ratio) > 0.0) {
		root = std::nextafter(root, infinity);
	}
	auto const degree_bound = circuit::size_to_up(degree);
	if (!degree_bound) {
		return std::unexpected(GuaranteeError::ArithmeticOverflow);
	}
	auto const multiplier = 4.0 * *degree_bound;
	auto scaled = multiplier * root;
	if (std::fma(multiplier, root, -scaled) > 0.0) {
		scaled = std::nextafter(scaled, infinity);
	}
	auto const scale = exponent / 2;
	auto result = std::ldexp(scaled, scale);
	// Scaling a normal result back is exact; a subnormal result may have lost
	// low bits. Raise it by one representable step if those bits rounded down.
	if (std::isfinite(result) && std::ldexp(result, -scale) < scaled) {
		result = std::nextafter(result, infinity);
	}
	if (!std::isfinite(result)) {
		if (standard_robustness_fits(block_error, alpha, degree)) {
			return std::numeric_limits<double>::max();
		}
		return std::unexpected(GuaranteeError::ArithmeticOverflow);
	}
	return result;
}

[[nodiscard]] auto attributable_observation(std::optional<double> const& left,
                                            std::optional<double> const& right)
		-> std::optional<double> {
	return left == right ? left : std::nullopt;
}

[[nodiscard]] auto conjunct(ValidationEvidence const& left,
                            ValidationEvidence const& right)
		-> ValidationEvidence {
	auto result = ValidationEvidence{
			.normalization_semantics =
					left.normalization_semantics && right.normalization_semantics,
			.absolute_block_error_semantics = left.absolute_block_error_semantics &&
	                                      right.absolute_block_error_semantics,
			.finite_matrices = left.finite_matrices && right.finite_matrices,
			.power_of_two_dimensions =
					left.power_of_two_dimensions && right.power_of_two_dimensions,
			.unitary_controls = left.unitary_controls && right.unitary_controls,
			.controls_disjoint = left.controls_disjoint && right.controls_disjoint,
			.normalized_isometries =
					left.normalized_isometries && right.normalized_isometries,
			.route_contract = left.route_contract && right.route_contract,
			.postselection_layout =
					left.postselection_layout && right.postselection_layout,
			.polynomial_has_required_parity = left.polynomial_has_required_parity &&
	                                      right.polynomial_has_required_parity,
			.qsvt_bounded = left.qsvt_bounded && right.qsvt_bounded,
			.reference_contractive =
					left.reference_contractive && right.reference_contractive,
			.encoding_contractive =
					left.encoding_contractive && right.encoding_contractive,
			.projected_unitary_subspaces =
					left.projected_unitary_subspaces && right.projected_unitary_subspaces,
			.standard_route_and_extraction = left.standard_route_and_extraction &&
	                                     right.standard_route_and_extraction,
			.degree_matches_phase_sequence = left.degree_matches_phase_sequence &&
	                                     right.degree_matches_phase_sequence,
			.phase_response_linked =
					left.phase_response_linked && right.phase_response_linked,
			.qsp_completion = left.qsp_completion && right.qsp_completion,
			.finite_certificate_data =
					left.finite_certificate_data && right.finite_certificate_data,
			.observed_unitarity_defect = attributable_observation(
					left.observed_unitarity_defect, right.observed_unitarity_defect),
			.observed_isometry_defect = attributable_observation(
					left.observed_isometry_defect, right.observed_isometry_defect),
			.observed_oracle_hermiticity_defect =
					attributable_observation(left.observed_oracle_hermiticity_defect,
	                                 right.observed_oracle_hermiticity_defect),
			.hermiticity_tolerance = attributable_observation(
					left.hermiticity_tolerance, right.hermiticity_tolerance),
			.assumptions = left.assumptions,
			.provenance = left.provenance,
	};
	result.assumptions.insert(result.assumptions.end(), right.assumptions.begin(),
	                          right.assumptions.end());
	result.provenance.insert(result.provenance.end(), right.provenance.begin(),
	                         right.provenance.end());
	return result;
}

struct PremiseField final {
	StandardPremise premise;
	bool ValidationEvidence::* field;
};

constexpr auto standard_premises = std::array{
		PremiseField{StandardPremise::NormalizationSemantics,
                 &ValidationEvidence::normalization_semantics},
		PremiseField{StandardPremise::AbsoluteBlockErrorSemantics,
                 &ValidationEvidence::absolute_block_error_semantics},
		PremiseField{StandardPremise::ReferenceContractive,
                 &ValidationEvidence::reference_contractive},
		PremiseField{StandardPremise::EncodingContractive,
                 &ValidationEvidence::encoding_contractive},
		PremiseField{StandardPremise::ProjectedUnitarySubspaces,
                 &ValidationEvidence::projected_unitary_subspaces},
		PremiseField{StandardPremise::StandardRouteAndExtraction,
                 &ValidationEvidence::standard_route_and_extraction},
		PremiseField{StandardPremise::DegreeMatchesPhaseSequence,
                 &ValidationEvidence::degree_matches_phase_sequence},
		PremiseField{StandardPremise::PhaseResponseLinked,
                 &ValidationEvidence::phase_response_linked},
		PremiseField{StandardPremise::RequiredParity,
                 &ValidationEvidence::polynomial_has_required_parity},
		PremiseField{StandardPremise::QSPCompletion,
                 &ValidationEvidence::qsp_completion},
		PremiseField{StandardPremise::FiniteCertificateData,
                 &ValidationEvidence::finite_certificate_data},
};

auto make_report(BlockEncodingGuarantee const& guarantee,
                 TransformRoute route,
                 GQSVTParity parity,
                 std::size_t query_count,
                 ErrorBudget budget) -> TransformErrorReport {
	auto provenance = guarantee.validation.provenance;
	provenance.insert(provenance.begin(), guarantee.provenance);
	return {
			.route = route,
			.parity = parity,
			.status = CertificationStatus::Uncertified,
			.normalization = guarantee.alpha,
			.block_error = guarantee.block_error,
			.full_oracle_error = guarantee.full_oracle_error,
			.validation = guarantee.validation,
			.budget = budget,
			.query_count = query_count,
			.assumptions = guarantee.validation.assumptions,
			.provenance = std::move(provenance),
	};
}

}  // namespace

namespace detail {

auto missing_standard_premises(ValidationEvidence const& evidence)
		-> std::vector<StandardPremise> {
	auto missing = std::vector<StandardPremise>{};
	for (auto const& [premise, field] : standard_premises) {
		if (!(evidence.*field)) {
			missing.push_back(premise);
		}
	}
	return missing;
}

}  // namespace detail

auto validate(BlockEncodingGuarantee const& guarantee)
		-> std::expected<void, GuaranteeError> {
	if (!std::isfinite(guarantee.alpha) || guarantee.alpha <= 0.0) {
		return std::unexpected(GuaranteeError::InvalidNormalization);
	}
	auto const& evidence = guarantee.validation;
	if (!valid_error(guarantee.block_error) ||
	    (guarantee.full_oracle_error &&
	     !valid_error(*guarantee.full_oracle_error)) ||
	    (evidence.observed_unitarity_defect &&
	     !valid_error(*evidence.observed_unitarity_defect)) ||
	    (evidence.observed_isometry_defect &&
	     !valid_error(*evidence.observed_isometry_defect)) ||
	    (evidence.observed_oracle_hermiticity_defect &&
	     !valid_error(*evidence.observed_oracle_hermiticity_defect)) ||
	    (evidence.hermiticity_tolerance &&
	     !valid_error(*evidence.hermiticity_tolerance))) {
		return std::unexpected(GuaranteeError::InvalidError);
	}
	return {};
}

auto validate(ErrorBudget const& budget)
		-> std::expected<void, GuaranteeError> {
	if (!valid_error(budget.polynomial_approximation) ||
	    !valid_error(budget.phase_synthesis) || !valid_error(budget.encoding) ||
	    !valid_error(budget.execution)) {
		return std::unexpected(GuaranteeError::InvalidBudget);
	}
	return {};
}

auto ErrorBudget::total() const -> std::expected<double, GuaranteeError> {
	if (auto valid = validate(*this); !valid) {
		return std::unexpected(valid.error());
	}
	auto first = checked_add(polynomial_approximation, phase_synthesis);
	if (!first) {
		return std::unexpected(first.error());
	}
	auto second = checked_add(*first, encoding);
	if (!second) {
		return std::unexpected(second.error());
	}
	return checked_add(*second, execution);
}

auto product(BlockEncodingGuarantee const& lhs,
             BlockEncodingGuarantee const& rhs)
		-> std::expected<BlockEncodingGuarantee, GuaranteeError> {
	if (auto valid = validate(lhs); !valid) {
		return std::unexpected(valid.error());
	}
	if (auto valid = validate(rhs); !valid) {
		return std::unexpected(valid.error());
	}
	auto alpha = checked_multiply(lhs.alpha, rhs.alpha);
	auto first_error = checked_multiply(lhs.alpha, rhs.block_error);
	auto second_error = checked_multiply(rhs.alpha, lhs.block_error);
	if (!alpha || *alpha == 0.0 || !first_error || !second_error) {
		return std::unexpected(GuaranteeError::ArithmeticOverflow);
	}
	auto block_error = checked_add(*first_error, *second_error);
	if (!block_error) {
		return std::unexpected(block_error.error());
	}
	auto full_oracle_error = std::optional<double>{};
	if (lhs.full_oracle_error && rhs.full_oracle_error) {
		auto composed = checked_add(*lhs.full_oracle_error, *rhs.full_oracle_error);
		if (!composed) {
			return std::unexpected(composed.error());
		}
		full_oracle_error = *composed;
	}
	return BlockEncodingGuarantee{
			.alpha = *alpha,
			.block_error = *block_error,
			.full_oracle_error = full_oracle_error,
			.provenance = "product(" + lhs.provenance + "," + rhs.provenance + ")",
			.validation = conjunct(lhs.validation, rhs.validation),
	};
}

auto hermitianize(BlockEncodingGuarantee const& source)
		-> std::expected<BlockEncodingGuarantee, GuaranteeError> {
	if (auto valid = validate(source); !valid) {
		return std::unexpected(valid.error());
	}
	auto result = source;
	result.provenance = "hermitianization(" + source.provenance + ")";
	return result;
}

auto estimate_standard(QSVTTransform const& transform, ErrorBudget budget)
		-> std::expected<TransformErrorReport, GuaranteeError> {
	auto const& guarantee = transform.source_guarantee();
	if (auto valid = validate(guarantee); !valid) {
		return std::unexpected(valid.error());
	}
	if (auto valid = validate(budget); !valid) {
		return std::unexpected(valid.error());
	}
	auto report = make_report(guarantee, TransformRoute::Standard,
	                          GQSVTParity::None, transform.degree(), budget);
	report.missing_premises =
			detail::missing_standard_premises(guarantee.validation);
	if (report.missing_premises.empty()) {
		auto robustness = standard_robustness(guarantee.block_error,
		                                      guarantee.alpha, transform.degree());
		if (!robustness) {
			return std::unexpected(robustness.error());
		}
		report.qsvt_robustness_bound = *robustness;
		report.status = CertificationStatus::Certified;
		auto encoding = checked_add(report.budget.encoding, *robustness);
		if (!encoding) {
			return std::unexpected(encoding.error());
		}
		report.budget.encoding = *encoding;
	}
	if (guarantee.full_oracle_error) {
		auto telescope = checked_multiply(static_cast<double>(transform.degree()),
		                                  *guarantee.full_oracle_error);
		if (!telescope) {
			return std::unexpected(telescope.error());
		}
		report.oracle_query_telescoping_bound = *telescope;
		auto encoding = checked_add(report.budget.encoding, *telescope);
		if (!encoding) {
			return std::unexpected(encoding.error());
		}
		report.budget.encoding = *encoding;
	}
	if (auto total = report.budget.total(); !total) {
		return std::unexpected(total.error());
	}
	return report;
}

auto estimate_generalized(GQSVTTransform const& transform, ErrorBudget budget)
		-> std::expected<TransformErrorReport, GuaranteeError> {
	auto const& guarantee = transform.guarantee();
	if (auto valid = validate(guarantee); !valid) {
		return std::unexpected(valid.error());
	}
	if (auto valid = validate(budget); !valid) {
		return std::unexpected(valid.error());
	}
	auto route = TransformRoute::DirectHermitian;
	auto query_count = transform.degree();
	switch (transform.route()) {
		case GQSVTStrategy::DirectHermitian:
			route = TransformRoute::DirectHermitian;
			break;
		case GQSVTStrategy::Hermitianized:
			route = TransformRoute::Hermitianized;
			break;
		case GQSVTStrategy::Multiplication:
			route = TransformRoute::Multiplication;
			query_count = transform.source_queries().total();
			break;
		case GQSVTStrategy::Auto:
			return std::unexpected(GuaranteeError::InvalidTransform);
	}
	auto report =
			make_report(guarantee, route, transform.parity(), query_count, budget);
	if (route == TransformRoute::Multiplication) {
		auto intermediate = product(guarantee, guarantee);
		if (!intermediate) {
			return std::unexpected(intermediate.error());
		}
		report.intermediate_encoding = std::move(*intermediate);
	}
	if (guarantee.full_oracle_error) {
		auto telescope = checked_multiply(static_cast<double>(query_count),
		                                  *guarantee.full_oracle_error);
		if (!telescope) {
			return std::unexpected(telescope.error());
		}
		report.oracle_query_telescoping_bound = *telescope;
		auto encoding = checked_add(report.budget.encoding, *telescope);
		if (!encoding) {
			return std::unexpected(encoding.error());
		}
		report.budget.encoding = *encoding;
	}
	if (auto total = report.budget.total(); !total) {
		return std::unexpected(total.error());
	}
	return report;
}

auto reference_operator(TransformReference const& reference)
		-> std::expected<Eigen::MatrixXcd, GuaranteeError> {
	return std::visit(
			[](auto const& value) -> std::expected<Eigen::MatrixXcd, GuaranteeError> {
				using Value = std::remove_cvref_t<decltype(value)>;
				if constexpr (std::same_as<Value, DenseReferenceOperator>) {
					if (value.value.rows() <= 0 || value.value.cols() <= 0 ||
			        !value.value.array().isFinite().all()) {
						return std::unexpected(GuaranteeError::InvalidReference);
					}
					return value.value;
				} else {
					if (value.normalized_source.rows() <= 0 ||
			        value.normalized_source.cols() <= 0 || !value.polynomial ||
			        !value.normalized_source.array().isFinite().all()) {
						return std::unexpected(GuaranteeError::InvalidReference);
					}
					if (value.parity != GQSVTParity::Odd &&
			        value.parity != GQSVTParity::Even) {
						return std::unexpected(GuaranteeError::UnsupportedReference);
					}
					auto decomposition = Eigen::JacobiSVD<Eigen::MatrixXcd>{
							value.normalized_source,
							Eigen::ComputeFullU | Eigen::ComputeFullV};
					if (decomposition.info() != Eigen::Success) {
						return std::unexpected(GuaranteeError::SVDNonconvergence);
					}
					auto const& singular = decomposition.singularValues();
					auto const rank_dimension = singular.size();
					if (value.parity == GQSVTParity::Odd) {
						auto const zero = value.polynomial(0.0);
						if (!std::isfinite(zero.real()) || !std::isfinite(zero.imag()) ||
				        zero != std::complex<double>{}) {
							return std::unexpected(GuaranteeError::InvalidReference);
						}
						auto diagonal = Eigen::VectorXcd{rank_dimension};
						for (Eigen::Index index = 0; index < rank_dimension; ++index) {
							diagonal(index) = value.polynomial(singular(index));
						}
						auto result =
								(decomposition.matrixU().leftCols(rank_dimension) *
				         diagonal.asDiagonal() *
				         decomposition.matrixV().leftCols(rank_dimension).adjoint())
										.eval();
						if (!result.array().isFinite().all()) {
							return std::unexpected(GuaranteeError::InvalidReference);
						}
						return result;
					}
					auto const zero = value.polynomial(0.0);
					if (!std::isfinite(zero.real()) || !std::isfinite(zero.imag())) {
						return std::unexpected(GuaranteeError::InvalidReference);
					}
					auto diagonal =
							Eigen::VectorXcd::Constant(value.normalized_source.cols(), zero)
									.eval();
					for (Eigen::Index index = 0; index < rank_dimension; ++index) {
						diagonal(index) = value.polynomial(singular(index));
					}
					auto result = (decomposition.matrixV() * diagonal.asDiagonal() *
			                   decomposition.matrixV().adjoint())
			                      .eval();
					if (!result.array().isFinite().all()) {
						return std::unexpected(GuaranteeError::InvalidReference);
					}
					return result;
				}
			},
			reference);
}

}  // namespace qsvt_tools::analysis
