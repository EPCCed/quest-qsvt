# Task 13 implementation brief

Base: start from the reviewed Task 12 implementation commit recorded in
`.superpowers/sdd/progress.md`. Do not implement Task 13 against documentation-
only base `8dda842` while Task 12 source work is still in flight.

Authority:

- `docs/superpowers/specs/2026-07-16-deterministic-typed-dag-design.md`
- Task 13 and the Task 14 integration notes in
  `docs/superpowers/plans/2026-07-16-deterministic-typed-dag.md`
- Task 10 `LoweredProgram`
- Task 11 `NativeCompMatrApi`, `QuestNativeApi`, `NativeError`, and
  `UniqueNativeCompMatr`
- Task 12 native cache and its stable-API/reservation contract

Implement test-first. Keep every Task 13 production declaration source-private
to `qsvt_quest_executor`. Do not install a header, publish the executor API,
apply a full lowered program, or begin Task 14.

## Files

Create:

- `src/qsvt_tools/src/backend/quest/detail/structured_scratch.hpp`
- `src/qsvt_tools/src/backend/quest/structured_scratch.cpp`
- `test/qsvt_tools/quest_executor_scratch_tests.cpp`

Modify only as required:

- `src/qsvt_tools/include/gates/traits.hpp`
- `test/qsvt_tools/gate_registry_tests.cpp`
- `test/qsvt_tools/recording_backend_tests.cpp`
- `src/qsvt_tools/src/backend/quest/detail/native_api.hpp`
- `src/qsvt_tools/src/backend/quest/native_api.cpp`
- `src/qsvt_tools/CMakeLists.txt`
- `test/qsvt_tools/CMakeLists.txt`
- `test/qsvt_tools/support/failing_native_api.hpp` for read-only scratch/fault
  observations

## Exact plan and error boundary

Implement the tracked `ScratchIssueCode`, `ScratchField`, `ScratchIssue`,
`ScratchError`, `ScratchPlan`, `ScratchLimits`, `plan_structured_scratch()`, and
`validate_scratch_plan()` declarations exactly. `ScratchError` is
`variant<NativeError, ScratchIssue>`: do not overload fake-native errors with
size or planner-invariant meaning.

Implement the tracked `ProjectorTransform`, `ProjectorView`, `ProjectorMatrixView`,
`DecodedStructuredProjector`, `DecodedCoordinateProjector`, `DecodedProjector`,
`ProjectorCoefficients`, `CoordinateProjectorValues`,
`projector_coefficients()`, `coordinate_projector_values()`, and production/injected
`decode_projector()` declarations exactly. This is the
one allocation-free checked decoder used by the planner, Task 14 validation,
refill, and coordinate emission. No caller duplicates its slice,
classification, identity, dimension, or evidence rules.

Decoder order is exact: instruction/ordinal/slices; scalar shape; nonzero and
native arity; `2^q`; nonnull outer `ProjectorHandle`; outer alternative and
payload count; then, for structured projectors, `4^q` and element bytes before
touching the nested handle, followed by correct nonnull nested variant, pointer
identity equal to the outer projector's nested handle, and isometry/dense rows
equal to `2^q`. Coordinate decoding instead checks dimension, basis range and
uniqueness, every Qubit/count narrowing, and checked
`outer_controls + arity - 1`. Arity/exponent failure takes precedence over
nested identity or row mismatch once the outer alternative is known. Never
shift, dereference, or inspect rows before its prerequisite succeeds.

The pure planner scans logical projector instructions only through this
decoder. Only structured results contribute arities; coordinate results
contribute the maximum control capacity. Range-sort/deduplicate structured
arities, then check resident bytes, entry count, requested vector limits, and
requested workspace bytes. Task 14 may revisit instructions only through the
decoder and never recomputes this plan.

A directly supplied plan skips scan/canonicalization: reject zero, duplicate,
or descending arities in input order first, then run steps 3-5 on the proven
ascending sequence.

After host reserve/resize, check and record actual entry/control/state
capacities through the same byte helpers before the first native create.

Preserve the field/arity/current/append/capacity evidence in the tracked docs.
Malformed lowered state and noncanonical supplied plans are
`plan_inconsistent`; representability/capacity failures are `size_overflow`.
Do not translate `std::bad_alloc`.

The planner alone canonicalizes discovered arities. Pool and workspace
factories call `validate_scratch_plan()` before reserve, resize, or native
creation. Empty arities are canonical. Reject zero, duplicate, or descending
supplied arities; never repair them. Re-run all relevant arithmetic and buffer
checks. Task 14 later maps size to public `size_overflow` and inconsistency to
`lowering_failed` from typed evidence.

`ScratchLimits` has distinct requested-control, requested-state,
requested-workspace, entry-capacity, actual-control, actual-state, and
actual-workspace byte limits. Production and injected
decoder/planner/validator/factory overloads invoke the same private paths. The
per-vector fields make control and state failure branches independently
testable even when their allocators choose equal capacities. Cover otherwise
impractical native, `2^q`, `4^q`,
`numeric_limits<size_t>::digits`, element, resident, vector, and workspace
boundaries without enormous allocations. Assert the compact exact evidence
table in the tracked design rather than inventing alternate tuples.

## Structured generator and pool

Implement the exact `structured_element()`, `StructuredScratchStats`,
`ScratchUseStats`, and `StructuredScratchPool<Api>` contracts.

`structured_element()` accepts only a `DecodedStructuredProjector`. Its
preconditions are a decoded view borrowed from the same still-live
`LoweredProgram` and `row,column < dimension`; the decoder already proved
nested identity, `2^q`, `4^q`, element bytes, and row count. It performs no
repeat validation or unchecked exponentiation. It is allocation-free and
shared by preparation validation and refill:

- decode computes the affine projector coefficients once per request;
- the structured decoded type retains no raw phase; it retains named
  projector-access orientation plus stored coefficients, so the element loop
  performs no `exp()` and never infers access direction from a phase;
- phase computes one forward stored-double coefficient pair; the adjoint pair
  is obtained only by exact componentwise `std::conj`, never by evaluating a
  signed exponential again;
- direct phase is `a I+bP`; adjoint phase is exactly
  `conj(a) I+conj(b)P^dagger` for those stored coefficients;
- reflection coefficients are always `{-1,2}`, but reflection access is still
  oriented;
- define stored `projector_element(row,column)` from dense `P` directly or as
  `sum_k V(row,k)*conj(V(column,k))` for an isometry;
- forward access uses that stored element and adjoint access uses exactly
  `conj(projector_element(column,row))`, with no Eigen product/adjoint result.

Change `gate_traits<ProjectorReflection>` to `oriented_adjoint_rule` and update
the registry/recording tests in this slice. Ideal reflection is self-adjoint,
but the exact adjoint of a rounded stored/generated matrix needs `P^dagger`.
Coordinate reflection remains numerically equivalent in either orientation.

The pool keeps one stable non-owning `Api*` and one
`UniqueNativeCompMatr<Api>` per canonical arity. It is non-copyable, nothrow
move-constructible, and not move-assignable. Production `prepare()` and
`testing::prepare_scratch_pool(api, plan, limits)` call one atomic private
factory: validate requested limits, reserve the complete entry table, observe
and check actual entry-capacity bytes, then create in ascending arity order.
There is no separately callable reserve phase. Actual-capacity rejection makes
zero native creates. Explicitly `pop_back()` to destroy in reverse storage
order; moved-from destruction is empty.

Pool stats are committed only on successful preparation:

- `allocations`: distinct scratch owners;
- `resident_qcomp_bytes`: checked sum of `4^q*sizeof(qcomp)`;
- `largest_qcomp_bytes`: checked maximum;
- `entry_capacity_bytes`: actual post-reserve
  `entries.capacity()*sizeof(ScratchEntry)`, not requested size.

Exclude QuEST row pointers/flags, allocator overhead, device bytes, failed
locals, and temporary plan-vector capacity. Production and injected overloads
observe allocator-selected capacity through that same real factory path.

Each entry owns `content_generation`, `ready_generation`, and `ready`.
`refill_and_sync(program, instruction, stats)` first calls the shared decoder
and finds the existing arity. Reject exhausted generation before mutation.
Immediately before its first write, set `ready=false`, call the sole pinned
`invalidate_comp_unitary()` shim to write unknown `-1`, and advance
`content_generation`, invalidating every old synchronized reference. Overwrite
every element, then synchronize. A write or
sync failure leaves the entry not ready. Only successful sync copies content to
ready generation, sets ready, and returns the tracked
`SynchronizedScratchRef` with stable readiness/generation identities and value.
It never creates, destroys, reserves, resizes, or allocates. A missing arity or
coordinate result is typed `plan_inconsistent`.

Task 14 will zero `ScratchUseStats` once per execution. Increment `refills` only
after all writes succeed and `syncs` only after successful sync. Thus write
failure changes neither count; sync failure changes only refills. A later call
must overwrite every element after a partial failed call.

## Coordinate workspace and emitter

Implement the tracked `CoordinateWorkspaceStats`, `CoordinateWorkspace`,
`make_diag1()`, `CoordinateStep`, `CoordinateSink`, and `emit_coordinate()`
declarations. The emitter accepts only `DecodedCoordinateProjector`.

`CoordinateStep::controls` and `states` are mutable `span<int>` views into the
workspace solely because pinned QuEST 4.3 accepts `int*`. A sink must neither
modify nor retain them; the real adapter passes them directly, with no
`const_cast`.

The workspace owns two `vector<int>` buffers whose logical sizes equal the
plan's exact maximum `outer_controls + arity - 1`. It is non-copyable, nothrow
move-constructible, and not move-assignable. Resize both before any native
creation. Warm checks use logical `size()`, never allocator spare capacity, and
warm emission only overwrites existing slots.

Stats record actual capacities independently:

- `control_capacity = controls.capacity()`;
- `state_capacity = states.capacity()`;
- `capacity_bytes = checked((control_capacity + state_capacity)*sizeof(int))`.

Production `prepare()` and
`testing::prepare_coordinate_workspace(plan, limits)` use one private factory:
validate requested counts and separate control/state/sum byte limits, resize
both vectors, observe each actual capacity, check separate control/state actual
byte limits and the actual sum against `max_actual_workspace_bytes`, then
return. Use this same factory path to prove
capacity, rather than logical size, drives accounting.

The shared decoder completes slices, nonzero arity, dimension `2^q`,
unique/in-range basis indices, and every Qubit/count check before the emitter.
The emitter checks logical workspace fit before the first sink. Use
`targets[0]` as pivot/basis bit zero. Original
outer controls come first in original order with their original states;
`targets[1:]` follow in original order with basis bits `1..q-1`.

`make_diag1(zero,one)` is the only inline-matrix constructor. It must set all
QuEST fields exactly:

- `numQubits = 1`;
- `numElems = 2`;
- `elems[0] = zero`;
- `elems[1] = one`.

Never leave metadata zero-initialized. `DiagMatr1` is an inline value, not a
native owner, and has no create/sync/destroy lifecycle. A `CoordinateStep`
carries that value plus pivot and aligned spans only for the synchronous
callback.

For a phase, compute the direct baseline/relative `qcomp` values once in the decoder and
obtain adjoint values only with `std::conj`; do not retain raw phase/orientation
or call `exp()` in the emitter. Emit baseline
`diag(values.baseline,values.baseline)` and selected relative
`diag(values.relative,1)`/`diag(1,values.relative)`. For reflection both decoded
values are exactly `-1`. Emit selected indices in stored order. Arity one,
empty coordinate set, full coordinate set, and no outer controls are defined.
Empty control spans are for Task 14's uncontrolled `applyDiagMatr1`; nonempty
spans are for pointer/count `applyMultiStateControlledDiagMatr1`.

The sink returns `expected<void,NativeError>`. Stop on the first error and never
invoke a later sink. Task 14 later stops the instruction stream too. This is a
fake-only basic guarantee; do not implement rollback.

Preparation validation in Task 14 reuses `decode_projector()`,
`structured_element()`, and `make_diag1()` without filling/syncing scratch or
allocating an Eigen matrix. Task 13 tests this source-private seam; it does not
implement Task 14.

## Test-first sequence

1. Add RED static tests for every exact type/field, error variant, pool/workspace
   ownership trait, callback result, and real/fake template instantiation.
2. Add mixed/repeated LoweredProgram planner tests and corrupt every structural
   input. Assert structured-only canonical arities, coordinate capacity, exact
   first failure, and zero native attempts.
3. Test every production/injected size boundary and evidence in precedence
   order.
4. Directly supply empty, canonical, zero, duplicate, descending, and
   capacity-invalid plans to both factories. Require typed rejection before any
   reserve/resize/native effect and no silent repair.
5. Test one owner per distinct arity, exact logical qcomp bytes, actual entry
   capacity bytes, injected create cleanup, reverse teardown, and moved-from
   emptiness.
6. Compare the generator and filled fake/real matrices against complex direct
   references for isometry/dense phase/reflection forward and adjoint. Include
   a deliberately non-Hermitian rounded dense projector and prove each adjoint
   matrix is exactly the conjugate transpose of the stored forward generated
   matrix.
7. Sweep every write/sync failure, readiness/content-generation invalidation
   before the first attempted write, ready-generation publication only after
   sync, staged counters, no early returned reference, no refill create/destroy,
   and full overwrite after a poisoned partial fill.
8. Record exact coordinate steps for asymmetric target order, mixed outer
   states, both pivot bits, both orientations, arity one, empty/full sets, and
   reflection. Inspect every `DiagMatr1` metadata field and element.
9. Probe unequal actual vector capacities and byte-limit failures; prove warm
   bounds remain the logical plan size.
10. Fail every sink ordinal and require no later callback.
11. Run a real QuEST scratch-element smoke and coordinate live-register smoke,
    destroying all owners before exit.
12. Implement only after focused tests are red.

Tag every new case `[quest_executor][scratch]`. Add exactly one filtered Catch
discovery with `TEST_SPEC "[scratch]"` and prefix
`unittests.quest_executor.scratch.`. Keep the lowering/resources/cache filters
and add no unfiltered duplicate.

## Verification

Run at minimum:

```bash
cmake --build out/build/clion-clang-debug \
  --target unit_tests_quest_executor --parallel 4
./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_quest_executor \
  "[scratch]"
ctest --test-dir out/build/clion-clang-debug --output-on-failure \
  -R '^unittests\.quest_executor\.scratch\.'
ctest --test-dir out/build/clion-clang-debug --output-on-failure \
  -R '^unittests\.quest_executor\.(lowering|resources|cache)\.'
ctest --test-dir out/build/clion-clang-debug -N \
  -R '^unittests\.quest_executor\.(lowering|resources|cache|scratch)\.'
git diff --check
```

Also run the changed-file formatter/checker, confirm every focused CTest case is
listed exactly once, and confirm no Task 13 header entered an installed file
set. After root and independent review approve, commit only tracked Task 13
files as:

`feat(executor): prepare bounded structured scratch pools`

Never stage `.superpowers/` or the ignored copied preset.
