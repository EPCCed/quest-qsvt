#pragma once

#include <circuit/circuit.hpp>
#include <circuit/payloads.hpp>
#include <encoding/block_encoding.hpp>
#include <transform.hpp>

#include <cstdint>
#include <expected>
#include <memory>
#include <span>

namespace qsvt_tools::encoding {

namespace detail {
class ProjectedEncodingFactoryAccess;
}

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

	[[nodiscard]] auto unitary() const noexcept
			-> circuit::UnitaryCircuit const&;
	[[nodiscard]] auto left() const noexcept -> ProjectedSubspace const&;
	[[nodiscard]] auto right() const noexcept -> ProjectedSubspace const&;
	[[nodiscard]] auto alpha() const noexcept -> double;
	[[nodiscard]] auto num_qubits() const noexcept -> std::uint32_t;
	[[nodiscard]] auto projected_hermitian() const noexcept -> bool;

 private:
	ProjectedUnitaryEncodingCircuit(circuit::UnitaryCircuit unitary,
	                                ProjectedSubspace left,
	                                ProjectedSubspace right,
	                                double alpha,
	                                std::uint32_t num_qubits,
	                                bool projected_hermitian) noexcept;

	circuit::UnitaryCircuit unitary_;
	ProjectedSubspace left_;
	ProjectedSubspace right_;
	double alpha_;
	std::uint32_t num_qubits_;
	bool projected_hermitian_;

	friend class detail::ProjectedEncodingFactoryAccess;
};

/**
 * Convert a validated block encoding into the typed projected-unitary form.
 *
 * The ambient oracle dimension must be a square power of two of at least two,
 * because every typed dense-unitary gate acts on at least one qubit.
 */
[[nodiscard]] auto from_block_encoding(
		block_encoding::BlockEncoding<Eigen::MatrixXcd> const& block_encoding,
		double hermiticity_tolerance = 1e-12)
		-> std::expected<ProjectedUnitaryEncodingCircuit, TransformBuildError>;

[[nodiscard]] auto create_projected_unitary_encoding(
		Eigen::MatrixXcd const& matrix,
		double hermiticity_tolerance = 1e-12)
		-> std::expected<ProjectedUnitaryEncodingCircuit, TransformBuildError>;

}  // namespace qsvt_tools::encoding
