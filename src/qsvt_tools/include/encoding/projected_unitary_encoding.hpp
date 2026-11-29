#pragma once

#include <base.hpp>
#include <circuit/circuit.hpp>
#include <circuit/payloads.hpp>
#include <guarantees.hpp>
#include <transform.hpp>

#include <cstdint>
#include <Eigen/Core>
#include <expected>
#include <memory>
#include <span>

namespace qsvt_tools::block_encoding {
template <stored_matrix Derived>
struct BlockEncoding;
}  // namespace qsvt_tools::block_encoding

namespace qsvt_tools::encoding {

namespace detail {
class ProjectedEncodingFactoryAccess;
}

/**
 * Admitted logical subspace of an ambient unitary register.
 *
 * The layout owns the normalized isometry and its query-qubit mapping; the
 * projector is the execution representation selected during admission
 * (coordinate when exact structure permits, otherwise isometry-backed).
 */
class ProjectedSubspace final {
 public:
	ProjectedSubspace(ProjectedSubspace const&) noexcept = default;
	ProjectedSubspace(ProjectedSubspace&& other) noexcept;
	auto operator=(ProjectedSubspace const&) noexcept
			-> ProjectedSubspace& = default;
	auto operator=(ProjectedSubspace&& other) noexcept -> ProjectedSubspace&;

	[[nodiscard]] auto layout() const noexcept
			-> std::shared_ptr<LogicalSubspaceLayout const> const&;
	[[nodiscard]] auto query() const noexcept -> std::span<circuit::Qubit const>;
	[[nodiscard]] auto isometry() const noexcept
			-> circuit::IsometryHandle const&;
	[[nodiscard]] auto projector() const noexcept
			-> circuit::ProjectorHandle const&;

 private:
	ProjectedSubspace(std::shared_ptr<LogicalSubspaceLayout const> layout,
	                  circuit::ProjectorHandle projector) noexcept;

	std::shared_ptr<LogicalSubspaceLayout const> layout_;
	circuit::ProjectorHandle projector_;

	friend class detail::ProjectedEncodingFactoryAccess;
};

/**
 * Immutable projected-unitary encoding with validated left/right layouts.
 *
 * Admission proves the ambient oracle unitary and both logical isometries,
 * retains the source normalization and guarantee, and records a
 * tolerance-dependent projected-Hermitian classification. That classification
 * is evidence for route selection only when the route's additional contract
 * is also satisfied.
 */
class ProjectedUnitaryEncodingCircuit final {
 public:
	ProjectedUnitaryEncodingCircuit(ProjectedUnitaryEncodingCircuit const&) =
			default;
	ProjectedUnitaryEncodingCircuit(
			ProjectedUnitaryEncodingCircuit&& other) noexcept;
	auto operator=(ProjectedUnitaryEncodingCircuit const&)
			-> ProjectedUnitaryEncodingCircuit& = default;
	auto operator=(ProjectedUnitaryEncodingCircuit&& other) noexcept
			-> ProjectedUnitaryEncodingCircuit&;

	[[nodiscard]] auto unitary() const noexcept -> circuit::UnitaryCircuit const&;
	[[nodiscard]] auto left() const noexcept -> ProjectedSubspace const&;
	[[nodiscard]] auto right() const noexcept -> ProjectedSubspace const&;
	[[nodiscard]] auto alpha() const noexcept -> double;
	[[nodiscard]] auto num_qubits() const noexcept -> std::uint32_t;
	/** Caller-tolerance classification; not by itself a direct-route certificate.
	 */
	[[nodiscard]] auto projected_hermitian() const noexcept -> bool;
	/** Relative full-oracle defect ||U-U^dagger|| / max(1, ||U||, ||U^dagger||).
	 */
	[[nodiscard]] auto observed_oracle_hermiticity_defect() const noexcept
			-> double;
	/** Caller-selected tolerance used to compute projected_hermitian(). */
	[[nodiscard]] auto hermiticity_tolerance() const noexcept -> double;
	[[nodiscard]] auto source_guarantee() const noexcept
			-> analysis::BlockEncodingGuarantee const&;

 private:
	ProjectedUnitaryEncodingCircuit(
			circuit::UnitaryCircuit unitary,
			ProjectedSubspace left,
			ProjectedSubspace right,
			double alpha,
			std::uint32_t num_qubits,
			bool projected_hermitian,
			double observed_oracle_hermiticity_defect,
			double hermiticity_tolerance,
			std::shared_ptr<analysis::BlockEncodingGuarantee const>
					source_guarantee) noexcept;

	circuit::UnitaryCircuit unitary_;
	ProjectedSubspace left_;
	ProjectedSubspace right_;
	double alpha_;
	std::uint32_t num_qubits_;
	bool projected_hermitian_;
	double observed_oracle_hermiticity_defect_;
	double hermiticity_tolerance_;
	std::shared_ptr<analysis::BlockEncodingGuarantee const> source_guarantee_;

	friend class detail::ProjectedEncodingFactoryAccess;
};

/**
 * Convert a validated block encoding into projected-unitary form.
 *
 * The ambient oracle dimension must be a square power of two of at least two,
 * because every dense-unitary gate acts on at least one qubit. The oracle,
 * both isometries, normalization, layouts, and finite nonnegative
 * hermiticity tolerance are validated. The generated guarantee is exact only
 * relative to the caller-supplied admitted logical block.
 */
[[nodiscard]] auto from_block_encoding(
		block_encoding::BlockEncoding<Eigen::MatrixXcd> const& block_encoding,
		double hermiticity_tolerance = 1e-12)
		-> std::expected<ProjectedUnitaryEncodingCircuit, TransformBuildError>;

/**
 * Admit a caller-certified block encoding without discarding its guarantee.
 *
 * The guarantee must be finite, nonnegative where applicable, and carry the
 * same normalization as the block encoding. Admission retains assumptions,
 * evidence, and provenance rather than converting an observed defect into a
 * stronger theorem claim.
 */
[[nodiscard]] auto from_block_encoding(
		block_encoding::BlockEncoding<Eigen::MatrixXcd> const& block_encoding,
		analysis::BlockEncodingGuarantee source_guarantee,
		double hermiticity_tolerance = 1e-12)
		-> std::expected<ProjectedUnitaryEncodingCircuit, TransformBuildError>;

/**
 * Construct the canonical padded block encoding of a finite nonempty matrix,
 * then admit its projected layouts and relative source guarantee.
 */
[[nodiscard]] auto create_projected_unitary_encoding(
		Eigen::MatrixXcd const& matrix,
		double hermiticity_tolerance = 1e-12)
		-> std::expected<ProjectedUnitaryEncodingCircuit, TransformBuildError>;

}  // namespace qsvt_tools::encoding
