#include <quest_qsvt/qsvt_tools/circuit.hpp>
#include <quest_qsvt/qsvt_tools/gates.hpp>

#include <Eigen/Core>
#include <memory>
#include <type_traits>
#include <utility>

namespace {

template <class Payload>
constexpr bool immutable_descriptor =
		std::is_nothrow_copy_constructible_v<Payload> &&
		std::is_nothrow_move_constructible_v<Payload> &&
		!std::is_copy_assignable_v<Payload> && !std::is_move_assignable_v<Payload>;

}  // namespace

int main() {
	using namespace qsvt_tools;
	static_assert(immutable_descriptor<circuit::UnitaryPayload>);
	static_assert(immutable_descriptor<circuit::IsometryPayload>);
	static_assert(immutable_descriptor<circuit::DiagonalPayload>);
	static_assert(immutable_descriptor<circuit::PauliPayload>);
	static_assert(immutable_descriptor<circuit::DenseProjectorPayload>);
	auto const identity = circuit::make_unitary(Eigen::Matrix2cd::Identity());
	if (!identity) {
		return 7;
	}
	auto owner = std::make_shared<circuit::UnitaryPayload>(**identity);
	auto copied = *owner;
	auto const from_rvalue =
			std::make_shared<circuit::UnitaryPayload>(std::move(*owner));
	if (!owner->value().isIdentity() || !copied.value().isIdentity() ||
	    !from_rvalue->value().isIdentity()) {
		return 8;
	}
	auto dense_circuit = circuit::freeze(
			circuit::gate(gates::DenseUnitary{{circuit::Qubit{0U}}, owner}),
			circuit::RegisterShape{1U});
	owner.reset();
	if (!dense_circuit ||
	    circuit::storage_stats(*dense_circuit).unique_unitary_payload_count !=
	        1U) {
		return 9;
	}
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
	auto shared =
			circuit::share(circuit::gate(gates::PauliX{circuit::Qubit{0U}}));
	auto const* shared_identity = shared.identity();
	auto moved = decltype(shared){std::move(shared)};
	auto assigned =
			circuit::share(circuit::gate(gates::PauliX{circuit::Qubit{1U}}));
	assigned = std::move(shared);
	if (!shared_identity || shared.identity() != shared_identity ||
	    moved.identity() != shared_identity ||
	    assigned.identity() != shared_identity) {
		return 10;
	}
	for (auto const* value : {&shared, &moved, &assigned}) {
		auto shared_circuit = circuit::freeze(*value, circuit::RegisterShape{1U});
		if (!shared_circuit) {
			return 11;
		}
		auto shared_recording = circuit::record(*shared_circuit);
		if (!shared_recording || shared_recording->instructions().size() != 1U ||
		    shared_recording->instructions().front().gate != "pauli_x" ||
		    shared_recording->instructions().front().targets !=
		        std::vector{circuit::Qubit{0U}}) {
			return 12;
		}
	}
	return 0;
}
