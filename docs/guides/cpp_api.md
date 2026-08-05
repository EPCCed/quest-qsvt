# C++ API guide

The supported installed C++ API is a set of namespaced CMake targets and their
public header file sets. Internal IO and driver libraries are build-tree
integration seams; installed applications should either use the public
deterministic/QuEST libraries or invoke the installed executables.

## Link by capability

```cmake
find_package(quest_qsvt CONFIG REQUIRED)

add_executable(my_transform main.cpp)
target_link_libraries(my_transform PRIVATE quest_qsvt::transforms)
```

Use the narrowest target that provides the needed boundary:

| Need | Target |
|---|---|
| Immutable expressions, circuits, recordings, and storage statistics | `quest_qsvt::circuit_core` |
| QSP/NLFT synthesis | `quest_qsvt::qsp_solver` |
| Standard and generalized transform factories | `quest_qsvt::transforms` |
| Guarantee and error analysis | `quest_qsvt::analysis` |
| Available deterministic aggregate | `quest_qsvt::qsvt_tools` |
| QuEST preparation and execution | `quest_qsvt::quest_executor` |
| QuEST diagnostics | `quest_qsvt::quest_diagnostics` |
| Coherent overlap workflows | `quest_qsvt::hadamard` |

The last three exist only in a QuEST-enabled package. Check
`quest_qsvt_WITH_QUEST` when one consumer project supports both package forms.
The exhaustive target inventory is in [CMake and targets](../reference/cmake_and_targets.md).

## Construction pipeline

A normal deterministic application follows strong factory boundaries:

1. construct typed payload values through their factories;
2. compose transient circuit expressions;
3. freeze once with an explicit `RegisterShape`;
4. inspect the immutable circuit or build a validated transform;
5. when QuEST is enabled, prepare once inside an active environment; and
6. execute the retained owner repeatedly before destroying all owners and
   finalizing the environment.

Do not hold references into a transient expression. A frozen circuit owns its
arena and payload handles. Transform objects retain the immutable circuit,
logical layouts, route metadata, normalization, and source guarantee.
Postselection remains transform/execution metadata rather than a unitary DAG
node.

Standard `create_qsvt_transform()` accepts an admitted projected encoding or a
matrix plus a tagged supported phase convention. `create_gqsvt_transform()`
selects and validates generalized routes from exact controls. Both return
`std::expected`; a failed factory publishes no partial transform.

## Prepared QuEST execution

This complete program demonstrates the ownership rule. The environment is
created first. The prepared circuit and register are scoped inside it, the
register is destroyed before prepared resources, and environment finalization
happens last. The same source is compiled against the project build and the
QuEST-enabled installed package.

<!-- documentation-example: docs/examples/quest_executor.cpp -->
```cpp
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
```

`QuESTExecutor::execute(circuit, qureg)` is a cold convenience path: it
prepares, executes once, and destroys the temporary owner. Use
`prepare()` when native compilation should be amortized. Every warm execution
preflights the environment fingerprint, validation epsilon, register type and
width, instruction operands, and distributed dense-target feasibility before
mutation.

Prepared execution has transactional publication. Lowering, validation,
capacity admission, exact-content canonicalization, cache planning, native
compilation, and proof binding all succeed before `PreparedCircuit` escapes.
See [QuEST preparation and execution](../architecture/quest_execution.md) for
the exact stages and accounting model.

## Error handling

Core APIs use `std::expected`, `std::optional`, or strong handles. Always test
the result before taking `.value()` or dereferencing. Important error domains
remain separate:

- circuit build errors describe invalid register, gate, payload, or freeze
  structure;
- transform build errors describe encoding, phase, layout, parity, route, and
  guarantee admission;
- preparation errors describe environment, numerical proof, storage,
  instruction, or native resource publication;
- execution errors describe preflight and application failures; and
- analysis returns explicit guarantees or diagnostics rather than upgrading an
  empirical observation to a proof.

Error enum spellings are source-level interfaces, but prose messages are
diagnostics and should not be parsed as a stable protocol.

## Content identity and statistics

Freeze-local sharing and QuEST preparation have distinct identity domains.
Payload equality uses exact canonical content after finite-value and signed-zero
normalization checks; digest values only narrow candidate lookup. Preparation
assigns first-encounter, rank-local `ContentId` values. They are transient, not
serialization identifiers.

`CircuitStorageStats` and prepared statistics are bounded models over explicitly
listed categories. They exclude allocator metadata, process RSS, opaque QuEST
allocations, and unmodelled container capacity. Use them for invariant and
scaling checks within their documented categories, not as a universal memory
profiler.
