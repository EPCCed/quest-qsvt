# From a circuit expression to QuEST execution

This walkthrough follows one small circuit through every public boundary that
matters: typed construction, immutable freezing, inspection, QuEST
preparation, execution, and state verification. It assumes basic C++ and qubit
notation, but no knowledge of the QuEST-QSVT circuit internals.

For the deeper contracts behind each step, see
[Circuit expressions](../architecture/circuit_expressions.md),
[Circuit freezing and storage](../architecture/circuit_freezing_and_storage.md),
and [QuEST preparation and execution](../architecture/quest_execution.md).

## The circuit and expected state

Start with two qubits in \f$\lvert 00\rangle\f$. Apply a Hadamard gate to
qubit zero, then apply Pauli X to qubit one when qubit zero is one:

\f[
\lvert 00\rangle
\xrightarrow{H_0}
\frac{\lvert 00\rangle + \lvert 01\rangle}{\sqrt{2}}
\xrightarrow{\operatorname{CNOT}_{0\rightarrow 1}}
\frac{\lvert 00\rangle + \lvert 11\rangle}{\sqrt{2}}.
\f]

The final amplitude vector in QuEST basis-index order should therefore be
\f$[1/\sqrt{2},0,0,1/\sqrt{2}]\f$. The program checks this numerically rather
than assuming that binary64 represents \f$1/\sqrt{2}\f$ exactly.

## Complete checked program

This is the complete example. The documentation build compiles these exact
bytes, and the installed-package consumer compiles the same source through
`quest_qsvt::quest_executor`.

<!-- documentation-example: docs/examples/bell_state_quest.cpp -->
```cpp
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
```

## 1. Admit the control and compose the expression

`Control` is a value containing a qubit and the Boolean state that enables the
guard. `Controls::make()` owns, sorts, and validates the set. Here `true` means
that Pauli X is applied when qubit zero is one.

`sequence()` owns its child expressions in execution order. This two-element
form is a static heterogeneous sequence: its child types and arity are known at
compile time. `control()` owns both the Pauli-X expression and the admitted
control set. No mutable circuit or operation vector is assembled.

```cpp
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
```

At this point `expression` is still a transient C++ value. It is cheap to
compose, but it is not yet an executable circuit.

## 2. Freeze and inspect the immutable circuit

`freeze()` checks the expression against a declared two-qubit register. It
validates target coordinates, controls, control-target separation, gate
scalars and payloads, resolves the expression structure, and publishes an
immutable circuit only when the complete expression is admissible.

```cpp
auto frozen =
		circuit::freeze(std::move(expression), circuit::RegisterShape{2U});
if (!frozen) {
	return 2;
}
auto recording = circuit::record(*frozen);
auto const storage = circuit::storage_stats(*frozen);
```

The example uses only public semantic inspection:

- `record()` confirms the resolved order is Hadamard followed by controlled
  Pauli X;
- `required_qubits()` confirms that execution needs two qubits; and
- `storage_stats()` reports two logical gates and one stored control.

`CircuitStorageStats` is a bounded model of the categories named by its fields.
It is not process RSS, allocator metadata, QuEST state-vector memory, or opaque
backend allocation accounting.

## 3. Prepare while QuEST is active

The immutable circuit is backend-neutral, so construction and inspection do
not require a QuEST environment. Preparation does. `QuESTExecutor` borrows the
already-active environment and returns a move-only `PreparedCircuit` owner.

```cpp
auto environment = QuESTEnvironment{};
auto prepared = backend::quest::QuESTExecutor{}.prepare(*frozen);
if (!prepared) {
	return 5;
}
```

Conceptually, preparation follows this flow:

```text
immutable circuit
  -> semantic lowering
  -> validation and capacity planning
  -> exact-content reuse and native preparation
  -> proof-bound prepared owner
  -> preflighted warm execution
```

`prepare()` is transactional: failure publishes no partially prepared owner.
The detailed ordering of cache planning, proof binding, native publication,
and scratch ownership is documented in
[QuEST preparation and execution](../architecture/quest_execution.md). Those
mechanisms are implementation details, not additional construction APIs.

## 4. Execute and verify the state

`Register{2}` creates a two-qubit state-vector register and initializes it to
\f$\lvert 00\rangle\f$. `PreparedCircuit::execute()` first checks the active
environment, register kind and width, numerical environment, validation
epsilon, and resolved instruction data. Only after preflight does it mutate
the register.

```cpp
auto register_owner = Register{2};
auto executed = prepared->execute(register_owner.get());
if (!executed) {
	return 6;
}
auto const amplitudes = getQuregAmps(register_owner.get(), 0, 4);
```

The returned execution statistics confirm that both instructions ran. The
example then reads all four amplitudes and compares them with the Bell-state
reference using `std::ranges::equal` and an absolute tolerance of `1e-12`.

The register lives in a nested scope, so it is destroyed first. The prepared
owner is destroyed next, releasing its native QuEST resources. The environment
owner is declared before both and therefore calls `finalizeQuESTEnv()` last.
This order is mandatory because a prepared owner borrows one continuous active
environment.

## Retained preparation versus the cold path

The example calls `prepare()` explicitly and then executes the retained owner.
That is the right shape when the same circuit will run more than once: native
preparation is paid once and later executions reuse the resident plan.

`QuESTExecutor::execute(circuit, qureg)` is the cold convenience path. It
prepares a temporary owner, executes once, and destroys the owner before
returning. It is useful for a one-off call, but it does not amortize
preparation.

## Failure boundaries

| Boundary | Meaning of failure |
|---|---|
| `Controls::make()` | The requested control set is structurally invalid. |
| `freeze()` | The expression is invalid for the declared register or contains inadmissible gate data. |
| `record()` | Semantic traversal of an already frozen circuit failed closed. |
| `prepare()` | The active environment, lowered program, numerical proof, capacity, or native publication was rejected. |
| `execute()` | Register preflight or one prepared application failed. |
| Amplitude comparison | Execution succeeded, but the observed state did not match this example's independent reference. |

The APIs retain structured error domains. Applications may format those
errors for people, but should not parse diagnostic prose as a stable protocol.

## Build and run the checked example

With a QuEST-enabled documentation build:

```bash
cmake --preset=unix-clang-docs
cmake --build --preset=build-unix-clang-docs \
  --target documentation_example_bell_state_quest
./out/build/unix-clang-docs/test/documentation/documentation_example_bell_state_quest
```

An exit status of zero confirms the construction, inspection, preparation,
execution-report, and final-state checks in this program. Continue with the
[C++ API guide](cpp_api.md) for the target inventory and with
[QSP synthesis](qsp_synthesis.md) when the next circuit should implement a
polynomial transform.
