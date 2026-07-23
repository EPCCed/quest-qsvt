#include <backend/quest_executor.hpp>

#include <circuit/expression.hpp>
#include <circuit/freeze.hpp>
#include <circuit/values.hpp>
#include <gates/gates.hpp>

#include <boost/mp11/list.hpp>
#include <concepts>
#include <expected>
#include <type_traits>
#include <utility>

namespace {

class ScopedQuESTEnvironment final {
 public:
	ScopedQuESTEnvironment() { initQuESTEnv(); }
	~ScopedQuESTEnvironment() {
		if (isQuESTEnvInit() != 0) {
			finalizeQuESTEnv();
		}
	}
	ScopedQuESTEnvironment(ScopedQuESTEnvironment const&) = delete;
	auto operator=(ScopedQuESTEnvironment const&)
			-> ScopedQuESTEnvironment& = delete;
};

class ScopedQureg final {
 public:
	explicit ScopedQureg(int qubits) : value_{createQureg(qubits)} {}
	~ScopedQureg() { destroyQureg(value_); }
	ScopedQureg(ScopedQureg const&) = delete;
	auto operator=(ScopedQureg const&) -> ScopedQureg& = delete;

	[[nodiscard]] auto get() noexcept -> Qureg& { return value_; }

 private:
	Qureg value_;
};

}  // namespace

int main() {
	using namespace qsvt_tools;
	using Capabilities = boost::mp11::mp_list<circuit::control_capability>;
	using Circuit = circuit::Circuit<Capabilities>;
	using Executor = backend::quest::QuESTExecutor;
	static_assert(std::is_final_v<Executor>);
	static_assert(std::same_as<decltype(std::declval<Executor const&>().prepare(
																 std::declval<Circuit const&>())),
	                           std::expected<backend::quest::PreparedCircuit,
	                                         backend::quest::PrepareError>>);
	static_assert(
			std::same_as<decltype(std::declval<Executor const&>().execute(
											 std::declval<Circuit const&>(), std::declval<Qureg&>())),
	                 std::expected<backend::quest::ExecutionStats,
	                               backend::quest::ExecutionError>>);

	auto environment = ScopedQuESTEnvironment{};
	auto register_owner = ScopedQureg{1};
	auto expression = circuit::weaken<Capabilities>(
			circuit::gate(gates::PauliX{circuit::Qubit{0U}}));
	auto source =
			circuit::freeze(std::move(expression), circuit::RegisterShape{1U});
	if (!source) {
		return 1;
	}
	auto first = Executor{}.prepare(*source);
	auto second = Executor{}.prepare(*source);
	if (!first || !second) {
		return 2;
	}
	*first = std::move(*second);
	if (second->valid()) {
		return 3;
	}

	initZeroState(register_owner.get());
	auto warm = first->execute(register_owner.get());
	if (!warm || warm->instructions_applied != 1U) {
		return 4;
	}
	initZeroState(register_owner.get());
	auto cold = Executor{}.execute(*source, register_owner.get());
	return cold && cold->instructions_applied == 1U ? 0 : 5;
}
