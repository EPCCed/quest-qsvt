#pragma once

#include <circuit/circuit.hpp>
#include <encoding/block_encoding.hpp>
#include <encoding/projected_unitary_encoding.hpp>
#include <guarantees.hpp>
#include <qsp_phase_convention.hpp>
#include <transform.hpp>

#include <cstddef>
#include <Eigen/Core>
#include <expected>
#include <functional>
#include <memory>
#include <optional>

namespace qsvt_tools {

namespace detail {
class StandardQSVTFactoryAccess;
}

using BlockEncodingFactory = std::function<std::optional<
		block_encoding::BlockEncoding<Eigen::MatrixXcd>>(Eigen::MatrixXcd const&)>;

/** Immutable standard-QSVT transform and its logical block interpretation. */
class QSVTTransform final {
 public:
	QSVTTransform(QSVTTransform const&) = default;
	QSVTTransform(QSVTTransform&& other) noexcept;
	auto operator=(QSVTTransform const&) -> QSVTTransform& = default;
	auto operator=(QSVTTransform&& other) noexcept -> QSVTTransform&;

	[[nodiscard]] auto circuit() const noexcept -> circuit::UnitaryCircuit const&;
	[[nodiscard]] auto input_layout() const noexcept
			-> std::shared_ptr<LogicalSubspaceLayout const> const&;
	[[nodiscard]] auto output_layout() const noexcept
			-> std::shared_ptr<LogicalSubspaceLayout const> const&;
	[[nodiscard]] auto degree() const noexcept -> std::size_t;
	/** Source block-encoding normalization used to interpret singular values. */
	[[nodiscard]] auto normalization() const noexcept -> double;
	/**
	 * Source block-encoding guarantee and theorem premises.
	 *
	 * This is not a certificate for the transformed output block.
	 */
	[[nodiscard]] auto source_guarantee() const noexcept
			-> analysis::BlockEncodingGuarantee const&;

 private:
	QSVTTransform(circuit::UnitaryCircuit circuit,
	              std::shared_ptr<LogicalSubspaceLayout const> input_layout,
	              std::shared_ptr<LogicalSubspaceLayout const> output_layout,
	              std::size_t degree,
	              double normalization,
	              std::shared_ptr<analysis::BlockEncodingGuarantee const>
	                  source_guarantee) noexcept;

	circuit::UnitaryCircuit circuit_;
	std::shared_ptr<LogicalSubspaceLayout const> input_layout_;
	std::shared_ptr<LogicalSubspaceLayout const> output_layout_;
	std::size_t degree_;
	double normalization_;
	std::shared_ptr<analysis::BlockEncodingGuarantee const> source_guarantee_;

	friend class detail::StandardQSVTFactoryAccess;
};

/** Build standard QSVT from an admitted encoding and symmetric py-qsp phases.
 */
[[nodiscard]] auto create_qsvt_transform(
		encoding::ProjectedUnitaryEncodingCircuit const& encoding,
		qsp_tools::solvers::WxSymmetricPhases<double> const& phases)
		-> std::expected<QSVTTransform, TransformBuildError>;

/** Build standard QSVT from an admitted encoding and Laurent py-qsp phases. */
[[nodiscard]] auto create_qsvt_transform(
		encoding::ProjectedUnitaryEncodingCircuit const& encoding,
		qsp_tools::solvers::WxLaurentPhases<double> const& phases)
		-> std::expected<QSVTTransform, TransformBuildError>;

/**
 * Admit a matrix block encoding, then build symmetric standard QSVT.
 *
 * A custom factory is invoked at most once with the original, unpadded matrix.
 * Its projected block must encode the power-of-two-padded matrix divided by
 * the returned normalization; empty or inconsistent results are rejected.
 */
[[nodiscard]] auto create_qsvt_transform(
		Eigen::MatrixXcd const& matrix,
		qsp_tools::solvers::WxSymmetricPhases<double> const& phases,
		double hermiticity_tolerance = 1e-12,
		BlockEncodingFactory block_encoding_factory = {})
		-> std::expected<QSVTTransform, TransformBuildError>;

/**
 * Admit a matrix block encoding, then build Laurent standard QSVT.
 *
 * A custom factory is invoked at most once with the original, unpadded matrix.
 * Its projected block must encode the power-of-two-padded matrix divided by
 * the returned normalization; empty or inconsistent results are rejected.
 */
[[nodiscard]] auto create_qsvt_transform(
		Eigen::MatrixXcd const& matrix,
		qsp_tools::solvers::WxLaurentPhases<double> const& phases,
		double hermiticity_tolerance = 1e-12,
		BlockEncodingFactory block_encoding_factory = {})
		-> std::expected<QSVTTransform, TransformBuildError>;

}  // namespace qsvt_tools
