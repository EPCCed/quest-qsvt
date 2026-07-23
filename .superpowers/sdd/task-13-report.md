# Task 13 implementation report

## Outcome

Implemented the source-private Task 13 structured-projector scratch pool,
coordinate-projector workspace/emitter, shared checked projector decoder and
scratch planner against the reviewed Task 12 worktree state. No Task 14 public
executor API was started, no Task 13 header was installed, and no files were
staged or committed.

## Files changed

Created:

- `src/qsvt_tools/src/backend/quest/detail/structured_scratch.hpp`
- `src/qsvt_tools/src/backend/quest/structured_scratch.cpp`
- `test/qsvt_tools/quest_executor_scratch_tests.cpp` (the RED test file was
  supplied in the worktree and was completed/strengthened in place)

Modified:

- `src/qsvt_tools/include/gates/traits.hpp`
- `test/qsvt_tools/gate_registry_tests.cpp`
- `test/qsvt_tools/recording_backend_tests.cpp`
- `src/qsvt_tools/src/backend/quest/detail/native_api.hpp`
- `src/qsvt_tools/src/backend/quest/native_api.cpp`
- `test/qsvt_tools/support/failing_native_api.hpp`
- `src/qsvt_tools/CMakeLists.txt`
- `test/qsvt_tools/CMakeLists.txt` was already modified by the supplied
  Task 12/13 test staging and contains the one required `[scratch]` discovery.

Intentionally preserved and did not stage the pre-existing uncommitted Task 12
cache files and tracked design/plan edits. `.superpowers/` remains untracked and
must not be included in a future commit.

## Design notes

- `decode_projector()` is the sole allocation-free projector classifier. Its
  production and injected overloads share one implementation and preserve the
  required instruction/slice, scalar, arity, exponent, outer payload, payload
  count, structured byte, nested identity/row, and coordinate validation order.
- Planner-discovered structured arities are sorted/deduplicated once; supplied
  plans are never repaired. Both scratch and coordinate factories validate the
  supplied plan before reserve/resize and use shared checked byte/sum helpers
  for requested and observed-capacity accounting.
- The pool owns one stable-API `UniqueNativeCompMatr` per canonical arity,
  creates in ascending order, explicitly tears down in reverse order, and
  publishes statistics only after successful preparation.
- Refill decodes first, rejects missing/coordinate/exhausted requests before
  mutation, then marks readiness false, invalidates QuEST's pinned
  `isApproxUnitary` flag to `-1`, advances content generation, overwrites every
  element, syncs, and only then publishes ready generation/reference identity.
- `structured_element()` directly evaluates dense coefficients or the
  isometry sum and uses named forward/adjoint projector access with stored
  affine coefficients. No Eigen product/adjoint temporary or per-element
  exponential is formed.
- Coordinate preparation owns two exact-logical-size `vector<int>` buffers;
  emission overwrites without growth, preserves original control ordering,
  uses `targets[0]` as pivot, constructs every inline diagonal through
  `make_diag1()`, and short-circuits on the first sink error.
- `ProjectorReflection` now uses `oriented_adjoint_rule`, with gate-registry and
  recording regressions proving forward-to-adjoint toggling while preserving
  the existing adjoint-to-forward behavior.
- Generation exhaustion is reachable only through a friend-declared
  `testing::ScratchPoolProbe`; its definition and mutation live solely in the
  scratch test translation unit. There is no production-callable mutation
  hook.
- The fake native adapter adds only the pinned invalidation operation plus a
  read-only invalidation-count observation used to prove failure precedence.

## Test-first evidence

RED before production implementation:

```text
cmake --build out/build/clion-clang-debug --target unit_tests_quest_executor --parallel 4
```

Result: failed exactly because
`backend/quest/detail/structured_scratch.hpp` was absent.

The supplied tests were then strengthened before GREEN to cover:

- offset/count corruption for all four lowered operand slices;
- native-arity, `2^q`, and `4^q` precedence over nested defects;
- exact generation exhaustion before readiness/flag/write/sync mutation;
- post-success sync failure staging;
- exact actual-capacity evidence;
- invalid direct plans through both factories;
- fake and real rounded dense forward/adjoint scratch refills; and
- a live controlled QuEST coordinate call through
  `applyMultiStateControlledDiagMatr1()`.

## Final verification

All commands were run from
`/Users/erich/Projects/quest-qsvt/.worktrees/deterministic-typed-dag`.

```text
cmake --build out/build/clion-clang-debug \
  --target unit_tests_quest_executor --parallel 4
```

Result: exit 0; focused target rebuilt and linked.

```text
./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_quest_executor \
  "[scratch]"
```

Result: exit 0; 1,018 assertions in 27 test cases.

```text
ctest --test-dir out/build/clion-clang-debug --output-on-failure \
  -R '^unittests\.quest_executor\.scratch\.'
```

Result: exit 0; 27/27 tests passed.

```text
ctest --test-dir out/build/clion-clang-debug --output-on-failure \
  -R '^unittests\.quest_executor\.(lowering|resources|cache)\.'
```

Result: exit 0; 51/51 earlier lowering/resource/cache tests passed.

```text
./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_circuit_core \
  "[registry]"
./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_circuit_core \
  "[recording]"
```

Result: exit 0; registry passed 356 assertions in 11 cases; recording
passed 513 assertions in 18 cases.

```text
ctest --test-dir out/build/clion-clang-debug -N \
  -R '^unittests\.quest_executor\.(lowering|resources|cache|scratch)\.'
```

Result: exit 0; 78 total focused discoveries. The listing contains 8 lowering,
23 resource, 20 cache, and 27 scratch cases, each with exactly one category
prefix and no duplicate scratch discovery.

```text
/opt/homebrew/opt/llvm/bin/clang-format --dry-run --Werror \
  src/qsvt_tools/src/backend/quest/detail/structured_scratch.hpp \
  src/qsvt_tools/src/backend/quest/structured_scratch.cpp \
  src/qsvt_tools/include/gates/traits.hpp \
  test/qsvt_tools/gate_registry_tests.cpp \
  test/qsvt_tools/recording_backend_tests.cpp \
  src/qsvt_tools/src/backend/quest/detail/native_api.hpp \
  src/qsvt_tools/src/backend/quest/native_api.cpp \
  test/qsvt_tools/support/failing_native_api.hpp \
  test/qsvt_tools/quest_executor_scratch_tests.cpp
```

Result: exit 0; no formatting diagnostics.

```text
rg -n -B 8 -A 8 'FILE_SET|structured_scratch' \
  src/qsvt_tools/CMakeLists.txt
git diff --check
```

Result: exit 0. Both Task 13 production files occur only in the private source
list of `qsvt_quest_executor`; neither enters either public `FILE_SET`.
`git diff --check` reported no whitespace errors.

## Self-review

- Checked the compact evidence tuples against the tracked table, including
  independent requested/actual control and state byte branches.
- Checked that no shift, nested dereference, row inspection, reserve, resize,
  native create, readiness mutation, write, or sync can occur before its
  specified prerequisite.
- Checked that decoder, refill, structured element generation, and coordinate
  emission are allocation-free; ordinary `std::bad_alloc` is not translated in
  preparation paths.
- Checked pool/workspace ownership traits, stable API binding, reverse cleanup,
  moved-from emptiness, generation publication, and staged counters.
- Checked that scratch statistics count only logical `qcomp` bytes and actual
  entry capacity, while coordinate statistics record each actual vector
  capacity and their checked sum.
- On this libc++ allocator both same-sized coordinate vectors selected equal
  capacities. The injected seam does not replace allocators, so unequal actual
  capacities cannot be forced without changing the exact production storage
  contract. Both per-vector requested and actual failure branches were reached
  independently, and all accounting/bounds use the two observed fields rather
  than assuming equality.
- No Task 14 execution worker, installed header, public alias, public error
  mapping, stage, or commit was added.

## Independent-review follow-up

- `StructuredScratchPool<Api>::prepare_with_limits` now constructs its concrete
  entry vector first and clamps the active entry limit to that vector's
  `max_size()` before the shared validator runs. Injected limits still combine
  by minimum, and validation still precedes reserve and all native work.
- The projector decoder now derives the `PreparedPayloadHandle` alternative
  indices for isometry, dense-projector, and projector handles from their types
  with a source-private Boost.MP11 helper. Compile-time assertions prove that
  each requested handle is present in the variant.
- No allocator-limit test hook was added: the concrete vector maximum is not a
  meaningfully reachable deterministic seam, while the existing injected-limit
  cases continue to cover the observable minimum-limit behavior.

### Follow-up verification

```text
cmake --build out/build/clion-clang-debug \
  --target unit_tests_quest_executor --parallel 4
```

Result: exit 0; the focused executor target rebuilt and linked.

```text
./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_quest_executor \
  "[scratch]"
```

Result: exit 0; 1,018 assertions in 27 test cases.

```text
ctest --test-dir out/build/clion-clang-debug --output-on-failure \
  -R '^unittests\.quest_executor\.scratch\.'
ctest --test-dir out/build/clion-clang-debug --output-on-failure \
  -R '^unittests\.quest_executor\.(lowering|resources|cache)\.'
```

Result: exit 0; scratch passed 27/27 and the prior
lowering/resource/cache group passed 51/51.

```text
/opt/homebrew/opt/llvm/bin/clang-format --dry-run --Werror \
  <all Task 13 changed C++ files>
git diff --check
```

Result: exit 0; no formatting diagnostics or whitespace errors.
