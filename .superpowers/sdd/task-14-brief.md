### Task 14: Implement cold and prepared execution with explicit failure guarantees

**Files:**
- Create: `src/qsvt_tools/include/backend/quest_executor.hpp`
- Create: `src/qsvt_tools/src/backend/quest/executor.cpp`
- Create: `src/qsvt_tools/src/backend/quest/detail/apply_instruction.hpp`
- Create: `src/qsvt_tools/src/backend/quest/detail/application_traits.hpp`
- Create: `src/qsvt_tools/src/backend/quest/detail/instruction_validation.hpp`
- Create: `src/qsvt_tools/src/backend/quest/detail/numerical_proof.hpp`
- Create: `src/qsvt_tools/src/backend/quest/detail/unitary_certificate.hpp`
- Create: `src/qsvt_tools/src/backend/quest/numerical_proof.cpp`
- Create: `src/qsvt_tools/src/backend/quest/unitary_certificate.cpp`
- Create: `src/qsvt_tools/src/circuit/numeric_environment.hpp`
- Create: `src/qsvt_tools/src/circuit/numeric_environment.cpp`
- Create: `src/qsvt_tools/src/circuit/numeric_bounds.hpp`
- Create: `src/qsvt_tools/src/circuit/numeric_bounds.cpp`
- Create: `test/qsvt_tools/circuit_numeric_environment_tests.cpp`
- Create: `test/qsvt_tools/quest_executor_api_tests.cpp`
- Create: `test/qsvt_tools/quest_executor_execution_tests.cpp`
- Create: `test/qsvt_tools/quest_executor_numerical_tests.cpp`
- Create: `test/qsvt_tools/quest_executor_stats_tests.cpp`
- Create: `test/qsvt_tools/quest_executor_validation_tests.cpp`
- Create: `test/qsvt_tools/quest_executor_public_header_test.cpp`
- Modify: `cmake/CheckQuEST43Api.cmake`
- Create: `cmake/CheckQuESTUnitaryFlagWrites.cmake`
- Modify: `src/qsvt_tools/include/circuit/circuit.hpp`
- Modify: `src/qsvt_tools/include/circuit/errors.hpp`
- Modify: `src/qsvt_tools/include/circuit/payloads.hpp`
- Modify: `src/qsvt_tools/src/circuit/circuit_access.hpp`
- Modify: `src/qsvt_tools/src/circuit/factories.cpp`
- Modify: `src/qsvt_tools/src/circuit/payloads.cpp`
- Modify: `src/qsvt_tools/src/backend/quest/detail/lowering.hpp`
- Modify: `src/qsvt_tools/src/backend/quest/detail/native_api.hpp`
- Modify: `src/qsvt_tools/src/backend/quest/detail/native_cache.hpp`
- Modify: `src/qsvt_tools/src/backend/quest/detail/structured_scratch.hpp`
- Modify: `src/qsvt_tools/src/backend/quest/lowering.cpp`
- Modify: `src/qsvt_tools/src/backend/quest/native_api.cpp`
- Modify: `src/qsvt_tools/src/backend/quest/native_cache.cpp`
- Modify: `src/qsvt_tools/src/backend/quest/structured_scratch.cpp`
- Modify: `test/qsvt_tools/circuit_payload_tests.cpp`
- Modify: `test/qsvt_tools/quest_executor_cache_tests.cpp`
- Modify: `test/qsvt_tools/quest_executor_lowering_tests.cpp`
- Modify: `test/qsvt_tools/quest_executor_scratch_tests.cpp`
- Modify: `src/qsvt_tools/CMakeLists.txt`
- Modify: `test/qsvt_tools/CMakeLists.txt`

Task 14 is the first slice which installs the executor header, publishes
`qsvt_quest_executor` with `EXPORT_NAME executor` and the
`quest_qsvt::quest_executor` alias, and exposes `prepare()`/`execute()`. Every
declared public method is fully defined in this task; there is no staged
`not_implemented` result. The executor header includes `<quest.h>` because it
names `Qureg`, so `qsvt_quest_executor` links `QuEST::QuEST` as a `PUBLIC`
dependency. Publish the executor header in an installable `FILE_SET HEADERS`
now; Task 23 adds the final repository-wide install/export command. Add a
genuinely public-only compile/link executable which sees only the alias target,
not the source-private include directory.

Add the installed backend-neutral `circuit::SemanticCircuitViewV1` to
`circuit/circuit.hpp`. It owns `shared_ptr<void const>`, has no default/public
raw-pointer constructor or unwrapping member, is nothrow copy/move safe, and is
created only by inline `semantic_view_v1(Circuit<Caps> const&)`. Its explicit
move operations copy the shared handle so source and destination both remain
valid, including self-move. A
source-private backend-neutral `SemanticCircuitViewAccessV1` friend recovers
`FrozenGraph const&`; no QuEST type/friend enters `Circuit`. The executor's
inline public templates create this opaque owning view and forward it to
non-template erased workers. Change Task 10 lowering to consume the semantic
view through that accessor rather than `CircuitAccess` or a raw borrow. Remove
the redundant Task 10 macro gate roster: generic `lowering_traits<Gate>` derives
the ordinal from `gates::gate_registry`, which remains the only gate list.

`PreparedCircuit::Impl` owns Task 10's immutable `LoweredProgram`, a finalized
`std::vector<NativeResourceRef>` binding table, Task 12's native cache, Task
13's coordinate workspace and structured scratch pool, captured validation
epsilon and numerical fingerprint, and pre-sized source-private execution
buffers. Its non-owning activity value is:

```cpp
struct PreparationActivity final {
  std::size_t storage_blocks{};
  std::size_t native_matrix_compilations{};
};
```

It never stores the validation capability described below.

Add these exact source-private validation values beside lowering:

```cpp
enum class InstructionField : std::uint8_t {
  ordinal, targets, controls, scalars, payloads, qubit, control_state,
  overlap, matrix_dimension, pauli_mask, coefficient,
};

enum class InstructionIssueCode : std::uint8_t { invalid, size_overflow };

struct InstructionIssue final {
  InstructionIssueCode code{};
  InstructionField field{};
  std::size_t instruction_index{};
  std::array<std::uint64_t, 4> context{};
  std::uint8_t context_size{};
};

enum class PayloadIssueCode : std::uint8_t {
  null_handle,
  numeric_environment_mismatch,
};

struct PayloadIssue final {
  PayloadIssueCode code{};
  std::size_t payload_index{};
  std::size_t alternative{};
  auto operator==(PayloadIssue const&) const -> bool = default;
};

using ProgramIssue = std::variant<InstructionIssue, PayloadIssue>;

struct InstructionView final {
  std::size_t instruction_index{};
  std::reference_wrapper<LoweredInstruction const> instruction;
  std::span<circuit::Qubit const> targets;
  std::span<circuit::Control const> controls;
  std::span<double const> scalars;
  std::span<PreparedPayloadHandle const> payloads;
};

struct NativeRequest final {
  NativeRepresentation representation{};
  PayloadIdentity identity{};
};

using NativeCachePlanError = std::variant<NativeCacheIssue, PayloadIssue>;
using NativeCacheError =
    std::variant<NativeError, NativeCacheIssue, PayloadIssue>;

struct NumericEnvironmentFingerprint;

class ValidatedLoweredProgram final {
 public:
  ValidatedLoweredProgram(ValidatedLoweredProgram const&) = delete;
  ValidatedLoweredProgram(ValidatedLoweredProgram&&) noexcept = default;
  auto operator=(ValidatedLoweredProgram const&)
      -> ValidatedLoweredProgram& = delete;
  auto operator=(ValidatedLoweredProgram&&)
      -> ValidatedLoweredProgram& = delete;
  [[nodiscard]] auto program() const noexcept -> LoweredProgram const&;

 private:
  explicit ValidatedLoweredProgram(LoweredProgram const&) noexcept;
  LoweredProgram const* program_{};
  friend auto validate_lowered_program(
      LoweredProgram const&, NumericEnvironmentFingerprint const&)
      -> std::expected<ValidatedLoweredProgram, ProgramIssue>;
};

[[nodiscard]] auto checked_instruction(
    LoweredProgram const&, std::size_t instruction_index) noexcept
    -> std::expected<InstructionView, InstructionIssue>;
[[nodiscard]] auto classify_native_request(
    PreparedPayloadHandle const&, std::size_t payload_index) noexcept
    -> std::expected<std::optional<NativeRequest>, PayloadIssue>;
[[nodiscard]] auto validate_lowered_program(
    LoweredProgram const&, NumericEnvironmentFingerprint const&)
    -> std::expected<ValidatedLoweredProgram, ProgramIssue>;
[[nodiscard]] auto plan_native_cache(ValidatedLoweredProgram const&) noexcept
    -> std::expected<NativeCachePlan, NativeCachePlanError>;
[[nodiscard]] auto plan_structured_scratch(
    ValidatedLoweredProgram const&)
    -> std::expected<ScratchPlan, ScratchIssue>;
[[nodiscard]] auto prepare_instruction(
    ValidatedLoweredProgram const&, std::size_t instruction_index,
    PreparationContext&)
    -> std::expected<PreparedInstruction, InstructionIssue>;
```

`checked_instruction()` is the sole source-private checked slice accessor. It
validates instruction index, ordinal, and target/control/scalar/payload slices
in that order before subspan, including checked `offset+count` and
`count<=INT_MAX`. A registry-generated trait then validates exact
target/scalar/payload shapes, finite scalars, qubit/count narrowing, target
uniqueness, duplicate/conflicting controls, target/control overlap, payload
alternative/identity and numerical fingerprint, dimensions, and Pauli mask.
The exact per-instruction precedence is: checked slices; trait operand shape;
finite scalars; qubit/count narrowing and register range; target uniqueness;
control uniqueness/conflict; target/control disjointness; payload
nonnull/type/shape; Pauli mask range; and payload-fingerprint compatibility.
Projector work delegates to `decode_projector()`: `plan_inconsistent` becomes
an `InstructionIssueCode::invalid` issue, while `size_overflow` becomes an
`InstructionIssueCode::size_overflow` issue, preserving the logical
instruction plus typed field/context evidence.

`validate_lowered_program()` is the only pass which calls the checked slice and
trait validators and receives the captured fingerprint explicitly. After
instructions in logical order, it scans the complete payload bank in ascending
index order so an unreferenced null handle or numerical-fingerprint mismatch
fails before planning. A referenced null or mismatch retains the earlier
instruction issue and logical index; the mismatch uses
`InstructionField::coefficient`. Only then does it return the move-only, nonforgeable,
non-owning `ValidatedLoweredProgram`. Create the token only after its
`LoweredProgram` has its final address, pass it synchronously by const
reference, never store it, and destroy it before the program; moving or
destroying the program while a token exists is a source-private precondition
guarded by assertions. Both pure planners accept only that capability and run
exactly once. Later metadata construction consumes validated views and does not
repeat general slicing or classification.

The allocation-free `classify_native_request()` is shared by validation, Task
12 planning, cache compilation/binding, and instruction preparation. Only
nonnull unitary and diagonal alternatives return a request; orientation is
added from the checked instruction. Remove Task 12's independent classifier.
Preparation and warm execution may revisit projector instructions only through
Task 13's shared `decode_projector()`; no Task 14 path duplicates projector
classification, payload identity, dimension, or evidence rules.

Add this typed storage evidence:

```cpp
enum class PreparedStorageBank : std::uint8_t {
  bindings, metadata, targets, controls, states,
  structural_controls, structural_states,
};

enum class PreparedStorageLimit : std::uint8_t { elements, bytes };

struct PreparedStorageIssue final {
  PreparedStorageBank bank{};
  PreparedStorageLimit limit{};
  std::size_t requested{};
  std::size_t element_size{};
  std::size_t capacity{};
};
```

Before any Task 14 vector resize, validate the seven banks in exactly that order; for each,
check requested elements against the actual vector's `max_size()`, then checked
`requested*sizeof(value_type)` against its production byte limit. An injected
`PreparedStorageLimits` varies those same limits. Only after every check passes
resize all seven vectors in that order and observe final capacities. Map failure
to public `size_overflow`; never use `length_error` as core control flow.
Ordinary `std::bad_alloc` follows the existing untranslated project policy.

Build a final `PreparedInstruction` table indexed by logical instruction and a
final `NativeResourceRef` table indexed by payload.
Warm execution consumes these results directly: no slice rescan, native-kind
inference, or duplicate count/classification logic. Re-decoding projectors is
allowed only through Task 13's shared decoder because refill/emission needs its
stored coefficients and coordinate basis.

Use an incomplete primary `application_traits<Gate>`. Each specialization
provides exact operand shape, preparation, and application. Generate both
checked-preparation and warm-application function tables directly from
`gates::gate_registry`; `static_assert` complete/unique coverage. There is no
manual application gate roster. Pin the compile-time contract exactly:

```cpp
template<class Gate>
struct application_traits;  // deliberately incomplete

template<class Gate>
concept CompleteApplicationTraits = gates::UnitaryGate<Gate> && requires(
    InstructionView const& view,
    PreparationContext& preparation,
    ApplicationContext& application,
    PreparedInstruction const& prepared) {
  { application_traits<Gate>::shape } -> std::convertible_to<OperandShape>;
  { application_traits<Gate>::prepare(view, preparation, prepared) }
      -> std::same_as<std::expected<void, InstructionIssue>>;
  { application_traits<Gate>::apply(application, prepared) }
      -> std::same_as<std::expected<void, ApplicationFailure>>;
};

inline constexpr auto application_dispatch =
    make_application_dispatch(gates::gate_registry{});
static_assert(complete_application_traits(gates::gate_registry{}));
```

Introduce the source-private
`NativeExecutionApi`: real and fake adapters accept allocation-free
`NativeCall` variants containing only primitive/scalars, initialized inline
matrix, prebuilt `PauliStr`, native references/immutable proof, and synchronous
mutable spans, and return `expected<void,NativeError>`. Wrap a fake failure as
`ApplicationFailure{native, instruction_index}` and stop immediately. All
operand spans are mutable only for QuEST's `int*` ABI; neither adapter may
modify or retain them. Trait application accepts `PreparedInstruction const&`.
The real
adapter returns success after QuEST's `void` call or QuEST terminates; an
`operation_failed` result is never mapped to a public recoverable code.
Task 10's typed `LoweringError` variant is mapped explicitly to the final public
preparation taxonomy at this boundary. An invalid `InstructionIssue` maps to
`lowering_failed` with its instruction index, except that the
`InstructionField::coefficient` issue emitted solely for a referenced
numerical-fingerprint mismatch maps to `quest_validation_incompatible` with
that index. Its size-overflow alternative maps to `size_overflow` with the same
index. An unreferenced-null `PayloadIssue` maps to `lowering_failed` without an
instruction index and with fixed typed payload-index/alternative detail; an
unreferenced `numeric_environment_mismatch` maps to
`quest_validation_incompatible` without an instruction index and with the same
payload evidence. Referenced payload failures were already wrapped as
instruction issues. Task 12 cache `size_overflow` maps to
public `size_overflow`; the production-unreachable `plan_exhausted` maps
defensively to `lowering_failed` with fixed internal-cache-plan detail rendered
from its typed bank/current/append/capacity fields. It is never presented as an
input-size failure. A defensive cache `PayloadIssue` retains the same typed
mapping. Task 13 scratch `size_overflow` likewise maps to public
`size_overflow`; `plan_inconsistent` maps to `lowering_failed` with fixed
internal-scratch-plan detail rendered from its typed
field/arity/current/append/capacity values. Nested
`NativeErrorCode::environment_inactive` maps to the existing public environment
error. `operation_failed` remains only on the source-private injected-adapter
worker result; `QuestNativeApi` never returns it, it has no public error-code
counterpart, and the public real-QuEST taxonomy never advertises it as
recoverable. Use `std::visit`/enum switches over traversal, operand-bank,
cache-issue, and scratch-issue fields and format public detail from those
values; never parse a private error string.
Semantic/cycle/shift/range/conflict/overlap traversal failures map to
`lowering_failed`; traversal `instruction_overflow` and `OperandBankOverflow`
map to `size_overflow`. Preserve the optional logical instruction and format the
static gate/context or strong bank/current-size/append-count fields directly.

Document here that the executor borrows the already-active QuEST environment,
never initializes/finalizes it, never changes the process-global error handler
or validation configuration, and owns no hidden thread-local state. The caller
externally synchronizes preparation, execution, owner movement, destruction,
finalization, validation changes, and error-handler changes; every prepared
object is destroyed before finalization and the source `Circuit` remains
immutable and concurrently readable.

The source-private warm buffers are fixed records, not ad hoc local vectors:

```cpp
struct ExecutionBuffers final {
  std::vector<int> targets;
  std::vector<int> controls;
  std::vector<int> states;
  std::vector<int> structural_controls;
  std::vector<int> structural_states;
};
```

The structural pair is a max-sized reusable workspace for controlled
`MultiQubitPhaseFlip/Shift`; it is separate from Task 13's coordinate workspace.

`PreparedCircuit::Impl` is allocated at its final address. In declaration order
it places stable `QuestNativeApi`/`QuestExecutionApi` first, its
`LoweredProgram` with strong payload handles next, then the binding table,
`vector<PreparedInstruction>`, `ExecutionBuffers`, and declaration-ordered
`optional<NativeMatrixCache<QuestNativeApi>>`,
`optional<CoordinateWorkspace>`, and
`optional<StructuredScratchPool<QuestNativeApi>>`. Engage the nondefault/
nonassignable optionals by exactly one nothrow publication move from each
atomic factory result. Owners bind the already-final API, not a temporary
aggregate or entry address. Snapshot final vector pointers/capacities only
after emplacement, and never assign or move an aggregate thereafter. Captured
scalar configuration and statistics contain no native owner
and do not alter this lifetime relation.
It builds all resources against that exact stable-address API object. Reverse
member destruction releases scratch owners, workspace storage, cache owners,
execution buffers, and bindings before the lowered payload handles, and
releases those handles before the API object, so pointer-derived cache keys
cannot dangle. Preparation never
constructs owners against a temporary/local API and then moves that API into
the implementation. Moving `PreparedCircuit` moves only its
`std::unique_ptr<Impl>`, so the API address, payload lifetimes, cache keys, and
owner bindings remain unchanged.

Moving `PreparedCircuit` moves only `unique_ptr<Impl>`. Specify moved-from
behavior: `valid()==false`, `stats()` returns a value-initialized value,
`required_qubits()` returns `nullopt`, and `execute()` returns
`invalid_prepared_circuit` without reading or mutating the register. Return
stats by value; never return a reference through a nullable implementation.

Use this preparation transaction order:

1. require the QuEST environment active, capture a supported
   `NumericEnvironmentFingerprint`, read the validation epsilon, and reject an
   unsupported fingerprint or negative/nonfinite epsilon;
2. lower the owning semantic view into a `LoweredProgram` at its final address;
3. validate `required_qubits<=INT_MAX`, every logical instruction, the complete
   payload bank, and every payload-evidence fingerprint exactly once, then
   obtain `ValidatedLoweredProgram`;
4. run `plan_native_cache(validated)` and
   `plan_structured_scratch(validated)` exactly once each;
5. validate all seven Task 14 backing requests, resize/publish the final
   binding, metadata, and execution buffers, and construct the reserve-only
   cache plus coordinate workspace without creating a native handle;
6. materialize the selected-orientation inline matrices, projector
   coefficients, `PauliStr` values, immutable application profiles, bindings,
   and prepared metadata into their final slots;
7. prove the exact materialized coefficient bits and immutable payload evidence
   against the captured QuEST validation epsilon without filling or syncing
   scratch; and
8. compile/fill/synchronize/publish cache owners and invoke Task 13's one atomic
   scratch-pool factory, whose entry vector is final before its first create.

The validation capability exists only across steps 3-7 and is destroyed before
the final `LoweredProgram`. Any failure destroys private transaction state and
publishes no `PreparedCircuit`, native handle, storage-block counter, or target
mutation. The seven Task 14 vector banks are checked in enum order before any
resize; the binding table has exactly `lowered.payloads.size()` entries and the
metadata table exactly the instruction count before the first native create.
All later assignment is by index without `push_back()` or resize.

The cache, binding and prepared-instruction tables, all five execution buffers,
and coordinate workspace
have final capacity before the first scratch native create. The scratch factory
finalizes and snapshots its own entry vector before that create; there is no
split reserve/create API. Cache publication stays within its already-reserved
owner and lookup tables. Tests capture `.data()`, `.size()`, and `.capacity()` for each
binding/execution/cache/workspace/scratch vector at that finalization point and
require them to remain unchanged after preparation and repeated warm execution;
`nullptr` is accepted for a zero-capacity vector. The binding table already has
exactly `lowered.payloads.size()` entries and the metadata table exactly the
instruction count before any native create. A failure
destroys any already-created owners in documented reverse order and publishes
no `PreparedCircuit`.

Bind all gate applications explicitly according to this exhaustive trait
table. Let `c=cos(theta)` and `s=sin(theta)` for `GQSVTRotation`:

```text
U = [[exp(i*(phi+lambda))*c, exp(i*phi)*s],
     [exp(i*lambda)*s,       -c]]
U^dagger = conjugate_transpose(U).
```

| Gate family | Prepared representation and pinned QuEST call |
|---|---|
| Pauli X/Y/Z, Phase S, Swap | matching exact/bespoke uncontrolled or arbitrary-state-controlled primitive; self-adjoint gates reuse their semantics |
| Hadamard | one project-owned `CompMatr1` from exact hexadecimal `0x1.6a09e667f3bcdp-1`; adjoint reuses those bits |
| T | one selected-orientation project-owned `DiagMatr1{1,(1+i)/sqrt(2)}` using that same hexadecimal constant; adjoint is stored conjugation |
| RotateX/RotateY/RotateZ/AxisRotation | one selected-orientation project-owned `CompMatr1` or `DiagMatr1` materialized from the requested rounded values |
| SqrtSwap | one selected-orientation project-owned exact-half `CompMatr2` |
| GQSVTRotation | one selected-orientation project-owned `CompMatr1` exactly as above |
| PhaseGadget | matching multi-state primitive with signed angle |
| PauliString/PauliGadget | matching multi-state primitive with prebuilt `PauliStr`; gadget angle is signed |
| DenseUnitary/DiagonalUnitary | persistent cache binding selected by payload identity, representation, and orientation |
| MultiQubitPhaseFlip/Shift | one selected-orientation structural `DiagMatr1` prepared below |
| coordinate projector | Task 13 inline-diagonal emitter |
| structured projector | Task 13 refill/sync followed immediately by certified dense apply |

All inline `CompMatr1`, `CompMatr2`, and `DiagMatr1` values live in
`PreparedInstruction`. One pure preparation constructor computes the selected
orientation once; proof and application borrow that same object. Do not store
both forward and adjoint values, call trigonometric/exponential functions on
the warm path, or certify an ideal symbolic gate in place of its applied bits.
Named primitives remain only where exact coefficients or bespoke semantics
need no hidden inexact-matrix certificate. These fixed one-/two-qubit values
are O(d) inline metadata, not Eigen payloads or native-cache entries, so unique
dense-oracle storage remains degree-independent.

Every structural control, including a single or zero-state control, uses the
multi-state form; empty controls use the uncontrolled form. The distributed
preflight profile is also a trait field, not inferred later: dense mixing is
GQSVTRotation, X, Y, H, RotateX, RotateY, AxisRotation, both SqrtSwap
orientations, DenseUnitary, and structured-projector `CompMatr`; Z, S/T,
RotateZ, multi-qubit phase, cached diagonal, and coordinate projectors are
diagonal. Swap, PhaseGadget, PauliString, PauliGadget, and other named bespoke
paths do not receive the generic dense node-local bound.

Prebuild every `PauliStr` exactly once after proving its explicit target count
and every target index fit QuEST's two-mask representation, whose limit is
`sizeof(PAULI_MASK_TYPE)*CHAR_BIT` (64 in the pinned build). Always call
`getPauliStr(word.c_str(), shifted_targets.data(), count)`; never use the
string-only overload, which reverses the word onto low qubits. The classifier
also checks the derived `outer_controls + targets - 1` count and every resulting
`int` slice before filling the structural phase workspace.

Pinned QuEST has no controlled multi-qubit phase-flip/shift API. For both,
choose `pivot=targets[0]`; fill the structural workspace with original controls
and their states followed by `targets[1:]` with state one. Apply initialized
`DiagMatr1{1,-1}` for flip or the selected-orientation
`DiagMatr1{1,exp(i*theta)}` prepared once for shift. Preparation chooses
`theta=angle` forward or `-angle` adjoint and retains only that value; warm
execution performs no exponential or conjugation. Empty combined controls call
`applyDiagMatr1`; otherwise call `applyMultiStateControlledDiagMatr1`. Do not
call the uncontrolled multi-qubit primitive when an outer control exists. Use
Task 14's mutable structural-control/state spans directly—no `const_cast`—and
never let the real or fake adapter retain or mutate them. Coordinate projectors
instead use Task 13's mutable coordinate-control/state spans with the same
empty versus multi-state inline-diagonal dispatch. Structured projectors
refill/sync, prove that exact decoded instruction, and enter the synchronous
certificate-and-dense-apply scope; no certificate escapes into prepared
metadata.

Define public function templates inline as thin forwarding adapters to
non-template erased workers so downstream capability instantiations have
complete linkage without exposing implementation storage.

**Public interface and accounting:**

```cpp
namespace qsvt_tools::backend::quest {

enum class PrepareErrorCode : std::uint8_t {
  environment_inactive,
  lowering_failed,
  size_overflow,
  quest_validation_incompatible,
};

struct PrepareError final {
  PrepareErrorCode code{};
  std::optional<std::size_t> instruction_index{};
  std::string detail;
};

enum class ExecutionErrorCode : std::uint8_t {
  invalid_prepared_circuit,
  environment_inactive,
  invalid_qureg,
  insufficient_qubits,
  distributed_matrix_too_large,
  numeric_environment_changed,
  validation_epsilon_changed,
  preparation_failed,
};

enum class QuregScalarInvariant : std::uint8_t {
  nonpositive_num_qubits,
  invalid_density_flag,
  amplitude_exponent_overflow,
  amplitude_count_mismatch,
};

struct ExecutionError final {
  ExecutionErrorCode code{};
  std::optional<std::size_t> instruction_index{};
  std::optional<QuregScalarInvariant> qureg_invariant{};
  std::optional<PrepareError> preparation_cause{};
  std::string detail;
};

struct ExecutionStats final {
  std::size_t instructions_applied{};
  std::size_t preparation_storage_blocks{};
  std::size_t application_storage_blocks{};
  std::size_t native_matrix_compilations{};
  std::size_t scratch_refills{};
  std::size_t scratch_syncs{};
};

struct PreparedHostCapacityBytes final {
  std::size_t implementation_object_bytes{};
  std::size_t lowered_program_capacity_bytes{};
  std::size_t native_binding_capacity_bytes{};
  std::size_t application_metadata_capacity_bytes{};
  std::size_t execution_workspace_capacity_bytes{};
  std::size_t native_cache_owner_capacity_bytes{};
  std::size_t native_cache_lookup_capacity_bytes{};
  std::size_t scratch_entry_capacity_bytes{};
  std::size_t coordinate_workspace_capacity_bytes{};
};

struct PreparedCircuitStats final {
  std::size_t instruction_count{};
  PreparedHostCapacityBytes host_capacity_bytes{};
  std::size_t native_matrix_compilations{};
  std::size_t native_matrix_cache_hits{};
  std::size_t native_host_element_bytes{};
  std::optional<std::size_t> modeled_native_device_element_bytes{};
  std::size_t peak_native_host_element_bytes{};
  std::optional<std::size_t> peak_modeled_native_device_element_bytes{};
  std::size_t structured_scratch_matrices{};
  std::size_t resident_scratch_element_bytes{};
  std::size_t largest_scratch_element_bytes{};
  std::size_t live_native_handles{};
  std::size_t total_modeled_prepared_host_bytes{};
  bool host_model_arithmetic_complete{true};
  bool device_model_available{false};
  bool overflow{false};
};

class PreparedCircuit final {
 public:
  ~PreparedCircuit();
  PreparedCircuit(PreparedCircuit&&) noexcept;
  auto operator=(PreparedCircuit&&) noexcept -> PreparedCircuit&;
  PreparedCircuit(PreparedCircuit const&) = delete;
  auto operator=(PreparedCircuit const&) -> PreparedCircuit& = delete;

  [[nodiscard]] auto execute(Qureg&)
      -> std::expected<ExecutionStats, ExecutionError>;
  [[nodiscard]] auto valid() const noexcept -> bool;
  [[nodiscard]] auto stats() const noexcept -> PreparedCircuitStats;
  [[nodiscard]] auto required_qubits() const noexcept
      -> std::optional<std::uint32_t>;

 private:
  struct Impl;
  explicit PreparedCircuit(std::unique_ptr<Impl>);
  std::unique_ptr<Impl> impl_;
  friend class QuESTExecutor;
};

class QuESTExecutor final {
 public:
  template<circuit::CircuitCapabilities Caps>
  [[nodiscard]] auto execute(circuit::Circuit<Caps> const& circuit,
                             Qureg& target) const
      -> std::expected<ExecutionStats, ExecutionError> {
    return execute_erased(circuit::semantic_view_v1(circuit), target);
  }

  template<circuit::CircuitCapabilities Caps>
  [[nodiscard]] auto prepare(circuit::Circuit<Caps> const& circuit) const
      -> std::expected<PreparedCircuit, PrepareError> {
    return prepare_erased(circuit::semantic_view_v1(circuit));
  }

 private:
  [[nodiscard]] auto execute_erased(
      circuit::SemanticCircuitViewV1, Qureg&) const
      -> std::expected<ExecutionStats, ExecutionError>;
  [[nodiscard]] auto prepare_erased(
      circuit::SemanticCircuitViewV1) const
      -> std::expected<PreparedCircuit, PrepareError>;
};

}  // namespace qsvt_tools::backend::quest
```

`native_matrix_compilations` counts persistent cached payload compilation only.
A structured instruction's phase-dependent refill and `syncCompMatr()` are
reported by the separate execution counters. Every
`PreparedHostCapacityBytes` has one object-size field and eight
actual-capacity-based fields; all are disjoint:

- `implementation_object_bytes = sizeof(PreparedCircuit::Impl)`, including all member object
  shells but excluding the outer public `PreparedCircuit` handle;
- `lowered_program_capacity_bytes` is the checked sum of
  `capacity() * sizeof(value_type)` for `LoweredProgram::{instructions,
  targets, controls, scalars, payloads}`;
- `native_binding_capacity_bytes` is
  `bindings.capacity() * sizeof(NativeResourceRef)`;
- `application_metadata_capacity_bytes` is
  `prepared_instructions.capacity() * sizeof(PreparedInstruction)` and includes
  its inline optional Pauli/proof/profile records exactly once;
- `execution_workspace_capacity_bytes` is the checked sum of actual target,
  control, state, structural-control, and structural-state capacities times
  `sizeof(int)`;
- `native_cache_owner_capacity_bytes` is the checked sum of Task 12's actual
  dense-owner and diagonal-owner capacity-byte fields;
- `native_cache_lookup_capacity_bytes` is Task 12's separate actual lookup
  capacity-byte field;
- `scratch_entry_capacity_bytes` is Task 13's actual post-reserve entry-capacity bytes; and
- `coordinate_workspace_capacity_bytes` is Task 13's checked sum of the two actual post-resize
  `int` vector capacity-byte fields.

The host record has one implementation-object category and eight
actual-capacity categories; do not describe all nine as allocator capacities.
`total_modeled_prepared_host_bytes` is the checked sum of those nine host
categories, `native_host_element_bytes`, and
`resident_scratch_element_bytes`. Native and scratch element fields count
disjoint logical `qcomp` storage: the native field is persistent cache elements
only, while the scratch field is structured scratch only. Neither overlaps the
owner-entry capacity categories. Plans are temporary and destroyed before publication. The model
also excludes payload backing/control blocks, the outer `PreparedCircuit`
handle, QuEST row-pointer tables and heap flags, allocator headers/rounding,
state-vector storage, and measured RSS.

Arithmetic overflow saturates each affected field and the affected total, sets `overflow=true`, and
sets `host_model_arithmetic_complete=false` when a host category or the host
total is affected. Saturation of a non-host counter may set `overflow` without
changing host completeness. Unavailable device accounting likewise leaves host
completeness unchanged and is represented by `std::nullopt` plus
`device_model_available=false`.

Extend Task 12's `NativeMatrixCacheStats` implementation (not merely this
aggregate) with exact post-reserve
`dense_owner_capacity_bytes`, `diagonal_owner_capacity_bytes`, and
`lookup_capacity_bytes`. Compute from actual vector capacities with saturating
arithmetic; keep the three fields stable for the cache lifetime. Tests inject
each capacity arithmetic overflow and prove owner and lookup categories do not
overlap native logical element bytes.

`resident_scratch_element_bytes` and `largest_scratch_element_bytes` map
directly from Task 13's exact logical-qcomp fields. The temporary
`ScratchPlan` and `NativeCachePlan` vectors are gone before publication and are
not included. `structured_scratch_matrices` is the number of live arity-indexed
scratch matrices, not the number of allocator or native-create invocations.
`scratch_refills` and `scratch_syncs` map from one zero-initialized
`ScratchUseStats` per execution and therefore count only successful write and
sync stages. A write failure increments neither; a sync failure increments only
the refill. The instruction is counted as applied only after its final native
application succeeds.

`ExecutionStats::preparation_storage_blocks` counts one published block for the
final `PreparedCircuit::Impl` and one for each nonempty final executor-owned
vector backing: the five lowered-program banks; bindings; application metadata;
the five execution workspaces; dense-owner, diagonal-owner, and cache lookup
tables; scratch entries; and coordinate control/state workspaces. A zero
capacity contributes zero and nonzero capacity contributes one, regardless of
allocator history. Temporary plans, payload control blocks, QuEST-owned matrix
storage/row tables/flags/device storage, and process-global allocations are
excluded. `application_storage_blocks` counts an equivalent backing first
published during one apply; the design permits none, so it is zero for cold and
prepared application.

Prepared execution reports zero preparation blocks and persistent
compilations. The erased cold worker retains ephemeral preparation blocks and
native compilations, invokes prepared execution, merges those counters into a
successful result, and destroys the ephemeral prepared object before every
return, including application failure. Tests snapshot `data()`, `size()`, and
`capacity()` for every owned vector plus native-handle counts and require
bit-identical snapshots across repeated warm execution. This is a storage
publication contract, not a claim about calls to `operator new`, allocator
internals, or QuEST-internal allocation.

Any `getQuESTGpuCacheSize()` observation is a separate optional process-global diagnostic. It is not live matrix VRAM, is never attributed to this prepared circuit or included in its totals, and the executor never calls `clearQuESTGpuCache()` to measure it.

Put the backend-neutral numerical admission helper in
`src/qsvt_tools/src/circuit/numeric_environment.*`:

```cpp
struct NumericEnvironmentFingerprint final {
  std::uint32_t proof_model_version{};
  int rounding_mode{};
  bool gradual_underflow{};
  std::uint64_t relevant_fp_control_bits{};
  auto operator==(NumericEnvironmentFingerprint const&) const -> bool = default;
};

enum class NumericEnvironmentIssue : std::uint8_t {
  unsupported_binary64,
  unsupported_evaluation_method,
  unsupported_rounding,
  unsupported_subnormals,
  unsupported_control_state,
};

[[nodiscard]] auto capture_numeric_environment() noexcept
    -> std::expected<NumericEnvironmentFingerprint,
                     NumericEnvironmentIssue>;
```

The proof translation units require IEEE binary64, `FLT_EVAL_METHOD==0`, no
fast-math, and disabled contraction. Runtime capture observes but never changes
`FE_TONEAREST`, gradual underflow, and architecture-relevant FP control bits
with FTZ/DAZ disabled, with a volatile behavior probe confirming their meaning.
No platform `sqrt`/`hypot` correctness premise is admitted. The QuEST API probe
separately requires `qreal == double` and `qcomp == complex<double>`.

`make_unitary()`, `make_isometry()`, `make_diagonal()`, and
`make_dense_projector()` call `capture_numeric_environment()` as their first
observable check. Unsupported state maps to
`BuildErrorCode::unsupported_numeric_environment` before tolerance, shape,
finiteness, or residual errors. On success each stores the exact fingerprint
with constant-size immutable outward evidence; `make_pauli_word()` and
`make_projector(CoordinateProjector)` are exempt, while isometry/dense projector
wrappers reuse their already-admitted payload evidence. Preparation first proves the environment active,
captures the current supported fingerprint and exact validation-epsilon bits,
then rejects a negative/nonfinite epsilon. Unsupported current state is
`quest_validation_incompatible` before lowering. A payload-evidence fingerprint
mismatch is the same public error during the one structural validation pass,
before either planner, prepared storage publication, or native creation.
Epsilon zero does not waive factory admission or fingerprint matching.
Execution recaptures the fingerprint before mutation and reports
`numeric_environment_changed` on unsupported state or mismatch.

Extend immutable payloads with these private records, each paired with its
admitted fingerprint:
`UnitaryNumerics{dimension,left_gram_error_bound,right_gram_error_bound,
max_row_norm_bound,max_column_norm_bound}`,
`IsometryNumerics{rows,columns,gram_operator_norm_bound,max_row_norm_bound}`,
`DiagonalNumerics{dimension,max_modulus_error_bound}`, and
`ProjectorNumerics{dimension,antihermitian_error_bound,
left_idempotence_error_bound,right_idempotence_error_bound,max_entry_bound,
max_row_norm_bound,max_column_norm_bound}`. Fields are finite nonnegative
upward bounds computed by deterministic coefficient loops, never copied Eigen
residuals. For `E=V^dagger V-I`, accumulate outward absolute row and column
sums and store
`sqrt_up(mul_up(||E||_1_up,||E||_infinity_up))`, an operator-norm bound.
Direct projector view selects left defect/row bounds; adjoint selects right
defect/column bounds. Include every source complex-dot envelope in the final
identity/projector subtraction envelope.

Use `u=numeric_limits<double>::epsilon()/2`,
`gamma(k)=k*u/(1-k*u)`,
`A(k)=up(k*denorm_min/(1-k*u))`, and
`omega(k,x)=up(gamma(k)*x+A(k))`. `add_up/down`, `sub_up/down`,
`mul_up/down`, and `square_up/down` perform signed outward adjustment after
each primitive. Integer dimensions enter only through checked
`size_to_up/down`; reject `k*u>=1`, proof-model range overflow, or nonfinite
endpoints. Cancellation-sensitive coefficient expressions are expanded
primitive by primitive, not rounded once at the end.

Implement software-directed square root in the backend-neutral circuit-private
`numeric_bounds.*`. Normalize
either signed zero to positive zero. For every other finite nonnegative
binary64 input, `sqrt_down()` binary-searches monotone nonnegative IEEE bit
patterns and compares `y*y` to `x` as exact dyadics using
`boost::multiprecision::cpp_int`, never floating multiplication.
`sqrt_up()` returns the exact root when equality holds and otherwise the
immediate successor. Reject negative/nonfinite inputs. Complex magnitudes and
axis norms use outward squares/sums followed only by these helpers; ordinary
`std::bad_alloc` from cold/factory `cpp_int` work remains untranslated.

For isometry-backed `P=V V^dagger`, with `n=rows`, `k=columns`, `delta` its
operator-norm Gram bound and `R` its maximum-row bound, compute through those
outward primitives:

```text
tau = omega(8*k,R^2)
h   = 2*tau
e_left = e_right = R^2*delta + 2*n*R^2*tau + n*tau^2 + tau
p   = R^2 + tau
r_row = r_column =
    add_up(mul_up(R,sqrt_up(add_up(1,delta))),
           mul_up(sqrt_up(size_to_up(n)),tau)).
```

Dense projectors select the named left/right defect and row/column bound. For the actual
Task 13 coefficients and `U=a I+b P`, certify the general expression, not an
idealized phase simplification:

```text
B0 = abs(|a|^2-1)
   + abs(a*conj(b))*h
   + abs(2*Re(b*conj(a))+|b|^2)*p
   + |b|^2*e
mu = omega(6,|b|*p) + omega(2,|a|+|b|*p)
R_U = |a|+|b|*r
R_hat = add_up(R_U,mul_up(sqrt_up(size_to_up(n)),mu))
M_fill = add_up(
    mul_up(mul_up(mul_up(2,R_U),sqrt_up(size_to_up(n))),mu),
    mul_up(size_to_up(n),square_up(mu)))
M_dot  = omega(8*n,R_hat^2)
M_sub  = omega(1,R_hat^2+M_dot+1)
B = B0+M_fill+M_dot+M_sub
N = up((1+gamma(3))*B*B+A(3)).
```

Require `N<=captured_epsilon`; never compare against a rounded square root. The `M_sub` term is mandatory
because QuEST freshly subtracts one from each diagonal Gram entry. The ideal
phase and reflection identities `B0=s*h+s^2*e` and `B0=2*h+4*e` are test
oracles only. Cached dense payloads use `D=omega(8*n,R^2)`,
`S=omega(1,R^2+D+1)`, `B=up(g+D+S)`, and the same direct `N` comparison.
Inline 2x2/4x4 prepared matrices independently compute `g,R` and use that
formula from the exact stored bits. Diagonal/coordinate values form outward
square/sum endpoints, use software `sqrt_up()`, subtract one outward, and
compare the maximum absolute endpoint linearly. Axis validation uses
`sqrt_down()` for an outward lower norm bound and requires it greater than
epsilon. Validation reads Task 13's pure coefficient/generator helpers and
never fills or synchronizes scratch. No warm path recomputes a coefficient,
transcendental, magnitude, residual, or proof.

After a scratch generation is checked for exhaustion and marked unready, the
project's sole `invalidate_comp_unitary()` shim assigns
`*matrix.isApproxUnitary = -1` before refill; QuEST's `syncCompMatr()` also
resets the flag to unknown. A later dense apply would otherwise trigger QuEST's
cubic check. Store only immutable `UnitaryProof` in prepared metadata. A
source-private `UnitaryCertificate` has no public/default
constructor, is neither copyable nor movable, and is constructed only within
`with_unitary_certificate(CertifiedCompMatrRef&&, UnitaryProof, apply)`. Every
cached dense owner and scratch entry has an adjacent project-owned content
generation. Cache generation is published after its one successful sync;
scratch rejects exhaustion, clears readiness, invalidates the native flag, and
advances content generation before its first write; only successful sync
publishes matching ready generation. `CertifiedCompMatrRef` is privately
constructible, move-only, consumed as `&&`, and carries stable flag,
ready/content generation, numeric-fingerprint, epsilon, and instruction
identity/value evidence.

The synchronous helper checks every identity/value, writes exactly
`*matrix.isApproxUnitary = 1` through the one pinned `mark_comp_unitary()` shim,
and immediately performs the dense QuEST apply before the lexical certificate
dies. It exposes no intervening callback and never returns or stores a token.
A stale/unready scratch generation, mismatched fingerprint/epsilon/instruction, wrong flag, or
uncertified proof returns through the injected private failure seam before any
native call for that instruction and maps to `invalid_prepared_circuit` with
the logical index. Earlier instructions may already have applied, so this
dynamic defensive defect has only the basic guarantee. Re-mark before every dense application because even a same-value
`setQuESTValidationEpsilon()` resets the flags. Add a source scan proving that
private mutable flag aliases cannot escape the certificate translation unit and
an AST-aware or equivalent source check finds exactly two project assignment
expressions: one `= -1` in `invalidate_comp_unitary()` and one `= 1` in
`mark_comp_unitary()`, with no other flag write. Add
a compile/link probe proving `CompMatr::isApproxUnitary` is exactly `int*` plus
the required sync/apply signatures. Never disable validation, mutate epsilon,
skip sync, or use `leftapplyCompMatr`; normal QuEST application preserves both
state-vector `U|psi>` and density-matrix `U rho U^dagger` semantics.

Execution requires a live QuEST-created `Qureg`; scalar inspection cannot prove
pointer ownership or detect a destroyed register. Before the first mutation,
use this exact precedence: reject moved-from prepared state; require the
environment active; reject `numQubits<=0`; reject `isDensityMatrix` outside
`{0,1}`; compute `exponent=(isDensityMatrix?2:1)*numQubits` with checked
unsigned arithmetic and reject an unrepresentable `2^exponent`; reject
`numAmps!=2^exponent`; reject insufficient qubits; recapture the numeric
environment and return `numeric_environment_changed` if it differs; read the
current validation epsilon, reject it if nonfinite/negative or not bit-identical to the captured
value; defensively recheck every prepared target/control range and disjointness;
then, only when `qureg.isDistributed!=0` and for trait-marked dense-mixing
instructions, require
`2^dense_mix_targets<=qureg.numAmpsPerNode`. Report scalar failures as
`invalid_qureg` plus the exact `QuregScalarInvariant`. Do not claim validation
of pointer liveness, ownership, `numAmpsPerNode`, rank, distribution metadata,
or any broader QuEST field set. Diagonal and bespoke non-dense Swap,
PhaseGadget, PauliString, and PauliGadget paths do not receive the generic dense
node-local bound.

Apply the immutable stream through pointer/count overloads and preserve
`targets[0]` as the least-significant matrix bit. Cold execution is precisely
prepare, execute, and deterministic destruction of the ephemeral prepared
object before return. Any project-detectable preflight failure leaves the live
register bit-identical.

For Task 13 coordinate steps, an empty control span dispatches
`applyDiagMatr1`; a nonempty span dispatches the pointer/count
`applyMultiStateControlledDiagMatr1` with the aligned states. The sink returns
success after a real QuEST `void` call returns. An injected sink error stops the
emitter and the instruction worker immediately, and the main worker never
applies a later instruction. No real or fake error path continues after a
failed step.

```cpp
auto QuESTExecutor::execute_erased(
    circuit::SemanticCircuitViewV1 circuit, Qureg& target) const
    -> std::expected<ExecutionStats, ExecutionError> {
  auto prepared = prepare_erased(std::move(circuit));
  if (!prepared) {
    return std::unexpected(ExecutionError{
        .code = ExecutionErrorCode::preparation_failed,
        .preparation_cause = prepared.error(),
        .detail = "cold execution preparation failed",
    });
  }
  auto const preparation = prepared->impl_->preparation_activity;
  auto application = prepared->execute(target);
  if (!application) {
    return std::unexpected(std::move(application.error()));
  }
  application->preparation_storage_blocks = preparation.storage_blocks;
  application->native_matrix_compilations = checked_counter_add(
      preparation.native_matrix_compilations,
      application->native_matrix_compilations);
  return application;
}
```

The local `PreparedCircuit` is destroyed on every exit after preparation.
`PreparationActivity` is a source-private two-counter value captured only after
successful publication; it is not an additional owning buffer. The public
inline `execute()` shown above always enters this erased merge-and-destroy path.

#### Test-first delivery slices

Keep the executor header and alias private/unpublished until Slice 14D provides
every declared method. Each earlier slice is a green private/core commit; the
untracked public executor fixtures may remain present but are not staged until
their include/target/API failure has been observed and the complete surface is
implemented. After recording that initial missing-alias/header RED, remove only
their premature source/target registrations from the working CMake file; keep
the fixture files intact and re-register them in Slice 14D. This lets the
existing private executor target remain green for Slices 14A-14C without
publishing a partial public surface.

- [ ] **Slice 14A RED — repair and extend numerical-admission fixtures.** In
      `circuit_numeric_environment_tests.cpp` first assert the exact
      `BuildErrorCode::unsupported_numeric_environment` precedence under
      non-nearest rounding and supported injected FTZ/DAZ/subnormal seams,
      unchanged caller FP state, retained fingerprint identity, and Pauli plus
      coordinate-projector exemptions. Add exact-dyadic `sqrt_up/down` cases for
      signed zero, subnormal/normal values, exact squares, and adjacent squares,
      plus an isometry fixture whose maximum entry differs from
      `sqrt(||E||_1 ||E||_infinity)`. Build before implementation and require a
      compile/test failure because the enum, evidence, and helpers are absent.

```bash
cmake --preset=clion-clang-debug
cmake --build out/build/clion-clang-debug \
  --target unit_tests_circuit_core --parallel 4
./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_circuit_core \
  '[circuit_numeric_environment]'
```

- [ ] **Slice 14A GREEN — implement strict factory admission and immutable
      evidence.** Add the backend-neutral capture helper, directed interval and
      dyadic-root primitives, private evidence/fingerprint storage, and first-
      check factory mapping. Run the focused test above plus existing payload
      and circuit-core suites, then commit only the core/evidence slice.

```text
feat(circuit): admit matrix payload numerics strictly
```

- [ ] **Slice 14B RED/GREEN — validate the lowered program once.** Add
      `quest_executor_validation_tests.cpp` cases for checked-slice precedence,
      referenced and unreferenced null payloads, projector issue wrapping,
      capability nonforgeability/lifetime, planner-call count/order, and
      fingerprint mismatch before planner/storage/native probes. First build
      and record failure from the absent `ProgramIssue`/
      `ValidatedLoweredProgram` API; register this source and its unique
      `[quest_executor_validation]` discovery before that build so an absent
      test cannot appear green. Then implement the shared classifier,
      validation capability, capability-taking planners, public error mapping,
      and remove Task 12's duplicate classifier. Run all lowering/cache/scratch
      regressions and commit the green private transaction boundary.

```bash
cmake --preset=clion-clang-debug
cmake --build out/build/clion-clang-debug \
  --target unit_tests_quest_executor --parallel 4
ctest --test-dir out/build/clion-clang-debug --output-on-failure \
  -R '^unittests\.quest_executor\.(validation|lowering|cache|scratch)\.'
```

```text
refactor(executor): validate lowered programs once
```

- [ ] **Slice 14C RED/GREEN — materialize and certify exact application
      values.** Add `quest_executor_numerical_tests.cpp` with bit-pattern checks
      for H/T's `0x1.6a09e667f3bcdp-1`, selected-orientation Rotate*/Axis,
      SqrtSwap, GQSVT, structural shift, and projector coefficients. Add
      higher-precision/equality/one-ULP proof boundaries, mandatory `M_sub`,
      `k*u>=1`, nonfinite/overflow, certificate identity/generation/readiness/
      epsilon/fingerprint/instruction failures, and the exact two-write flag
      audit. Record RED from absent prepared-value/proof/certificate workers;
      register the source and unique `[quest_executor_numerical]` discovery
      before that build;
      implement them, prove the native call observes the same bits, run the
      numerical/certificate and existing native-resource tests, and commit.

```bash
cmake --preset=clion-clang-debug
cmake --build out/build/clion-clang-debug \
  --target unit_tests_quest_executor --parallel 4
ctest --test-dir out/build/clion-clang-debug --output-on-failure \
  -R '^unittests\.quest_executor\.(numerical|resources)\.'
cmake -DPROJECT_SOURCE_DIR="$PWD" \
  -P cmake/CheckQuESTUnitaryFlagWrites.cmake
```

```text
feat(executor): certify exact prepared operators
```

- [ ] **Slice 14D RED — normalize the existing public fixtures before
      production.** Replace stale allocation-counter names with
      `preparation_storage_blocks`/`application_storage_blocks`; replace any
      `scratch_allocations` expectation with `structured_scratch_matrices`;
      assert moved-from stats field-by-field instead of requiring an unspecified
      aggregate `operator==`; keep no live `Qureg` across environment
      finalization; use RAII registers on assertion paths; make the lifetime
      test release a dense payload and source circuit; and add direct includes
      for `<utility>`, `<initializer_list>`, and Eigen where used. Re-register
      the four executor fixture sources and standalone public-consumer target
      before the first RED. Record three intentional failures in order without
      committing an incomplete surface: configure fails because the public
      alias is absent; after adding the minimal alias/export wiring, compilation
      fails because `<backend/quest_executor.hpp>` is absent; after adding the
      exact complete header declarations and `FILE_SET`, linking fails because
      the erased/prepared definitions are absent. Only then implement the
      complete workers. The final Slice 14D commit is the first state that
      publishes the alias/header.

```bash
cmake --preset=clion-clang-debug
```

Expected RED 1: generation reports that `quest_qsvt::quest_executor` does not
exist. Add only the target alias/export properties, then run:

```bash
cmake --preset=clion-clang-debug
cmake --build out/build/clion-clang-debug \
  --target quest_executor_public_header_test --parallel 4
```

Expected RED 2: compilation cannot find `<backend/quest_executor.hpp>`. Add the
exact public header and `FILE_SET`, then run:

```bash
cmake --build out/build/clion-clang-debug \
  --target unit_tests_quest_executor quest_executor_public_header_test \
  --parallel 4
```

Expected RED 3: compilation reaches the exact API and linking reports the
missing erased/prepared definitions. Implement the complete executor before the
next green run; do not commit any intermediate partial public state.

- [ ] **Slice 14D GREEN — publish and complete cold/prepared execution.** Add
      the public target alias/export/header, stable-address transaction, all
      registry-generated preparation/application traits, QuEST preflight,
      state/density semantics, cold counter merge/resource destruction, exact
      storage accounting, failure cleanup, and public-only consumer. Run every
      acceptance item below and commit the complete public slice.

```text
feat(executor): add cold and prepared QuEST execution
```

- [ ] Add bit-identical sentinel-state tests for each scalar register invariant: `numQubits <= 0`, density flag below/above `{0,1}`, an exponent at the first unrepresentable `qindex` power, and a one-off `numAmps` mismatch for both state-vector and density-matrix flags. Assert the typed `QuregScalarInvariant` and deterministic precedence when several fields are invalid. These tests exercise only the audited scalar subset and retain the live QuEST-created-register precondition.
- [ ] Continue precedence tests with insufficient qubits, changed numeric
      fingerprint, changed validation epsilon, defensive target/control bounds
      or overlap, distributed dense node-local overflow, and preparation
      failure. Every whole-stream preflight failure occurs before mutation.
- [ ] Add public API tests for move-only/noexcept-movable `PreparedCircuit`, both `std::expected` signatures, complete method definitions/linkage, structured error formatting, and absence of `not_implemented` or real-native-failure error codes.
- [ ] Prove `SemanticCircuitViewV1` is an opaque copy-safe owner: moved-from and
      self-moved views remain valid; a view and a prepared circuit survive
      destruction of the originating public `Circuit`,
      no public raw-pointer construction/unwrapping is possible, and arbitrary
      capability instantiations link through the erased worker.
- [ ] Exercise every Task 13 mapping: scratch `size_overflow` becomes public
      `size_overflow`; `plan_inconsistent` becomes `lowering_failed` with the
      exact typed field/arity/current/append/capacity detail; nested environment
      failure retains the environment code. Never parse private detail text.
- [ ] Exercise every `ProgramIssue` mapping and precedence: invalid instruction
      to `lowering_failed` with index, size-overflow instruction to
      `size_overflow` with index, referenced null wrapped at its logical
      instruction, and ascending-bank unreferenced null to indexless
      `lowering_failed` with payload index/alternative. Cover referenced and
      unreferenced numerical-fingerprint mismatches as indexed and indexless
      `quest_validation_incompatible`, respectively. Prove no planner sees a
      malformed program and neither planner accepts a raw `LoweredProgram`.
- [ ] Instrument the eight-step preparation order and prove environment/
      epsilon admission precedes lowering, full validation and payload
      fingerprint matching precede both planners, and both planners run once;
      bindings
      and all five execution buffers reach final size/capacity before native
      creation; cache/workspace factories finish first; and the one atomic
      scratch factory reserves/checks its entry table immediately before its
      first create. No pure generated-operator validation fills or syncs a
      scratch matrix.
- [ ] Snapshot `.data()`, `.size()`, and `.capacity()` for bindings, every execution
      buffer, all cache vectors, both coordinate vectors, and the scratch-entry
      vector at their real factory finalization points. Require exact stability
      after preparation and repeated warm execution, accepting `nullptr` for
      zero capacity, and require the binding table to have final payload-count
      size before the first native create.
- [ ] Through the one production validator and injected limits, fail element
      and checked-byte admission independently for bindings, metadata, targets,
      controls, states, structural controls, and structural states. Assert the
      exact bank/limit/requested/element-size/capacity tuple, the stated
      precedence, zero resize/native attempts before all checks pass, and no
      `length_error` translation; retain the documented `bad_alloc` policy.
- [ ] In the injected fake adapter only, add a failure after instruction `k`, require its internal application error with index `k`, and do not claim rollback. The public real-QuEST error taxonomy must not advertise this as recoverable.
- [ ] Inject a coordinate sink failure after the baseline and at each relative
      step. Require no later sink call and no later instruction application;
      retain the fake-only basic guarantee for mutations already performed.
- [ ] Test the independent numerical-metadata loops and upward rounding against
      higher-precision/reference calculations. Cover positive epsilon equality
      acceptance and a one-ULP-beyond rejection for dense, diagonal, axis,
      isometry-backed, and dense-projector evidence. Make a boundary fixture
      whose outcome changes if the mandatory `M_sub` term is omitted. Verify
      the isometry record uses the independent
      `sqrt(||E||_1 ||E||_infinity)` operator-norm bound rather than a maximum
      entry.
- [ ] Cover strict factory admission at the epsilon/subnormal boundary and
      under unsupported/changed rounding and FTZ/DAZ modes. Require
      `unsupported_numeric_environment` before every other matrix-factory
      error, exact fingerprint retention, unchanged caller FP state, and the
      Pauli/coordinate exemptions. Test software `sqrt_up/down` over both signed
      zeros, subnormal/normal values, exact squares, and adjacent squares using
      an exact-dyadic oracle.
- [ ] Prove bit identity between preparation, numerical proof, and native call
      for H/T's hexadecimal constant, RotateX/Y/Z, AxisRotation, both SqrtSwap
      orientations, GQSVTRotation, structural shift, and projector
      coefficients. Require only the selected oriented value in metadata and no
      warm trigonometric/exponential evaluation.
- [ ] Compare the general `U=aI+bP` certificate bound with explicitly generated
      dense phase/reflection matrices, including nonideal stored coefficients;
      exercise `k*u>=1`, nonfinite, and every checked-overflow rejection without
      filling or syncing scratch.
- [ ] Through the pinned real adapter, prove `syncCompMatr()` resets the flag to
      `-1`, the scoped helper marks only the certified flag immediately before
      every apply, and a same-value epsilon setter reset is re-marked on the next
      apply. Through the private fake seam, reject wrong flag identity, wrong
      instruction/epsilon, uncertified proof, and a stale scratch generation
      after refill without making a native call for that instruction. Put an
      earlier successful instruction before the stale certificate and assert
      the documented basic guarantee. Source-scan for exactly two assignments:
      `= -1` only in `invalidate_comp_unitary()` and `= 1` only in
      `mark_comp_unitary()`.
- [ ] Assert cold and prepared paths produce identical full complex states for
      both state vectors and density registers; compare density output against
      an explicit `U rho U^dagger` reference rather than a left-only action.
- [ ] Add an asymmetric two-target dense operator and prove full-state agreement only when QuEST's least-significant-first target order is preserved.
- [ ] Exercise empty, one-state, zero-state, and mixed zero/one structural
      controls for each primitive family and the multi-qubit phase fallback.
      Cover the exact derived-control-count overflow. Prebuild Pauli words at
      the pinned mask boundary, accept index 63 and reject 64, and prove the
      explicit shifted-target overload preserves word order.
- [ ] Inject node-local sizes at either side of every trait profile boundary.
      Require the dense bound for exactly GQSVTRotation, X, Y, H, RotateX,
      RotateY, AxisRotation, both SqrtSwap orientations, DenseUnitary, and
      structured projector; prove diagonal and bespoke paths are not rejected.
- [ ] Execute one prepared circuit twice and require zero application storage
      blocks, zero native handle creates/destroys, zero persistent native
      compilations, and bit-identical owned-vector snapshots for both warm
      calls; structured instructions must report the exact expected scratch
      refill/sync counts.
- [ ] Verify staged structured counters on success, write failure, and sync
      failure, and require `instructions_applied` to advance only after final
      native application success.
- [ ] Assert prepared destruction returns live native handles to zero and cold return leaves none alive.
- [ ] Count `preparation_storage_blocks` from the exact nonempty backing list,
      require `application_storage_blocks==0`, and verify the cold erased worker
      merges preparation blocks/compilations on success while releasing all
      ephemeral resources before both success and application-failure returns.
- [ ] Verify the implementation-object category and all eight actual-capacity
      host categories use the exact formulas above, are disjoint, and sum with
      native and resident-scratch logical
      element bytes exactly into `total_modeled_prepared_host_bytes`. Prove the
      `Impl` shell is included exactly once, the outer handle and documented
      overheads are excluded, and `host_model_arithmetic_complete` remains true
      when only device accounting is unavailable.
- [ ] Include Task 13's resident/largest logical-qcomp bytes, actual
      scratch-entry capacity bytes, and coordinate workspace capacity bytes
      exactly once; require `structured_scratch_matrices` to equal the live
      distinct-arity count rather than a create/allocation count; keep workspace storage disjoint from lowered controls and
      Task 14 execution buffers. Inject each host arithmetic overflow and assert
      saturation, `overflow=true`, and
      `host_model_arithmetic_complete=false` only for affected host arithmetic.
- [ ] Report logical device element bytes only when derivable from public data; otherwise use `std::nullopt`/`device_model_available=false`. Keep process-global GPU-cache observations separate and never fold them into circuit memory totals.
- [ ] Implement all registered QuEST 4.3 applications through compile-time-exhaustive dispatch.
- [ ] Extend `CheckQuEST43Api.cmake` to compile/link the exact pinned
      `qreal`/`qcomp`, `CompMatr::isApproxUnitary`, sync, arbitrary-state-control,
      Pauli, and dense-apply surfaces used here. Build the public-header
      executable with only `quest_qsvt::quest_executor` and its PUBLIC
      transitive dependencies; do not add source-private include paths.
- [ ] Register API, validation, numerical, execution, stats, and public-header cases under unique
      `unittests.quest_executor.{api,validation,numerical,execution,stats,public_header}.` names.
      Require every focused case to appear exactly once in `ctest -N` output.

```bash
cmake --build out/build/clion-clang-debug \
  --target unit_tests_quest_executor --parallel 4
ctest --test-dir out/build/clion-clang-debug --output-on-failure \
  -R '^unittests\.quest_executor\.(api|validation|numerical|execution|stats|public_header)\.'
ctest --test-dir out/build/clion-clang-debug -N \
  -R '^unittests\.quest_executor\.(api|validation|numerical|execution|stats|public_header)\.'
```

- [ ] Confirm the four Slice 14 commits above are present, every acceptance
      case is green, and no additional catch-all Task 14 commit is necessary.

```text
feat(circuit): admit matrix payload numerics strictly
refactor(executor): validate lowered programs once
feat(executor): certify exact prepared operators
feat(executor): add cold and prepared QuEST execution
```

