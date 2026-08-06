# Circuit-to-QuEST Walkthrough Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Add a plain but technically useful worked example that follows a two-qubit Bell-state circuit from typed expression construction through immutable freezing and prepared QuEST execution.

**Architecture:** Keep the reader-facing walkthrough in the active guide tree and the exact executable source in `docs/examples`. Compile the same source in the project documentation build and the installed QuEST-consumer fixture, while the documentation validator enforces byte identity, navigation reachability, and QuEST-disabled optional-example behavior.

**Tech Stack:** C++23, immutable QuEST-QSVT circuit expressions, QuEST 4.3, CMake 3.30+, CTest, Markdown/Doxygen, and the repository Python documentation validator.

## Global Constraints

- Use only installed public circuit and QuEST-executor headers in the example.
- Keep the example limited to a Bell-state circuit; do not introduce QSP, QSVT, generalized QSVT, transforms, postselection, or source-private executor types.
- Check `Controls::make()`, `freeze()`, `record()`, `prepare()`, and `execute()` before dereference; do not add exception-based core control flow.
- Verify amplitudes with a floating-point tolerance and never claim that binary64 equals \f$1/\sqrt{2}\f$ exactly.
- Destroy the `Qureg` before the prepared owner and destroy both before `finalizeQuESTEnv()`.
- Keep public target names, installed headers, QuEST lifetime rules, and circuit/executor behavior unchanged.
- Use `documentation-example` exact-byte checking and compile the source through both the project documentation target and installed QuEST-consumer fixture.
- Treat the Bell example as optional compiled documentation in QuEST-disabled configurations.
- Reuse the existing preparation and ownership architecture pages; do not add a new figure.
- Preserve the unrelated untracked `plan/qsvt_correctness_audit.md` file.

---

### Task 1: Add the executable Bell-state example and build contracts

**Files:**
- Create: `docs/examples/bell_state_quest.cpp`
- Modify: `test/documentation/CMakeLists.txt:175-185`
- Modify: `test/documentation/CMakeLists.txt:252-258`
- Modify: `test/install/quest_executor_consumer/CMakeLists.txt:25-36`
- Test: `docs/examples/bell_state_quest.cpp`

**Interfaces:**
- Consumes: `circuit::Controls::make(std::span<Control const>)`, `circuit::sequence()`, `circuit::control()`, `circuit::freeze()`, `circuit::record()`, `circuit::storage_stats()`, `backend::quest::QuESTExecutor::prepare()`, `PreparedCircuit::execute()`, and QuEST 4.3 `Qureg` lifecycle/amplitude APIs.
- Produces: executable source `docs/examples/bell_state_quest.cpp` and build targets named `documentation_example_bell_state_quest` in both the project documentation build and installed QuEST-consumer fixture.
- Produces: exit code zero only when the admitted circuit contains the expected two instructions and QuEST returns Bell-state amplitudes within `1e-12`.

- [ ] **Step 1: Create a deliberately failing executable seam**

Create `docs/examples/bell_state_quest.cpp` with a test-program body that compiles but fails when run:

```cpp
int main() { return 1; }
```

- [ ] **Step 2: Register the QuEST-conditional project target**

Add this target after `documentation_example_quest_executor` inside the existing `if(quest_qsvt_ENABLE_QUEST)` block in `test/documentation/CMakeLists.txt`:

```cmake
	add_executable(
		documentation_example_bell_state_quest
		"${CMAKE_SOURCE_DIR}/docs/examples/bell_state_quest.cpp"
	)
	target_link_libraries(
		documentation_example_bell_state_quest
		PRIVATE quest_qsvt::quest_executor
	)
```

- [ ] **Step 3: Admit the source in the QuEST-disabled documentation contract**

Extend the optional compiled-example arguments in `test/documentation/CMakeLists.txt` to contain both QuEST-bearing examples:

```cmake
	list(APPEND _quest_qsvt_documentation_arguments
		--optional-compiled-example docs/examples/quest_executor.cpp
		--optional-compiled-example docs/examples/bell_state_quest.cpp
	)
```

- [ ] **Step 4: Register the installed-consumer target**

Append to `test/install/quest_executor_consumer/CMakeLists.txt`:

```cmake
add_executable(
	documentation_example_bell_state_quest
	"${QUEST_QSVT_DOCUMENTATION_EXAMPLES_DIR}/bell_state_quest.cpp"
)
target_link_libraries(
	documentation_example_bell_state_quest
	PRIVATE quest_qsvt::quest_executor
)
```

- [ ] **Step 5: Configure, build, and run the seam to verify RED**

Run:

```bash
cmake --preset=clion-clang-debug
cmake --build out/build/clion-clang-debug \
  --target documentation_example_bell_state_quest
./out/build/clion-clang-debug/test/documentation/documentation_example_bell_state_quest
```

Expected: configuration and compilation succeed, then the executable exits with status `1`.

- [ ] **Step 6: Implement the complete public Bell-state example**

Replace `docs/examples/bell_state_quest.cpp` with:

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

- [ ] **Step 7: Build and run the example to verify GREEN**

Run:

```bash
cmake --build out/build/clion-clang-debug \
  --target documentation_example_bell_state_quest
./out/build/clion-clang-debug/test/documentation/documentation_example_bell_state_quest
```

Expected: compilation succeeds and the executable exits with status `0`.

- [ ] **Step 8: Compile and run the same source through the installed package**

Run in an environment where the same QuEST prefix remains in `CMAKE_PREFIX_PATH`:

```bash
cmake --install out/build/clion-clang-debug \
  --prefix out/install/bell-state-walkthrough
cmake -S test/install/quest_executor_consumer \
  -B out/build/clion-clang-debug/installed-quest-executor-consumer \
  -DCMAKE_PREFIX_PATH="$PWD/out/install/bell-state-walkthrough;$CMAKE_PREFIX_PATH" \
  -DCMAKE_TOOLCHAIN_FILE="$VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake"
cmake --build out/build/clion-clang-debug/installed-quest-executor-consumer \
  --target documentation_example_bell_state_quest
./out/build/clion-clang-debug/installed-quest-executor-consumer/documentation_example_bell_state_quest
```

Expected: the consumer finds `quest_qsvt::quest_executor`, compiles the exact documentation source using installed headers, and exits with status `0`.

- [ ] **Step 9: Inspect and commit the executable contract**

Run:

```bash
git diff --check
git diff -- docs/examples/bell_state_quest.cpp \
  test/documentation/CMakeLists.txt \
  test/install/quest_executor_consumer/CMakeLists.txt
git add docs/examples/bell_state_quest.cpp \
  test/documentation/CMakeLists.txt \
  test/install/quest_executor_consumer/CMakeLists.txt
git commit -m "docs: add executable Bell-state example"
```

Expected: the commit contains only the executable example and its project/installed-consumer build contracts.

---

### Task 2: Add the worked walkthrough and active-manual navigation

**Files:**
- Create: `docs/guides/circuit_to_quest.md`
- Modify: `docs/index.md:20-29`
- Modify: `docs/guides/getting_started.md:105-117`
- Test: `test/documentation/validate_documentation.py`

**Interfaces:**
- Consumes: the exact bytes of `docs/examples/bell_state_quest.cpp` from Task 1 and the established `documentation-example` marker contract.
- Produces: active guide `docs/guides/circuit_to_quest.md`, reachable from `docs/index.md` and `docs/guides/getting_started.md`.
- Produces: a line-by-line public-API explanation of Bell-state construction, freezing, inspection, QuEST preparation, execution, state verification, cold/warm behavior, and ownership.

- [ ] **Step 1: Create the complete guide without adding navigation links**

Create `docs/guides/circuit_to_quest.md` with the following content. The full fenced source after the `documentation-example` marker must remain byte-for-byte identical to `docs/examples/bell_state_quest.cpp`:

````markdown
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
````

- [ ] **Step 2: Run the standalone documentation validator to verify RED**

Run:

```bash
python test/documentation/validate_documentation.py --root .
```

Expected: FAIL with `active document is unreachable from docs/index.md: docs/guides/circuit_to_quest.md`.

- [ ] **Step 3: Link the walkthrough from the manual index**

Add this entry first under `## Library and C++ user path` in `docs/index.md`:

```markdown
- [Circuit-to-QuEST walkthrough](guides/circuit_to_quest.md) — build, freeze,
  inspect, prepare, and execute a two-qubit Bell-state circuit.
```

- [ ] **Step 4: Link the walkthrough from Getting Started**

Add this entry first under `## Choose the next workflow` in `docs/guides/getting_started.md`:

```markdown
- To follow one circuit from typed construction through prepared execution,
  work through [Circuit to QuEST](circuit_to_quest.md).
```

- [ ] **Step 5: Run the fast documentation checks to verify GREEN**

Run:

```bash
python test/documentation/validate_documentation.py --root .
cmake --build out/build/clion-clang-debug \
  --target documentation_example_bell_state_quest documentation_checks
./out/build/clion-clang-debug/test/documentation/documentation_example_bell_state_quest
ctest --test-dir out/build/clion-clang-debug \
  -R '^documentation\.contract$' --output-on-failure
```

Expected: the standalone validator reports a valid active graph while noting
the intentionally skipped configured inventories; the configured contract,
compiled example, and example execution all pass.

- [ ] **Step 6: Verify the warning-fatal documentation and public boundary**

Run:

```bash
cmake --preset=unix-clang-docs
cmake --build --preset=build-unix-clang-docs \
  --target documentation_checks quest-qsvt-docs public_header_checks \
           documentation_example_bell_state_quest
ctest --preset=test-unix-clang-docs -L documentation
./out/build/unix-clang-docs/test/documentation/documentation_example_bell_state_quest
```

Expected: all targets build, Doxygen emits no fatal warning, every
documentation-labelled test passes, and the example exits with status `0`.

- [ ] **Step 7: Verify the QuEST-disabled optional-example boundary**

Run:

```bash
cmake --preset=unix-clang-debug \
  -B out/build/unix-clang-debug-core \
  -Dquest_qsvt_ENABLE_QUEST=OFF
cmake --build out/build/unix-clang-debug-core \
  --target public_header_checks documentation_checks \
           documentation_example_circuit_core \
           documentation_example_qsp_synthesis
ctest --test-dir out/build/unix-clang-debug-core \
  -R '^documentation\.contract$' --output-on-failure
```

Expected: the core configuration does not discover QuEST, does not define the
Bell-state executable, accepts it as an optional compiled example, and passes
the remaining documentation/public-header contracts.

- [ ] **Step 8: Inspect and commit the active documentation**

Run:

```bash
git diff --check
git status --short
git diff -- docs/guides/circuit_to_quest.md \
  docs/guides/getting_started.md docs/index.md
git add docs/guides/circuit_to_quest.md \
  docs/guides/getting_started.md docs/index.md
git commit -m "docs: add circuit to QuEST walkthrough"
```

Expected: the commit contains only the new active guide and its two navigation
links. The unrelated `plan/qsvt_correctness_audit.md` remains untracked and
unstaged.

- [ ] **Step 9: Run the final scoped acceptance gate**

Run:

```bash
cmake --build --preset=build-unix-clang-docs \
  --target documentation_checks quest-qsvt-docs public_header_checks \
           documentation_example_bell_state_quest
ctest --preset=test-unix-clang-docs -L documentation
./out/build/unix-clang-docs/test/documentation/documentation_example_bell_state_quest
git diff --check
git status --short --branch
```

Expected: all documentation and public-header checks pass, the Bell-state
program exits with status `0`, `git diff --check` emits no output, and the only
remaining untracked path is the pre-existing `plan/qsvt_correctness_audit.md`.
