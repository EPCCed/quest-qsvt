# Task 11 implementation brief

Base: use the independently reviewed Task 10 completion commit recorded in
`.superpowers/sdd/progress.md` immediately before dispatch.

Authority:

- `docs/superpowers/specs/2026-07-16-deterministic-typed-dag-design.md`
- Task 11 in `docs/superpowers/plans/2026-07-16-deterministic-typed-dag.md`
- the pinned QuEST checkout at revision
  `187e93669f4fd25e76d307fbb5980d3f40626df8`

Implement only the source-private native adapter seam and move-only dense and
diagonal RAII owners. Task 12 adds production payload compilation and caches;
Task 13 adds structured scratch; Task 14 first publishes the completed executor.
Do not install a header, add an executor alias/export name, expose a partial
public class, or begin cache/scratch/execution work.

## Required files and boundary

Create:

- `src/qsvt_tools/src/backend/quest/detail/native_api.hpp`
- `src/qsvt_tools/src/backend/quest/detail/native_resource.hpp`
- `src/qsvt_tools/src/backend/quest/native_api.cpp`
- `test/qsvt_tools/quest_executor_resource_tests.cpp`
- `test/qsvt_tools/support/failing_native_api.hpp`

Modify only:

- `src/qsvt_tools/CMakeLists.txt`
- `test/qsvt_tools/CMakeLists.txt`

Keep every production file private to `qsvt_quest_executor`; do not add it to an
installed file set. Keep the fake header private to the test target. Do not
modify the copied `CMakeUserPresets.json`, except to preserve the already-audited
fresh QuEST prefix if Task 10 left that ignored local setting in place.

## Exact source-private error value

Define this allocation-free value in `native_api.hpp`:

```cpp
enum class NativeErrorCode : std::uint8_t {
  environment_inactive,
  operation_failed,
};

enum class NativeOperation : std::uint8_t {
  create,
  write,
  sync,
  apply,
};

enum class NativeResourceKind : std::uint8_t {
  none,
  dense,
  diagonal,
};

struct NativeError {
  NativeErrorCode code{};
  NativeOperation operation{};
  NativeResourceKind resource{};
  std::optional<std::size_t> attempt_ordinal{};
  auto operator==(NativeError const&) const -> bool = default;
};
```

`operation_failed` is emitted only by the injected fake. It stays on internal
fake-worker results through Task 14 and never becomes a public recoverable
native-failure code. `NativeOperation::apply` is reserved for Task 14; Task 11
does not add application APIs.

The only real-path error in this type is:

```cpp
NativeError{
    NativeErrorCode::environment_inactive,
    NativeOperation::create,
    NativeResourceKind::dense, // or diagonal
    std::nullopt};
```

The owner factory returns it before invoking native creation.

## Exact adapter and concept contract

`QuestNativeApi` defines distinct aliases `CompMatrix = CompMatr` and
`DiagMatrix = DiagMatr`, plus these exact method families:

```cpp
[[nodiscard]] auto environment_active() const noexcept -> bool;

[[nodiscard]] auto create_comp_matrix(std::uint32_t)
    -> std::expected<CompMatrix, NativeError>;
[[nodiscard]] auto write_comp(
    CompMatrix&, std::size_t row, std::size_t column, qcomp)
    -> std::expected<void, NativeError>;
[[nodiscard]] auto sync_comp(CompMatrix&)
    -> std::expected<void, NativeError>;
auto destroy_comp(CompMatrix&) noexcept -> void;

[[nodiscard]] auto create_diag_matrix(std::uint32_t)
    -> std::expected<DiagMatrix, NativeError>;
[[nodiscard]] auto write_diag(DiagMatrix&, std::size_t index, qcomp)
    -> std::expected<void, NativeError>;
[[nodiscard]] auto sync_diag(DiagMatrix&)
    -> std::expected<void, NativeError>;
auto destroy_diag(DiagMatrix&) noexcept -> void;
```

The concepts require every exact `std::expected` return above and require:

```cpp
{ const_api.environment_active() } noexcept -> std::same_as<bool>;
{ api.destroy_comp(matrix) } noexcept -> std::same_as<void>;
{ api.destroy_diag(matrix) } noexcept -> std::same_as<void>;
```

The corresponding `requires` parameter list contains `Api const& const_api`;
the concept must reject an adapter which offers only a non-const environment
query.

They also require each raw handle type to be nothrow move constructible,
nothrow move assignable, and nothrow destructible. Add compile-time assertions
that both `QuestNativeApi` and the fake satisfy their dense/diagonal concepts.

`QuestNativeApi` wraps only pinned QuEST calls. It never initializes/finalizes
the environment, changes validation, or replaces the error handler. Its native
create/write/sync functions return success after their QuEST call or direct
write returns normally. They never emit `operation_failed`, and they do not
catch/translate QuEST's default process exit or a caller-installed foreign
exception. The `std::expected` shape exists to inject failures through the fake.

Before narrowing `std::uint32_t` to QuEST `int`, the caller has proven
`qubits <= static_cast<std::uint32_t>(INT_MAX)`. Document this internal
precondition and place `assert(std::in_range<int>(qubits))` immediately before
the cast; do not turn an unchecked narrowing into a native call. Task 14 maps an
oversized arity to the project's `size_overflow` before this adapter is invoked.

## Exact owner and lifetime contract

Implement `UniqueNativeCompMatr<Api>` and `UniqueNativeDiagMatr<Api>` as strong,
non-interchangeable class templates. Each stores:

- a non-owning `Api*`;
- a disengageable raw handle, preferably `std::optional<Handle>`.

Each owner has a private no-throw adopting constructor, deleted copy operations,
explicitly `noexcept` move operations and destructor, mutable `get()`, and no
raw ownership-release API.

Binding preconditions:

- the exact API object used by `create()` remains at a stable address and
  outlives every owner bound to it;
- after successful native creation, the real QuEST environment remains active
  continuously until the last owner is destroyed;
- creation, write, sync, owner movement, destruction, environment finalization,
  validation changes, and error-handler changes are externally synchronized;
- an engaged raw handle remains valid and uncorrupted.

`create()` checks `environment_active()` before calling `api.create_*()`. On
success it establishes ownership without another potentially throwing move.
On an API error it returns the error without publishing an owner.

Move construction transfers both API pointer and handle and disengages the
source. Move assignment:

1. guards self-move;
2. destroys the destination's current handle through its current API;
3. transfers the source API pointer and handle;
4. disengages the source.

This ordering must work for two different fake API instances. Moved-from
destruction is empty. An engaged destructor always calls the matching
`destroy_*`; it never silently leaks because `environment_active()` became
false. Violating the active-environment/API-lifetime/valid-handle precondition
follows QuEST's fatal boundary, and a foreign exception escaping destruction
terminates at the `noexcept` boundary.

An individual owner guarantees exact-once teardown only. Global or table-level
reverse destruction belongs to owner-bearing aggregates in Tasks 12-14. Do not
add global interleaved-order tracking to Task 11.

## Fake API contract

Use distinct strong structs for dense and diagonal fake handles, never aliases
of the same integer type. The fake owns deterministic state containing:

- one global ordinal over attempted fallible create/write/sync operations;
- an optional configured failure ordinal;
- typed operation/resource/id records;
- successful create, destroy, and live counts per resource kind;
- fake matrix values indexed by strong handle id.

At the configured ordinal, return:

```cpp
NativeError{
    NativeErrorCode::operation_failed,
    attempted_operation,
    resource_kind,
    attempt_ordinal};
```

Failed create is not counted as a successful create and creates no live handle.
Write and sync failures leave their already-created handle live for its RAII
owner to destroy. `destroy_comp()` and `destroy_diag()` are exactly `void
noexcept`, cannot be configured to fail, and perform no allocation. Use
fixed-capacity arrays/counters for destruction traces rather than an unbounded
`std::vector::push_back()` inside a `noexcept` path.

## Test-first sequence

1. Add RED compile-time assertions for the exact enums/fields, concepts,
   expected return types, deleted copies, noexcept owner moves/destructors, and
   dense/diagonal non-constructibility and non-assignability.
2. Add RED create-failure tests for both resource kinds: no owner, no successful
   create, no destroy, and zero live handles.
3. Add a clearly test-only transaction in the resource test which creates one
   owner, writes every matrix element, synchronizes, and returns the completed
   owner. Sweep every create/write/sync failure ordinal for dense and diagonal
   transactions. Each failure returns no owner, balances every successful
   create with exactly one destroy, and ends with zero live handles.
4. Add RED move tests: construction, same-API assignment, cross-API assignment,
   self-move, moved-from destruction, and destination destruction before source
   adoption. Assert exact API/kind/id routing and exact-once destruction.
5. Add a real-adapter smoke which creates, writes, synchronizes, and destroys
   one two-dimensional dense and one diagonal resource while the test runner's
   QuEST environment is active.
6. Implement the minimal generic owners and real adapter after all tests are
   red. Do not implement production payload compilation; Task 12 repeats the
   failure sweep against `NativeMatrixCache::get_or_compile()` and verifies the
   source payload remains unchanged.

## Test runner and CMake

Keep the `unit_tests_quest_executor` build target. Link it to the existing
`quest_test_runner` instead of `Catch2::Catch2WithMain`; this supplies one active
QuEST environment per discovered-test process and finalizes only after test
locals, including every owner, are destroyed.

All Task 10 lowering cases already carry `[quest_executor][lowering]`. Tag every
new case `[quest_executor][resources]`. Register two filtered discovery calls on
the same executable:

- `TEST_SPEC "[lowering]"` with prefix
  `unittests.quest_executor.lowering.`;
- `TEST_SPEC "[resources]"` with prefix
  `unittests.quest_executor.resources.`.

Do not retain an unfiltered discovery call which duplicates both groups. The
resource verification regex below must select only resource tests.

## Verification

Run at minimum:

```bash
cmake --build out/build/clion-clang-debug \
  --target unit_tests_quest_executor --parallel 4
ctest --test-dir out/build/clion-clang-debug --output-on-failure \
  -R '^unittests\.quest_executor\.resources'
git diff --check
```

Also run the lowering group after the test-runner/discovery change, compile the
private source headers through both real and fake concept assertions, run the
changed-file formatter/checker, and verify CTest lists each lowering/resource
case exactly once. Report RED evidence, assertion/test counts, the real smoke,
and any deviation before claiming completion.

Commit only the tracked Task 11 implementation/test/CMake files as:

`feat(executor): own QuEST native resources with RAII`

Never stage `.superpowers/` or the ignored copied preset.
