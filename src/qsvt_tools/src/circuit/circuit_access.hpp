#pragma once

#include "frozen_graph.hpp"

#include <circuit/circuit.hpp>

#include <memory>
#include <utility>

namespace qsvt_tools::circuit::detail {

struct CircuitAccess {
	template <CircuitCapabilities Caps>
	[[nodiscard]] static auto graph(Circuit<Caps> const& circuit) noexcept
			-> std::shared_ptr<FrozenGraph const> const& {
		return circuit.graph_;
	}

	template <CircuitCapabilities Caps>
	[[nodiscard]] static auto make(std::shared_ptr<FrozenGraph const> graph)
			-> Circuit<Caps> {
		return Circuit<Caps>{std::move(graph)};
	}
};

}  // namespace qsvt_tools::circuit::detail
