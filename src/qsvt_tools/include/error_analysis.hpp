#pragma once

#include "circuit.hpp"

#include <complex>
#include <cstddef>
#include <cstdint>
#include <Eigen/Eigen>
#include <expected>
#include <functional>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace qsvt_tools::analysis {

/** Whether a report is backed by recorded theorem hypotheses. */
enum class CertificationStatus : std::uint8_t { Certified, Uncertified };
/** Transformation route associated with a bound or observation. */
enum class TransformRoute : std::uint8_t {
	Standard,
	DirectHermitian,
	Hermitianized,
	Multiplication,
};

/** Errors returned by guarantee propagation and empirical diagnostics. */
enum class GuaranteeError : std::uint8_t {
	InvalidNormalization,
	InvalidError,
	InvalidReference,
	MissingLayout,
	DimensionMismatch,
	ExecutionFailure,
};

/** Recorded premises and observed defects are deliberately separate. */
struct ValidationEvidence {
	bool finite_matrices = false;
	bool power_of_two_dimensions = false;
	bool unitary_controls = false;
	bool controls_disjoint = false;
	bool normalized_isometries = false;
	bool route_contract = false;
	bool postselection_layout = false;
	bool polynomial_has_required_parity = false;
	bool qsvt_bounded = false;
	bool reference_contractive = false;
	bool encoding_contractive = false;
	double observed_unitarity_defect = 0.0;
	double observed_isometry_defect = 0.0;
	std::vector<std::string> assumptions{};
	std::vector<std::string> provenance{};
};

/** Conditional (alpha, epsilon) block-encoding guarantee. */
struct BlockEncodingGuarantee {
	double alpha = 1.0;
	double block_error = 0.0;
	std::optional<double> full_oracle_error{};
	std::string provenance{};
	ValidationEvidence validation{};
};

/** Independent numerical-error budget entries. */
struct ErrorBudget {
	double polynomial_approximation = 0.0;
	double phase_synthesis = 0.0;
	double encoding = 0.0;
	double execution = 0.0;

	[[nodiscard]] auto total() const noexcept -> double {
		return polynomial_approximation + phase_synthesis + encoding + execution;
	}
};

/** Conditional transform bound with assumptions and provenance. */
struct TransformErrorReport {
	TransformRoute route = TransformRoute::Standard;
	CertificationStatus status = CertificationStatus::Uncertified;
	ErrorBudget budget{};
	std::optional<double> qsvt_robustness_bound{};
	std::optional<double> oracle_query_telescoping_bound{};
	std::size_t query_count = 0;
	std::vector<std::string> assumptions{};
	std::vector<std::string> provenance{};
};

/** Opt-in deterministic controls for empirical diagnostics. */
struct ErrorEstimationOptions {
	bool enabled = false;
	std::size_t dense_dimension_limit = 64;
	std::size_t probes = 16;
	std::size_t power_iterations = 4;
	std::uint64_t seed = 0x51535654ULL;
};

/** Method used to obtain non-certified empirical evidence. */
enum class EmpiricalMethod : std::uint8_t {
	DenseSpectralNorm,
	RandomizedPowerIteration,
};

/** Observed transform error; never a certified upper bound. */
struct EmpiricalTransformEvidence {
	double observed_error = 0.0;
	EmpiricalMethod method = EmpiricalMethod::DenseSpectralNorm;
	std::uint64_t seed = 0;
	std::size_t probes = 0;
	std::size_t iterations = 0;
	TransformRoute route = TransformRoute::Standard;
	bool certified_upper_bound = false;
};

/** Explicit dense reference for empirical comparison. */
struct DenseReferenceOperator {
	Eigen::MatrixXcd value;
};

/** Reference built from the SVD-defined odd or even singular-value action. */
struct SVDPolynomialReference {
	Eigen::MatrixXcd source;
	std::function<std::complex<double>(double)> polynomial;
	GQSVTParity parity = GQSVTParity::Odd;
};

using TransformReference =
		std::variant<DenseReferenceOperator, SVDPolynomialReference>;

[[nodiscard]] auto validate(BlockEncodingGuarantee const& guarantee)
		-> std::expected<void, GuaranteeError>;

[[nodiscard]] auto product(BlockEncodingGuarantee const& lhs,
                           BlockEncodingGuarantee const& rhs)
		-> std::expected<BlockEncodingGuarantee, GuaranteeError>;

[[nodiscard]] auto hermitianize(BlockEncodingGuarantee const& source)
		-> std::expected<BlockEncodingGuarantee, GuaranteeError>;

[[nodiscard]] auto estimate_standard(BlockEncodingGuarantee const& encoding,
                                     std::size_t degree,
                                     ErrorBudget non_encoding_budget = {})
		-> std::expected<TransformErrorReport, GuaranteeError>;

[[nodiscard]] auto estimate_generalized(BlockEncodingGuarantee const& encoding,
                                        std::size_t query_count,
                                        TransformRoute route,
                                        ErrorBudget known_budget = {})
		-> std::expected<TransformErrorReport, GuaranteeError>;

[[nodiscard]] auto reference_operator(TransformReference const& reference)
		-> std::expected<Eigen::MatrixXcd, GuaranteeError>;

[[nodiscard]] auto estimate_empirical_transform(
		circuit::Circuit const& transform,
		circuit::LogicalSubspaceLayout const& input,
		circuit::LogicalSubspaceLayout const& output,
		TransformReference const& reference,
		TransformRoute route,
		ErrorEstimationOptions const& options)
		-> std::expected<EmpiricalTransformEvidence, GuaranteeError>;

[[nodiscard]] auto estimate_empirical_transform(
		circuit::Circuit const& transform,
		TransformReference const& reference,
		ErrorEstimationOptions const& options)
		-> std::expected<EmpiricalTransformEvidence, GuaranteeError>;

}  // namespace qsvt_tools::analysis
