#pragma once

#include <circuit/circuit.hpp>
#include <circuit/errors.hpp>
#include <circuit/payloads.hpp>
#include <circuit/values.hpp>
#include <guarantees.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <variant>
#include <vector>

namespace qsvt_tools::encoding::detail {
class ProjectedEncodingFactoryAccess;
}

namespace qsvt_tools {

enum class GQSVTPostselection : std::uint8_t;

namespace detail {
class GQSVTFactoryAccess;
class StandardQSVTFactoryAccess;
}  // namespace detail

enum class TransformBuildErrorCode : std::uint8_t {
	invalid_encoding,
	invalid_phase_sequence,
	invalid_layout,
	unsupported_route,
	invalid_route_contract,
	circuit_build_failed,
	circuit_freeze_failed,
};

struct TransformBuildError {
	TransformBuildErrorCode code;
	std::variant<std::monostate, circuit::BuildError, circuit::FreezeError> cause;
	std::string detail;
};

/** Exact source-oracle orientations retained independently of graph shape. */
struct SourceQueryCounts final {
	std::size_t forward{};
	std::size_t adjoint{};

	[[nodiscard]] constexpr auto total() const noexcept -> std::size_t {
		return forward + adjoint;
	}
	auto operator==(SourceQueryCounts const&) const -> bool = default;
};

/**
 * Immutable map between a logical vector and an ambient register subspace.
 *
 * `ancillas()` fixes logical-sector controls; `query()` orders the ambient
 * query qubits; the isometry loads/extracts logical amplitudes and the
 * projector selects the same admitted subspace. Returned references and spans
 * borrow this layout.
 */
class LogicalSubspaceLayout final {
 public:
	[[nodiscard]] auto ancillas() const noexcept -> circuit::Controls const&;
	[[nodiscard]] auto query() const noexcept -> std::span<circuit::Qubit const>;
	[[nodiscard]] auto isometry() const noexcept
			-> circuit::IsometryHandle const&;
	[[nodiscard]] auto projector() const noexcept
			-> circuit::ProjectorHandle const&;

 private:
	LogicalSubspaceLayout(circuit::Controls ancillas,
	                      std::vector<circuit::Qubit> query,
	                      circuit::IsometryHandle isometry,
	                      circuit::ProjectorHandle projector) noexcept;

	circuit::Controls ancillas_;
	std::vector<circuit::Qubit> query_;
	circuit::IsometryHandle isometry_;
	circuit::ProjectorHandle projector_;

	friend class encoding::detail::ProjectedEncodingFactoryAccess;
	friend class detail::GQSVTFactoryAccess;
	friend class detail::StandardQSVTFactoryAccess;
};

/**
 * Immutable route continuation applied only after its bridge projection.
 *
 * The associated layout identifies the bridge subspace. The continuation is
 * transform metadata and an execution stage, not a node appended to the main
 * unitary circuit by callers.
 */
class PostselectionContinuation final {
 public:
	[[nodiscard]] auto layout() const noexcept
			-> std::shared_ptr<LogicalSubspaceLayout const> const&;
	[[nodiscard]] auto circuit() const noexcept -> circuit::UnitaryCircuit const&;

 private:
	PostselectionContinuation(std::shared_ptr<LogicalSubspaceLayout const> layout,
	                          circuit::UnitaryCircuit circuit) noexcept;

	std::shared_ptr<LogicalSubspaceLayout const> layout_;
	circuit::UnitaryCircuit circuit_;
	friend class detail::GQSVTFactoryAccess;
};

/**
 * Runtime projection and staging contract separated from unitary DAG shape.
 *
 * `input()` is the admitted logical input stage. `output()` is present when
 * the requested odd/even extraction has a distinct final layout, and
 * `continuation()` describes any unitary that follows an explicit bridge
 * projection. Execution must preserve this order.
 */
class PostselectionContract final {
 public:
	[[nodiscard]] auto requested() const noexcept -> GQSVTPostselection;
	[[nodiscard]] auto input() const noexcept
			-> std::shared_ptr<LogicalSubspaceLayout const> const&;
	[[nodiscard]] auto output() const noexcept
			-> std::optional<std::shared_ptr<LogicalSubspaceLayout const>> const&;
	[[nodiscard]] auto continuation() const noexcept
			-> std::optional<PostselectionContinuation> const&;

 private:
	PostselectionContract(
			GQSVTPostselection requested,
			std::shared_ptr<LogicalSubspaceLayout const> input,
			std::optional<std::shared_ptr<LogicalSubspaceLayout const>> output,
			std::optional<PostselectionContinuation> continuation) noexcept;

	GQSVTPostselection requested_;
	std::shared_ptr<LogicalSubspaceLayout const> input_;
	std::optional<std::shared_ptr<LogicalSubspaceLayout const>> output_;
	std::optional<PostselectionContinuation> continuation_;
	friend class detail::GQSVTFactoryAccess;
};

/**
 * Absolute probability evidence produced by an explicit projection pipeline.
 *
 * Both fields are measured on the evolving unnormalised register:
 * `input_probability` follows input projection (or the initial state when no
 * input projection is required), and `output_probability` follows every main,
 * bridge, continuation, and output stage. `success_probability()` is the
 * absolute final mass, never a conditional ratio.
 */
struct PostselectionResult final {
	double input_probability{};
	double output_probability{};

	[[nodiscard]] constexpr auto success_probability() const noexcept -> double {
		return output_probability;
	}
};

enum class TransformExecutionErrorCode : std::uint8_t {
	invalid_layout,
	invalid_register,
	resource_preparation_failed,
	input_postselection_failed,
	circuit_execution_failed,
	bridge_postselection_failed,
	continuation_execution_failed,
	output_postselection_failed,
	probability_read_failed,
	conditioning_failed,
	invalid_probability,
	stale_postselection_result,
	zero_success_probability,
};

struct TransformExecutionError final {
	TransformExecutionErrorCode code{};
	std::string detail;
};

}  // namespace qsvt_tools
