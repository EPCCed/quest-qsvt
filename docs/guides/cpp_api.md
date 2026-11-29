# C++ API guide

The installed C++ interface consists of namespaced CMake targets and their
public headers. The IO and driver libraries in the source tree are internal;
an installed application should either use the public libraries or run the
installed programs.

## Choosing a target

```cmake
find_package(quest_qsvt CONFIG REQUIRED)

add_executable(my_transform main.cpp)
target_link_libraries(my_transform PRIVATE quest_qsvt::transforms)
```

Link the narrowest target that provides what the application needs:

| Purpose | Target |
|---|---|
| Expressions, frozen circuits, recordings and storage statistics | `quest_qsvt::circuit_core` |
| QSP and NLFT synthesis | `quest_qsvt::qsp_solver` |
| Standard and generalized transforms | `quest_qsvt::transforms` |
| Guarantees and error analysis | `quest_qsvt::analysis` |
| All backend-neutral libraries | `quest_qsvt::qsvt_tools` |
| Preparation and execution on QuEST | `quest_qsvt::quest_executor` |
| Diagnostics on QuEST | `quest_qsvt::quest_diagnostics` |
| Hadamard-test overlaps | `quest_qsvt::hadamard` |

The last three exist only in a QuEST-enabled installation; a project that
supports both forms can test `quest_qsvt_WITH_QUEST`. The complete list is in
[CMake options, presets and targets](../reference/cmake_and_targets.md).

## From values to execution

A typical application proceeds as follows:

1. create matrix and projector payloads through their factories;
2. compose circuit expressions from gates and payloads;
3. freeze the expression once, against an explicit `RegisterShape`;
4. inspect the frozen circuit, or build a transform from it;
5. with QuEST, prepare the circuit once while the QuEST environment is active;
6. execute the prepared circuit as often as required, then destroy every
   prepared object and register before finalising the environment.

References into an expression must not be retained: expressions are transient.
A frozen circuit owns its storage and payload handles, and a transform holds
the frozen circuit together with its logical layouts, route, normalization and
source guarantee. Postselection belongs to the transform and its execution;
it is not a node of the unitary circuit.

`create_qsvt_transform()` accepts either a projected encoding or a matrix,
together with phases in a supported, explicitly tagged convention.
`create_gqsvt_transform()` selects and validates a generalized route for the
given controls. Both return `std::expected`, and a failed call produces no
partial transform.

## Prepared execution on QuEST

The following program shows the required order of ownership. The QuEST
environment is created first; the prepared circuit and the register are
created within it; the register is destroyed before the prepared circuit; and
the environment is finalised last. The source is
`docs/examples/quest_executor.cpp`.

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

`QuESTExecutor::execute(circuit, qureg)` is a convenience for a single run: it
prepares the circuit, executes it once and discards the preparation. Use
`prepare()` when the circuit is executed repeatedly, so that native compilation
is done once. Before every execution the prepared circuit checks, without
modifying the register, that the floating-point environment and QuEST's
validation tolerance are unchanged, that the register has the expected type and
width, that the instruction operands are valid, and that distributed dense
operations are feasible.

Preparation either succeeds completely or has no effect. Lowering,
validation, resource limits, content deduplication, cache planning, native
compilation and the binding of unitarity proofs must all succeed before a
`PreparedCircuit` is returned. The stages are described in
[QuEST execution](../architecture/quest_execution.md).

## Errors

The core interfaces report failure through `std::expected`, `std::optional`
or handles that may be empty; check the result before using `.value()` or
dereferencing it. The error types are kept separate:

- circuit build errors concern the register, gates, payloads or freezing;
- transform build errors concern the encoding, phases, layouts, parity, route
  and source guarantee;
- preparation errors concern the environment, numerical proofs, storage,
  instructions and native resources;
- execution errors concern the checks made before execution and the
  application of instructions; and
- analysis returns guarantees and diagnostics, and never presents an
  empirical observation as a bound.

The error enumerations are part of the source interface. The accompanying
messages are for people and should not be parsed.

## Content identity and statistics

Sharing within a frozen circuit and deduplication during QuEST preparation use
different notions of identity. Payloads are compared by their exact canonical
content, after non-finite values have been rejected and signed zeros
normalized; hash digests only narrow the search for a match. Preparation
numbers distinct contents in order of first appearance. These `ContentId`
values are local to one preparation and are not suitable for serialization.

`CircuitStorageStats` and the prepared-circuit statistics model a stated list of
storage categories. They exclude allocator overheads, process memory, QuEST's
own allocations and unmodelled container capacity, and are intended for
checking invariants and scaling rather than for memory profiling.
