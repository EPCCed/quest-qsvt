# From a circuit expression to QuEST execution

This walkthrough follows one small circuit through each stage of its life:
construction, freezing, inspection, preparation on QuEST, execution and
verification of the final state. It assumes familiarity with C++ and qubit
notation, but no knowledge of the library's internals.

Each step is described in more detail in
[Circuit expressions](../architecture/circuit_expressions.md),
[Circuit freezing and storage](../architecture/circuit_freezing_and_storage.md),
and [QuEST preparation and execution](../architecture/quest_execution.md).

## The circuit and the expected state

Two qubits start in \f$\lvert 00\rangle\f$. A Hadamard gate is applied to
qubit zero, followed by a Pauli X on qubit one controlled by qubit zero:

\f[
\lvert 00\rangle
\xrightarrow{H_0}
\frac{\lvert 00\rangle + \lvert 01\rangle}{\sqrt{2}}
\xrightarrow{\operatorname{CNOT}_{0\rightarrow 1}}
\frac{\lvert 00\rangle + \lvert 11\rangle}{\sqrt{2}}.
\f]

In QuEST's basis ordering the final amplitudes are therefore
\f$[1/\sqrt{2},0,0,1/\sqrt{2}]\f$. The program compares them with a
tolerance, since \f$1/\sqrt{2}\f$ is not exactly representable in binary64.

## The program

The complete example is `docs/examples/bell_state_quest.cpp`; it links
`quest_qsvt::quest_executor`.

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

## 1. Building the expression

A `Control` pairs a qubit with the Boolean state on which the controlled
operation acts; here `true` means that Pauli X is applied when qubit zero is
one. `Controls::make()` takes ownership of the controls, sorts them and checks
that they are valid.

`sequence()` holds its child expressions in execution order. With two
children of different types it is a fixed sequence whose length and element
types are known at compile time. `control()` holds both the Pauli-X expression
and the validated controls. At no point is a mutable list of operations built
up.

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

At this point `expression` is an ordinary, inexpensive C++ value; it is not
yet a circuit that can be executed.

## 2. Freezing and inspection

`freeze()` checks the expression against the declared two-qubit register. It
validates the target qubits, the controls and their separation from the
targets, and the gate parameters and payloads, and resolves the structure of
the expression. An immutable circuit is returned only if the whole expression
is valid.

```cpp
auto frozen =
		circuit::freeze(std::move(expression), circuit::RegisterShape{2U});
if (!frozen) {
	return 2;
}
auto recording = circuit::record(*frozen);
auto const storage = circuit::storage_stats(*frozen);
```

The example inspects the circuit through the public interface only:

- `record()` confirms that the Hadamard gate precedes the controlled Pauli X;
- `required_qubits()` confirms that two qubits are needed; and
- `storage_stats()` reports two logical gates and one stored control.

`CircuitStorageStats` models only the storage categories named by its fields;
it says nothing about process memory, allocator overheads or QuEST's
state-vector storage.

## 3. Preparation

A frozen circuit does not depend on any backend, so construction and
inspection need no QuEST environment. Preparation does: `QuESTExecutor` uses
the active environment and returns a `PreparedCircuit`, which can be moved but
not copied.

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

Preparation either succeeds completely or leaves nothing behind. The order in
which caches are planned, unitarity proofs bound and native resources created
is described in [QuEST execution](../architecture/quest_execution.md); these
are implementation details rather than part of the interface.

## 4. Execution and verification

`Register{2}` creates a two-qubit state-vector register initialised to
\f$\lvert 00\rangle\f$. `PreparedCircuit::execute()` first checks the QuEST
environment, the kind and width of the register, the floating-point
environment, QuEST's validation tolerance and the instruction data; only then
does it modify the register.

```cpp
auto register_owner = Register{2};
auto executed = prepared->execute(register_owner.get());
if (!executed) {
	return 6;
}
auto const amplitudes = getQuregAmps(register_owner.get(), 0, 4);
```

The returned statistics confirm that both instructions were applied. The
example then reads the four amplitudes and compares them with the Bell state
using `std::ranges::equal` and an absolute tolerance of `1e-12`.

The register is declared in an inner scope and is destroyed first; the
prepared circuit is destroyed next, releasing its QuEST resources; and the
environment object, declared before both, calls `finalizeQuESTEnv()` last. This
order is required, because a prepared circuit relies on the environment
remaining active for its whole lifetime.

## Preparing once or executing directly

The example calls `prepare()` and then executes the prepared circuit. This is
appropriate when a circuit runs more than once: the cost of preparation is
incurred once, and later executions reuse the prepared plan.

`QuESTExecutor::execute(circuit, qureg)` instead prepares a temporary copy,
executes it once and discards it. It is convenient for a single run, but the
preparation is repeated on every call.

## Where failures are reported

| Call | Meaning of a failure |
|---|---|
| `Controls::make()` | The requested control set is structurally invalid. |
| `freeze()` | The expression is invalid for the declared register or contains inadmissible gate data. |
| `record()` | Traversal of the frozen circuit found an inconsistency and stopped. |
| `prepare()` | The environment, the lowered program, a unitarity proof, a resource limit or a QuEST allocation was rejected. |
| `execute()` | A check on the register failed, or applying an instruction failed. |
| Amplitude comparison | Execution succeeded, but the state differs from the expected Bell state. |

Errors are reported as structured values. Applications may format them for
display, but should not parse the messages.

## Build and run the example

With a QuEST-enabled build:

```bash
cmake --preset debug -Dquest_qsvt_BUILD_EXAMPLES=ON
cmake --build --preset debug --target example_bell_state_quest
./out/build/debug/docs/examples/example_bell_state_quest
```

An exit status of zero means that every check in the program passed. The
[C++ API guide](cpp_api.md) lists the available targets, and
[QSP synthesis](qsp_synthesis.md) explains how to build circuits that
implement polynomial transforms.
