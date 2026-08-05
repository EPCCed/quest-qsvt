#include <backend/quest_executor.hpp>
#include <circuit.hpp>
#include <gates.hpp>

#include <utility>
#include <vector>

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

	auto environment = QuESTEnvironment{};
	if (isQuESTEnvInit() == 0) {
		return 1;
	}

	auto expression = circuit::gate(gates::PauliX{circuit::Qubit{0U}});
	auto frozen =
			circuit::freeze(std::move(expression), circuit::RegisterShape{1U});
	if (!frozen) {
		return 2;
	}

	auto executor = backend::quest::QuESTExecutor{};
	auto prepared = executor.prepare(*frozen);
	if (!prepared || !prepared->required_qubits() ||
	    *prepared->required_qubits() != 1U) {
		return 3;
	}

	{
		auto register_owner = Register{1};
		auto result = prepared->execute(register_owner.get());
		if (!result || result->instructions_applied != 1U ||
		    getQuregAmps(register_owner.get(), 0, 2) !=
		        std::vector<qcomp>{qcomp{0.0, 0.0}, qcomp{1.0, 0.0}}) {
			return 4;
		}
	}

	return 0;
}
