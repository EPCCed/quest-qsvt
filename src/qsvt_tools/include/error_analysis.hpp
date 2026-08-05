#pragma once

#include <gqsvt_controls.hpp>
#include <guarantees.hpp>

#include <complex>
#include <cstddef>
#include <cstdint>
#include <Eigen/Core>
#include <expected>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace qsvt_tools {
class GQSVTTransform;
class QSVTTransform;
}  // namespace qsvt_tools

namespace qsvt_tools::analysis {

enum class CertificationStatus : std::uint8_t { Certified, Uncertified };

enum class TransformRoute : std::uint8_t {
	Standard,
	DirectHermitian,
	Hermitianized,
	Multiplication,
};

enum class GuaranteeError : std::uint8_t {
	InvalidNormalization,
	InvalidError,
	InvalidBudget,
	ArithmeticOverflow,
	InvalidReference,
	UnsupportedReference,
	DimensionMismatch,
	InvalidTransform,
	DiagnosticsDisabled,
	InvalidOptions,
	PreparationFailure,
	ProjectionFailure,
	ExecutionFailure,
	SVDNonconvergence,
};

enum class StandardPremise : std::uint8_t {
	NormalizationSemantics,
	AbsoluteBlockErrorSemantics,
	ReferenceContractive,
	EncodingContractive,
	ProjectedUnitarySubspaces,
	StandardRouteAndExtraction,
	DegreeMatchesPhaseSequence,
	PhaseResponseLinked,
	RequiredParity,
	QSPCompletion,
	FiniteCertificateData,
};

[[nodiscard]] constexpr auto premise_name(StandardPremise premise) noexcept
		-> std::string_view {
	switch (premise) {
		case StandardPremise::NormalizationSemantics:
			return "normalization_semantics";
		case StandardPremise::AbsoluteBlockErrorSemantics:
			return "absolute_block_error_semantics";
		case StandardPremise::ReferenceContractive:
			return "reference_contractive";
		case StandardPremise::EncodingContractive:
			return "encoding_contractive";
		case StandardPremise::ProjectedUnitarySubspaces:
			return "projected_unitary_subspaces";
		case StandardPremise::StandardRouteAndExtraction:
			return "standard_route_and_extraction";
		case StandardPremise::DegreeMatchesPhaseSequence:
			return "degree_matches_phase_sequence";
		case StandardPremise::PhaseResponseLinked:
			return "phase_response_linked";
		case StandardPremise::RequiredParity:
			return "required_parity";
		case StandardPremise::QSPCompletion:
			return "qsp_completion";
		case StandardPremise::FiniteCertificateData:
			return "finite_certificate_data";
	}
	return "unknown";
}

/** Caller-supplied nonnegative absolute error terms composed by analysis. */
struct ErrorBudget final {
	double polynomial_approximation{};
	double phase_synthesis{};
	double encoding{};
	double execution{};

	[[nodiscard]] auto total() const -> std::expected<double, GuaranteeError>;
};

/**
 * Analytical result with explicit certification, premises, and provenance.
 *
 * `Certified` means every premise required by the implemented standard-QSVT
 * theorem path is present. Missing premises remain listed rather than being
 * replaced by assumptions. Generalized-route reports are currently returned
 * as `Uncertified` even when their finite metadata validates.
 */
struct TransformErrorReport final {
	TransformRoute route{TransformRoute::Standard};
	GQSVTParity parity{GQSVTParity::None};
	CertificationStatus status{CertificationStatus::Uncertified};
	double normalization{1.0};
	double block_error{};
	std::optional<double> full_oracle_error{};
	ValidationEvidence validation{};
	ErrorBudget budget{};
	std::optional<double> qsvt_robustness_bound{};
	std::optional<double> oracle_query_telescoping_bound{};
	std::optional<BlockEncodingGuarantee> intermediate_encoding{};
	std::size_t query_count{};
	std::vector<StandardPremise> missing_premises{};
	std::vector<std::string> assumptions{};
	std::vector<std::string> provenance{};
};

struct ErrorEstimationOptions final {
	bool enabled{false};
	std::size_t dense_dimension_limit{64};
	std::size_t probes{16};
	std::size_t power_iterations{4};
	std::uint64_t seed{0x51535654ULL};
};

enum class EmpiricalMethod : std::uint8_t {
	DenseSpectralNorm,
	RandomizedPowerIteration,
};

/**
 * Reproducible finite numerical observation, not an analytical certificate.
 *
 * Method, seed, probes, iterations, and route record how the estimate was
 * produced. Current estimators set `certified_upper_bound` to false.
 */
struct EmpiricalTransformEvidence final {
	double observed_error{};
	EmpiricalMethod method{EmpiricalMethod::DenseSpectralNorm};
	std::uint64_t seed{};
	std::size_t probes{};
	std::size_t iterations{};
	TransformRoute route{TransformRoute::Standard};
	bool certified_upper_bound{false};
	auto operator==(EmpiricalTransformEvidence const&) const -> bool = default;
};

struct DenseReferenceOperator final {
	Eigen::MatrixXcd value;
};

struct SVDPolynomialReference final {
	/** Exact normalized source B=A/alpha. */
	Eigen::MatrixXcd normalized_source;
	std::function<std::complex<double>(double)> polynomial;
	GQSVTParity parity{GQSVTParity::Odd};
};

using TransformReference =
		std::variant<DenseReferenceOperator, SVDPolynomialReference>;

[[nodiscard]] auto validate(BlockEncodingGuarantee const& guarantee)
		-> std::expected<void, GuaranteeError>;
[[nodiscard]] auto validate(ErrorBudget const& budget)
		-> std::expected<void, GuaranteeError>;
[[nodiscard]] auto product(BlockEncodingGuarantee const& lhs,
                           BlockEncodingGuarantee const& rhs)
		-> std::expected<BlockEncodingGuarantee, GuaranteeError>;
[[nodiscard]] auto hermitianize(BlockEncodingGuarantee const& source)
		-> std::expected<BlockEncodingGuarantee, GuaranteeError>;
[[nodiscard]] auto estimate_standard(QSVTTransform const& transform,
                                     ErrorBudget budget = {})
		-> std::expected<TransformErrorReport, GuaranteeError>;
/** Return a validated but currently uncertified generalized-route report. */
[[nodiscard]] auto estimate_generalized(GQSVTTransform const& transform,
                                        ErrorBudget budget = {})
		-> std::expected<TransformErrorReport, GuaranteeError>;
[[nodiscard]] auto reference_operator(TransformReference const& reference)
		-> std::expected<Eigen::MatrixXcd, GuaranteeError>;

}  // namespace qsvt_tools::analysis
