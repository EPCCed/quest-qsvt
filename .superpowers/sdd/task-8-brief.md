# Task 8 implementation brief

Base: `59114ba` on `codex/deterministic-typed-dag`.

Authority:

- `docs/superpowers/specs/2026-07-16-deterministic-typed-dag-design.md`
- Task 8 in `docs/superpowers/plans/2026-07-16-deterministic-typed-dag.md`

Implement semantic circuit inspection and exact persistent-storage accounting.
Do not start Task 9 recording/backend work in this slice.

## Required files

Create the two public headers, the versioned source-private semantic cursor,
inspection/stats implementations, private stats fixture, and the two focused
test files named by Task 8. Modify only the circuit public friend boundary and
the two CMake files required to install/build/test the slice.

Preserve the existing private `Threads::Threads` linkage and never stage
`.superpowers/`.

## Test-first sequence

1. Add RED public inspection/header tests for exact types, constraints,
   zero-based keys, logical structural preorder, transparent imports, repeated
   shared occurrences, callback-lifetime const spans, child counts, local
   operands, required qubits, exact formatting grammar, copies/shape aliases,
   and iterative deep traversal.
2. Implement `semantic_view_v1` as the one bounds-checked cursor over frozen
   storage. It must expose root/node/child/payload access and structured private
   failures, validate every root/ref/import/slice/ordinal/payload index, and be
   directly reusable by Task 9. Public walk is not execution order.
3. Implement public inspection through thin friends and a non-owning erased
   callback into non-template source code. Keep arena/graph/ownership types out
   of public API signatures. Assign `NodeKey` and `PayloadKey` from private
   typed identity, never pointer values. Use iterative algorithms only.
4. Add RED exact stats tests for every resident bank/import field, all six
   payload categories, recursive projector dependencies, identity dedup,
   retained-segment closure versus selected-root logical count, copies/wrappers,
   coordinate projector rules, degrees 1/16/64/128, overflow, malformed refs,
   and local cycles.
5. Implement stats over each unique retained segment exactly once. Use checked
   add/multiply, saturate affected fields to `SIZE_MAX`, and distinguish
   arithmetic overflow from structural incompleteness. Count logical gates by
   iterative memoized postorder with edge multiplicity and gray-cycle detection.
6. Add standalone/public-header opacity checks and final deep/format/linear
   regressions.

## Bound details

- Public traversal is logical structural preorder: wrappers first, sequences
  left-to-right, imports transparent, shared occurrences repeated.
- First-discovery keys are zero-based and traversal-scoped. Same physical
  node/typed payload identity reuses a key within one walk.
- Formatting is exactly the grammar and `:.17g` scalar policy in the committed
  plan. Payload category names may be printed; payload keys, contents, slots,
  addresses, capacities, and ownership may not.
- `required_qubits` is allocation-free/noexcept and uses final cached summary
  qubits, not register slack.
- Physical stats include the complete retained import closure; logical count
  starts at the graph's selected root.
- `graph_capacity_bytes` is inclusive and non-overlapping. Used-bank byte fields
  are subdivisions, not additions to the total.
- Coordinate projector own backing is
  `basis_indices.size() * sizeof(std::size_t)` only. Descriptor shells and
  dimension are excluded. Recursively count nested isometry/dense handles once.
- Malformed graphs are fresh private fixtures only. Never mutate a published
  graph or construct an intrusive import cycle. Public walk/format do not expose
  malformed injection.
- Core remains independent of QuEST and spdlog. Normal allocation failure may
  retain the standard-library throwing contract; do not use exceptions as
  domain control flow.

## Verification

Run at minimum:

```bash
cmake --build out/build/clion-clang-debug \
  --target unit_tests_circuit_core public_header_checks --parallel 4
./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_circuit_core \
  '[circuit][inspection]'
./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_circuit_core \
  '[circuit][stats]'
ctest --test-dir out/build/clion-clang-debug --output-on-failure \
  -R '^unittests\.circuit_core\.'
git diff --check
```

Also run the repository's formatting/dependency/public-header checks applicable
to touched files. Commit only tracked Task 8 files as:

`feat(circuit): add semantic inspection and storage stats`

Report the RED evidence, final assertions/cases, header-check evidence, and any
deliberate deviation before claiming completion.
