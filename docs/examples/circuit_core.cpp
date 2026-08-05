#include <circuit.hpp>
#include <gates.hpp>

#include <utility>

int main() {
	using namespace qsvt_tools;

	auto expression = circuit::gate(gates::PauliX{circuit::Qubit{0U}});
	auto frozen =
			circuit::freeze(std::move(expression), circuit::RegisterShape{1U});
	if (!frozen) {
		return 1;
	}

	auto const stats = circuit::storage_stats(*frozen);
	auto recording = circuit::record(*frozen);
	if (!stats.complete || stats.overflow || stats.logical_gate_count != 1U ||
	    circuit::required_qubits(*frozen) != 1U || !recording ||
	    recording->instructions().size() != 1U ||
	    recording->instructions().front().gate != "pauli_x") {
		return 2;
	}

	return 0;
}
