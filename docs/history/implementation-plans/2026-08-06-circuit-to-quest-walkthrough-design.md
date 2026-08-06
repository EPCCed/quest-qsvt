# Circuit-to-QuEST worked walkthrough

Status: approved design, pending implementation

## Problem

The active manual contains small compiled examples for a backend-neutral
Pauli-X circuit, QSP synthesis, and one prepared QuEST execution. Those
examples establish public API and package boundaries, but they do not guide a
reader through one circuit from its mathematical intent to its final QuEST
state. The C++ API guide also has to remain a concise reference rather than
becoming a line-by-line tutorial.

Add a separate worked walkthrough that is plain enough for a first reader to
follow, while retaining the admission, ownership, preparation, and numerical
details needed to be useful in real code.

## Reader and scope

The primary reader knows basic C++ and the meaning of a qubit, but need not
know the QuEST-QSVT circuit architecture. The walkthrough uses a two-qubit Bell
state because it exercises ordered composition, a control, immutable freezing,
prepared execution, and nontrivial output verification without introducing
QSP or QSVT mathematics.

Starting from \f$\lvert 00\rangle\f$, the circuit applies a Hadamard gate to
qubit zero followed by a positive-controlled Pauli-X gate on qubit one. The
expected result is

\f[
\frac{\lvert 00\rangle + \lvert 11\rangle}{\sqrt{2}}.
\f]

## Documentation structure

Add `docs/guides/circuit_to_quest.md` as an active manual page. Link it from
the library/C++ path in `docs/index.md` and from the workflow choices in
`docs/guides/getting_started.md`.

The guide follows this reader-visible sequence:

1. state the input and expected Bell state;
2. create the admitted positive control and typed two-step expression;
3. freeze the expression against a two-qubit `RegisterShape`;
4. inspect the immutable circuit through its recording, required-qubit count,
   and storage statistics;
5. initialize one QuEST environment and prepare the circuit once;
6. create a two-qubit state-vector register in \f$\lvert 00\rangle\f$;
7. execute the retained prepared owner and inspect the execution report;
8. read and tolerance-check all four amplitudes;
9. distinguish retained warm execution from the cold convenience path; and
10. destroy the register and prepared native owner before finalizing QuEST.

The guide will reproduce one complete source file exactly, then explain its
sections in smaller excerpts. It will link to the existing circuit-expression,
freezing/storage, preparation, and ownership pages for deeper detail rather
than duplicating those pages.

## Executable example

Add `docs/examples/bell_state_quest.cpp`. The program will contain:

- a small non-copyable RAII owner for the QuEST environment;
- a small non-copyable RAII owner for one `Qureg`;
- checked `Controls::make()`, `freeze()`, `QuESTExecutor::prepare()`, and
  `PreparedCircuit::execute()` boundaries;
- public recording and storage-statistics checks that establish the frozen
  circuit has two logical gates and requires two qubits;
- execution-report checks for the expected instruction count; and
- tolerance-based verification of amplitudes
  \f$[1/\sqrt{2}, 0, 0, 1/\sqrt{2}]\f$ in QuEST basis order.

The example will use public installed headers only. It will not name or include
source-private arena, lowering, proof, cache, or preparation-transaction
types. The code will make lifetime order structural: the register is destroyed
before the prepared owner, and both are destroyed before the environment
owner finalizes QuEST.

## Explanation of preparation

The reader-facing preparation explanation will describe the supported
conceptual flow:

```text
immutable circuit
  -> semantic lowering
  -> validation and capacity planning
  -> exact-content reuse and native preparation
  -> proof-bound prepared owner
  -> preflighted warm execution
```

It will state that `prepare()` is transactional and that a failed preparation
publishes no partial owner. It will explain exact-content reuse and preparation
at a conceptual level, while referring readers to
`docs/architecture/quest_execution.md` for the current detailed source order.
No source-private entity will be presented as installed API.

## Error handling

The example will preserve the existing non-exception control flow. Each
factory or executor result is checked before dereference, and distinct exit
codes keep control admission, circuit freezing, preparation, execution, and
state verification failures separable. The guide will name those failure
domains and explain that applications may format the structured errors rather
than treating diagnostic prose as a stable protocol.

Amplitude checks will use a documented floating-point tolerance. The guide
will not claim that binary64 values equal \f$1/\sqrt{2}\f$ exactly.

## Build and verification integration

Add a QuEST-conditional `documentation_example_bell_state_quest` executable in
the documentation test CMake project and link it only to
`quest_qsvt::quest_executor`. Add the same source to the installed
QuEST-consumer fixture so it verifies installed headers, transitive
dependencies, and exported target behavior.

Place a `documentation-example` marker immediately before the guide's complete
source block. The documentation validator will byte-compare the block with
`docs/examples/bell_state_quest.cpp` and require the source to belong to an
enabled example target. In a QuEST-disabled configuration, list it as an
optional compiled example alongside the existing executor example.

Verification will cover:

- the focused example target and executable;
- the installed QuEST-consumer fixture;
- `documentation_checks` and `documentation.contract`;
- warning-fatal `quest-qsvt-docs`;
- `public_header_checks`;
- the QuEST-disabled documentation/example contract; and
- `git diff --check`.

## Non-goals

- Do not turn this walkthrough into a QSP, standard-QSVT, generalized-QSVT, or
  postselection tutorial.
- Do not expand the C++ API reference with a second long worked example.
- Do not create a second temporary ownership abstraction or expose a reusable
  public RAII wrapper that the library does not ship.
- Do not document source-private implementation symbols as public API.
- Do not add a new figure when the existing preparation and ownership figures
  already provide the deeper architecture view.
- Do not change public targets, installed headers, QuEST lifetime contracts,
  or circuit/executor behavior.
