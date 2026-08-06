#include <backend/quest_executor.hpp>
#include <circuit.hpp>
#include <gates.hpp>

#include <algorithm>
#include <array>
#include <complex>
#include <numbers>
#include <utility>

namespace {

class QuESTEnvironment final {
 public:
	QuESTEnvironment() { initQuESTEnv(); }
	~QuESTEnvironment() {
		if (isQuESTEnvInit() != 0) {
			finalizeQuESTEnv();
		}
	}
	QuESTEnvironment(QuESTEnvironment const&) = delete;
	auto operator=(QuESTEnvironment const&) -> QuESTEnvironment& = delete;
};

class Register final {
 public:
	explicit Register(int qubits) : value_{createQureg(qubits)} {
		initZeroState(value_);
	}
	~Register() { destroyQureg(value_); }
	Register(Register const&) = delete;
	auto operator=(Register const&) -> Register& = delete;
	[[nodiscard]] auto get() noexcept -> Qureg& { return value_; }

 private:
	Qureg value_;
};

}  // namespace

int main() {
	using namespace qsvt_tools;

	auto controls = circuit::Controls::make(
			std::array{circuit::Control{circuit::Qubit{0U}, true}});
	if (!controls) {
		return 1;
	}

	auto expression = circuit::sequence(
			circuit::gate(gates::Hadamard{circuit::Qubit{0U}}),
			circuit::control(
					circuit::gate(gates::PauliX{circuit::Qubit{1U}}),
					std::move(*controls)));
	auto frozen =
			circuit::freeze(std::move(expression), circuit::RegisterShape{2U});
	if (!frozen) {
		return 2;
	}

	auto recording = circuit::record(*frozen);
	auto const storage = circuit::storage_stats(*frozen);
	if (!recording || recording->instructions().size() != 2U ||
	    recording->instructions()[0].gate != "hadamard" ||
	    recording->instructions()[1].gate != "pauli_x" ||
	    storage.logical_gate_count != 2U || storage.control_count != 1U ||
	    !storage.complete || storage.overflow ||
	    circuit::required_qubits(*frozen) != 2U) {
		return 3;
	}

	auto environment = QuESTEnvironment{};
	if (isQuESTEnvInit() == 0) {
		return 4;
	}

	auto prepared = backend::quest::QuESTExecutor{}.prepare(*frozen);
	if (!prepared || prepared->stats().instruction_count != 2U ||
	    prepared->required_qubits() != 2U) {
		return 5;
	}

	{
		auto register_owner = Register{2};
		auto executed = prepared->execute(register_owner.get());
		if (!executed || executed->instructions_applied != 2U) {
			return 6;
		}

		auto constexpr inv_sqrt_two = 1.0 / std::numbers::sqrt2;
		auto const expected = std::array{
				qcomp{inv_sqrt_two, 0.0},
				qcomp{0.0, 0.0},
				qcomp{0.0, 0.0},
				qcomp{inv_sqrt_two, 0.0},
		};
		auto const amplitudes = getQuregAmps(register_owner.get(), 0, 4);
		auto constexpr tolerance = 1e-12;
		auto const close = [](qcomp actual, qcomp reference) {
			return std::abs(actual - reference) <= tolerance;
		};
		if (!std::ranges::equal(amplitudes, expected, close)) {
			return 7;
		}
	}

	return 0;
}
