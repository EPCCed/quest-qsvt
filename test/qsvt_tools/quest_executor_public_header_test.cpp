#include <backend/quest_transforms.hpp>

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

template <class T>
concept HasLegacyQuestApply = requires(T const& circuit, Qureg& qureg) {
	circuit.apply(qureg);
};

template <class T>
concept HasLegacyRootHandle = requires(T const& circuit) {
	circuit.root_handle();
};

}  // namespace

int main() {
	using namespace qsvt_tools;
	using Capabilities = boost::mp11::mp_list<circuit::control_capability>;
	using Circuit = circuit::Circuit<Capabilities>;
	using Executor = backend::quest::QuESTExecutor;
	using PreparedTransform = backend::quest::PreparedTransform;
	using QuestTransformError = backend::quest::QuestTransformError;
	static_assert(!HasLegacyQuestApply<Circuit>);
	static_assert(!HasLegacyRootHandle<Circuit>);
	static_assert(std::is_final_v<Executor>);
	static_assert(std::is_final_v<PreparedTransform>);
	static_assert(std::movable<PreparedTransform>);
	static_assert(!std::copy_constructible<PreparedTransform>);
	static_assert(std::same_as<decltype(std::declval<Executor const&>().prepare(
																 std::declval<Circuit const&>())),
	                           std::expected<backend::quest::PreparedCircuit,
	                                         backend::quest::PrepareError>>);
	static_assert(
			std::same_as<decltype(std::declval<Executor const&>().execute(
											 std::declval<Circuit const&>(), std::declval<Qureg&>())),
	                 std::expected<backend::quest::ExecutionStats,
	                               backend::quest::ExecutionError>>);
	static_assert(
			std::same_as<decltype(backend::quest::prepare(
											 std::declval<Executor const&>(),
											 std::declval<GQSVTTransform const&>())),
	                 std::expected<PreparedTransform, QuestTransformError>>);
	static_assert(
			std::same_as<decltype(backend::quest::execute(
											 std::declval<Executor const&>(),
											 std::declval<GQSVTTransform const&>(),
											 std::declval<Qureg&>())),
	                 std::expected<PostselectionResult, QuestTransformError>>);
	static_assert(std::same_as<decltype(backend::quest::condition(
																 std::declval<Qureg&>(),
																 std::declval<PostselectionResult const&>())),
	                           std::expected<void, QuestTransformError>>);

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
	if (!cold || cold->instructions_applied != 1U) {
		return 5;
	}

	initZeroState(register_owner.get());
	auto conditioned = backend::quest::condition(register_owner.get(),
	                                             PostselectionResult{1.0, 1.0});
	return conditioned ? 0 : 6;
}
