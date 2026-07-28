#include "error_analysis.hpp"

#include <quest.h>
#include <algorithm>
#include <cmath>
#include <complex>
#include <Eigen/SVD>
#include <limits>
#include <random>
#include <ranges>

namespace qsvt_tools::analysis {
namespace {

auto valid_error(double value) -> bool {
	return std::isfinite(value) && value >= 0.0;
}

auto valid_budget(ErrorBudget const& budget) -> bool {
	return valid_error(budget.polynomial_approximation) &&
	       valid_error(budget.phase_synthesis) && valid_error(budget.encoding) &&
	       valid_error(budget.execution);
}

auto theorem_hypotheses(ValidationEvidence const& evidence) -> bool {
	return evidence.finite_matrices && evidence.route_contract &&
	       evidence.polynomial_has_required_parity && evidence.qsvt_bounded &&
	       evidence.reference_contractive && evidence.encoding_contractive;
}

auto route_of(GQSVTStrategy strategy) -> TransformRoute {
	switch (strategy) {
		case GQSVTStrategy::DirectHermitian:
		case GQSVTStrategy::Auto:
			return TransformRoute::DirectHermitian;
		case GQSVTStrategy::Hermitianized:
			return TransformRoute::Hermitianized;
		case GQSVTStrategy::Multiplication:
			return TransformRoute::Multiplication;
	}
	return TransformRoute::DirectHermitian;
}

struct ScopedQureg {
	explicit ScopedQureg(int qubits) : value(createQureg(qubits)) {}
	~ScopedQureg() { destroyQureg(value); }
	ScopedQureg(ScopedQureg const&) = delete;
	auto operator=(ScopedQureg const&) -> ScopedQureg& = delete;
	Qureg value;
};

void set_state(Qureg& qureg, Eigen::VectorXcd const& state) {
	std::vector<qcomp> amplitudes(static_cast<std::size_t>(qureg.numAmps),
	                              qcomp{0.0, 0.0});
	for (Eigen::Index index = 0; index < state.size(); ++index) {
		amplitudes[static_cast<std::size_t>(index)] = state(index);
	}
	setQuregAmps(qureg, 0, amplitudes);
}

auto state_of(Qureg const& qureg) -> Eigen::VectorXcd {
	auto amplitudes = getQuregAmps(qureg, 0, qureg.numAmps);
	Eigen::VectorXcd state(qureg.numAmps);
	for (Eigen::Index index = 0; index < state.size(); ++index) {
		state(index) = amplitudes[static_cast<std::size_t>(index)];
	}
	return state;
}

auto total_qubits(circuit::LogicalSubspaceLayout const& input,
                  circuit::LogicalSubspaceLayout const& output) -> int {
	auto maximum = -1;
	auto update = [&](std::vector<int> const& qubits) {
		if (!qubits.empty()) {
			maximum = std::max(maximum, *std::ranges::max_element(qubits));
		}
	};
	update(input.ancilla_qubits);
	update(input.query_qubits);
	update(output.ancilla_qubits);
	update(output.query_qubits);
	return std::max(1, maximum + 1);
}

auto apply_logical(circuit::Circuit const& transform,
                   circuit::LogicalSubspaceLayout const& input,
                   circuit::LogicalSubspaceLayout const& output,
                   Eigen::VectorXcd const& value)
		-> std::expected<Eigen::VectorXcd, GuaranteeError> {
	auto const qubits = total_qubits(input, output);
	auto embedded = circuit::embed_logical_state(input, value, qubits);
	if (!embedded) {
		return std::unexpected(GuaranteeError::DimensionMismatch);
	}
	ScopedQureg qureg(qubits);
	set_state(qureg.value, *embedded);
	transform.apply(qureg.value);
	auto extracted =
			circuit::extract_logical_state(state_of(qureg.value), output);
	if (!extracted) {
		return std::unexpected(GuaranteeError::ExecutionFailure);
	}
	return *extracted;
}

auto exact_effective_operator(circuit::Circuit const& transform,
                              circuit::LogicalSubspaceLayout const& input,
                              circuit::LogicalSubspaceLayout const& output)
		-> std::expected<Eigen::MatrixXcd, GuaranteeError> {
	auto const columns = input.isometry.cols();
	auto const rows = output.isometry.cols();
	Eigen::MatrixXcd effective(rows, columns);
	for (Eigen::Index column = 0; column < columns; ++column) {
		Eigen::VectorXcd basis = Eigen::VectorXcd::Zero(columns);
		basis(column) = 1.0;
		auto image = apply_logical(transform, input, output, basis);
		if (!image || image->size() != rows) {
			return std::unexpected(GuaranteeError::ExecutionFailure);
		}
		effective.col(column) = *image;
	}
	return effective;
}

}  // namespace

auto validate(BlockEncodingGuarantee const& guarantee)
		-> std::expected<void, GuaranteeError> {
	if (!std::isfinite(guarantee.alpha) || guarantee.alpha <= 0.0) {
		return std::unexpected(GuaranteeError::InvalidNormalization);
	}
	if (!valid_error(guarantee.block_error) ||
	    (guarantee.full_oracle_error &&
	     !valid_error(*guarantee.full_oracle_error)) ||
	    (guarantee.validation.observed_unitarity_defect &&
	     !valid_error(*guarantee.validation.observed_unitarity_defect)) ||
	    (guarantee.validation.observed_isometry_defect &&
	     !valid_error(*guarantee.validation.observed_isometry_defect)) ||
	    (guarantee.validation.observed_oracle_hermiticity_defect &&
	     !valid_error(
					 *guarantee.validation.observed_oracle_hermiticity_defect)) ||
	    (guarantee.validation.hermiticity_tolerance &&
	     !valid_error(*guarantee.validation.hermiticity_tolerance))) {
		return std::unexpected(GuaranteeError::InvalidError);
	}
	return {};
}

auto product(BlockEncodingGuarantee const& lhs,
             BlockEncodingGuarantee const& rhs)
		-> std::expected<BlockEncodingGuarantee, GuaranteeError> {
	if (auto result = validate(lhs); !result) {
		return std::unexpected(result.error());
	}
	if (auto result = validate(rhs); !result) {
		return std::unexpected(result.error());
	}
	auto evidence = lhs.validation;
	evidence.assumptions.insert(evidence.assumptions.end(),
	                            rhs.validation.assumptions.begin(),
	                            rhs.validation.assumptions.end());
	evidence.provenance.insert(evidence.provenance.end(),
	                           rhs.validation.provenance.begin(),
	                           rhs.validation.provenance.end());
	return BlockEncodingGuarantee{
			.alpha = lhs.alpha * rhs.alpha,
			.block_error = lhs.alpha * rhs.block_error + rhs.alpha * lhs.block_error,
			.full_oracle_error = std::nullopt,
			.provenance = "product(" + lhs.provenance + "," + rhs.provenance + ")",
			.validation = std::move(evidence),
	};
}

auto hermitianize(BlockEncodingGuarantee const& source)
		-> std::expected<BlockEncodingGuarantee, GuaranteeError> {
	if (auto result = validate(source); !result) {
		return std::unexpected(result.error());
	}
	auto result = source;
	result.provenance = "hermitianization(" + source.provenance + ")";
	return result;
}

auto estimate_standard(BlockEncodingGuarantee const& encoding,
                       std::size_t degree,
                       ErrorBudget budget)
		-> std::expected<TransformErrorReport, GuaranteeError> {
	if (auto result = validate(encoding); !result) {
		return std::unexpected(result.error());
	}
	if (!valid_budget(budget)) {
		return std::unexpected(GuaranteeError::InvalidError);
	}
	TransformErrorReport report{
			.route = TransformRoute::Standard,
			.status = CertificationStatus::Uncertified,
			.budget = budget,
			.query_count = degree,
			.assumptions = encoding.validation.assumptions,
			.provenance = encoding.validation.provenance,
	};
	report.provenance.push_back(encoding.provenance);
	if (theorem_hypotheses(encoding.validation)) {
		report.qsvt_robustness_bound =
				4.0 * static_cast<double>(degree) *
				std::sqrt(encoding.block_error / encoding.alpha);
		report.budget.encoding += *report.qsvt_robustness_bound;
		report.status = CertificationStatus::Certified;
	} else {
		report.assumptions.emplace_back(
				"QSVT square-root robustness bound withheld: theorem premises are "
				"incomplete");
	}
	if (encoding.full_oracle_error) {
		report.oracle_query_telescoping_bound =
				static_cast<double>(degree) * *encoding.full_oracle_error;
		report.budget.encoding += *report.oracle_query_telescoping_bound;
	}
	return report;
}

auto estimate_generalized(BlockEncodingGuarantee const& encoding,
                          std::size_t query_count,
                          TransformRoute route,
                          ErrorBudget budget)
		-> std::expected<TransformErrorReport, GuaranteeError> {
	if (auto result = validate(encoding); !result) {
		return std::unexpected(result.error());
	}
	if (!valid_budget(budget)) {
		return std::unexpected(GuaranteeError::InvalidError);
	}
	TransformErrorReport report{
			.route = route,
			.status = CertificationStatus::Uncertified,
			.budget = budget,
			.query_count = query_count,
			.assumptions = encoding.validation.assumptions,
			.provenance = encoding.validation.provenance,
	};
	report.provenance.push_back(encoding.provenance);
	report.assumptions.emplace_back(
			"generalized route error propagation is not theorem-certified");
	if (encoding.full_oracle_error) {
		report.oracle_query_telescoping_bound =
				static_cast<double>(query_count) * *encoding.full_oracle_error;
		report.budget.encoding += *report.oracle_query_telescoping_bound;
	}
	return report;
}

auto reference_operator(TransformReference const& reference)
		-> std::expected<Eigen::MatrixXcd, GuaranteeError> {
	return std::visit(
			[](auto const& value) -> std::expected<Eigen::MatrixXcd, GuaranteeError> {
				using value_type = std::remove_cvref_t<decltype(value)>;
				if constexpr (std::same_as<value_type, DenseReferenceOperator>) {
					if (value.value.rows() <= 0 || value.value.cols() <= 0 ||
			        !value.value.array().isFinite().all()) {
						return std::unexpected(GuaranteeError::InvalidReference);
					}
					return value.value;
				} else {
					if (!value.polynomial || value.source.rows() <= 0 ||
			        value.source.cols() <= 0 ||
			        !value.source.array().isFinite().all()) {
						return std::unexpected(GuaranteeError::InvalidReference);
					}
					Eigen::JacobiSVD<Eigen::MatrixXcd> svd(
							value.source, Eigen::ComputeFullU | Eigen::ComputeFullV);
					auto transformed = Eigen::VectorXcd(svd.singularValues().size());
					for (Eigen::Index i = 0; i < transformed.size(); ++i) {
						transformed(i) = value.polynomial(svd.singularValues()(i));
					}
					if (value.parity == GQSVTParity::Odd) {
						return (svd.matrixU().leftCols(transformed.size()) *
				            transformed.asDiagonal() *
				            svd.matrixV().leftCols(transformed.size()).adjoint())
				        .eval();
					}
					if (value.parity == GQSVTParity::Even) {
						return (svd.matrixV().leftCols(transformed.size()) *
				            transformed.asDiagonal() *
				            svd.matrixV().leftCols(transformed.size()).adjoint())
				        .eval();
					}
					return std::unexpected(GuaranteeError::InvalidReference);
				}
			},
			reference);
}

auto estimate_empirical_transform(circuit::Circuit const& transform,
                                  circuit::LogicalSubspaceLayout const& input,
                                  circuit::LogicalSubspaceLayout const& output,
                                  TransformReference const& reference,
                                  TransformRoute route,
                                  ErrorEstimationOptions const& options)
		-> std::expected<EmpiricalTransformEvidence, GuaranteeError> {
	if (!options.enabled) {
		return std::unexpected(GuaranteeError::ExecutionFailure);
	}
	auto expected = reference_operator(reference);
	if (!expected || expected->rows() != output.isometry.cols() ||
	    expected->cols() != input.isometry.cols()) {
		return std::unexpected(GuaranteeError::DimensionMismatch);
	}
	auto const dimension =
			static_cast<std::size_t>(std::max(expected->rows(), expected->cols()));
	if (dimension <= options.dense_dimension_limit) {
		auto actual = exact_effective_operator(transform, input, output);
		if (!actual) {
			return std::unexpected(actual.error());
		}
		return EmpiricalTransformEvidence{
				.observed_error =
						(*actual - *expected).norm() == 0.0
								? 0.0
								: Eigen::JacobiSVD<Eigen::MatrixXcd>(*actual - *expected)
											.singularValues()(0),
				.method = EmpiricalMethod::DenseSpectralNorm,
				.seed = options.seed,
				.probes = 0,
				.iterations = 0,
				.route = route,
				.certified_upper_bound = false,
		};
	}

	if (options.probes == 0 || options.power_iterations == 0) {
		return std::unexpected(GuaranteeError::ExecutionFailure);
	}
	std::mt19937_64 generator(options.seed);
	std::normal_distribution<double> normal;
	double observed = 0.0;
	for (std::size_t probe = 0; probe < options.probes; ++probe) {
		Eigen::VectorXcd vector(expected->cols());
		for (auto& coefficient : vector) {
			coefficient = {normal(generator), normal(generator)};
		}
		vector.normalize();
		for (std::size_t iteration = 0; iteration < options.power_iterations;
		     ++iteration) {
			auto actual = apply_logical(transform, input, output, vector);
			if (!actual) {
				return std::unexpected(actual.error());
			}
			auto residual = (*actual - *expected * vector).eval();
			observed = std::max(observed, residual.norm());
			auto adjoint_actual =
					apply_logical(transform.adjoint(), output, input, residual);
			if (!adjoint_actual) {
				return std::unexpected(adjoint_actual.error());
			}
			vector = (*adjoint_actual - expected->adjoint() * residual).eval();
			if (vector.norm() <= std::numeric_limits<double>::epsilon()) {
				break;
			}
			vector.normalize();
		}
	}
	return EmpiricalTransformEvidence{
			.observed_error = observed,
			.method = EmpiricalMethod::RandomizedPowerIteration,
			.seed = options.seed,
			.probes = options.probes,
			.iterations = options.power_iterations,
			.route = route,
			.certified_upper_bound = false,
	};
}

auto estimate_empirical_transform(circuit::Circuit const& transform,
                                  TransformReference const& reference,
                                  ErrorEstimationOptions const& options)
		-> std::expected<EmpiricalTransformEvidence, GuaranteeError> {
	if (!transform.gqsvt_layout() || !transform.gqsvt_layout()->output) {
		return std::unexpected(GuaranteeError::MissingLayout);
	}
	auto const& layout = *transform.gqsvt_layout();
	return estimate_empirical_transform(transform, layout.input, *layout.output,
	                                    reference, route_of(layout.strategy),
	                                    options);
}

}  // namespace qsvt_tools::analysis
