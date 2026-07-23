# Task 7 Report: Canonical Structural Wrappers and Iterative Lifetime

## Status

Implementation and verification are complete on `codex/deterministic-typed-dag`.

- Base: `0032739`
- Commit: `d15c3a8` (`feat(circuit): canonicalize structural wrappers`)
- Scope: five of the seven allowed Task 7 files changed; no scope widening
- `.superpowers/` remains untracked and will not be staged

## TDD Evidence

### Canonical and total-value RED

The canonical tests were written before production changes. The first focused
build failed on the deliberately missing source-private surface:

```text
error: no member named 'offset' in '...::NodeSnapshot'
error: no member named 'controls' in '...::NodeSnapshot'
error: no member named 'has_graph' in namespace '...::testing'
```

The batch covered empty/singleton/nested sequences, double adjoints, retained
`Adjoint(Sequence)`, zero/cancelling/wide nested shifts, empty/compatible
controls, resolved conflict/overlap/bounds contexts, explicit share/import
barriers, post-compaction artificial limits, and observable/re-freezable
Circuit rvalue sources.

### Deep ownership RED

The deep tests were added after the canonical batch was green. Their first
build failed with the intended ownership invariants:

```text
static assertion failed: sizeof(SegmentHandle) == sizeof(void*)
note: expression evaluates to '16 == 8'
error: no member named 'live_segment_count' in namespace '...::testing'
```

A review-driven regression then reproduced an import-alias move-assignment UAF:

```text
CHECK(live_segment_count() == baseline + 1U)
with expansion: 0 == 1
SIGSEGV - Segmentation violation signal
```

Move assignment now steals the source pointer before releasing the destination.
The required `[circuit][deep]` filter is green for this regression, the
100,000-segment wrapper chain, repeated imported fan-in, and a root-only
diamond.

## Canonical Planner

- Empty and singleton sequences disappear; direct unshared local sequences
  flatten into a fresh persistent node.
- Double adjoints cancel, while `Adjoint(Sequence)` stays structural.
- Zero shifts disappear and direct local shifts combine with checked `int64_t`
  arithmetic. Public `QubitOffset` remains `int32_t`; planned and frozen node
  offsets are `int64_t`.
- Empty controls disappear. Direct unshared local controls merge into a fresh
  sorted node, preserve each state, deduplicate matching qubit/state pairs, and
  reject opposite states. Diagnostics report resolved control coordinates.
- Share children canonicalize before their returned reference becomes a memo
  barrier. Imported references are opaque barriers.
- Rewrites only create or select references; they never mutate a shared planned
  node. An iterative reachability pass compacts local nodes in original
  topological order, remaps local IDs, and runs before storage/count planning.

## Ownership

- `SegmentHandle` contains exactly one raw pointer. `ArenaSegment` begins with
  atomic reference count one and an intrusive `release_next_` link.
- Retains use a no-wrap relaxed CAS. Final release uses an acquire-release
  decrement after a nonzero check. Copy assignment retains the new segment
  before releasing the old one.
- The emitter owns a newly allocated segment through `SegmentHandle` before any
  reserve or emission.
- Final release detaches and nulls every import, pushes newly-zero dependencies
  onto an allocation-free intrusive pending list, and deletes iteratively.
  `SegmentHandle` is the only deletion path.
- `Circuit` still owns `shared_ptr<const FrozenGraph>`; segment imports no
  longer build a transitive `shared_ptr` graph closure.

## Final Verification

```text
cmake --build out/build/clion-clang-debug \
  --target unit_tests_circuit_core public_header_checks --parallel 4
success; public circuit headers compile independently

unit_tests_circuit_core '[circuit][canonical]'
All tests passed (103 assertions in 6 test cases)

unit_tests_circuit_core '[circuit][deep]'
All tests passed (24 assertions in 2 test cases)

unit_tests_circuit_core
All tests passed (903 assertions in 54 test cases)

ctest --test-dir out/build/clion-clang-debug --output-on-failure \
  -R '^unittests\.circuit_core\.'
100% tests passed, 0 tests failed out of 54
```

Additional audits:

- `clang-format --dry-run --Werror`: success for every changed C++ file
- forbidden dependency scan: no QuEST, Qureg, or spdlog references in the
  changed public/core production files
- `git diff --check`: success
- only allowed Task 7 paths will be staged; `.superpowers/` remains untracked

## Review

Self-review found and fixed the move-assignment alias UAF, added no-wrap retain
logic, checked the reference count before decrement, and corrected deep-test
tagging so the required filter selects the lifetime tests. No known Critical or
Important Task 7 issue remains.
