# Task 14B implementation report

## Outcome

Implemented Slice 14B as a source-private, one-pass lowered-program validation
transaction. A move-only, nonforgeable, non-owning
`ValidatedLoweredProgram` capability is created only after structural and
payload evidence succeeds. Native-cache and structured-scratch planners now
accept only that capability, and the private orchestration seam proves that
validation precedes both planners and that the planners run once in
native-then-scratch order.

The slice is committed as
`035b2ca45056bb04a1a1c87f6611e901cdd71eaa` with message
`refactor(executor): validate lowered programs once`.

No Slice 14C numerical certification or Slice 14D public executor API was
implemented. The four supplied Slice 14D fixtures remain present, untracked,
and unchanged. This report and the rest of `.superpowers/` also remain
untracked.

## Files in the Slice 14B commit

Created:

- `src/qsvt_tools/src/backend/quest/detail/planning.hpp`
- `src/qsvt_tools/src/backend/quest/detail/validation.hpp`
- `src/qsvt_tools/src/backend/quest/planning.cpp`
- `src/qsvt_tools/src/backend/quest/validation.cpp`
- `test/qsvt_tools/quest_executor_validation_tests.cpp`

Modified:

- `src/qsvt_tools/CMakeLists.txt`
- `src/qsvt_tools/src/backend/quest/detail/native_cache.hpp`
- `src/qsvt_tools/src/backend/quest/detail/structured_scratch.hpp`
- `src/qsvt_tools/src/backend/quest/native_cache.cpp`
- `src/qsvt_tools/src/backend/quest/structured_scratch.cpp`
- `test/qsvt_tools/CMakeLists.txt`
- `test/qsvt_tools/quest_executor_cache_tests.cpp`
- `test/qsvt_tools/quest_executor_lowering_tests.cpp`
- `test/qsvt_tools/quest_executor_scratch_tests.cpp`

## Test-first evidence

The Slice 14B validation source and its unique
`[quest_executor_validation]` discovery were registered before production
implementation. The first focused build was:

```text
cmake --build out/build/clion-clang-debug \
  --target unit_tests_quest_executor --parallel 4
```

RED result: compilation failed with
`fatal error: 'backend/quest/detail/planning.hpp' file not found`, proving that
the absent capability/planning API—not an undiscovered test—was the failure.

The cache compilation contract received a second focused RED before the old
cache classifier was removed:

```text
./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_quest_executor \
  '[quest_executor][cache][classification][failure]'
```

RED result: a null typed handle reached the old cache-local identity helper and
aborted at its nonnull assertion. After dense and diagonal compilation were
routed through the shared null-safe classifier, the same test passed eight
assertions and made no native API attempt.

During GREEN, migrating both planners to the capability intentionally exposed
the remaining raw-planner test call sites at compile time. Those fixtures were
updated to validate first; no compatibility raw overload was retained.

Final precedence review added a regression in which both orientation and the
target slice were invalid. It initially failed two assertions because
orientation masked the mandated slice check. Moving orientation admission
after all four checked slices made the slice evidence win while retaining a
typed ordinal issue once the slices are valid.

## Implementation notes

- `checked_instruction()` is the single checked slice accessor. It checks the
  logical index and registry ordinal, then target/control/scalar/payload slices
  in order before orientation. It creates no subspan until each corresponding
  slice passes checked offset-plus-count arithmetic and the QuEST `int` count
  boundary.
- A dispatch table generated directly from `gates::gate_registry` validates
  all 22 gates. It enforces operand shape, finite scalars, qubit narrowing and
  register bounds, target/control uniqueness and disjointness, payload type,
  identity, dimensions, Pauli masks, and captured numeric fingerprints in the
  specified precedence. Finite axis values pass structural admission; axis
  normalization belongs to the later numerical-proof boundary.
- Projector validation delegates to Task 13's `decode_projector()` and maps its
  structured evidence back to the logical instruction without duplicating
  projector classification or dimension rules.
- `validate_lowered_program()` visits instructions in logical order, then
  completes an ascending payload-bank scan. Referenced failures retain their
  instruction; a referenced fingerprint mismatch uses
  `InstructionField::coefficient`. Unreferenced failures retain typed payload
  index and alternative evidence.
- `classify_native_request()` is allocation-free and null-safe for every
  payload alternative. Only unitary and diagonal handles produce native
  requests. Validation, native-cache planning, and concrete cache
  compilation/key binding all use this one classifier; the Task 12 classifier
  and duplicate payload-identity helper were removed.
- `ValidatedLoweredProgram` cannot be default-constructed, copied, assigned, or
  forged from a raw program. Its nothrow move transfers the stable program
  lease and deauthorizes the source token. The private orchestration result
  owns the capability while the two plans are consumed synchronously.
- Invalid admission invokes neither planner. Valid admission invokes the
  native-cache planner exactly once and then the structured-scratch planner
  exactly once. Tests inject those planner callables directly, rather than
  observing adjacent markers, and cover both planner failure paths.

## Final verification

All commands ran from the deterministic typed-DAG worktree with the copied
`clion-clang-debug` user preset and the local QuEST 4.3-compatible development
installation.

```text
cmake --build out/build/clion-clang-debug \
  --target unit_tests_quest_executor unit_tests_circuit_core \
           public_header_checks --parallel 4
```

Result: exit 0. The only compiler diagnostics were the pre-existing Catch2
`__COUNTER__` C2y-extension warnings in the lowering fixture.

```text
./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_quest_executor \
  '[quest_executor_validation]'
```

Result: exit 0; 86 assertions in 7 test cases.

```text
./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_quest_executor
./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_circuit_core
```

Result: exit 0; executor passed 2,660 assertions in 86 cases and circuit core
passed 1,945 assertions in 97 cases.

```text
ctest --test-dir out/build/clion-clang-debug --output-on-failure \
  -R '^unittests\.quest_executor\.(validation|lowering|cache|scratch)\.'
```

Result: exit 0; 63/63 discovered tests passed.

```text
cmake --build out/build/clion-clang-debug --target qsp_oracle_validate
clang-format --dry-run --Werror <all changed C++ files>
git diff --check
```

Result: all commands exited 0. Oracle validation created only its usual Python
bytecode cache, which was removed afterward.

## Self-review and concerns

- Rechecked the implementation against the Slice 14B precedence, complete
  payload-bank scan, capability lifetime, shared-classifier, projector-reuse,
  and planner-order requirements.
- Confirmed there is no raw `LoweredProgram` planner overload and no independent
  native-cache payload-identity/classification path.
- Confirmed the commit scope excludes `.superpowers/`, generated bytecode, and
  all four pre-existing Slice 14D fixtures.
- The initial implementation was subsequently subjected to the review-fix pass
  recorded below; its findings supersede this initial self-review.

## Review-fix pass

The follow-up review fixed four concrete contract gaps:

- Pauli validation now derives the actual target-count and target-index domain
  from `sizeof(PAULI_MASK_TYPE) * CHAR_BIT`. Tests admit the last index and the
  full mask width for both Pauli gate forms, reject the next index/count, and
  retain payload-before-mask precedence.
- Validation is now a stable, non-owning lease over an lvalue
  `LoweredProgram`. Rvalue admission/planning is deleted. The transfer-only
  token carries a generation, its move deauthorizes the source, and program
  copy/move/assignment/destruction asserts that no live lease exists.
- Instruction validation is a closed trait registry generated from one table
  and proven at compile time to be complete, unique, and exactly ordered like
  `gates::gate_registry`. No default payload-validation fallback remains.
- The complete structural stage and two-defect precedence matrices, nested
  projector failures, and projector overflow evidence are exercised. The old
  planner-stage observer was replaced by injected native-cache and scratch
  planner functions, proving invocation count, order, short-circuiting, and
  exact result/error propagation through the actual call seam.

Test-first RED evidence for this pass:

- Pauli index 64 and target count 65 were initially accepted; the focused
  boundary test failed exactly those two assertions.
- Rvalue validation/planning initially satisfied six forbidden compile-time
  expressions, and the requested lease probe did not exist.
- A finite non-unit axis was initially rejected, and the closed validation
  registry/coverage names were initially absent at compile time.
- The planner-injection test initially failed to compile because
  `ProgramPlannerFunctions` did not exist; after replacement, tests exercise
  the real injected callables rather than side-band observations.

Final review-fix verification:

```text
cmake --build out/build/clion-clang-debug \
  --target unit_tests_quest_executor unit_tests_circuit_core \
           public_header_checks --parallel 4
```

Result: exit 0 (`ninja: no work to do` on the final fresh invocation).

```text
./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_quest_executor \
  '[quest_executor_validation]'
./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_quest_executor \
  '[quest_executor][scratch][coordinate][emit]'
./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_quest_executor
./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_circuit_core
```

Result: exit 0 throughout. Validation passed 405 assertions in 16 cases; the
lease-scope regression passed 39 assertions in one case; the complete executor
passed 2,979 assertions in 95 cases; circuit core passed 1,945 assertions in 97
cases.

```text
ctest --test-dir out/build/clion-clang-debug --output-on-failure \
  -R '^unittests\.quest_executor\.(validation|lowering|cache|scratch)\.'
cmake --build out/build/clion-clang-debug --target qsp_oracle_validate
clang-format --dry-run --Werror <all review-fix C++ files>
git diff --check
```

Result: exit 0 throughout; 72/72 discovered tests passed. Oracle validation's
generated `test/data/__pycache__` directory was removed afterward.

The review-fix pass is committed as
`3b88e58f607b891b11d8d5d16c775483bad0129d` with message
`fix(executor): enforce validated program invariants`.
