#pragma once

#include <circuit/ir_family.hpp>
#include <circuit/circuit.hpp>
#include <circuit/detail/freeze_impl.hpp>

#include <expected>
#include <memory>
#include <utility>

namespace qsvt_tools::circuit {

template <Expression E>
[[nodiscard]] auto freeze(E&& expression, RegisterShape shape)
		-> std::expected<Circuit<capabilities_t<E>>, FreezeError> {
	auto graph_accessor =
			[]<CircuitCapabilities Caps>(Circuit<Caps> const& circuit)
			-> std::shared_ptr<detail::FrozenGraph const> { return circuit.graph_; };
	auto planner = detail::FreezePlanner{shape};
	if (auto const planned = detail::dispatch_freeze(
					expression, planner, ExpressionPath{}, graph_accessor);
	    !planned) {
		return std::unexpected(planned.error());
	}
	auto graph = planner.finish();
	if (!graph) {
		return std::unexpected(graph.error());
	}
	return Circuit<capabilities_t<E>>{std::move(graph).value()};
}

}  // namespace qsvt_tools::circuit
