#include <quest_qsvt/qsvt_tools/circuit.hpp>
#include <quest_qsvt/qsvt_tools/gates.hpp>

#include <memory>
#include <type_traits>
#include <utility>

int main() {
	using namespace qsvt_tools;
	static_assert(std::is_final_v<circuit::ProjectorHandle>);
	static_assert(sizeof(circuit::ProjectorHandle) ==
	              sizeof(std::shared_ptr<circuit::Projector const>));
	static_assert(
			!std::is_constructible_v<circuit::ProjectorHandle,
	                             std::shared_ptr<circuit::Projector const>>);
	static_assert(!std::is_constructible_v<circuit::ProjectorHandle,
	                                       circuit::Projector const*>);
	auto projector = circuit::make_projector(
			circuit::CoordinateProjector{.dimension = 2U, .basis_indices = {1U, 0U}});
	if (!projector ||
	    std::get<circuit::CoordinateProjector>(**projector).basis_indices !=
	        std::vector<std::size_t>{0U, 1U}) {
		return 1;
	}
	auto const projector_copy = *projector;
	if (projector_copy.get() != projector->get()) {
		return 2;
	}
	auto projector_circuit =
			circuit::freeze(circuit::gate(gates::ProjectorReflection{
													{circuit::Qubit{0U}}, projector_copy}),
	                    circuit::RegisterShape{1U});
	if (!projector_circuit) {
		return 3;
	}
	auto expression = circuit::gate(gates::PauliX{circuit::Qubit{0U}});
	auto frozen =
			circuit::freeze(std::move(expression), circuit::RegisterShape{1U});
	if (!frozen) {
		return 4;
	}
	auto const stats = circuit::storage_stats(*frozen);
	if (!stats.complete || stats.overflow || stats.logical_gate_count != 1U ||
	    stats.total_unique_payload_bytes != 0U ||
	    circuit::required_qubits(*frozen) != 1U) {
		return 5;
	}
	auto recording = circuit::record(*frozen);
	if (!recording || recording->instructions().size() != 1U ||
	    recording->instructions().front().gate != "pauli_x") {
		return 6;
	}
	return 0;
}
