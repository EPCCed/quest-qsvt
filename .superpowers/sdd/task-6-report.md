# Task 6 Report: Checked Segmented Circuit Freeze

## Status

Complete on `codex/deterministic-typed-dag`.

- Base: `ec6f67f`
- Commit: `434e35e` (`feat(circuit): freeze expressions into segmented DAG storage`)
- Review follow-up: `e8a23b0`
  (`test(circuit): exercise failed-freeze strong guarantee`)
- Scope: exactly the fourteen files listed in the Task 6 brief
- `.superpowers/` remained untracked and was never staged

## TDD Evidence

### Public API RED

The new freeze tests and CMake registration were added before production code.
The intended first build failure was:

```text
test/qsvt_tools/circuit_freeze_tests.cpp:5:10:
fatal error: 'circuit/circuit.hpp' file not found
```

### Source-private inspector RED

After the opaque public handle and freeze dispatch existed, inspector-driven
storage tests were added before the private inspector:

```text
fatal error: 'freeze_inspector.hpp' file not found
```

The minimal source-private arena, graph, inspector, and planner implementation
then made the focused suite green.

### Signed nested-shift RED/GREEN

A regression retained both wrappers around
`shift(shift(gate(q0), -1), +1)`. The first planner version rejected the
intermediate negative raw coordinate:

```text
15/16 test cases passed; REQUIRE(frozen) failed
```

Traces now retain signed relative coordinates plus original-qubit and offset
provenance. Validation happens against the complete occurrence offset, and
conversion to `uint32_t` happens only after final validation. The regression is
green and the inspector still observes both shift nodes.

### Nested checked-limit RED/GREEN

A nested artificial-limit scope proved the original RAII guard reset to global
defaults instead of restoring its enclosing scope:

```text
295/296 assertions passed; REQUIRE_FALSE(frozen) failed
```

`ScopedCheckedCountLimits` now saves and restores the previous thread-local
limits. The focused suite returned to green.

## Public and Private Architecture

- `Circuit<Caps>` is a final, non-default-constructible opaque shared handle.
  Its exact MP11-compatible capability container is preserved; duplicate,
  strengthened, and non-list capability types are rejected.
- `frozen_expression_category` is separate from the Task 5 wrapper categories.
  Public circuits expose only `shape()` and `empty()`; graph access remains in
  the source-private `CircuitAccess` friend.
- Installed `detail/freeze_impl.hpp` performs category dispatch into a
  non-template PImpl planner. It contains no arena mutation.
- The arena uses compact node records with `uint32_t` IDs/slices, `uint16_t`
  registry ordinals, flat edge/qubit/control/scalar/payload-index banks, the
  exact six-alternative typed payload variant, and a `SegmentHandle` ownership
  abstraction.
- The source-private inspector returns owned value snapshots, counts,
  capacities, node/reference indices, and opaque identity tokens. It exposes no
  arena vector, handle, span, or mutable reference.

## Validation, Identity, and Summaries

- Gate validation preserves the nested owned `BuildError` only for
  `invalid_gate`; all other freeze errors have no cause.
- Expression paths are deterministic preorder/left-to-right paths. Shared and
  imported memo hits rebase raw-summary paths and revalidate every logical
  occurrence.
- Signed coordinate, accumulated-offset, and error-context arithmetic is
  checked before addition. Saturation is used only to represent otherwise
  unrepresentable overflow context without invoking signed overflow.
- Semantic summaries cache sorted used qubits, target qubits, and whole-root
  guards. Sequence guards are the exact intersection across nonempty children,
  so genuinely nested conflicts fail while opposite-state sibling controls are
  valid.
- Copied `SharedExpr` values reuse one physical local plan; independent shares
  do not. Memo entries are published only after successful validation.
- Imported roots memoize by `(root-segment identity, NodeId)`. Memo hits reuse
  the raw summary, rebase paths, and rerun offset/shape validation. The segment
  import table separately deduplicates by segment identity.
- `share(Circuit)` and transparent weakening add no node. Same-shape refreezes
  copy the graph handle; compatible aliases share the segment/root; shifted
  imports remain checked against the destination shape.
- Payloads deduplicate only by `(typed variant alternative, handle identity)`.

## Mechanical Two-Pass Contract

Pass one performs all intrinsic/composition validation and owns every planned
node. Before any `ArenaSegment` allocation, `make_storage_plan()` completes and
checks:

- planned node count;
- all six flat-pool counts and byte counts;
- first-encounter typed payload identities;
- first-encounter segment imports;
- artificial and inherent fixed-width limits with the prescribed contexts.

Only after that immutable storage plan succeeds does pass two construct a
private segment, reserve nodes/imports/all six pools exactly once, seed planned
imports and typed payloads, emit children postorder, and publish the graph.
Local node IDs equal vector indices and every local child ID is smaller than its
parent. Lookup and narrowing invariants are asserted before fixed-width casts.

Task 6 preserves singleton/nested sequences, double adjoints, zero/nested
shifts, and nonempty structural controls. Empty expressions are normalized
without orphan physical empty nodes. Canonical rewrites and intrusive teardown
remain Task 7 work.

## Final Verification

```text
cmake --build out/build/clion-clang-debug \
  --target unit_tests_circuit_core public_header_checks --parallel 4
```

Result: success with no compiler warnings. Every public circuit/freeze header
compiled independently.

```text
./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_circuit_core \
  '[circuit][freeze]'
All tests passed (404 assertions in 16 test cases)

./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_circuit_core
All tests passed (819 assertions in 48 test cases)

ctest --test-dir out/build/clion-clang-debug --output-on-failure \
  -R '^unittests\.circuit_core\.'
100% tests passed, 0 tests failed out of 48
```

Additional audits:

- `clang-format` applied to all Task 6 C++ files;
- `git diff --check`: success;
- forbidden dependency scan: no QuEST/Qureg or spdlog references in the new
  public/core freeze files;
- staged path list: exactly the fourteen Task 6 files;
- `.superpowers/` excluded from staging and commit.

## Self-Review and Concerns

Self-review found and fixed the intermediate signed-coordinate rejection,
nested-limit restoration, transitive standard-library includes, narrowing
guards, and the boundary that initially computed storage counts after segment
construction. These are covered by focused regressions or independent header
compilation.

No known Critical or Important Task 6 contract issue remains. Identity lookup
in the build plan is intentionally linear and deterministic; replacing it with
an order-preserving hash index can be considered only if profiling a later
task shows planning time matters for extremely large distinct import/payload
sets.

Independent review reported no Critical or Important findings. Its first Minor
was fixed in `e8a23b0`: the strong-guarantee regression now visits a valid
payload-bearing import, plans a valid local payload-bearing gate, and plans a
valid shared occurrence before a later shared occurrence fails; imported graph
and segment identities plus payload identity/value remain unchanged. The
second Minor requests a fixture with two distinct roots in one segment; that
fixture depends on later graph construction facilities and is recorded for
Task 8 rather than widening Task 6.
