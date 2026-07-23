### Task 7: Canonicalize wrappers and make deep graph lifetime iterative

Base commit: `0032739`

Read the complete Task 7 section in
`docs/superpowers/plans/2026-07-16-deterministic-typed-dag.md` and the bound
normalization/ownership sections of the design spec before editing.

Allowed production/test files:

- `src/qsvt_tools/include/circuit/circuit.hpp`
- `src/qsvt_tools/include/circuit/detail/freeze_impl.hpp`
- `src/qsvt_tools/src/circuit/arena.hpp`
- `src/qsvt_tools/src/circuit/freeze.cpp`
- `src/qsvt_tools/src/circuit/freeze_inspector.hpp`
- `src/qsvt_tools/src/circuit/frozen_graph.hpp`
- `test/qsvt_tools/circuit_freeze_tests.cpp`

Required TDD order:

1. Add focused `[circuit][canonical]` red tests for every bound rewrite,
   including explicit-share/import barriers, unreachable-node compaction,
   artificial limits, resolved control contexts, and the legal 64-bit net
   shift boundary.
2. Add total-value red tests for Circuit rvalue construction/assignment.
3. Implement persistent canonical planning and iterative reachability
   compaction without mutating shared planned nodes or inspecting imports.
4. Add `[circuit][deep]` red tests for a 100,000-segment wrapper chain and a
   shared fan-in/diamond whose live-segment count returns to baseline.
5. Implement the one-pointer intrusive SegmentHandle exactly as bound. A new
   segment must be owned before reserve/emission, and final release must null
   imports before iterative deletion.
6. Run focused canonical/deep tests, the entire circuit-core binary, CTest core
   discovery, public-header checks, formatting, forbidden-dependency scan, and
   `git diff --check`.

Do not distribute adjoint over sequence in Task 7. Retain the structural
adjoint; Task 9 proves semantic reversal. Keep public `QubitOffset` int32 and
make only planned/frozen net offsets int64. Do not add public arena access.

Write `.superpowers/sdd/task-7-report.md`, stage only the allowed seven files,
and commit with:

`feat(circuit): canonicalize structural wrappers`

Never stage `.superpowers/`.
