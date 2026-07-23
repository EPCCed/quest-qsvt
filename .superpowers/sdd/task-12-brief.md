# Task 12 implementation brief

Base: `fb299cf`, plus the reviewed Task 12 documentation clarification which
must be committed before dispatching implementation.

Authority:

- `docs/superpowers/specs/2026-07-16-deterministic-typed-dag-design.md`
- Task 12 in `docs/superpowers/plans/2026-07-16-deterministic-typed-dag.md`
- Task 10 lowering in `src/qsvt_tools/src/backend/quest/detail/`
- Task 11 native API/owners and fake support
- pinned QuEST revision `187e93669f4fd25e76d307fbb5980d3f40626df8`

Implement only source-private persistent dense/diagonal payload compilation,
identity/orientation caching, and its focused tests. Task 13 owns structured
scratch. Task 14 first publishes the executor and builds the parallel native
resource table. Do not install a header, export an executor target alias, apply
gates, or begin scratch/public executor work.

## Files

Create:

- `src/qsvt_tools/src/backend/quest/detail/native_cache.hpp`
- `src/qsvt_tools/src/backend/quest/native_cache.cpp`
- `test/qsvt_tools/quest_executor_cache_tests.cpp`

Modify only as required:

- `src/qsvt_tools/CMakeLists.txt`
- `test/qsvt_tools/CMakeLists.txt`
- `test/qsvt_tools/support/failing_native_api.hpp` for additional read-only
  cache-test accessors

Keep production cache files private to `qsvt_quest_executor`. Generic template
definitions used by the fake must be visible in the private header;
`native_cache.cpp` may contain real-adapter instantiation or non-template
helpers.

## Exact cache contract

Implement the exact `NativeCacheBank`, `NativeCacheIssueCode`,
`NativeCacheIssue`, `NativeCacheError`, `NativeCachePlan`,
`SaturatingSize`, `saturating_add()`, `plan_native_cache()`,
`NativeMatrixCacheStats`, representation/key/ref, private strong-index, and
`NativeMatrixCache` declarations from the tracked Task 12 plan.

`plan_native_cache(LoweredProgram const&) noexcept` is pure and allocation-free.
Scan the payload bank once, count only `UnitaryHandle` as dense and
`DiagonalHandle` as diagonal, ignore every other alternative, preserve
occurrence multiplicity, and never identity-deduplicate. Task 14 reuses this
function; it must not duplicate payload classification or counts.

Use this exact issue precedence before reserve or native creation:

1. dense entry limit;
2. diagonal entry limit;
3. checked lookup sum and conservative `UINT32_MAX` total-entry limit;
4. dense vector `max_size()`;
5. diagonal vector `max_size()`;
6. lookup vector `max_size()`;
7. reserve dense, diagonal, then lookup.

Allow at most `UINT32_MAX` entries and issue indices
`0..UINT32_MAX-1`. Entry evidence is
`{size_overflow, bank, 0, requested, UINT32_MAX}`. Lookup evidence is
`{size_overflow, lookup, dense_entries, diagonal_entries, UINT32_MAX}`, using
`SIZE_MAX` as capacity on a true lower `size_t` addition limit. Vector evidence
is `{size_overflow, bank, 0, requested, vector.max_size()}`. Do not translate
ordinary `bad_alloc`.

Provide a source-private injected limit/probe seam which calls the same
production validation helpers with synthetic entry, dense-max-size,
diagonal-max-size, lookup-max-size, next-index, and native-arity limits. Use it
only for branches that cannot be reached safely with real multi-billion-entry
allocations. Production passes `UINT32_MAX`, each actual vector's `max_size()`,
and `INT_MAX`; tests must not reimplement the precedence or evidence logic.

Store logical plan capacities separately from vector capacity. The cache owns
one stable non-owning `Api*`, is non-copyable, nothrow move-constructible, and
not move-assignable. A moved-from cache has empty owner tables. Its destructor
uses explicit `pop_back()` loops per table; do not rely on vector destruction
order and do not impose a global dense/diagonal interleaving order.

Indices are private/factory-issued, non-default, and representation-strong.
`dense_at()` and `diagonal_at()` require an index from the same live cache and
defensively assert its table bound. They remain `noexcept` reference accessors.

The cache key is exactly payload pointer identity, native representation, and
orientation. It retains no strong handle and performs no content hashing.
Tests keep handles alive; Task 14 must declare `LoweredProgram` before cache so
its strong handles outlive cache keys.

## Exact hit/miss transaction

For each overload:

1. Form the identity/representation/orientation key.
2. Search the flat lookup with an STL/ranges algorithm.
3. On hit, saturating-increment only `native_matrix_cache_hits` and return the
   existing index. Do this before miss-capacity checks.
4. On miss, check the selected logical owner table, then logical lookup
   capacity. The first failure is exactly
   `{plan_exhausted, bank, current, 1, logical_capacity}` and precedes any
   native call.
5. Defensively reject a next index outside the conservative range as
   `{size_overflow, selected_bank, current, 1, UINT32_MAX}`.
6. Compute the power-of-two arity and logical native element bytes without an
   unchecked narrowing. Before owner creation reject `arity > INT_MAX` as
   `{size_overflow, selected_bank, arity, 0, INT_MAX}`.
7. Create one local Task 11 RAII owner.
8. Stream every payload element through `write_*()` and short-circuit on the
   first error. Forward dense uses `(row,column)`; adjoint dense uses
   `conj(payload(column,row))`; forward diagonal uses the element; adjoint
   diagonal uses its conjugate. Do not materialize an Eigen adjoint or copy.
9. Synchronize the local owner.
10. Create the private index from the checked current table size.
11. Move the owner into its already-reserved representation table.
12. Append the already-reserved key/index lookup entry.
13. Commit every compilation/resource/byte/peak/live/overflow statistic through
    `saturating_add()`.
14. Return the index.

No expected failure may occur after publication begins. Create/write/sync
failure publishes no owner, lookup entry, index, or statistic. The local owner
performs exact cleanup and the source payload remains byte-for-byte unchanged.

Statically assert nothrow movement of the owners and nothrow
construction/movement of keys, indices, the resource variant, and lookup
entries. Immediately before publication assert spare reserved capacity in both
the selected owner table and lookup vector. The publication region contains no
allocation or user-defined throwing operation.

Every additive stat update uses the one source-private constexpr
`saturating_add()` helper. Saturate to `SIZE_MAX`, OR its overflow result into
cache stats, and leave unaffected fields exact. Peak is the maximum of its old
value and newly committed saturated resident bytes. Successful persistent
resources are monotonic, so peak equals final resident cache bytes after
successful preparation. Failed local resources publish no stats and failed
preparation later publishes no `PreparedCircuit`.

Task 14 maps genuine cache `size_overflow` to public `size_overflow`.
Production-unreachable `plan_exhausted` is an internal planner invariant and is
defensively mapped to `lowering_failed` with typed fixed detail, never to a user
size error. `NativeError` mapping remains as already bound.

## Test-first sequence

1. Add RED static contract checks for all exact types/fields, error variant,
   private non-default indices, cross-representation rejection, cache
   non-copyability, nothrow move construction, deleted move assignment, and all
   nothrow publication prerequisites.
2. Test the real planner on mixed lowered payload alternatives and its shared
   count-finalization seam at each boundary. Assert exact dense, diagonal,
   lookup-sum/total, dense-max-size, diagonal-max-size, and lookup-max-size
   precedence/evidence before reserve or fake-native attempts. Drive otherwise
   unreachable vector/count boundaries through the injected production-helper
   probe, never through enormous real allocations.
3. Test selected-table `plan_exhausted` before lookup exhaustion, hit-before-
   capacity behavior, and defensive next-index/`INT_MAX` arity evidence.
4. Directly boundary-test `saturating_add()` at zero, exact limit, and one-past
   limit; prove every additive stats path uses it.
5. Add RED asymmetric complex dense tests: same handle forward twice and
   adjoint twice gives two compilations and two hits; fake values match forward
   and transpose-conjugated references element by element.
6. Repeat for one complex diagonal handle and elementwise conjugation.
7. Prove independently created equal-valued dense and diagonal payloads compile
   separately.
8. Repeat sharing across two imported frozen segments and prove one identity
   survives Task 10 lowering.
9. Snapshot stats across a hit: only hit count changes; bytes, matrix counts,
   peak, and live handles do not. Prove strong indices cannot address the other
   table.
10. Sweep every create/write/sync ordinal against production
   `get_or_compile()` for dense and diagonal matrices. Require exact nested
   `NativeError`, no cache/stat publication, exact cleanup, zero final live
   handles, and byte-identical source payload storage.
11. Compile several resources of both kinds, inject a later failure, and verify
   descending destruction IDs separately per representation. Do not compare a
   global interleaved sequence.
12. Add a real QuEST smoke compiling forward and adjoint dense and diagonal
    payloads through `NativeMatrixCache<QuestNativeApi>`, inspect native CPU
    elements exactly, and destroy the cache before test exit.
13. Implement only after the focused tests are red.

Tag every new case `[quest_executor][cache]`. Add one filtered discovery call:

- `TEST_SPEC "[cache]"`
- prefix `unittests.quest_executor.cache.`

Keep the existing lowering and resource filters, and do not add an unfiltered
duplicate discovery.

## Verification

Run at minimum:

```bash
cmake --build out/build/clion-clang-debug \
  --target unit_tests_quest_executor --parallel 4
ctest --test-dir out/build/clion-clang-debug --output-on-failure \
  -R '^unittests\.quest_executor\.cache'
ctest --test-dir out/build/clion-clang-debug --output-on-failure \
  -R '^unittests\.quest_executor\.(lowering|resources)'
git diff --check
```

Also run the direct test executable, the changed-file formatter/checker, verify
CTest lists every lowering/resource/cache case exactly once, and confirm no
cache header entered an installed file set.

After root and independent review approve, commit only tracked Task 12 files as:

`feat(executor): cache native matrices by payload orientation`

Never stage `.superpowers/` or the ignored copied preset.
