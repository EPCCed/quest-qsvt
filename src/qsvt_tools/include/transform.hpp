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

/** Immutable staged unitary applied after an explicit bridge projection. */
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

/** Runtime projection request separated from theorem extraction metadata. */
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

/** Absolute probability evidence produced by an explicit projection pipeline.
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
