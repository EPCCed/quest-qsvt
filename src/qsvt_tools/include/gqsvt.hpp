#pragma once

#include <circuit/circuit.hpp>
#include <encoding/projected_unitary_encoding.hpp>
#include <gqsvt_controls.hpp>
#include <guarantees.hpp>
#include <transform.hpp>

#include <expected>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace qsvt_tools {

namespace detail {
class GQSVTFactoryAccess;
}

/** Physical GQET layout and immutable logical extraction metadata. */
class GQSVTLayout final {
 public:
	[[nodiscard]] auto query() const noexcept -> std::span<circuit::Qubit const>;
	[[nodiscard]] auto input() const noexcept
			-> std::shared_ptr<LogicalSubspaceLayout const> const&;
	[[nodiscard]] auto output() const noexcept
			-> std::optional<std::shared_ptr<LogicalSubspaceLayout const>> const&;

 private:
	GQSVTLayout(std::vector<circuit::Qubit> query,
	            std::shared_ptr<LogicalSubspaceLayout const> input,
	            std::optional<std::shared_ptr<LogicalSubspaceLayout const>>
	                output) noexcept;

	std::vector<circuit::Qubit> query_;
	std::shared_ptr<LogicalSubspaceLayout const> input_;
	std::optional<std::shared_ptr<LogicalSubspaceLayout const>> output_;
	friend class detail::GQSVTFactoryAccess;
};

/** Runtime projection request separated from the theorem extraction layout. */
class PostselectionContract final {
 public:
	[[nodiscard]] auto requested() const noexcept -> GQSVTPostselection;
	[[nodiscard]] auto input() const noexcept
			-> std::shared_ptr<LogicalSubspaceLayout const> const&;
	[[nodiscard]] auto output() const noexcept
			-> std::optional<std::shared_ptr<LogicalSubspaceLayout const>> const&;

 private:
	PostselectionContract(
			GQSVTPostselection requested,
			std::shared_ptr<LogicalSubspaceLayout const> input,
			std::optional<std::shared_ptr<LogicalSubspaceLayout const>>
					output) noexcept;

	GQSVTPostselection requested_;
	std::shared_ptr<LogicalSubspaceLayout const> input_;
	std::optional<std::shared_ptr<LogicalSubspaceLayout const>> output_;
	friend class detail::GQSVTFactoryAccess;
};

/** Immutable typed GQET circuit and its theorem-bearing metadata. */
class GQSVTTransform final {
 public:
	GQSVTTransform(GQSVTTransform const&) = default;
	GQSVTTransform(GQSVTTransform&& other) noexcept;
	auto operator=(GQSVTTransform const&) -> GQSVTTransform& = default;
	auto operator=(GQSVTTransform&& other) noexcept -> GQSVTTransform&;

	[[nodiscard]] auto circuit() const noexcept -> circuit::UnitaryCircuit const&;
	[[nodiscard]] auto layout() const noexcept
			-> std::shared_ptr<GQSVTLayout const> const&;
	[[nodiscard]] auto route() const noexcept -> GQSVTStrategy;
	[[nodiscard]] auto parity() const noexcept -> GQSVTParity;
	[[nodiscard]] auto normalization() const noexcept -> double;
	[[nodiscard]] auto postselection() const noexcept
			-> PostselectionContract const&;
	[[nodiscard]] auto guarantee() const noexcept
			-> analysis::BlockEncodingGuarantee const&;

 private:
	GQSVTTransform(circuit::UnitaryCircuit circuit,
	               std::shared_ptr<GQSVTLayout const> layout,
	               GQSVTStrategy route,
	               GQSVTParity parity,
	               double normalization,
	               PostselectionContract postselection,
	               std::shared_ptr<analysis::BlockEncodingGuarantee const>
	                   guarantee) noexcept;

	circuit::UnitaryCircuit circuit_;
	std::shared_ptr<GQSVTLayout const> layout_;
	GQSVTStrategy route_;
	GQSVTParity parity_;
	double normalization_;
	PostselectionContract postselection_;
	std::shared_ptr<analysis::BlockEncodingGuarantee const> guarantee_;
	friend class detail::GQSVTFactoryAccess;
};

/**
 * Build GQET from an admitted projected encoding.
 *
 * `DirectHermitian` is available for an exactly shared projected-Hermitian
 * source with no odd/even postselection. `Hermitianized` structurally embeds
 * a general source oracle with one sector qubit and supports odd, even, or the
 * full doubled C20 logical block. `Auto` selects the direct route only when
 * its stricter contract is satisfied; multiplication remains unsupported.
 */
[[nodiscard]] auto create_gqsvt_transform(
		encoding::ProjectedUnitaryEncodingCircuit const& encoding,
		GQSVTControls const& controls,
		GQSVTPostselection postselection = GQSVTPostselection::None,
		GQSVTStrategy strategy = GQSVTStrategy::Auto)
		-> std::expected<GQSVTTransform, TransformBuildError>;

}  // namespace qsvt_tools
