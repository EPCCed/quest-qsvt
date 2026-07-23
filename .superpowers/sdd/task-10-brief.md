# Task 10 implementation brief

Base: use the reviewed Task 9 completion commit recorded in
`.superpowers/sdd/progress.md` immediately before dispatch.

Authority:

- `docs/superpowers/specs/2026-07-16-deterministic-typed-dag-design.md`
- Task 10 in `docs/superpowers/plans/2026-07-16-deterministic-typed-dag.md`
- `.superpowers/sdd/task10-quest43-preflight.md`
- the pinned QuEST checkout at revision
  `187e93669f4fd25e76d307fbb5980d3f40626df8`

Implement only the exact QuEST API compatibility boundary and source-private
lowering to contiguous instructions. Tasks 11-13 add native ownership, cache,
and structured scratch; Task 14 first publishes and fully defines
`QuESTExecutor`, `PreparedCircuit`, `prepare()`, and `execute()`. Do not install
an executor header, expose a partial public class, leave an undefined public
method, or invent a `not_implemented` error in this slice.

## Package and build boundary

Use the audited fresh install
`/tmp/quest43-preflight-187e9366-20260716/install` in the copied local
`CMakeUserPresets.json` while it exists. It was built from the pinned checkout;
an exact compile-and-link/runtime probe loaded its dylib and confirmed
`qreal=double`, `qcomp=std::complex<double>`, `qindex=long long`, all required
signatures, and optional GPU-cache bytes equal to zero. If temporary storage was
cleared, create an equivalent fresh install from the pinned revision. Never use
`/Users/erich/Projects/QuEST/build`: its package config references an absent
`QuESTTargets.cmake`. Do not commit the copied-preset change.

Keep `find_package(QuEST CONFIG REQUIRED)` unversioned. The pinned API-complete
`devel` checkout and fresh install still report 4.2.0; no published 4.3 tag is
the authority. QuEST remains required at configure time because the legacy
aggregate, drivers, and tests are still present. Do not introduce
`quest_qsvt_ENABLE_QUEST` or attempt a project-wide OFF configure in Task 10;
Task 23 owns that transition after legacy removal.

Create an internal `qsvt_quest_executor` target for Tasks 10-13 tests. Do not set
the installed `EXPORT_NAME`, add the public alias, or install an executor header
until Task 14.

## Required files and scope

Create:

- `cmake/CheckQuEST43Api.cmake`
- `src/qsvt_tools/src/backend/quest/detail/instruction.hpp`
- `src/qsvt_tools/src/backend/quest/detail/lowering.hpp`
- `src/qsvt_tools/src/backend/quest/lowering.cpp`
- `test/qsvt_tools/quest_executor_lowering_tests.cpp`

Modify only `ProjectOptions.cmake`, the qsvt-tools/test CMake files listed in the
plan, and the local copied preset unless a narrow compilation dependency is
demonstrably required. Do not begin Task 11 resource ownership or any native
matrix allocation/application.

## Test-first sequence

1. Add RED configure tests proving the compatibility check compiles and links an
   executable against `QuEST::QuEST`, rather than merely parsing headers. Add a
   deliberate missing/wrong-signature fixture with a precise diagnostic.
2. Add RED precision checks for `qreal == double`,
   `qcomp == std::complex<double>`, and the audited `qindex == long long` ABI.
3. Add RED exact-signature probes which use
   `static_cast<ExactSignature>(&overload)` and ODR-use every pointer. Required
   groups are environment/register lifecycle; validation epsilon; distinct
   `CompMatr`/`DiagMatr` create, sync and destroy; fixed and dynamic
   arbitrary-state-controlled dense/diagonal application; every named gate used
   by the registry; `getPauliStr`; and seed APIs. Probe
   `getQuESTGpuCacheSize()` separately as optional diagnostics.
4. Add RED private type tests for checked `Slice32`, contiguous
   `LoweredInstruction` and `LoweredProgram`, and the exact `LoweringError`
   variant. Its traversal alternative is Task 9's `ExecutionFailureV1`
   unchanged; its only other alternative is strongly typed
   `OperandBankOverflow`. Native handles/indices and the final public executor
   type do not exist yet.
5. Add RED lowering tests for every registry entry. Compare instruction order,
   resolved shift/control state, orientation, scalar order, payload-handle
   borrowing, and gate ordinal against Task 9's recording backend. Include an
   asymmetric two-target matrix whose expected operand order proves
   `targets[0]` remains the least-significant matrix bit.
6. Add RED defensive tests proving every Task 9 walker failure is retained
   field-for-field in `LoweringError`: semantic payload; semantic/cycle/shift/
   range/conflict/overlap/instruction-overflow category; optional logical
   instruction; static gate `string_view`; fixed `array<int64_t,4>` context; and
   context size. Add separate checked operand-bank overflow tests for targets,
   controls, scalars, and payloads with exact nonzero current-size/append-count
   values, would-be instruction/gate, and no partial append. Cover the
   100,000-wrapper imported graph. Lowering must remain iterative and reuse
   `execution_walk_v1.hpp`.
7. Under the normal QuEST-enabled configuration, run source/header dependency
   scans and target-link inspection proving the new circuit core does not include
   `<quest.h>`, link QuEST, or expose backend types. This is not a full OFF
   configure test.

## Exact QuEST signatures and failure boundary

The probe must bind at least these exact audited forms, plus every named gate
selected by generated lowering coverage:

```cpp
int isQuESTEnvInit();
QuESTEnv getQuESTEnv();
qreal getQuESTValidationEpsilon();

CompMatr createCompMatr(int);
DiagMatr createDiagMatr(int);
void syncCompMatr(CompMatr);
void syncDiagMatr(DiagMatr);
void destroyCompMatr(CompMatr);
void destroyDiagMatr(DiagMatr);

void applyMultiStateControlledCompMatr(
    Qureg, int*, int*, int, int*, int, CompMatr);
void applyMultiStateControlledDiagMatr(
    Qureg, int*, int*, int, int*, int, DiagMatr);

PauliStr getPauliStr(char const*, int*, int);
qindex getQuESTGpuCacheSize();  // optional diagnostics only
```

Also probe fixed `CompMatr1`/`CompMatr2` and `DiagMatr1`/`DiagMatr2`
application overloads; arbitrary-state-controlled S/T/H, Swap/SqrtSwap, Pauli
X/Y/Z, rotations and axis rotation, phase gadget, Pauli string, and Pauli
gadget operations; `setQuESTSeeds`, `setQuESTSeedsToDefault`, `getQuESTSeeds`,
and `getQuESTNumSeeds`. Use the prefixed 4.3-candidate debug/seed names, not the
older published Doxygen spelling.

Creation returns native handles. Sync, destroy, and application return `void`.
Do not claim that the real adapter can translate validation/resource faults into
`std::expected`: QuEST's default path is process-fatal, and this project neither
changes the global error handler nor uses exception-based core control flow.
Task 10's errors cover source-private lowering/size failures only. Later public
preparation/execution errors cover predictable project preflight; fallible
native operations remain an injected fake seam in Tasks 11-14.

Define Task 10's private failure exactly as:

- `TraversalLoweringError = circuit::detail::ExecutionFailureV1`;
- `OperandBank { targets, controls, scalars, payloads }`;
- `OperandBankOverflow { bank, current_size, append_count,
  logical_instruction, gate }` with name `operand_bank_overflow`;
- `LoweringError = variant<TraversalLoweringError, OperandBankOverflow>`.

Do not allocate or flatten a detail string. Before appending one instruction,
check all four banks against `size_t` arithmetic overflow and the 32-bit slice
limit, then mutate none or all. Task 14 uses typed visitation/switches to map and
format the public `PrepareError`; it never parses Task 10 text.

## Lowering constraints

- Reuse Task 9's source-private `execution_walk_v1.hpp` and semantic cursor.
  Do not duplicate traversal or reconstruct a gate object.
- Generate exhaustive ordinal dispatch from `gates::gate_registry` through one
  constexpr function-pointer table and explicit undefined-by-default
  `lowering_traits<G>`. Missing, duplicate, or extra coverage must fail at
  compile time.
- Borrow immutable payload handles from the source-private cursor only for the
  synchronous lowering call. `LoweredProgram` retains the required strong
  handles, never a raw node/segment reference or reconstructed `G`.
- Preserve Task 9's execution order, adjoint orientation, resolved shifts,
  normalized controls, global phase, and exact error precedence/context. Retain
  `ExecutionFailureV1` directly instead of remapping its categories in Task 10.
- Preserve input target order. QuEST interprets the first target as the
  least-significant matrix bit; do not sort or reverse target spans.
- Emit no native handle or index in Task 10. Task 12 introduces strong
  dense/diagonal resource references, never an untagged integer index, when
  actual resource assignment/compilation becomes available.
- Keep all staging APIs source-private. Do not add installed QuEST types to the
  backend-neutral circuit core.

## Deferred but binding handoff

Task 10 lowering metadata must leave Tasks 11-14 able to implement without
another graph traversal:

- distinct `CompMatr` and `DiagMatr` owners/caches and strong indices;
- validation-epsilon capture and exact dense/diagonal/axis prevalidation;
- a live QuEST-created `Qureg` precondition and only the pinned
  `validate_quregFields` scalar subset, in order: nonpositive qubit count,
  density flag outside `{0,1}`, checked expected-amplitude exponent not
  representable in `qindex`, then `numAmps` mismatch with
  `2^((density ? 2 : 1) * numQubits)`; this does not prove pointer ownership or
  liveness;
- subsequent execution precedence: insufficient qubits, changed epsilon,
  defensive target/control checks, then distributed-dense node-local bound;
- one structured `CompMatr` scratch per arity, with phase-dependent warm
  refill/sync counters;
- coordinate phases/reflections through arbitrary-state-controlled
  `DiagMatr1`, never nonunitary projector operations;
- logical host-element accounting, optional device modeling, and separate
  process-global GPU-cache diagnostics.

Do not implement these deferred native behaviors in Task 10.

## Verification

Run at minimum:

```bash
cmake --preset=clion-clang-debug
cmake --build out/build/clion-clang-debug \
  --target unit_tests_quest_executor public_header_checks --parallel 4
ctest --test-dir out/build/clion-clang-debug --output-on-failure \
  -R '^unittests\.quest_executor\.lowering'
git diff --check
```

Also run the dedicated CMake compatibility-probe success/failure tests,
clang-format/check for changed C++/CMake files, the core QuEST/spdlog dependency
scan, concrete core target-link inspection, and affected standalone-header
checks. Do not run or claim project-wide `quest_qsvt_ENABLE_QUEST=OFF`; record
that this verification is deferred to Task 23. Record that the final successful
probe linked and loaded the selected fresh-install dylib.

Commit only tracked Task 10 implementation files as:

`build(executor): require QuEST 4.3 and add lowering boundary`

Never stage `.superpowers/` or the local copied-preset change. Report RED
evidence, exact probe/compiler/link/runtime evidence, all lowering assertion
counts, deep-wrapper evidence, core dependency-scan evidence, and deliberate
deviations before claiming completion.
