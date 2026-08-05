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

/**
 * Physical GQET query register and immutable logical extraction metadata.
 *
 * The input layout is always present. A route may omit a distinct output
 * layout; callers must consult the transform's postselection contract rather
 * than infer extraction from query width or circuit shape.
 */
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

/**
 * Immutable GQET circuit with route, layout, staging, and guarantee metadata.
 *
 * `circuit()` is only the unitary main stage. `postselection()` is
 * authoritative for input/bridge/output projections and continuation;
 * `source_queries()` records forward/adjoint source-oracle occurrences
 * independently of canonical graph sharing. The guarantee remains conditional
 * on its recorded evidence and assumptions.
 */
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
	[[nodiscard]] auto degree() const noexcept -> std::size_t;
	[[nodiscard]] auto source_queries() const noexcept -> SourceQueryCounts;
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
	               std::size_t degree,
	               SourceQueryCounts source_queries,
	               PostselectionContract postselection,
	               std::shared_ptr<analysis::BlockEncodingGuarantee const>
	                   guarantee) noexcept;

	circuit::UnitaryCircuit circuit_;
	std::shared_ptr<GQSVTLayout const> layout_;
	GQSVTStrategy route_;
	GQSVTParity parity_;
	double normalization_;
	std::size_t degree_;
	SourceQueryCounts source_queries_;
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
 * full doubled C20 logical block. Reduced controls select the multiplication
 * route explicitly or through `Auto` and require matching odd/even staging.
 */
[[nodiscard]] auto create_gqsvt_transform(
		encoding::ProjectedUnitaryEncodingCircuit const& encoding,
		GQSVTControls const& controls,
		GQSVTPostselection postselection = GQSVTPostselection::None,
		GQSVTStrategy strategy = GQSVTStrategy::Auto)
		-> std::expected<GQSVTTransform, TransformBuildError>;

}  // namespace qsvt_tools
