#pragma once

#include <circuit/circuit.hpp>
#include <circuit/errors.hpp>
#include <circuit/payloads.hpp>
#include <circuit/values.hpp>
#include <guarantees.hpp>

#include <cstdint>
#include <span>
#include <string>
#include <variant>
#include <vector>

namespace qsvt_tools::encoding::detail {
class ProjectedEncodingFactoryAccess;
}

namespace qsvt_tools {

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

class LogicalSubspaceLayout final {
 public:
	[[nodiscard]] auto ancillas() const noexcept -> circuit::Controls const&;
	[[nodiscard]] auto query() const noexcept -> std::span<circuit::Qubit const>;
	[[nodiscard]] auto isometry() const noexcept
			-> circuit::IsometryHandle const&;

 private:
	LogicalSubspaceLayout(circuit::Controls ancillas,
	                      std::vector<circuit::Qubit> query,
	                      circuit::IsometryHandle isometry) noexcept;

	circuit::Controls ancillas_;
	std::vector<circuit::Qubit> query_;
	circuit::IsometryHandle isometry_;

	friend class encoding::detail::ProjectedEncodingFactoryAccess;
	friend class detail::GQSVTFactoryAccess;
	friend class detail::StandardQSVTFactoryAccess;
};

}  // namespace qsvt_tools
