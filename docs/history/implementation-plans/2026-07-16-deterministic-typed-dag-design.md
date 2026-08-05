# Deterministic Typed Circuit DAG and QuEST Executor — Design

> **Historical design specification (July 2026).** This document records the
> design intent before implementation and may differ from the shipped code.
> See the [active manual](../../index.md) for current contracts.

> **Historical specification.** The deterministic DAG and executor design
> remains the architectural record, but its handle-identity payload and test
> infrastructure passages were superseded on 2026-08-03 by exact-content
> canonicalization, rank-local preparation `ContentId`s, UUIDv4 test sandboxes,
> and responsibility-local CMake file sets. See [Circuit freezing and
> storage](../../architecture/circuit_freezing_and_storage.md) and [Correctness
> and evidence](../../development/correctness_and_evidence.md) for the current
> contracts.

**Goal:** Replace the current pointer-per-node circuit representation and
gate-inheritance execution surface with a backend-neutral, compile-time typed,
immutable deterministic circuit DAG and a robust QuEST 4.3 executor, while
preserving the dense-payload sharing that reduced degree-100, 1024 x 1024 QSVT
host storage from about 12.56 GiB to about 64 MiB.

## Stage boundary

This specification covers only the first independently shippable milestone:

1. deterministic unitary gate values and expression composition;
2. validated freezing into immutable DAG storage;
3. exact storage instrumentation;
4. cold and prepared QuEST execution;
5. migration of projected encodings, QSVT, GQSVT, diagnostics, Hadamard tests,
   and drivers to the new deterministic API.

Existing route-level postselection remains supported during this milestone,
but it is not represented as a unitary gate or circuit node. A validated
`GQSVTTransform` owns the postselection contract, and its high-level executor
returns the subnormalised state probability. Explicit conditioning is outside
the circuit executor. The later channel milestone will move this operation
into the unified channel DAG.

The later channel milestone will have a separate design and implementation
plan. It will add probabilistic mixtures, projection/postselection as quantum
operations, partial trace, density-matrix execution, sampled trajectories, and
stochastic-QSVT certificates. No provisional channel node, density-matrix
policy, stochastic ensemble, or random-number interface belongs in this
milestone.

The three currently installed `sampling` headers are broken prototypes rather
than supported consumers. This milestone removes them from the installed
header set and deletes the unsupported public declarations. Git history
retains them as migration evidence. Their replacement will be designed against
the completed deterministic API rather than adapted in place.

## Current problems to remove

The current `Circuit` has already achieved the important matrix-sharing
result, but it is not a robust typed DAG:

- Every node is a separate `shared_ptr`, sequences own vectors of owning child
  pointers, and public `root_handle()` exposes the storage representation.
- Public gates inherit mutable vector-bearing bases, carry a manually
  maintained `GateType`, and include QuEST in the backend-neutral declarations.
- `QuantumGate` and the transform/lowering visitors are separate manual gate
  registries. A new gate can compile while silently receiving an incorrect
  catch-all adjoint or incomplete control/shift behavior.
- Controlled gate classes duplicate their uncontrolled counterparts even
  though control is a structural circuit operation.
- Structural control currently leaves basis and logical-subspace projectors
  unchanged. That silently discards the requested control.
- `Circuit` owns an optional `GQSVTLayout` by value. Copy, adjoint, control, and
  shift can therefore copy dense isometries or leave semantic metadata stale.
- `Circuit::apply_with_stats()` traverses and reconstructs gates for every
  application. Controls and traversal frames repeatedly allocate vectors.
- Native resource ownership, diagonal/projector scratch, and storage statistics
  are split across several code paths and do not provide one complete resource
  account.
- Hadamard code and tests traverse raw nodes themselves, while QSVT helpers
  contain additional QuEST-native postselection and matrix resource handling.
- Installed core headers expose `Qureg` despite QuEST being a private target
  dependency.

The migration is an intentional low-level source break. High-level QSVT and
GQSVT mathematical routes, tagged py-qsp phase conventions, and driver behavior
remain stable.

## Compile-time and runtime boundary

“Compile-time circuit” means that node families, fixed gate arities,
capabilities, adjoint rules, validation requirements, formatting metadata, and
backend-lowering coverage are represented and checked by C++ types. Runtime
QSVT degrees, solver-produced phases, qubit indices, matrices, and isometries
remain immutable runtime values. A degree-8105 QSVT sequence must not produce
8105 nested C++ template instantiations.

The public layer uses C++23 concepts and expression values. Static expressions
retain their exact types; runtime-sized homogeneous sequences use one dynamic
expression type. Both freeze into the same runtime DAG.

Core functions are pure and return `std::expected`. They do not log or use
exceptions for expected validation failures. `{fmt}` formatters provide stable
error and diagnostic text; `spdlog` is used only by application, driver, and
execution boundaries that choose to emit those results.

## Public value types

Raw `int` and `double` arguments are replaced at the composition boundary by
small explicit values:

```cpp
namespace qsvt_tools::circuit {

struct Qubit {
  std::uint32_t value;
  auto operator<=>(Qubit const&) const = default;
};

struct QubitOffset {
  std::int32_t value;
  auto operator<=>(QubitOffset const&) const = default;
};

struct Radians {
  double value;
};

struct Control {
  Qubit qubit;
  bool on;
};

class Controls {
 public:
  [[nodiscard]] static auto make(std::span<Control const>)
      -> std::expected<Controls, BuildError>;
  [[nodiscard]] auto values() const noexcept -> std::span<Control const>;
};

struct RegisterShape {
  std::uint32_t qubits;
};

}  // namespace qsvt_tools::circuit
```

`Controls::make` rejects duplicate qubits. Overlap with targets is checked when
the control expression is frozen. `Radians` is finite-checked by the relevant
gate factory or during freezing. Qubit addition uses checked arithmetic;
negative or overflowing shifts are errors rather than wrapped indices.

Matrices, isometries, diagonal values, Pauli words, and structured projectors
use identity-bearing `shared_ptr<const Payload>` handles. Payload factories
validate and take ownership once. Equal matrix values are not content-hashed;
sharing is explicit by handle identity.

Matrix-bearing factories have a stricter numerical boundary than purely
structural factories. `make_unitary()`, `make_isometry()`, `make_diagonal()`,
and `make_dense_projector()` first admit the current floating-point environment
through the backend-neutral proof model described below. Failure returns the
public `BuildErrorCode::unsupported_numeric_environment` before tolerance,
dimension, finite-value, or residual validation. The factories never change the
caller's rounding or subnormal controls. `make_pauli_word()`, coordinate
projectors, and projector wrappers around an already-admitted handle perform no
floating-point proof and therefore do not require admission. This ordering is
part of the public error contract, not an implementation accident.

## Gate model and authoritative registry

Gate values are final immutable records, not subclasses. Fixed-arity gates
store targets in `std::array<Qubit, N>`. Runtime-arity gates expose read-only
spans into immutable owned values or payloads. Controlled gate classes and
`GateType` are removed; `control(expr, controls)` is the only control model.

One `boost::mp11::mp_list` is the authoritative deterministic gate registry.
The type-erased leaf variant, compile-time test matrix, and backend coverage
checks are derived from that list. A Boost.Hana tuple may be generated from the
MP11 list for heterogeneous `constexpr` metadata and tests, but Hana is not a
second registry and is not used in the execution hot path.

Every registered gate must define, without a permissive primary fallback:

- fixed or dynamic arity;
- immutable operand and parameter access;
- validation;
- exact adjoint transformation;
- payload visitation for storage accounting;
- `{fmt}` metadata;
- lowering for each supported backend.

Compilation fails if any registered gate lacks one of these definitions. The
adjoint implementation has no catch-all assumption that an unknown gate is
Hermitian.

The deterministic registry contains only unitary operations. Basis and logical
subspace projection are removed from it. Projector phase and projector
reflection remain because they are unitary. GQSVT input/output subspaces are
validated transform metadata and postselection remains an explicit high-level
execution step until the channel milestone.

### Immutable gate-record and trait contract

The 22 registry entries use directly constructible final records with private
storage, default value semantics, and read-only accessors. Constructing a gate
does not execute validation or allocate backend state. Payload and projector
descriptor factories validate the heavy immutable data once; explicit
`gate_traits<G>::validate()` checks the lightweight gate-to-target contract,
and `freeze()` repeats that check before publication. An invalid record is an
inert value and cannot become an executable `Circuit` without validation.

Fixed-arity records store `std::array<Qubit, N>` and return a fixed-extent
`std::span<Qubit const, N>`. Dynamic records take an owned
`std::vector<Qubit>` by value, preserve its semantic order, and return a
read-only dynamic-extent span. Every dynamic registry gate requires at least
one target. A controlled global phase is represented by an
`exp(i phi) I` dense or diagonal unitary on one target, not by a zero-arity
exception or a new gate type.

The records and parameters are:

| Gate | Constructor parameters beyond the gate name |
|---|---|
| `GQSVTRotation` | `Qubit`, `Radians theta`, `Radians phi`, `Radians lambda = {0}` |
| `PauliX`, `PauliY`, `PauliZ`, `Hadamard`, `Phase`, `TGate` | `Qubit` |
| `RotateX`, `RotateY`, `RotateZ` | `Qubit`, `Radians angle` |
| `AxisRotation` | `Qubit`, `Radians angle`, `Eigen::Vector3d axis` |
| `Swap`, `SqrtSwap` | `Qubit`, `Qubit` |
| `MultiQubitPhaseFlip` | `std::vector<Qubit>` |
| `MultiQubitPhaseShift`, `PhaseGadget` | `std::vector<Qubit>`, `Radians angle` |
| `PauliString` | `std::vector<Qubit>`, `PauliHandle` |
| `PauliGadget` | `std::vector<Qubit>`, `PauliHandle`, `Radians angle` |
| `DiagonalUnitary` | `std::vector<Qubit>`, `DiagonalHandle` |
| `DenseUnitary` | `std::vector<Qubit>`, `UnitaryHandle` |
| `ProjectorPhase` | `std::vector<Qubit>`, `ProjectorHandle`, `Radians phase` |
| `ProjectorReflection` | `std::vector<Qubit>`, `ProjectorHandle` |

Only payload handles carry identity. Adjoint never constructs a replacement
gate, negates stored parameters, or creates an adjoint payload. It changes an
`Orientation` value. Self-adjoint entries canonicalize to `forward`; all other
entries toggle `forward` and `adjoint`. Backend lowering interprets orientation
exactly, including `R(theta, phi, lambda)^dagger`, `S^dagger`, `T^dagger`,
inverse square-root swap, conjugated diagonals, dense conjugate transpose, and
oriented projector phase/reflection access. The self-adjoint list is exactly
Pauli X/Y/Z, Hadamard, Swap, MultiQubitPhaseFlip, and PauliString.
`ProjectorReflection` is deliberately oriented: a rounded stored dense or
isometry-generated projector need not be exactly Hermitian, so adjoint lowering
must access its conjugate transpose even though the ideal mathematical
reflection is self-adjoint. This preserves payload identity and makes the
native cache key `(payload identity, representation, orientation)` sufficient.

`gate_traits` has an intentionally undefined primary template. Every explicit
specialization provides this exact vocabulary:

```cpp
template<std::size_t N>
struct fixed_arity : std::integral_constant<std::size_t, N> {};

template<std::size_t Minimum = 1>
struct dynamic_arity {
  static constexpr std::size_t minimum = Minimum;
};

struct self_adjoint_rule {};
struct oriented_adjoint_rule {};

using validation_result = std::expected<void, circuit::BuildError>;

template<class>
struct gate_traits;  // intentionally undefined

template<>
struct gate_traits<RotateX> {
  using arity = fixed_arity<1>;
  using capabilities = circuit::unitary_capabilities;
  using adjoint_rule = oriented_adjoint_rule;
  inline static constexpr std::string_view name = "rotate_x";
  inline static constexpr std::array scalar_names{
      std::string_view{"angle"}};

  static auto targets(RotateX const&) noexcept
      -> std::span<circuit::Qubit const>;
  static auto validate(RotateX const&) -> validation_result;
  static constexpr auto adjoint_orientation(Orientation) noexcept
      -> Orientation;
  static auto scalar_values(RotateX const&) noexcept
      -> std::array<double, scalar_names.size()>;

  template<class Visitor>
  static constexpr void visit_payloads(RotateX const&, Visitor&&);
};
```

Scalar order is `theta, phi, lambda` for `GQSVTRotation`; `angle` for axial
rotations, multi-qubit phase shift, phase gadget, and Pauli gadget;
`angle, axis_x, axis_y, axis_z` for `AxisRotation`; and `phase` for
`ProjectorPhase`. Other lists are empty. Payload visitation supplies a stable
role plus the typed handle. Projector gates visit the shared projector handle
and its reachable isometry or dense-projector handle. Zero-payload traits
provide an explicit no-op visitor.

All registered gates carry `unitary_capabilities`. The capability tags and
`unitary_capabilities` therefore live in `circuit/capabilities.hpp` when the
registry is introduced; the expression task consumes that file rather than
redeclaring the tags. A compile-time `CompleteGateTraits<G>` check requires the
exact arity, capability, adjoint-rule, name, scalar, target, validation,
orientation, and payload-visitor interface for every registry entry.

Gate validation preserves target order and reports the first deterministic
failure: arity/emptiness, first duplicate target, first nonfinite scalar, null
payload, payload/target dimension mismatch, then gate-specific axis, Pauli, or
projector constraints. A matrix-bearing payload factory instead reports
`unsupported_numeric_environment` before its existing tolerance, shape,
finite-value, numerical-residual, and byte-count order. Context fields use these
stable meanings:

- `duplicate_target`: `[qubit, first_index, duplicate_index]`;
- `empty_targets`: no context;
- `nonfinite_parameter`: `[scalar_ordinal]`;
- `invalid_axis`: no context for a finite non-unit axis;
- `invalid_pauli_word`: `[index, unsigned_char]` for an invalid symbol, or
  `[word_length, target_count]` for a gate mismatch;
- `invalid_payload`: `[row, column]` or `[index]` for the first nonfinite
  entry, and `[payload_ordinal]` for a null gate handle;
- `invalid_matrix_dimension`: `[rows, columns]`, `[vector_size]`, or
  `[expected_dimension, actual_dimension]`;
- `nonunitary_matrix`: `[dimension]` for a dense residual or
  `[first_bad_index]` for a diagonal entry;
- `invalid_isometry`: `[rows, columns]`;
- `invalid_projector`: `[reason, ...details]`, where reason ordinals are `0`
  nonfinite (`[0, row, column]`), `1` non-Hermitian (`[1, dimension]`), `2`
  non-idempotent (`[2, dimension]`), `3` coordinate index out of range
  (`[3, basis_position]`), `4` duplicate coordinate index
  (`[4, duplicate_position]`), `5` null nested handle (`[5]`), and `6`
  target-dimension mismatch (`[6, expected, actual]`);
- `unsupported_numeric_environment`: no numeric context;
- `arithmetic_overflow`: `[field_ordinal]`.

Matrix scans use row-major logical index order. Relative validation accepts a
finite nonnegative tolerance and compares the Frobenius residual with
`relative * max(1, reference.norm())`. Unitaries check `U^dagger U = I`;
isometries require nonempty power-of-two row and column dimensions, rows at
least columns, and `V^dagger V = I`; dense projectors check Hermiticity and
idempotence; diagonals require finite unit-modulus entries; Pauli words are
nonempty uppercase `I/X/Y/Z`. Byte counts use checked multiplication.
Nonfinite tolerance reports `nonfinite_parameter` with context `[0]`; negative
tolerance reports `invalid_payload` without numeric context. Dense-projector
nonfinite entries use `invalid_projector` reason `0`, while other payload
factories use `invalid_payload`. Byte field ordinals are `0` unitary, `1`
isometry, `2` diagonal, `3` Pauli word, and `4` dense projector.

## Typed expression layer

The stable public DSL consists of immutable values and pure combinators:

```cpp
template<class T>
concept UnitaryGate = boost::mp11::mp_contains<
    gate_registry, std::remove_cvref_t<T>>::value;

template<class T, class Capability>
inline constexpr bool has_capability_v = boost::mp11::mp_contains<
    typename expression_traits<std::remove_cvref_t<T>>::capabilities,
    Capability>::value;

template<class Subset, class Superset>
concept CapabilitySubset = boost::mp11::mp_empty<
    boost::mp11::mp_set_difference<Subset, Superset>>::value;

template<class T>
concept Expression = requires {
  typename expression_traits<std::remove_cvref_t<T>>::capabilities;
  typename expression_traits<std::remove_cvref_t<T>>::category;
};

template<class T>
concept Adjointable = Expression<T> &&
    has_capability_v<T, adjoint_capability>;

template<class T>
concept Controllable = Expression<T> &&
    has_capability_v<T, control_capability>;

template<class T>
concept Relocatable = Expression<T> &&
    has_capability_v<T, shift_capability>;

[[nodiscard]] constexpr auto gate(UnitaryGate auto value);

template<Expression... E>
[[nodiscard]] constexpr auto sequence(E&&... expressions);

template<std::ranges::input_range R>
  requires Expression<std::ranges::range_value_t<R>>
[[nodiscard]] auto sequence(R&& expressions);

template<Adjointable E>
[[nodiscard]] constexpr auto adjoint(E&& expression);

template<Controllable E>
[[nodiscard]] auto control(E&& expression, Controls controls);

template<Relocatable E>
[[nodiscard]] constexpr auto shift(E&& expression, QubitOffset offset);

template<Expression E>
[[nodiscard]] constexpr auto share(E&& expression);

template<class Caps, Expression E>
  requires CapabilitySubset<Caps, capabilities_t<E>>
[[nodiscard]] constexpr auto weaken(E&& expression);
```

The unfrozen expression-trait categories are closed and explicit. They live in
`qsvt_tools::circuit::detail` and are named `gate_category`,
`static_sequence_category`, `dynamic_sequence_category`, `adjoint_category`,
`control_category`, `shift_category`, `shared_category`, and
`weakened_category`. The `expression_traits` primary remains undefined; each
supported wrapper has an explicit specialization. `StaticSequence<>` is the
sequence identity and retains all `unitary_capabilities`.

Every wrapper owns private immutable storage and exposes only this read-only
vocabulary:

- `GateExpr::value() -> G const&`;
- `StaticSequence::expressions() -> tuple const&`;
- `DynSeq::expressions() -> span<Round const>`;
- `AdjointExpr::expression() -> E const&`;
- `ControlExpr::expression() -> E const&` and
  `controls() -> Controls const&`;
- `ShiftExpr::expression() -> E const&` and
  `offset() -> QubitOffset`;
- `SharedExpr::expression() -> E const&` and `identity() -> E const*`, without
  exposing the owning `shared_ptr`;
- `WeakenedExpr::expression() -> E const&`.

Every reference, span, and pointer accessor is const-lvalue-qualified and
unavailable on temporaries; the value-returning `offset()` remains safe on an
rvalue. Range materialization follows the yielded element reference category,
so a temporary borrowed view over an lvalue source copies its elements and
does not mutate that source. An explicitly owned rvalue `vector<Round>` may
transfer its contiguous allocation into `DynSeq`.

Variadic `sequence` produces a statically typed expression. Range-based
`sequence` produces a homogeneous dynamic sequence whose C++ type and template
depth are independent of its length. A frozen `Circuit` also models
`Expression`, allowing an oracle or subcircuit to be frozen once and referenced
many times without copying nodes or payloads.

The range overload materializes `DynSeq<Round>`. Degrees 1, 128, and 8105
therefore have the same C++ type. `share(expr)` gives one subexpression an
explicit identity during a freeze so repeated occurrences emit one local node;
there is no implicit structural or content hash.

Capabilities are represented as MP11 type sets. Sequence computes the
intersection of child capabilities, structural wrappers preserve only the
capabilities their operation supports, and `weaken<Caps>(expr)` may remove but
never add capabilities. Unsupported operations therefore fail constraints
rather than returning runtime “unsupported” errors. This capability mechanism
remains useful to the future channel layer without introducing any channel
type now.

Expression wrappers do not execute, expose mutable collections, or allocate
backend resources. Runtime validation occurs once at `freeze`.

## Freezing and canonical form

```cpp
template<Expression E>
[[nodiscard]] auto freeze(E&& expression, RegisterShape shape)
    -> std::expected<Circuit<capabilities_t<E>>, FreezeError>;
```

Freezing is a two-pass operation:

1. validate operands, payloads, register bounds, and composition contracts;
   normalize the expression; count exact storage requirements;
2. reserve each required pool once and emit the canonical graph.

Validated local factories reject malformed controls, parameters, and payloads
as early as possible. Freeze performs composition-dependent validation after
all shifts and wrappers have been resolved. Publication has the strong
exception guarantee: failure leaves imported circuits and payloads untouched
and publishes no partially built `FrozenGraph`.

The public template remains available to downstream expression code through
the installed `detail/freeze_impl.hpp`, but that header performs only
compile-time category dispatch into a non-template, type-erased planner
interface. Arena vectors, graph mutation, ownership internals, and test
instrumentation remain source-private.

Normalization is deliberately small and semantics-preserving:

- remove empty sequences and unwrap singleton sequences;
- flatten unshared local nested sequences while retaining imported circuits and
  explicit-share roots as opaque barriers;
- cancel double adjoints;
- remove zero shifts and combine nested shifts with checked arithmetic;
- remove empty controls and combine direct unshared local nested controls into a
  fresh node;
- reject duplicate qubits within one explicit `Controls` value, deduplicate the
  same qubit/state across compatible nested whole-root guards, and reject
  opposite nested states or control/target overlap.

There is no general optimizer, matrix content hashing, gate cancellation, or
commutation rewrite in this milestone.

Implementation is staged across the freezer tasks. Task 6 validates all gate,
register, shift, control, and import contracts; normalizes empty expressions;
treats `weaken` as transparent; memoizes explicit shares; and imports frozen
circuits. It intentionally retains singleton/nested sequences, double
adjoints, zero/nested shifts, and empty/nested controls as structural nodes.
Task 7 adds the remaining canonical rewrites listed above. Tests in Task 6 must
not assume Task 7 node counts.

Task 7 rewrites the plan persistently: a rewrite creates a new planned value
and never mutates a node that another logical occurrence may share. Content is
canonicalized before `SharedExpr` publishes its memo entry, after which that
root is a rewrite barrier. Imported roots are also opaque. An iterative
reachability compaction removes superseded local nodes in original topological
order and remaps local IDs before storage is counted, so eliminated wrappers
consume neither persistent storage nor artificial checked-count limits.
`AdjointNode(SequenceNode)` remains structural; later iterative lowering owns
the reversed semantic child order and orientation without duplicating shared
subgraphs.

`FreezeError` is structured. It records an error code, logical expression path,
gate name when applicable, and relevant numeric context. An `invalid_gate`
error additionally owns the originating `BuildError`; the established numeric
context is not repurposed to encode its cause. Gate names always refer to
static `gate_traits<G>::name` storage. Expression paths are deterministic: the
root is empty, a sequence appends its zero-based child index, each unary
wrapper appends zero, and `weaken` is transparent. Invalid shared content is
reported at its first left-to-right logical occurrence and is memoized only
after successful validation.

Overflow and resolved-qubit contexts are fixed:

- node ID: `[planned_nodes]`;
- segment slot: `[planned_imports]`;
- pool offset: `[pool_ordinal, planned_elements]`;
- byte count: `[pool_ordinal, count, sizeof_element]`;
- signed qubit underflow or overflow: `[original_qubit, offset]`;
- register bounds: `[resolved_qubit, register_qubits]`;
- conflicting control or control/target overlap: `[resolved_control_qubit]`.

Pool ordinals are edges `0`, qubits `1`, controls `2`, scalars `3`, payload
indices `4`, and the typed payload table `5`. A negative offset is valid when
every resolved qubit remains nonnegative; `negative_shift` means resolved
underflow, not merely an offset below zero. Validation includes:

- finite angles, axes, matrix entries, and diagonal entries;
- nonnegative, in-register, distinct targets and controls;
- fixed and dynamic arity contracts;
- square power-of-two dense unitary dimensions;
- relative-tolerance unitarity and Hermiticity policies;
- normalized rotation axes;
- valid Pauli symbols and matching word/target lengths;
- normalized isometries and dimensionally consistent structured projectors;
- checked pool, node-ID, edge-slice, qubit, and byte-count arithmetic.

## Immutable DAG storage

`Circuit<Caps>` is a small value-semantic handle containing one
`shared_ptr<const FrozenGraph>`. `FrozenGraph` stores the register shape, a root
segment handle, and its local root `NodeId`. Nodes are private. For readability,
unqualified `Circuit` in this document means the full-capability unitary alias.
`Caps` must be a unique MP11-compatible type-list subset of
`unitary_capabilities`; a duplicate, strengthened, or non-list type cannot
instantiate `Circuit`. The exact compatible list container is preserved so a
valid `weaken<Caps>` expression always has a valid
`Circuit<capabilities_t<E>>` result. The circuit trait category is
`detail::frozen_expression_category`, declared with the circuit type rather
than the unfrozen wrapper traits.

`Circuit` exposes no graph or expression accessor. A private
`detail::CircuitAccess` friend supplies ownership and root data to the freezer
and later internal consumers. Re-freezing a circuit with the same shape returns
a handle copy. Re-freezing with a different compatible shape creates only a
new `FrozenGraph` view over the same root segment and node after its cached
semantic summary fits the requested register. The original shape is not a
hard local-arity bound for a circuit imported beneath a checked shift.
Circuit rvalue construction and assignment retain the source graph handle
rather than nulling it: they are noexcept copy-like value operations. A source
object therefore remains observable and re-freezable after an rvalue operation.

Each materializing freeze emits one contiguous `ArenaSegment`; handle-copy and
compatible shape-alias fast paths emit none. A segment owns a deduplicated
table of imported `SegmentHandle` values, plus compact vectors
for node records, child edges, dynamic qubit operands, controls, and scalar
parameter banks. Slot zero identifies the current segment. `NodeRef` contains a
segment-local import slot plus a local `NodeId`; imported segments resolve their
own references through their own import tables. Combining independently frozen
graphs therefore cannot reinterpret an old graph-relative segment index.

Task 6 introduces a private `SegmentHandle` abstraction backed initially by
shared ownership; Task 7 replaces only its implementation with iterative
intrusive teardown. Arena records use `Slice32{offset, count}`. A gate record
contains a `uint16_t` registry ordinal plus target, scalar, and payload-index
slices; a sequence contains an edge slice; adjoint contains one `NodeRef`;
control contains a `NodeRef` and control slice; shift contains a `NodeRef` and
checked `int64_t` signed offset. Public `QubitOffset` values remain `int32_t`,
but a legal nested net shift can exceed that width while its resolved qubits
remain within the `uint32_t` register domain. The payload-index bank addresses
a deduplicated variant table of
`UnitaryHandle`, `IsometryHandle`, `DiagonalHandle`, `PauliHandle`,
`DenseProjectorHandle`, and `ProjectorHandle`. Nodes never contain a
`gates::Gate`, vector, owning child pointer, or Eigen value. Import slot
`n > 0` maps to `imports[n - 1]`.
The registry has a compile-time capacity assertion of at most 65,536 entries,
and conversion from the generated registry index to `uint16_t` is statically
checked.

Identity is explicit and local. `SharedExpr` memoization uses its exposed
pointer identity only during one freeze: copies share, independent `share`
calls do not, and there is no cross-freeze memoization. Frozen circuits
deduplicate the import table by segment identity, never by `FrozenGraph`
address; imported-root memoization separately keys `(segment identity,
NodeId)`, so different roots in one segment share one import slot. A shared
circuit expression adds no extra physical node.
Payloads deduplicate by typed handle identity, never by content. Memoization
reuses only the intrinsic node plan and raw semantic summary; each logical
occurrence still validates its surrounding shift, controls, and register shape.
This permits one shared raw subexpression to be rebased differently at multiple
occurrences without hiding an occurrence-specific error.

Every `FrozenGraph` caches a source-private semantic summary containing sorted
used qubits, sorted target qubits, and the control states that guard the whole
root through transparent adjoint/shift wrappers. Used qubits validate shifts
and shape aliases; target qubits validate outer control overlap; root guards
validate only genuinely nested whole-expression controls and must not reject a
valid sequence merely because different internal gates use opposite control
states. A nonempty sequence's whole-root guards are the exact control/state
pairs in the intersection of every nonempty child's guards; an empty sequence
has none. Thus singleton and uniformly guarded sequences retain their guards,
while differing branches do not manufacture a conflict.

Nodes are emitted in topological order, local children precede parents, and
cross-segment edges point only to already-published frozen segments. These
rules guarantee acyclicity by construction. Reusing an imported oracle many
times adds one imported-segment handle and repeated non-owning edge references,
not one owning pointer per occurrence.

Pass one owns a complete build plan and validates in deterministic
pre-order/left-to-right path order without publishing. Pass two creates a
wholly private segment, calls `reserve` exactly once for every pool and import
table, emits children post-order, and publishes only after all records and
imports are complete. A local `NodeId` is its node-vector index, so every local
child ID is smaller than its parent; imported references are already published
and exempt from local numeric ordering. Sequence edge slices preserve semantic
order.

`NodeId`, import slots, pool offsets, and counts use checked fixed-width
conversions. Sequence and dynamic-operand nodes contain offset/count slices
into their segment’s pools. Node records contain no owning child pointers and
no Eigen matrices. Freeze, semantic walking, formatting, preparation, and
statistics are iterative.

Copying a circuit copies only the graph handle. Freezing adjoint, control, or
shift around an existing circuit adds at most one small wrapper node/segment
and no dense payload. Reusing a frozen oracle through a runtime QSVT sequence
imports its segment once even when it has O(d) logical occurrences.

Task 7's intrusive `SegmentHandle` contains one raw segment pointer. A new
segment starts with reference count one and is owned by a handle before any
reserve or emission can fail. Copies retain with relaxed ordering; final
release uses acquire-release ordering; copy assignment retains the new segment
before releasing the old. The final owner pushes the segment onto an intrusive
pending list, detaches and nulls every imported handle before deletion,
decrements those imports, and iteratively pushes imports whose count reaches
zero. Only this allocation-free path deletes an `ArenaSegment`; vector
destruction must never recursively release an import chain.
This private intrusive refinement is required specifically so teardown of deep
import chains is iterative and allocation-free; it does not change public
`Circuit` value semantics.

The deep acceptance is staged. Task 7 freezes and destroys a 100,000-segment
imported-wrapper chain and verifies source-private live-segment accounting
returns to its baseline, including shared fan-in. Tasks 8, 9, and 10 add the
iterative inspect/count, recording, and preparation checks respectively. The
milestone acceptance then exercises all stages together.

The public inspection surface is semantic rather than representational:

```cpp
struct NodeKey { std::uint64_t value; };
struct PayloadKey { std::uint64_t value; };

struct NodeView {
  NodeKey id;
  NodeCategory category;
  std::size_t child_count;
  std::string_view gate_name;
  std::span<Qubit const> targets;
  std::span<Control const> controls;
  std::span<double const> scalars;
  std::span<PayloadKey const> payload_keys;
  std::int64_t shift_offset;
};

[[nodiscard]] auto required_qubits(Circuit const&) noexcept -> std::uint32_t;
[[nodiscard]] auto logical_gate_count(Circuit const&) -> std::size_t;
[[nodiscard]] auto storage_stats(Circuit const&) -> CircuitStorageStats;
template<class Visitor> auto walk(Circuit const&, Visitor&&) -> void;
[[nodiscard]] auto format_as(Circuit const&) -> std::string;
```

`walk` is iterative logical structural pre-order over occurrences: a wrapper
precedes its child, sequence children are left-to-right, imports are
transparent, and shared physical nodes are revisited for every incoming edge.
One physical node or typed payload identity receives the same zero-based
first-discovery ordinal during one walk, but `NodeKey` and `PayloadKey` are
traversal-scoped strong values and never contain an address. `child_count` makes
the stream reconstructible. Targets, controls, and 64-bit shift offsets are
structural local values rather than accumulated execution state. In particular,
public `walk` does not reverse a sequence beneath an adjoint and is not an
execution-order lowering interface. Task 9 owns adjoint reversal and wrapper
accumulation. View spans are const and expire when the visitor callback returns.
`walk` never exposes arena vectors, segment slots, child handles, ownership
handles, or pointer-derived tokens.

Task 8 also introduces one source-private, bounds-checked
`semantic_view_v1` cursor API. It provides `root()`, `node(cursor)`,
`child(cursor, index)`, structural operand spans, the runtime gate ordinal, and
validated payload-at-index access. Each operation returns a structured internal
failure and validates the selected root, node IDs, import slots, pool slices,
registry ordinals, and payload indices before exposing a view. Task 9 reuses
this cursor directly because execution-order traversal cannot be reconstructed
from the public pre-order stream. The adapter may expose typed payload-handle
borrows inside the source tree, but never through public inspection APIs.

`required_qubits` is zero for an empty circuit and otherwise one plus the
maximum final used qubit in the cached semantic summary, including controls.
It is independent of unused register-shape slack and performs no allocation.
`format_as` is a deterministic iterative structural s-expression using the
same order and this exact grammar:

```text
(empty)
(gate NAME targets=[...] scalars=[...] payloads=[CATEGORY,...])
(sequence CHILD...)
(adjoint CHILD)
(control controls=[Q=0|1,...] CHILD)
(shift offset=N CHILD)
```

Qubit, control, scalar, and payload-category operands are comma-separated with
no spaces. Scalars use `{fmt}` formatting `"{:.17g}"`; controls use decimal
qubits and `0` or `1` states. Payloads print their semantic categories only,
never traversal keys, identities, addresses, or contents. The format also omits
segment slots, capacities, and ownership details. Copies and compatible shape
aliases format identically. `root_handle()`, public node variants, and
mutable-looking layout attachment are removed.

Task 6 tests use a source-private snapshot inspector and injected checked-count
limits. The inspector returns values only: planned/emitted sizes, actual
capacities, reserve-call counts, node kinds, local references, and opaque
identity tokens. It never returns arena containers, ownership handles, or
mutable references. Artificial limits make every fixed-width overflow path
testable without enormous allocations. Task 8's public semantic walk remains
separate.

## Transform metadata

Circuit structure and QSVT meaning are separate values. A circuit cannot own an
optional GQSVT layout.

`QSVTTransform` and `GQSVTTransform` contain:

- a deterministic frozen circuit;
- a shared validated logical-layout payload;
- route, parity, normalization, and postselection contract;
- the existing guarantee and provenance records.

Logical layouts store shared isometry payload handles instead of dense Eigen
matrices by value. Shifted layouts reuse the isometry handle and checked-shift
only their qubit metadata. Transform factories are the only way to construct
route-bearing layouts.

`ProjectedUnitaryEncodingCircuit` stores one frozen unitary. Its adjoint is a
lazy typed expression over that circuit, not a separately materialized circuit.
The standard matrix overload creates the projected encoding once and reuses
the same unitary and projector payloads throughout both QSVT branches.

The multiplication route no longer inserts a nonunitary logical projector into
the unitary circuit. Its transform records the required output projection;
checked high-level execution applies that postselection explicitly and reports
failure without pretending it is a controllable unitary gate.

High-level QuEST transform execution returns a `PostselectionResult` containing
input and output success probabilities and leaves the selected state
subnormalised. `condition(Qureg&, PostselectionResult const&)` is a separate,
explicit operation that rejects zero probability. This preserves every current
GQSVT route without adding a postselection node to the deterministic DAG.

## Target and dependency split

The existing `quest_qsvt::qsvt_tools` target remains the public aggregate so
downstream target names and install layout do not change. Internally it is
split into:

```text
circuit_core
  strong values, gate registry, expression DSL, freeze, arena, stats
  PUBLIC: Eigen, fmt, range-v3, Boost.MP11, Boost.Hana
  no QuEST, no spdlog, no driver utilities

quest_executor
  QuEST 4.3 lowering, cold apply, prepared execution, native RAII/stats
  depends on circuit_core and QuEST

qsvt_transforms
  projected encodings, standard QSVT, GQSVT routes, validated layouts
  depends on circuit_core and the existing QSP convention/solver targets

qsvt_analysis
  backend-neutral guarantees and deterministic error analysis
  depends on qsvt_transforms

qsvt_quest_diagnostics and qsvt_hadamard
  QuEST-bearing empirical diagnostics and overlap pipelines
  depend on qsvt_transforms and quest_executor

qsvt_tools
  supported umbrella target preserving quest_qsvt::qsvt_tools
```

Backend-neutral installed headers do not include `<quest.h>` or expose
`Qureg`. QuEST-specific APIs live under a backend header and link QuEST
publicly where their declarations require it. Every installed header receives
a standalone compile test.

Task 14 publishes `qsvt_quest_executor`; the final package uses
`EXPORT_NAME quest_executor` and the
build-tree alias `quest_qsvt::quest_executor`. Because
`backend/quest_executor.hpp` names `Qureg`, it includes `<quest.h>` and the
executor target links `QuEST::QuEST` as a `PUBLIC` dependency; a downstream
consumer receives the include path and ABI without relying on the test target's
private includes. The target declares an installable CMake `FILE_SET HEADERS`
containing the executor header and the backend-neutral
`circuit/circuit.hpp`/semantic-view surface. Task 14 tests that file set from a
genuinely public-only compile-and-link target. Task 23 adds the final
`install(TARGETS ... FILE_SET HEADERS)`/export consumer workflow; Task 14 does
not claim that the repository-wide optional-QuEST install migration is already
complete.

## Backend contract

Backend support is compile-time exhaustive. A backend declares its supported
gate registry and supplies lowering for every registered gate. MP11-generated
static assertions reject missing, duplicated, or extra lowering entries. The
coverage detector is SFINAE-safe: a missing `error_type`, a missing or malformed
type list, or a lowering with the wrong return type evaluates false instead of
causing an unrelated hard error.

The frozen arena contains a gate ordinal and operand-bank slices, not an object
of type `G`. Task 9 therefore removes the Task 4
`gates::OrientedGateView<G>{G const&, ...}` and defines the final backend view in
`qsvt_tools::circuit`:

```cpp
template<gates::UnitaryGate G>
struct OrientedGateView final {
  gates::Orientation orientation{};
  std::span<double const> scalars{};
  std::span<PayloadKey const> payload_keys{};
};
```

`G` is a compile-time phantom selected from the validated runtime ordinal. The
view, resolved-target span, and accumulated-control span borrow storage only for
the `lower` callback; a backend copies anything it retains. Lowering never
reconstructs `G`. Payload keys describe sharing but are not payload handles.
Task 10 obtains actual immutable payload-handle borrows only through the
source-private semantic cursor and its explicit `lowering_traits<G>`.

A recording backend is implemented first. It lowers circuits to a stable
instruction description without simulation and is used to test structural
adjoint, control, shift, ordering, and normalization independently of QuEST.
The QuEST backend is differentially tested against that description and direct
dense references.

Recording domain failures are structured and the error value is
allocation-free:

```cpp
enum class RecordingErrorCode : std::uint8_t {
  invalid_node_ref,
  invalid_slice,
  invalid_gate_ordinal,
  invalid_payload_index,
  cycle,
  shift_overflow,
  qubit_out_of_range,
  control_conflict,
  control_target_overlap,
  instruction_overflow
};

struct RecordingError {
  RecordingErrorCode code{};
  std::optional<std::size_t> logical_instruction{};
  std::string_view gate{};
  std::array<std::int64_t, 4> context{};
  std::uint8_t context_size{};
};
```

The optional instruction index is zero-based and absent before a gate has been
selected. `gate` is the static trait name or empty for structural failures.
Normal `std::bad_alloc` propagation remains the standard-library allocation
contract rather than being translated into a domain error.

`RecordingBackend` owns the instruction vector and transfers it with
`finish() &&`. `record` retains one graph handle for the complete traversal,
builds a private result, and publishes only on success. A returned `Recording`
owns copied targets, controls, scalars, orientations, and payload keys, but no
circuit or payload handles, so it neither depends on the circuit lifetime nor
pins matrix storage. Payload keys are zero-based, traversal-scoped alias labels
assigned in semantic emission order from typed handle identity. Repeated
shared/imported identities reuse a key, which `Recording::format` renders as
`payload#N`; equal key values from separate recordings do not establish payload
equivalence. A recorded instruction therefore has no default equality that
could imply matrix or circuit equivalence.

`Recording::format()` has one exact, pointer-free grammar. An empty recording
is `(recording)`. Otherwise it is:

```text
(recording (instruction index=N gate=NAME orientation=forward|adjoint targets=[Q,...] controls=[Q=0|1,...] scalars=[S,...] payloads=[payload#K,...]) ...)
```

`Q` denotes a decimal qubit value and is rendered without a literal prefix.
Operand lists are comma-separated without spaces, scalar values use `{:.17g}`,
and adjacent instructions are separated by one space. The format contains no
cursor keys, addresses, segment slots, capacities, or ownership details.

The source-private `execution_walk_v1.hpp` performs execution-order traversal
for both Task 9 recording and Task 10 preparation. It uses the semantic cursor,
an explicit enter/leave stack, and an active-path set for cycle detection. Each
frame carries a checked 64-bit accumulated shift and adjoint state. Adjoint
sequences schedule children in reverse and gate orientation is obtained only
through `gate_traits<G>::adjoint_orientation`; self-adjoint gates remain
forward. Controls are resolved when their wrapper is entered, scoped to its
child, and restored on leave. Before emission they are sorted by ascending
resolved qubit; compatible same-state duplicates collapse to one control.
Conflicting states report the earlier active occurrence as `first_state` and
the later occurrence as `second_state`. The walker defensively rejects
shift/qubit overflow, register-bound failures, conflicting controls,
control-target overlap, instruction-count overflow, and malformed cursor state.
It revisits shared nodes per logical occurrence and never recurses, including
for a 100,000-wrapper graph.

The walker is backend-neutral and its source-private emission carries the
validated semantic cursor/node, resolved targets and controls, orientation, and
zero-based instruction index. Namespace-scope policies dispatch the already
validated runtime ordinal through one registry-generated constexpr function
table. The recording policy maps the cursor's typed payload identities to
public numeric keys. Task 10's policy instead borrows the same cursor's actual
immutable payload handles for `lowering_traits<G>`. The public
`OrientedGateView<G>` remains key-only, and neither policy reconstructs `G`.
Traversal failures also remain source-private and are mapped by each outer
backend adapter. `execution_walk_v1` never names or returns `RecordingError`;
recording maps failures to that type, while Task 10 retains
`ExecutionFailureV1` unchanged as the traversal alternative of its private
`LoweringError`. This preserves the explicit semantic, cycle, shift, range,
conflict, overlap, and instruction-overflow categories; `SemanticFailure`;
optional logical instruction; static gate `string_view`; fixed four-element
`int64_t` context; and context size. Task 14 alone visits and formats those
typed fields into public `PrepareError`; it never parses a private error string.
Policy-specific emission failures remain policy-native.

Task 10's only additional lowering failure is a distinct
`OperandBankOverflow`. It carries a strong bank enum with exactly targets,
controls, scalars, and payloads plus the exact untruncated current size and
append count, would-be logical instruction, and gate name. All four checked
bank additions are validated before any bank is mutated, preserving private
publication and preventing a partially appended instruction.

Failure precedence is cursor validation, wrapper shift/control validation,
gate-target resolution, normalized control/target overlap, instruction limit,
then backend lowering. Cursor and wrapper failures have neither a logical
instruction nor gate name. After phantom `G` selection, gate-local failures
carry the zero-based would-be instruction and `gate_traits<G>::name`. Context
payloads are fixed as follows: invalid node reference `[value]`; invalid slice
`[field, value]`, where targets, scalars, payload indices, edges, and controls
are fields 0 through 4; invalid ordinal `[ordinal]`; invalid payload index
`[index]`; cycle `[]`; shift overflow `[accumulated, local]`; qubit range
`[original, shift, register_qubits]`; control conflict
`[resolved_qubit, first_state, second_state]`; control-target overlap
`[resolved_qubit]`; and instruction overflow `[]`.

Backends do not inspect private arena storage directly. A private, versioned
read-only traversal interface supplies validated node views. The only installed
bridge into that interface is a backend-neutral, opaque lifetime token:

```cpp
namespace qsvt_tools::circuit {

namespace detail {
struct SemanticCircuitViewAccessV1;
}

class SemanticCircuitViewV1 final {
 public:
  SemanticCircuitViewV1(SemanticCircuitViewV1 const&) noexcept = default;
  SemanticCircuitViewV1(SemanticCircuitViewV1&& other) noexcept
      : graph_(other.graph_) {}
  auto operator=(SemanticCircuitViewV1 const&) noexcept
      -> SemanticCircuitViewV1& = default;
  auto operator=(SemanticCircuitViewV1&& other) noexcept
      -> SemanticCircuitViewV1& {
    graph_ = other.graph_;
    return *this;
  }

 private:
  explicit SemanticCircuitViewV1(std::shared_ptr<void const> graph) noexcept;
  std::shared_ptr<void const> graph_;
  friend struct detail::SemanticCircuitViewAccessV1;
  template<CircuitCapabilities Caps>
  friend auto semantic_view_v1(Circuit<Caps> const&) noexcept
      -> SemanticCircuitViewV1;
};

template<CircuitCapabilities Caps>
[[nodiscard]] auto semantic_view_v1(Circuit<Caps> const& circuit) noexcept
    -> SemanticCircuitViewV1;

}  // namespace qsvt_tools::circuit
```

`SemanticCircuitViewV1` has no public/default/raw-pointer constructor and no
public unwrapping member. `semantic_view_v1()` is an inline `Circuit<Caps>`
adapter which converts the circuit's `shared_ptr<FrozenGraph const>` to the
type-erased `shared_ptr<void const>`, retaining the graph and its import closure
for every copy of the view. Move construction/assignment intentionally copies
that shared handle, matching `Circuit`: both the source and destination remain
valid opaque views, including after self-move. The source-private, backend-neutral
`SemanticCircuitViewAccessV1` is the only friend which recovers
`FrozenGraph const&`; lowering accepts the opaque view and immediately uses
that accessor. No QuEST type or QuEST-specific friend enters `Circuit`, and no
executor can hold a dangling raw graph borrow. The supported installed API
therefore exposes no raw graph access while giving installed template adapters
a complete lifetime-safe boundary.

## QuEST 4.3 execution

The QuEST backend targets the API-complete QuEST `devel` revision
`187e93669f4fd25e76d307fbb5980d3f40626df8`. Its package metadata still reports
4.2.0, so the package version is not a compatibility authority. Compatibility
is established by compiling and linking the real executor and consumer targets
against `QuEST::QuEST`; source-private assertions require `qreal` to be `double`
and `qcomp` to be `std::complex<double>` because immutable circuit payloads use
that precision. The source build-tree package is incomplete; development uses
either a fresh installation of that pinned revision or the installed prefix
`/Users/erich/Projects/opt/quest` after verifying its public headers and linked
symbols. A 2026-07-30 portability amendment retired the redundant standalone
configure-time function-signature probe after it proved brittle with QuEST's
combined C11/C++17 target features.

During the staged migration, QuEST remained required at configure time because
the legacy aggregate, drivers, and tests depended on it. The completed target
boundary now keeps `qsvt_circuit_core`, `qsvt_transforms`, `qsvt_analysis`, and
the corresponding installed aggregate available with
`quest_qsvt_ENABLE_QUEST=OFF`. The executor, QuEST diagnostics, Hadamard
workflow, drivers, and their tests exist only when the option is ON. A
core-only installed config contains no QuEST dependency lookup. An ON config
resolves `QuEST::QuEST` before importing targets, and QuEST-enabled consumer
projects enable both C and C++ because the upstream target publicly requires
C11 and C++17.

The backend borrows the already-active QuEST process environment. It never
initializes or finalizes QuEST, never changes the process-global input-error
handler or validation configuration, and uses no hidden `thread_local` state.
It provides cold and prepared paths through a separate executor object. The
installed header defines complete error and statistics values before the class
templates that instantiate `std::expected`; its exact public ordering and
vocabulary are:

```cpp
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

  [[nodiscard]] auto execute(Qureg& target)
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
```

The concise `storage_blocks` names deliberately do not claim to count
calls made by `operator new`, a standard allocator, QuEST, or the process-wide
allocator. Their exact operational meaning is defined in the accounting section.

This is the completed executor surface and is first published when execution is
implemented. The earlier lowering, resource-owner, cache, and scratch slices
remain source-private and testable through private seams; they do not install an
undefined `execute()`/`prepare()` member, publish a partially functional
`PreparedCircuit`, or return a misleading `not_implemented` domain error.

The erased cold worker calls `prepare_erased()`, retains the preparation
storage-block and native-compilation counters, calls the resulting
`PreparedCircuit::execute()`, merges those counters into the successful
application statistics, and destroys the ephemeral prepared object before
returning. A preparation failure becomes `preparation_failed` with the complete
typed `PrepareError` as its cause. An application failure is returned only after
the ephemeral prepared object has released all of its native resources. The
public inline template never calls a prepared member directly and never skips
that merge-and-destroy path.

`PreparedCircuit` is move-only,
non-thread-safe, and must be destroyed before `finalizeQuESTEnv()`. The source
`Circuit` remains immutable and concurrently readable. `Circuit` itself has no
`apply(Qureg&)` member and the core remains usable when QuEST is unavailable.
The caller externally synchronizes preparation, execution, destruction,
environment finalization, and validation-configuration changes. Execution
requires a live `Qureg` created by QuEST; public struct fields can support
defensive checks but cannot prove pointer ownership.

The inline templates call `semantic_view_v1(circuit)` and forward the opaque
owning view to non-template erased workers declared in the installed executor
header and defined in `executor.cpp`. The erased boundary accepts no `void*` or
raw borrow. A failed preparation remains a typed `PrepareError` cause inside
`ExecutionError`; it is never reduced to a formatted string.

`PreparedCircuit::Impl` is allocated at its final address and uses explicit
staged engagement because the cache, workspaces, and scratch pool are
nondefault-constructible and nonassignable. In declaration order it contains:

1. stable `QuestNativeApi`/`QuestExecutionApi` state;
2. immutable `LoweredProgram` and its strong payload handles;
3. finalized native resource bindings and prepared-instruction metadata;
4. every fixed execution buffer, including the structural-phase control/state
   workspace;
5. `optional<NativeMatrixCache<QuestNativeApi>>`;
6. `optional<CoordinateWorkspace>`; and
7. `optional<StructuredScratchPool<QuestNativeApi>>`.

Each Task 12/13 atomic factory may return its owner-bearing aggregate by value
and publish it through exactly one nothrow move into its disengaged final
optional. Owners bind the already-final API object, never the aggregate or entry
address. No aggregate is moved or assigned after that publication; record its
final vector pointers/capacities only after optional emplacement. The API is
therefore stable before every owner, payload handles outlive
pointer-identity cache keys, and reverse declaration-order destruction releases
scratch and cache owners before payload handles and finally the API. The binding
and prepared-instruction tables plus every execution buffer are resized to
their final logical size and have their actual pointers/capacities recorded
before the first native create. Task 13's one atomic scratch factory remains the
only scratch construction path: it reserves/checks its own entry vector and
then creates owners. No split reserve/create API is introduced.

Moving `PreparedCircuit` moves only `unique_ptr<Impl>`. The source becomes
invalid; `valid()` returns false, `stats()` returns a value-initialized stats
object, `required_qubits()` returns `nullopt`, and `execute()` returns
`ExecutionErrorCode::invalid_prepared_circuit` without touching a register.
This makes moved-from observation explicit without returning references into a
possibly null implementation. A valid prepared object is non-thread-safe and
its external synchronization/lifetime preconditions remain unchanged.

The same public error is the defensive destination for corrupted or stale
prepared metadata discovered by the injected seam. It carries the zero-based
instruction index when one has been selected, stops before the corresponding
native call, and never masquerades as an input-size, QuEST-environment, or
recoverable native-operation error. Production construction makes this state
unreachable; tests may inject it to prove fail-fast behaviour.

`createCompMatr()` and `createDiagMatr()` return native handles. Their sync,
destroy, and application functions return `void`. QuEST's default validation
and native-resource failure path terminates the process, while its only custom
boundary is a process-global callback which must not return. The executor does
not replace that callback and does not use exceptions as core control flow.
Consequently, public `std::expected` results cover only predictable
project-detectable lowering, size, environment, validation, register, and
configuration failures. Fallible create/fill/sync/apply operations remain an
injected fake-backend seam for resource and partial-mutation tests; they are not
a recoverability promise of the real QuEST adapter.

The injected seam uses this exact source-private, allocation-free error value:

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

struct ApplicationFailure final {
  NativeError native{};
  std::size_t instruction_index{};
  auto operator==(ApplicationFailure const&) const -> bool = default;
};

struct NativeOperandView final {
  std::span<int> targets;
  std::span<int> controls;
  std::span<int> states;
};

struct NativeFixedCall;
struct NativeInlineComp1Call;
struct NativeInlineComp2Call;
struct NativeInlineDiag1Call;
struct NativePauliCall;
struct NativePauliGadgetCall;
struct NativePhaseGadgetCall;
struct NativeDenseCall;
struct NativeDiagonalCall;

using NativeCall = std::variant<NativeFixedCall,
                                NativeInlineComp1Call,
                                NativeInlineComp2Call,
                                NativeInlineDiag1Call,
                                NativePauliCall,
                                NativePauliGadgetCall,
                                NativePhaseGadgetCall,
                                NativeDenseCall,
                                NativeDiagonalCall>;

template<class Api>
concept NativeExecutionApi = requires(
    Api& api, Api const& const_api, Qureg& qureg, NativeCall const& call) {
  { const_api.environment_active() } noexcept -> std::same_as<bool>;
  { const_api.validation_epsilon() } -> std::same_as<double>;
  { api.apply(qureg, call) }
      -> std::same_as<std::expected<void, NativeError>>;
};
```

Every `Native*Call` is a trivially/nothrow-copyable synchronous view containing
only the relevant primitive enum/scalars, initialized inline matrix, prebuilt
`PauliStr`, strong native reference, immutable `UnitaryProof`, and
`NativeOperandView`. It owns no vector/string/matrix storage and cannot retain a
span. A `UnitaryCertificate` is instead a lexically scoped implementation detail
created only inside `with_unitary_certificate()` and is never a call or prepared
metadata field. `QuestExecutionApi::apply()` visits this primitive variant and calls only
pinned pointer/count overloads; the injected fake implements the same concept.
Every `NativeOperandView` span is mutable solely because pinned QuEST accepts
`int*`; real and fake adapters must neither modify nor retain any operand.
Both return `expected<void, NativeError>` without allocating. A fake failure is
wrapped immediately with the current zero-based instruction in
`ApplicationFailure` and stops the current multi-step gate and the instruction
stream. Production cannot produce `operation_failed`; reaching that alternative
through the real adapter is a violated internal invariant and terminates rather
than inventing a public recoverable error.

Application dispatch is compile-time exhaustive without another gate list:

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

The primary template remains incomplete. Individual specializations state the
operand shape and primitive lowering, while both the checked preparation table
and warm application table are generated directly from the one authoritative
`gates::gate_registry`. Adding a gate to the registry without a specialization
is a compile error. Task 14 also removes Task 10's redundant macro registry:
generic `lowering_traits<Gate>` derives its ordinal with `mp_find` and the
registry itself drives traversal dispatch. There is no second or third manual
gate roster.

`operation_failed` is emitted only by an injected fake adapter. It remains an
internal preparation/application result and is never mapped to a public
recoverable native-failure code. The real adapter returns success after a
native call returns normally and does not catch or translate either QuEST's
default terminating path or an exception thrown by a caller-installed foreign
error handler. `environment_inactive` is the only real-path `NativeError`: the
owner factory reports it before invoking native creation so the final public
boundary can map it to the existing environment error.

Preparation and warm execution share one checked classification product rather
than parallel switch statements:

```cpp
enum class InstructionField : std::uint8_t {
  ordinal,
  targets,
  controls,
  scalars,
  payloads,
  qubit,
  control_state,
  overlap,
  matrix_dimension,
  pauli_mask,
  coefficient,
};

enum class InstructionIssueCode : std::uint8_t {
  invalid,
  size_overflow,
};

struct InstructionIssue final {
  InstructionIssueCode code{};
  InstructionField field{};
  std::size_t instruction_index{};
  std::array<std::uint64_t, 4> context{};
  std::uint8_t context_size{};
};

enum class PreparedStorageBank : std::uint8_t {
  bindings,
  metadata,
  targets,
  controls,
  states,
  structural_controls,
  structural_states,
};

enum class PreparedStorageLimit : std::uint8_t {
  elements,
  bytes,
};

struct PreparedStorageIssue final {
  PreparedStorageBank bank{};
  PreparedStorageLimit limit{};
  std::size_t requested{};
  std::size_t element_size{};
  std::size_t capacity{};
};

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
[[nodiscard]] auto prepare_instruction(
    ValidatedLoweredProgram const&, std::size_t instruction_index,
    PreparationContext&) -> std::expected<PreparedInstruction, InstructionIssue>;
```

`checked_instruction()` is the sole checked slice accessor. It validates the
instruction index, ordinal, and targets/controls/scalars/payloads slices in that
order before any subspan, including checked `offset+count` and `count<=INT_MAX`.
The registry-generated trait then validates exact fixed/dynamic target arity,
exact scalar/payload counts and alternatives, finite scalars, payload identity,
and dimensions. It converts every qubit/count once, rejects target duplicates,
same-state duplicate controls, conflicting-state controls, and
control/target overlap. It proves the normalized `int` operands and checked bank
offsets that step 6 later records in `PreparedInstruction`; the validation pass
itself publishes no metadata. Task 13 projector gates delegate all
outer/nested projector identity and dimension work to `decode_projector()`.
Its `plan_inconsistent` alternative is wrapped as
`InstructionIssueCode::invalid`; its `size_overflow` alternative is wrapped as
`InstructionIssueCode::size_overflow`. The wrapper preserves the logical
instruction and maps the typed `ScratchField` plus numeric evidence into the
fixed instruction field/context without parsing text.
The shared `classify_native_request()` is used by validation, Task 12's planner,
cache compilation/binding, and instruction preparation; only non-null unitary
and diagonal payload alternatives return a request. A null handle returns typed
payload-index evidence and is never sent to an identity accessor or assertion;
the validating instruction wraps it as `InstructionField::payloads` while
preserving the logical instruction and payload slot.
Orientation is added from the checked instruction when forming the cache key.
Task 14 removes the former independent classification from
`backend/quest/native_cache.cpp`; neither preparation nor application
reimplements payload-alternative rules.

Preparation validates the complete lowered stream against the captured
fingerprint before invoking either pure planner. `validate_lowered_program()` is the only pass that calls
`checked_instruction()` and the registry-generated trait validator. It then
scans the payload bank in ascending index order, so even a malformed unreferenced
null handle or numerical-fingerprint mismatch returns `PayloadIssue` before
planning. A referenced null or mismatch retains the earlier
logical-instruction precedence and is wrapped as an `InstructionIssue`; a
fingerprint mismatch uses `InstructionField::coefficient`. Only then does
validation return a non-owning,
nonforgeable `ValidatedLoweredProgram` capability. The token is source-private,
move-only, created only after its `LoweredProgram` is at its final address,
passed synchronously by const reference, never stored in `PreparedCircuit`, and
destroyed before that program. Moving or destroying the program while a token
exists is a private precondition violation guarded by assertions. Both the native
cache and structured-scratch planners accept that capability, run exactly once,
and may assume the already-proved slice, payload, arity, and projector
invariants. The later metadata-building pass uses validated views and does not
repeat checked slicing. Projector-specific planning, preparation, and warm
refill may still revisit a projector only through Task 13's one
`decode_projector()` implementation. This ordering prevents a planner from
asserting on malformed input and fixes validation as the first observable
failure.

The preparation transaction is therefore ordered as follows:

1. admit the QuEST environment, numerical fingerprint, and validation epsilon;
2. lower the owning semantic view into a private `LoweredProgram`;
3. validate every logical instruction and the complete payload bank once, then
   obtain the validation capability;
4. run the native-cache and structured-scratch planners once each;
5. validate all requested Task 14 storage, then publish its final backing blocks;
6. materialize prepared inline/projector coefficients, `PauliStr` values, and
   metadata;
7. prove the exact prepared coefficients and payload evidence compatible with
   the captured QuEST validation epsilon; and
8. create, fill, synchronize, and publish native resources.

Any failure destroys only private transaction state. No `PreparedCircuit`,
native handle, storage-publication counter, or target mutation is observable.

At the public preparation boundary, an invalid `InstructionIssue` maps to
`lowering_failed` with its instruction index except that the
`InstructionField::coefficient` issue emitted solely for a referenced numerical-
fingerprint mismatch maps to `quest_validation_incompatible` with that index. A
size-overflow instruction issue maps to `size_overflow` with the same index. An
unreferenced-null `PayloadIssue` maps to `lowering_failed` with no instruction
index and fixed detail containing its payload index and alternative. An
unreferenced `numeric_environment_mismatch` maps to
`quest_validation_incompatible` without an instruction index and with the same
typed payload evidence. Referenced payload failures were already wrapped as
instruction issues and therefore retain their logical instruction. All detail
text is formatted from these typed values rather than parsed from an internal
string.

Preparation builds a final `vector<PreparedInstruction>` indexed one-to-one
with `LoweredProgram::instructions` and a final
`vector<NativeResourceRef>` indexed one-to-one with
`LoweredProgram::payloads`. Warm execution consumes those tables directly; it
does not repeat general slice classification, call `getPauliStr()`, or infer a
native representation. The sole exception is re-decoding a projector through
Task 13's `decode_projector()` because its structured
descriptor and coordinate basis drive refill/emission alongside Task 14's
prepared coefficients; this is a deliberate shared decoder call, not duplicated
classification.

After lowered validation and both pure plans, but before resizing any Task
14-owned vector, one shared validator checks the seven
banks in the enum order above. For each bank it first checks requested elements
against that real vector's `max_size()`, then checks
`requested*sizeof(value_type)` without overflow against the production byte
limit. An injected `PreparedStorageLimits` changes only those same element/byte
limits. Any failure maps typed evidence to public `size_overflow`. Only after
all fourteen checks succeed are the vectors resized in that same order and
their final capacities observed. This prevents `length_error` from becoming
domain control flow. Ordinary `std::bad_alloc` remains the project-wide
untranslated allocation-failure policy.

Before either planner, the one validation pass checks
`required_qubits<=INT_MAX`, then visits instructions in logical order with this
exact per-instruction
precedence: checked slices; trait operand shape; finite scalars; qubit/count
narrowing and register range; target uniqueness; control uniqueness/conflict;
target/control disjointness; payload nonnull/type/shape; Pauli mask range; and
payload numerical-fingerprint compatibility. A matrix dimension is formed only
after its arity/exponent check. The pass proves every Pauli index is below
`sizeof(PAULI_MASK_TYPE)*CHAR_BIT` (two masks, two bits per Pauli), but does not
construct a `PauliStr` or inline matrix. Step 6 constructs each `PauliStr` once
and stores it in prepared metadata; step 7 performs QuEST numerical-compatibility
proofs against the already-materialized bits. No warm path calls
`getPauliStr()` or relies on its fatal validator.

Preparation performs all graph traversal, wrapper accumulation, instruction
storage publication, persistent payload-matrix compilation, and
structured-scratch creation. It emits a contiguous instruction stream
containing resolved target/control slices, orientation, and immutable payload
references. Warm
execution performs no graph traversal, gate reconstruction, persistent native
compilation, native handle creation/destruction, or executor-owned host
capacity change. A structured projector instruction necessarily refills its
phase-dependent preallocated scratch matrix and calls `syncCompMatr()` before
application; these operations are reported separately as scratch refills and
scratch synchronizations, not persistent native compilations. QuEST-internal
allocations are outside this guarantee unless its public API documents them.

Adjoint, shift, and control state are accumulated iteratively during lowering.
Execution never recurses, even for a deeply wrapped graph. A 100,000-wrapper
adversarial circuit must freeze, inspect, prepare, and destroy without stack
overflow.

Native matrices are cached by `(payload identity, native representation,
orientation)` within one prepared representation. Adjoint orientation streams
directly from the immutable Eigen payload into QuEST storage and does not
allocate a host-side adjoint copy. Structural control preserves each gate's
global phase exactly and uses arbitrary-state-control APIs directly where
available. Dense `CompMatr` and diagonal `DiagMatr` use distinct move-only
owners, native tables, synchronization paths, and strong native indices.
Structured projector phase/reflection lowering prepares an arity-indexed RAII
scratch pool with one dense matrix for each distinct target arity. Coordinate-projector phases and reflections
instead use arbitrary-state-controlled `DiagMatr1` operations and no dense
scratch matrix. QuEST's projector/postselection operations are never used as
unitary circuit lowering.

The trait mapping is fixed and reviewable:

| Gate family | Native call |
|---|---|
| Pauli X/Y/Z, Phase (S), and Swap | matching un/`MultiStateControlled` primitive; coefficients are exact binary64 or the path has bespoke semantics and no matrix certificate is claimed |
| Hadamard | project-owned `CompMatr1` built once from the hexadecimal binary64 `1/sqrt(2)` constant; adjoint reuses the same bits |
| T | project-owned `DiagMatr1{1,(1+i)/sqrt(2)}` from that same hexadecimal constant; adjoint is componentwise conjugation |
| Rotate X/Y/Z, AxisRotation | project-owned `CompMatr1` or `DiagMatr1` materialized once from the requested angle/axis; adjoint is the stored conjugate transpose |
| GQSVTRotation | project-owned `CompMatr1` from `[[e^(i(phi+lambda))c,e^(i phi)s],[e^(i lambda)s,-c]]`; adjoint is the stored conjugate transpose |
| SqrtSwap | project-owned exact `CompMatr2` with binary64 half coefficients; adjoint is the stored conjugate transpose |
| PhaseGadget, PauliGadget | matching multi-state primitive with signed angle |
| PauliString | matching multi-state `PauliStr` primitive using the prepared value |
| DenseUnitary, DiagonalUnitary | cache binding selected by payload identity/representation/orientation |
| MultiQubitPhaseFlip/Shift | one structural `DiagMatr1` call described below |
| coordinate projector | Task 13 coordinate emitter into `NativeInlineDiag1Call` |
| structured projector | Task 13 refill, certificate, then `NativeDenseCall` |

All inline `CompMatr1`, `CompMatr2`, and `DiagMatr1` coefficients and metadata
fields are materialized once in preparation by one pure constructor and retained
in `PreparedInstruction`. Numerical proof and native application consume that
same prepared object; neither recomputes trigonometric or exponential values.
The H/T constant is the exact project-owned hexadecimal binary64 literal
`0x1.6a09e667f3bcdp-1`, so no separately initialized QuEST translation-unit
static can affect the applied bits. Named primitives are restricted to gates
whose exact coefficients or bespoke QuEST semantics require no hidden inexact
matrix certificate. These one- and two-qubit inline values occupy fixed
`PreparedInstruction` metadata; they create no Eigen payload, content hash, or
size-dependent native-cache entry and preserve the DAG's matrix-sharing bound.
Every structural control
uses the multi-state form, including a single control and zero-state controls;
an empty control span uses the uncontrolled form. This preserves controlled
global phase rather than rewriting gates into phase-insensitive rotations.

Pinned QuEST 4.3 has no controlled `applyMultiQubitPhaseFlip/Shift` entry
point. These gates therefore use one prepared structural workspace containing
two `vector<int>` buffers, both resized once to
`max(outer_controls + target_count - 1)` across these instructions. Preparation
computes the forward `DiagMatr1` once, conjugates it once when the lowered
orientation is adjoint, and stores only that selected value in the instruction
metadata. At each application, without growth or transcendental evaluation,
choose `pivot=targets[0]`, copy the original
structural controls/states first, append `targets[1:]` in original order with
state one, and select the prepared `DiagMatr1{1,-1}` for flip or prepared phase
value for shift. Empty combined controls use `applyDiagMatr1`; otherwise
use `applyMultiStateControlledDiagMatr1`. This represents exactly the phase on
the all-one target subspace under the outer structural controls. The checked
classifier has already proved nonempty unique targets, disjoint controls,
aligned counts, finite angle, and workspace fit. The workspace spans are
mutable only for QuEST's `int*` API, are valid for the synchronous call, and are
never retained or modified by the adapter. Its actual capacities are included
with the other execution workspaces.

Each `application_traits` specialization also declares a runtime
`dense_mix_targets` profile for the distributed preflight. Dense mixing includes
GQSVTRotation, X, Y, H, RotateX, RotateY, AxisRotation, both SqrtSwap
orientations, DenseUnitary, and structured projector `CompMatr` calls. Z,
S/T/RotateZ, multi-qubit phase, cached diagonal, and coordinate projector calls are
diagonal; Swap, phase/Pauli gadgets, PauliString, and the remaining exact or
bespoke named QuEST paths do not receive the generic dense node-local bound. The
profile is stored in `PreparedInstruction`, not inferred from payload kind
during execution.

The source-private cache is planned before native creation. Its exact planning,
failure, and accounting values are:

```cpp
enum class NativeCacheBank : std::uint8_t {
  dense,
  diagonal,
  lookup,
};

enum class NativeCacheIssueCode : std::uint8_t {
  size_overflow,
  plan_exhausted,
};

struct NativeCacheIssue final {
  NativeCacheIssueCode code{};
  NativeCacheBank bank{};
  std::size_t current_size{};
  std::size_t append_count{};
  std::size_t capacity{};
  auto operator==(NativeCacheIssue const&) const -> bool = default;
};

using NativeCachePlanError = std::variant<NativeCacheIssue, PayloadIssue>;
using NativeCacheError =
    std::variant<NativeError, NativeCacheIssue, PayloadIssue>;

struct NativeCachePlan final {
  std::size_t dense_entries{};
  std::size_t diagonal_entries{};
  auto operator==(NativeCachePlan const&) const -> bool = default;
};

[[nodiscard]] auto plan_native_cache(ValidatedLoweredProgram const&) noexcept
    -> std::expected<NativeCachePlan, NativeCachePlanError>;

struct SaturatingSize final {
  std::size_t value{};
  bool overflow{};
  auto operator==(SaturatingSize const&) const -> bool = default;
};

[[nodiscard]] constexpr auto saturating_add(
    std::size_t left, std::size_t right) noexcept -> SaturatingSize;

struct NativeMatrixCacheStats final {
  std::size_t native_matrix_compilations{};
  std::size_t native_matrix_cache_hits{};
  std::size_t dense_native_matrices{};
  std::size_t diagonal_native_matrices{};
  std::size_t native_host_element_bytes{};
  std::size_t peak_native_host_element_bytes{};
  std::size_t dense_owner_capacity_bytes{};
  std::size_t diagonal_owner_capacity_bytes{};
  std::size_t lookup_capacity_bytes{};
  std::size_t live_native_handles{};
  bool overflow{};
  auto operator==(NativeMatrixCacheStats const&) const -> bool = default;
};
```

`native_host_element_bytes` and its peak count only logical `qcomp` elements
owned by persistent dense/diagonal cache entries. They exclude structured
scratch elements, which are counted only by the resident/largest scratch
fields, so prepared totals remain disjoint.

The pure planner scans the validated program's payload bank once without
allocation. It
counts only `UnitaryHandle` alternatives as dense requests and
`DiagonalHandle` alternatives as diagonal requests; all isometry, Pauli,
projector, and structured-projector payload alternatives are ignored. It does
not identity-deduplicate. The shared classifier has already rejected null
handles while establishing the validation capability. Task 14 calls this one
planner rather than duplicating the scan or count rules.

Planning and factory validation use one deterministic precedence. They first
check the dense entry limit, then the diagonal entry limit, then the checked
lookup sum and the conservative total-entry limit, allowing at most
`UINT32_MAX` entries and hence indices `0..UINT32_MAX-1`. The exact entry-limit
evidence is `{size_overflow, bank, 0, requested, UINT32_MAX}`. Lookup-sum or
total-limit evidence is
`{size_overflow, lookup, dense_entries, diagonal_entries, UINT32_MAX}`; if a
true `size_t` addition overflow occurs on a platform whose `SIZE_MAX` is lower,
the final capacity field is `SIZE_MAX`. The factory then checks dense
`max_size()`, diagonal `max_size()`, and lookup `max_size()`, in that order.
Vector evidence is `{size_overflow, bank, 0, requested, vector.max_size()}`.
Only after every check passes does it reserve the dense owner table, diagonal
owner table, and flat lookup table, in that order and before any native resource
can be created. Ordinary standard-library allocation failure retains the
project's existing `std::bad_alloc` behavior and is not translated into a
domain error.

After reserve, cache statistics record actual allocator-selected capacity
bytes for all three vectors:
`dense.capacity()*sizeof(DenseOwner)`,
`diagonal.capacity()*sizeof(DiagonalOwner)`, and
`lookup.capacity()*sizeof(LookupEntry)`. They never substitute planned entry
counts. These checked fields are committed before compilation and remain stable
for the cache lifetime because publication never exceeds reserved capacity.

A source-private injected limit/probe seam invokes these same production
validation helpers with synthetic entry, dense-`max_size`,
diagonal-`max_size`, lookup-`max_size`, next-index, and native-arity limits.
Production supplies `UINT32_MAX`, the actual vectors' `max_size()` values, and
`INT_MAX`; tests never duplicate the validation precedence or evidence logic
and never allocate production-scale boundary fixtures.

Dense and diagonal native indices have private constructors and are issued only
by the cache. They expose a read-only `uint32_t` value for source-private
instruction storage, remain compile-time non-interchangeable, and cannot be
default-constructed or forged by ordinary callers. `dense_at()` and
`diagonal_at()` are `noexcept` reference accessors with the precondition that
the index was issued by the same live cache; each also carries a defensive
bounds assertion. The cache is non-copyable, nothrow move-constructible, and
not move-assignable. It stores a pointer to the same stable-address API object
used by every contained owner.

The cache stores pointer identities only and does not retain another strong
payload handle. `PreparedCircuit::Impl` therefore declares its
`LoweredProgram` before its cache, so the lowered program's strong payload
handles outlive every pointer-derived lookup key. Its API object is declared
before both. Destruction consequently releases scratch and cache resources,
then payload handles, and only then the API object. The cache destructor clears
each owner table explicitly with `pop_back()` until empty. This proves reverse
storage-order teardown separately for dense and diagonal tables; no globally
interleaved destruction order is recorded or required.

`get_or_compile()` first forms the identity/representation/orientation key and
searches the flat lookup. A hit increments only the saturating hit counter and
returns the existing strong index, even when the plan has no remaining miss
capacity. A miss checks the selected logical owner table and then the logical
lookup capacity before any native call. Either exhausted capacity returns
`{plan_exhausted, bank, current, 1, logical_capacity}` using the first failing
bank. A defensive next-index failure then returns
`{size_overflow, selected_bank, current, 1, UINT32_MAX}`. After deriving the
native arity but before owner creation, a defensive arity greater than
`INT_MAX` returns
`{size_overflow, selected_bank, arity, 0, INT_MAX}`. These defensive checks do
not displace the earlier plan-exhaustion precedence. The production planner
proves `plan_exhausted` unreachable, while the source-private result remains
available to test the invariant.

The miss then creates one local RAII owner, streams every forward or adjoint
value from the immutable payload, synchronizes it, constructs the private
index, moves the owner into its already-reserved table, appends the
already-reserved lookup entry, commits all statistics, and returns the index.
Dense adjoints read `conj(payload(column, row))`; diagonal adjoints read
`conj(payload(index))`. There is no Eigen adjoint value or other host-side
matrix copy. Compile-time assertions require nothrow owner movement and
nothrow construction/movement of the key, index, resource variant, and lookup
entry. Immediately before publication, defensive assertions prove the selected
owner table and lookup vector both have spare reserved capacity. The publication
region contains no allocation or user-defined throwing operation.

Create, write, or sync failure therefore publishes no owner, lookup entry,
index, compilation, byte count, or live-handle statistic. The local owner
destroys any partially filled native resource, and the source payload remains
byte-for-byte unchanged. Successful persistent resources are monotonic within
one cache, so peak host element bytes are the maximum committed resident bytes
and equal the final resident cache bytes after successful preparation. Failed
local resources do not affect this committed peak, and failed preparation
returns no `PreparedCircuit`. All cache-stat arithmetic saturates affected
fields to `SIZE_MAX` and sets `overflow=true`; unaffected fields retain their
exact values. Every additive counter and byte update uses the one source-private
constexpr `saturating_add()` helper. Peak bytes are the maximum of the previous
peak and the newly committed saturated resident bytes. Direct boundary tests
cover exact-limit and one-past-limit additions rather than relying only on
large integration fixtures.

At the Task 14 boundary, cache `size_overflow` maps to public
`PrepareErrorCode::size_overflow`. `plan_exhausted` is not an input-size error:
it is defensively mapped to `PrepareErrorCode::lowering_failed` with a fixed
internal-cache-plan detail assembled from its typed bank/current/append/capacity
fields. `NativeErrorCode::environment_inactive` retains its existing public
mapping, while fake-only `operation_failed` remains private. A `PayloadIssue`
is normally consumed by the earlier instruction validator; if the defensive
cache seam produces one from an otherwise validated capability, it maps to
`lowering_failed` with its typed payload index/alternative evidence and never
reaches an identity assertion.

Structured scratch has a separate source-private plan and error vocabulary. It
is not folded into `NativeError`, because arithmetic/capacity failures and a
broken lowered-program invariant have different public mappings from native
environment or injected-operation failures:

```cpp
enum class ScratchIssueCode : std::uint8_t {
  size_overflow,
  plan_inconsistent,
};

enum class ScratchField : std::uint8_t {
  instruction,
  arity,
  projector_payload,
  matrix_dimension,
  matrix_elements,
  element_bytes,
  resident_bytes,
  entries,
  generation,
  qubit_value,
  coordinate_basis,
  coordinate_controls,
  coordinate_states,
  coordinate_workspace,
};

struct ScratchIssue final {
  ScratchIssueCode code{};
  ScratchField field{};
  std::uint32_t arity{};
  std::size_t current_size{};
  std::size_t append_count{};
  std::size_t capacity{};
  auto operator==(ScratchIssue const&) const -> bool = default;
};

using ScratchError = std::variant<NativeError, ScratchIssue>;

struct ScratchPlan final {
  std::vector<std::uint32_t> arities;
  std::size_t max_coordinate_controls{};
  auto operator==(ScratchPlan const&) const -> bool = default;
};

[[nodiscard]] auto plan_structured_scratch(ValidatedLoweredProgram const&)
    -> std::expected<ScratchPlan, ScratchIssue>;
[[nodiscard]] auto validate_scratch_plan(ScratchPlan const&)
    -> std::expected<void, ScratchIssue>;

namespace testing {

struct ScratchLimits final {
  std::size_t max_native_arity{};
  std::size_t max_dimension_exponent{};
  std::size_t max_element_exponent{};
  std::size_t max_element_bytes{};
  std::size_t max_resident_bytes{};
  std::size_t max_entries{};
  std::size_t max_coordinate_controls{};
  std::size_t max_control_buffer{};
  std::size_t max_state_buffer{};
  std::size_t max_requested_control_bytes{};
  std::size_t max_requested_state_bytes{};
  std::size_t max_requested_workspace_bytes{};
  std::size_t max_entry_capacity_bytes{};
  std::size_t max_actual_control_bytes{};
  std::size_t max_actual_state_bytes{};
  std::size_t max_actual_workspace_bytes{};
};

[[nodiscard]] auto plan_structured_scratch(
    LoweredProgram const&, ScratchLimits const&)
    -> std::expected<ScratchPlan, ScratchIssue>;
[[nodiscard]] auto validate_scratch_plan(
    ScratchPlan const&, ScratchLimits const&)
    -> std::expected<void, ScratchIssue>;

}  // namespace testing

enum class ProjectorTransform : std::uint8_t {
  phase,
  reflection,
};

enum class ProjectorView : std::uint8_t {
  direct,
  adjoint,
};

struct ProjectorCoefficients final {
  qcomp identity{};
  qcomp projector{};
  auto operator==(ProjectorCoefficients const&) const -> bool = default;
};

struct CoordinateProjectorValues final {
  qcomp baseline{};
  qcomp relative{};
  auto operator==(CoordinateProjectorValues const&) const -> bool = default;
};

[[nodiscard]] auto projector_coefficients(
    ProjectorTransform, double phase,
    ProjectorView) noexcept -> ProjectorCoefficients;
[[nodiscard]] auto coordinate_projector_values(
    ProjectorTransform, double phase,
    ProjectorView) noexcept -> CoordinateProjectorValues;

using ProjectorMatrixView = std::variant<
    std::reference_wrapper<circuit::IsometryPayload const>,
    std::reference_wrapper<circuit::DenseProjectorPayload const>>;

struct DecodedStructuredProjector final {
  std::size_t instruction_index{};
  std::uint32_t arity{};
  std::size_t dimension{};
  std::size_t matrix_bytes{};
  ProjectorMatrixView matrix;
  ProjectorTransform transform{};
  ProjectorView projector_view{};
  double phase{};
};

struct DecodedCoordinateProjector final {
  std::size_t instruction_index{};
  std::uint32_t arity{};
  std::size_t dimension{};
  std::reference_wrapper<circuit::CoordinateProjector const> projector;
  std::span<circuit::Qubit const> targets;
  std::span<circuit::Control const> controls;
  ProjectorTransform transform{};
  ProjectorView projector_view{};
  double phase{};
};

using DecodedProjector = std::variant<
    DecodedStructuredProjector, DecodedCoordinateProjector>;

[[nodiscard]] auto decode_projector(
    LoweredProgram const&, std::size_t instruction) noexcept
    -> std::expected<DecodedProjector, ScratchIssue>;

namespace testing {

[[nodiscard]] auto decode_projector(
    LoweredProgram const&, std::size_t instruction,
    ScratchLimits const&) noexcept
    -> std::expected<DecodedProjector, ScratchIssue>;

}  // namespace testing
```

`decode_projector()` is the one allocation-free checked structural decoder. The
planner, Task 14 preparation validation, structured refill, and coordinate
emission all
obtain their classification and borrowed views from it. The production and
injected overloads call one implementation; no caller repeats slice, payload,
identity, dimension, or route rules. It returns the finite phase and orientation
but does not evaluate a transcendental function.

For a projector instruction the decoder checks, in order: logical instruction
and all slices before subspanning; scalar count one for phase or zero for
reflection; nonzero target arity; native arity limit; representability of
`2^arity`; a non-null first `ProjectorHandle`; the outer projector alternative;
and the exact payload count. Once the outer alternative identifies a structured
projector, it checks `4^arity` and element-byte representability before touching
the nested handle, then requires a non-null nested handle of the right variant
whose pointer identity equals the handle stored inside the outer projector.
Finally, isometry and dense-projector payload rows must equal `2^arity` before a
`DecodedStructuredProjector` can be returned. Dense payload squareness remains
the immutable payload invariant. Coordinate decoding instead validates
dimension `2^arity`, unique/in-range basis indices, every target/control qubit
and count to `int`, and checked `outer_controls + arity - 1` capacity.

This order gives arity and exponent failures precedence over nested-identity or
row mismatch once the outer projector alternative is known. Neither a shift,
`4^arity`, payload dereference, nor row access occurs before its prerequisite
check. The injected decoder drives arities at and beyond each active limit,
including `numeric_limits<size_t>::digits`, without constructing a large
matrix.

`plan_structured_scratch()` is pure but may allocate its returned arity vector;
ordinary `std::bad_alloc` is not translated. It scans projector instructions in
logical order through `decode_projector()`. Only decoded isometry/dense requests
contribute arities. Decoded coordinate requests contribute only their checked
control capacity. The planner range-sorts and deduplicates structured arities,
then checks cumulative resident bytes, entry count, and requested workspace
limits. Task 14 may revisit projector instructions during validation and warm
execution, but only through `decode_projector()`; it does not duplicate the
classification logic or recompute the scratch plan.

A directly supplied plan skips decoding and canonicalization. Its factory
validation first rejects zero, duplicate, or descending arities in input order,
then applies the same arity/exponent/byte checks to the proven ascending
sequence, followed by entry, coordinate-count, vector, and requested-workspace
checks. Empty arities are canonical. Factories never silently repair a supplied
plan, and Task 14 supplies only the plan made from its same `LoweredProgram`.

The compact evidence contract below lists
`{code, field, arity, current_size, append_count, capacity}`. `L_*` denotes the
active production or injected limit, so tests assert the injected value rather
than a hard-coded platform maximum.

| Failure | Exact evidence |
|---|---|
| instruction, slice, or scalar shape | `{plan_inconsistent, instruction, q, instruction, 0, instruction_count}` |
| zero or native-limit arity | `{plan_inconsistent, arity, 0, 0, 0, 1}` or `{size_overflow, arity, q, 0, q, L_native}` |
| `2^q` or `4^q` exponent | `{size_overflow, matrix_dimension, q, 0, q, L_dimension}` or `{size_overflow, matrix_elements, q, q, q, L_elements}` |
| first/nested payload wrong kind | `{plan_inconsistent, projector_payload, q, slot, actual_variant, expected_variant}` |
| first/nested payload null or unequal identity | `{plan_inconsistent, projector_payload, q, slot, 0, 1}` |
| payload-count mismatch | `{plan_inconsistent, projector_payload, q, actual_count, 0, expected_count}` |
| structured/coordinate row dimension | `{plan_inconsistent, matrix_dimension, q, actual_rows, 0, 2^q}` |
| matrix element bytes or resident sum | `{size_overflow, element_bytes, q, 4^q, sizeof(qcomp), L_element_bytes}` or `{size_overflow, resident_bytes, q, resident, matrix_bytes, L_resident}` |
| noncanonical plan or entry count | `{plan_inconsistent, entries, q, previous_q, q, arity_count}` or `{size_overflow, entries, 0, 0, requested, L_entries}` |
| exhausted refill generation | `{size_overflow, generation, q, UINT64_MAX, 1, UINT64_MAX}` |
| coordinate count or qubit | `{size_overflow, coordinate_controls, q, outer, q-1, L_coordinate}` or `{size_overflow, qubit_value, q, operand_position, qubit, INT_MAX}` |
| coordinate basis | `{plan_inconsistent, coordinate_basis, q, position, index, dimension}`; duplicate uses `{first_position, second_position, dimension}` |
| requested control/state vector | `{size_overflow, coordinate_controls|coordinate_states, 0, 0, requested, L_control|L_state}` |
| requested control/state bytes | `{size_overflow, coordinate_controls|coordinate_states, 0, requested, sizeof(int), L_requested_control|L_requested_state}` |
| requested workspace sum | `{size_overflow, coordinate_workspace, 0, control_bytes, state_bytes, L_requested_workspace}` |
| actual scratch-entry capacity | `{size_overflow, entries, 0, actual_capacity, sizeof(ScratchEntry), L_entry_capacity}` |
| actual control/state capacity bytes | `{size_overflow, coordinate_controls|coordinate_states, 0, actual_capacity, sizeof(int), L_actual_control|L_actual_state}` |
| actual workspace sum | `{size_overflow, coordinate_workspace, 0, actual_control_bytes, actual_state_bytes, L_actual_workspace}` |

Payload kind evidence uses `PreparedPayloadHandle::index()` for the actual and
expected variants. Null first/nested handles and unequal nested pointer identity
use the relevant payload slot with a failed `0` match against required `1`.
This makes wrong kind, null, and unequal identity deterministic without
serializing pointer values.

Production `ScratchLimits` use `INT_MAX`, platform exponent and byte limits,
actual vector `max_size()` values, and `SIZE_MAX` for the seven distinct
requested-control, requested-state, requested-workspace, entry-capacity,
actual-control, actual-state, and actual-workspace byte limits. Injected limits
reduce those exact fields and run through the same decoder, planner, validator,
and atomic factory paths. Separate per-vector byte limits make both deterministic
first-failure branches testable even when equal allocators choose equal
capacities.

The scratch-matrix and warm-use values are exact logical host accounting:

```cpp
struct StructuredScratchStats final {
  std::size_t matrix_count{};
  std::size_t resident_qcomp_bytes{};
  std::size_t largest_qcomp_bytes{};
  std::size_t entry_capacity_bytes{};
  auto operator==(StructuredScratchStats const&) const -> bool = default;
};

struct ScratchUseStats final {
  std::size_t refills{};
  std::size_t syncs{};
  auto operator==(ScratchUseStats const&) const -> bool = default;
};

struct CoordinateWorkspaceStats final {
  std::size_t control_capacity{};
  std::size_t state_capacity{};
  std::size_t capacity_bytes{};
  auto operator==(CoordinateWorkspaceStats const&) const -> bool = default;
};

```

Scratch byte fields are `4^q * sizeof(qcomp)` logical element bytes. They do not
include QuEST row-pointer tables, flags, allocator overhead, or device storage.
`matrix_count` is the number of distinct planned structured arities and hence
the number of live prepared scratch matrices; it is not an allocator-call
counter. Resident bytes are their checked sum and largest bytes are their
checked maximum.
`entry_capacity_bytes` is the actual post-reserve
`entries.capacity() * sizeof(ScratchEntry)`, not the requested arity count.
The coordinate workspace resizes both vectors to the same logical size, but
does not assume that their allocator-selected capacities are equal.
`control_capacity` and `state_capacity` record the actual post-resize
`vector::capacity()` values and `capacity_bytes` is the checked
`(control_capacity + state_capacity) * sizeof(int)` sum. Warm bounds use each
vector's logical `size()`—the plan maximum—not spare allocator capacity.
`ScratchPlan::arities` is temporary preparation storage, is destroyed before a
prepared object is published, and is not included in persistent stats.

The source-private pool and workspace contracts are:

```cpp
[[nodiscard]] auto structured_element(
    DecodedStructuredProjector const&, ProjectorCoefficients const&,
    std::size_t row,
    std::size_t column) noexcept -> qcomp;

template<NativeCompMatrApi Api>
class StructuredScratchPool final {
 public:
  [[nodiscard]] static auto prepare(Api&, ScratchPlan const&)
      -> std::expected<StructuredScratchPool, ScratchError>;
  [[nodiscard]] auto refill_and_sync(
      DecodedStructuredProjector const&, ProjectorCoefficients const&,
      ScratchUseStats&)
      -> std::expected<
          std::reference_wrapper<typename Api::CompMatrix>, ScratchError>;
  [[nodiscard]] auto stats() const noexcept -> StructuredScratchStats;

  ~StructuredScratchPool() noexcept;
  StructuredScratchPool(StructuredScratchPool&&) noexcept;
  StructuredScratchPool(StructuredScratchPool const&) = delete;
  auto operator=(StructuredScratchPool&&) -> StructuredScratchPool& = delete;
  auto operator=(StructuredScratchPool const&)
      -> StructuredScratchPool& = delete;
};

class CoordinateWorkspace final {
 public:
  [[nodiscard]] static auto prepare(ScratchPlan const&)
      -> std::expected<CoordinateWorkspace, ScratchIssue>;
  [[nodiscard]] auto stats() const noexcept -> CoordinateWorkspaceStats;

  CoordinateWorkspace(CoordinateWorkspace&&) noexcept;
  CoordinateWorkspace(CoordinateWorkspace const&) = delete;
  auto operator=(CoordinateWorkspace&&) -> CoordinateWorkspace& = delete;
  auto operator=(CoordinateWorkspace const&)
      -> CoordinateWorkspace& = delete;
};

namespace testing {

template<NativeCompMatrApi Api>
[[nodiscard]] auto prepare_scratch_pool(
    Api&, ScratchPlan const&, ScratchLimits const&)
    -> std::expected<StructuredScratchPool<Api>, ScratchError>;
[[nodiscard]] auto prepare_coordinate_workspace(
    ScratchPlan const&, ScratchLimits const&)
    -> std::expected<CoordinateWorkspace, ScratchIssue>;

}  // namespace testing
```

The pool stores a pointer to the same stable-address `Api` used by each
contained owner. The pool and workspace are non-copyable, nothrow
move-constructible, and not move-assignable. Production `prepare()` and the
injected testing overload call the same private atomic factory. The pool path is
exactly: validate the supplied plan and requested limits; reserve the complete
entry table; observe and check actual entry-capacity bytes against
`max_entry_capacity_bytes`; then create and append scratch owners in ascending
arity order. There is no separately callable reserve phase. Actual-capacity
failure performs no native create; a later create failure destroys all
preceding owners. Its destructor uses explicit `pop_back()` teardown in
reverse storage order, and a moved-from pool has no owners.

The workspace production/testing factory similarly validates requested counts,
each requested byte count, and `max_requested_workspace_bytes`; resizes both
vectors; observes their actual capacities; checks each against its distinct
actual byte limit and their sum against `max_actual_workspace_bytes`; and only
then returns the workspace. The testing
overloads alter limits but execute these same reserve/resize and observation
steps, so order and allocator-selected capacity behavior are tested through the
real factory path rather than a detached arithmetic probe.

After the validated decoder returns, Task 14 calls
`projector_coefficients()` or `coordinate_projector_values()` exactly once in
preparation and stores the result in `PreparedInstruction`. For a phase, compute
one forward stored-double pair and, for an adjoint instruction, replace it with
its exact componentwise `std::conj`; store only the selected pair and never
re-evaluate a signed exponential. Reflection
returns `{-1,2}` for structured generation and `{-1,-1}` for coordinate
emission. Warm decoding still validates the immutable descriptor and obtains the
projector access direction, but refill, proof, and native application consume
the retained prepared coefficient/value object. No warm path evaluates a
transcendental function, and the certificate proves exactly the bits that refill
or coordinate emission applies.

`structured_element()` is the one allocation-free mathematical source for both
preparation validation and warm refill. Its preconditions are that its decoded
argument was returned by `decode_projector()` while the same `LoweredProgram`
remains alive, that the coefficient object belongs to the same prepared
instruction, and that `row,column < decoded.dimension`. The decoder has already
proved
nonnull nested identity, `2^arity` dimension, `4^arity` element count, and
payload rows, so this low-level accessor performs no repeated validation or
unchecked exponentiation. With `P` denoting either the dense
projector or the isometry projector `V V^dagger`, define the stored access
`projector_element(row,column)` as the dense coefficient or
`sum_k V(row,k)*conj(V(column,k))`. Forward access uses that value; adjoint
access uses exactly `conj(projector_element(column,row))`. The generator returns
`coefficients.identity * I + coefficients.projector * accessed_P`. This is
`exp(-i theta) I + (exp(i theta) - exp(-i theta)) P` for phase and `2P-I` for
reflection in forward orientation, and the exact conjugate transpose of the
stored rounded forward matrix in adjoint orientation. No Eigen product,
adjoint, or temporary matrix is formed.

Task 14 first calls `decode_projector(program, instruction)`, requires its
structured alternative, verifies that its transform and access direction match
the prepared coefficient metadata and that its instruction index and phase bit
pattern match the retained tags, and passes both to `refill_and_sync()`.
Refill finds the already-owned decoded arity, overwrites every row/column entry
through `structured_element()`, and only then calls the injected sync.
It never creates, destroys, reserves, resizes, or otherwise allocates. A
missing arity or a request/projector dimension mismatch is a typed
`plan_inconsistent` issue. `ScratchUseStats` is zeroed once per Task 14
execution and accumulates successful stages within that call: `refills`
increments only after all writes succeed, while `syncs` increments only after
sync succeeds. Thus a sync failure may report one refill and zero syncs; a
write failure reports neither. Every later refill overwrites every entry, so a
partially written failed attempt cannot leak stale elements into a successful
sync. The function returns the matrix reference only after successful sync.

Coordinate lowering uses an allocation-free emitter over one prepared
workspace:

```cpp
[[nodiscard]] auto make_diag1(qcomp zero, qcomp one) noexcept -> DiagMatr1;

struct CoordinateStep final {
  DiagMatr1 matrix{};
  int pivot{};
  std::span<int> controls;
  std::span<int> states;
};

template<class Sink>
concept CoordinateSink = requires(Sink& sink, CoordinateStep const& step) {
  { sink(step) } -> std::same_as<std::expected<void, NativeError>>;
};

template<CoordinateSink Sink>
[[nodiscard]] auto emit_coordinate(
    DecodedCoordinateProjector const&, CoordinateProjectorValues const&,
    CoordinateWorkspace&, Sink&&)
    -> std::expected<void, ScratchError>;
```

The shared decoder completes every slice, nonzero-arity, `2^q` dimension,
basis-index/uniqueness, qubit-to-`int`, and count-to-`int` check before the
emitter is entered. Task 14 first matches the decoded instruction index,
transform, view, and phase bits against the retained coordinate values. The
emitter additionally proves the decoded combined count
fits the workspace's logical size before the first sink call. It fills, but
never grows, aligned control/state buffers.
Original structural controls come first in original order with states
`control.on ? 1 : 0`; `targets[1:]` follow in original order with states from
basis bits `1..q-1`. `targets[0]` is the pivot and corresponds to basis bit
zero. The spans are mutable solely because pinned QuEST 4.3 declares
`applyMultiStateControlledDiagMatr1()` with `int*` parameters. A sink must not
modify or retain them; the source-private real adapter passes them directly and
its exact call pins the non-owning signature. Callback spans are valid only
during the synchronous call.

`make_diag1()` is the single constructor used by emission and preparation
validation. Besides the two elements, it always sets QuEST's required inline
metadata to `numQubits=1` and `numElems=2`; neither field is left
zero-initialized or inferred by the sink. Tests inspect both metadata fields and
both elements on every emitted step. A `DiagMatr1` is an inline value, not a
native owner: it requires no create, sync, or destroy. `CoordinateStep` and its
pivot/span metadata live only for the callback and contribute no persistent
prepared-vector capacity.

Emit one baseline step with `diag(values.baseline, values.baseline)` under only
the original controls. For each coordinate basis index in stored order, emit a
relative step under the combined controls with `diag(values.relative,1)` when
bit zero is zero, or `diag(1,values.relative)` when bit zero is one. For phase,
the prepared direct values are the stored forward `exp(-i phase)` and
`exp(2i phase)` results, and adjoint values are their exact `std::conj` values.
For reflection both values are exactly `-1`. With no
controls, Task 14 dispatches the step through `applyDiagMatr1`; otherwise it
uses the pointer/count `applyMultiStateControlledDiagMatr1`. Arity one has no
coordinate-derived controls. Empty and full coordinate sets are valid and
produce `-I`/the prepared baseline phase and `I`/the prepared transformed phase,
respectively. Maximum
workspace capacity is exactly `outer_controls + arity - 1`.

An injected sink can fail. The emitter short-circuits at the first error and
never invokes a later sink; Task 14 likewise never applies a later step or
instruction after that error. This is the existing fake-only basic guarantee,
not rollback. The real QuEST sink returns success after its `void` call returns.

Task 14 does not materialize or cubically revalidate every generated structured
operator. It instead consumes the exact `ProjectorCoefficients{identity=a,
projector=b}` retained by Task 14's prepared instruction and the immutable
payload bounds below. Coordinate baseline/relative `DiagMatr1` values are still
checked through the same pure value helpers used by `emit_coordinate()`; this
is constant work per distinct coefficient pair and creates no scratch fill,
sync, warm-use count, or Eigen matrix.

At the Task 14 boundary, scratch `size_overflow` maps to public
`PrepareErrorCode::size_overflow`. `plan_inconsistent` maps defensively to
`PrepareErrorCode::lowering_failed` with a fixed detail assembled from its
typed field/arity/current/append/capacity values. Nested
`NativeErrorCode::environment_inactive` retains the environment mapping;
fake-only `operation_failed` remains private. No Task 13 header is installed and
no Task 13 code enters the public API.

Every QuEST resource has a move-only RAII owner. Each owner stores a non-owning
pointer to the exact native API object used to create its handle. That API object
has a stable address and outlives every bound owner. Owner move construction
transfers both the handle and API pointer; move assignment first destroys the
destination's old handle through its old API and then adopts both values from
the source. Self-move is guarded, and moved-from destruction is empty. Dense and
diagonal raw handles and owners are compile-time non-interchangeable.

Injected fake-API preparation failure destroys all resources already created.
An individual owner guarantees exact-once destruction. Reverse destruction is
an explicit property of each owner-bearing aggregate: its child owners are
released in reverse storage order, and the prepared implementation destroys all
scratch/cache owners before destroying their API object. No native handle
outlives the prepared owner. Real-adapter destruction is `noexcept` under the
binding preconditions that the owner and native handle are valid, its API object
is still alive at the same address, and the QuEST environment has remained
active continuously from creation through destruction. Preparation, execution,
owner movement, environment finalization, validation changes, and error-handler
changes are externally synchronized. Violating these preconditions enters
QuEST's fatal path rather than producing a recoverable `NativeError`; an owner
never silently skips destruction merely because the environment is inactive.

The generic resource concepts require `environment_active()` on `Api const&` to
return exactly `bool` and be `noexcept`, and require `destroy_comp()` and
`destroy_diag()` to return exactly `void` and be `noexcept`. Their raw handle
types are nothrow move constructible, nothrow move assignable, and nothrow
destructible so ownership cannot be lost while establishing or moving an owner.
Before narrowing an arity to QuEST's `int`, preparation proves that it is at
most `INT_MAX`; larger values are rejected as a project-detectable size error
before calling QuEST.

One backend-neutral source-private helper owns numerical-environment admission
for both core payload factories and the QuEST executor:

```cpp
struct NumericEnvironmentFingerprint;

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
fast-math, and disabled contraction. Runtime capture requires
`fegetround()==FE_TONEAREST`, gradual underflow, and architecture-relevant FP
control bits with FTZ/DAZ (or their platform equivalents) disabled. A volatile
behaviour probe checks the control-bit interpretation. The helper observes but
never changes this state. It does not require a correctly rounded system
`sqrt`; directed square root is implemented in software below.

Every matrix-bearing payload factory calls this helper as its first observable
check. Unsupported state maps to
`BuildErrorCode::unsupported_numeric_environment`. On success the factory
computes its immutable outward numerical evidence and stores the exact admitted
fingerprint with that evidence. The fingerprint/evidence fields remain private
payload state and add only constant storage per unique payload; no matrix or
residual copy is retained.

Preparation first proves `isQuESTEnvInit()!=0`, then captures a supported
fingerprint and the validation epsilon. A negative, NaN, or infinite epsilon,
an unsupported environment, or a payload-evidence fingerprint that is not
exactly equal to the preparation fingerprint is
`quest_validation_incompatible`. Unsupported current state is rejected before
lowering; a payload mismatch is rejected by structural validation before either
pure planner, any Task 14 prepared-storage publication, or native creation.
Epsilon zero disables QuEST numerical validation but does not waive
factory admission or fingerprint matching, because later execution may still
consume the stored evidence. Positive epsilon uses the pinned predicates
`norm((U U^dagger-I)[r,c])<=epsilon`, `abs(abs(d)-1)<=epsilon`, and
`norm(axis)>epsilon`.

Execution captures the environment again before target mutation, requires an
exact match with the prepared fingerprint, and returns the distinct public
`numeric_environment_changed` error on unsupported state or mismatch.

```cpp
struct NumericEnvironmentFingerprint final {
  std::uint32_t proof_model_version{};
  int rounding_mode{};
  bool gradual_underflow{};
  std::uint64_t relevant_fp_control_bits{};
  auto operator==(NumericEnvironmentFingerprint const&) const -> bool = default;
};
```

It lives with the circuit implementation (for example
`src/qsvt_tools/src/circuit/numeric_environment.*`), contains no QuEST type,
is compiled once into the circuit core, and is consumed by the executor through
its private include/link boundary rather than installed.
Source-private payload-evidence accessors expose the immutable records to the
executor without adding numerical getters to the public circuit API.

Immutable payload factories compute constant-size numerical metadata:

```cpp
struct UnitaryNumerics final {
  std::size_t dimension{};
  double left_gram_error_bound{};
  double right_gram_error_bound{};
  double max_row_norm_bound{};
  double max_column_norm_bound{};
};

struct IsometryNumerics final {
  std::size_t rows{};
  std::size_t columns{};
  double gram_operator_norm_bound{};
  double max_row_norm_bound{};
};

struct DiagonalNumerics final {
  std::size_t dimension{};
  double max_modulus_error_bound{};
};

struct ProjectorNumerics final {
  std::size_t dimension{};
  double antihermitian_error_bound{};
  double left_idempotence_error_bound{};
  double right_idempotence_error_bound{};
  double max_entry_bound{};
  double max_row_norm_bound{};
  double max_column_norm_bound{};
};
```

Each record is stored with the exact `NumericEnvironmentFingerprint` admitted by
its factory. Fields are finite nonnegative upward bounds. Direct access selects left
defect/row bounds; adjoint `P^dagger` access selects right defect/column bounds.
An isometry stores `delta>=||V^dagger V-I||_2` and
`R>=max_i||V_i||_2`; its derived left/right and row/column projector bounds are
equal, but both named sides are carried into the proof. No dense `V V^dagger`
is retained.

These records are not copied Eigen residuals. Each factory runs a deterministic
row/column accumulation over the stored coefficients and adds its complex-dot
error before the final identity/projector subtraction error; the subtraction
envelope therefore includes the dot error. For an isometry, let
`E=V^dagger V-I`. The loop accumulates outward absolute row and column sums of
the element intervals, then stores
`delta=sqrt_up(mul_up(||E||_1_up,||E||_infinity_up))`. This is an actual
spectral/operator-norm upper bound by
`||E||_2<=sqrt(||E||_1 ||E||_infinity)`, not the maximum entrywise residual.
Projector defects, anti-Hermitian defects, and row/column norms use analogous
independent outward loops. Eigen residuals may enforce factory tolerance but
never authorize a certificate.

Let `u=std::numeric_limits<double>::epsilon()/2`, using the source-private
assertion that `qreal` is exactly `double`. Define `gamma(k)=k*u/(1-k*u)`,
`A(k)=up(k*std::numeric_limits<double>::denorm_min()/(1-k*u))`, and
`omega(k,x)=up(gamma(k)*x+A(k))`. `up`/`down` are true signed outward
interval operations: add/subtract/multiply/square use the adjacent binary64
value in the required direction after each primitive, not merely once after a
cancellation-sensitive expression. The displayed algebra is shorthand for that
primitive-by-primitive expansion. In particular, compute intervals
for `|a|^2-1`, `a*conj(b)`, and
`2*Re(b*conj(a))+|b|^2`, then take an outward absolute upper endpoint. Reject
`k*u>=1`, nonfinite endpoints, or checked overflow. The absolute denormal term
in `omega` covers gradual-underflow operations; unsupported FTZ/DAZ is rejected.
Dimensions and operation counts enter these expressions only through checked
`size_to_up()`/`size_to_down()` integer-to-binary64 conversion; if an endpoint
is not finite or the proof-model range is exceeded, certification fails rather
than rounding the integer inward.

Directed square root does not trust the platform `sqrt` or `hypot`. It first
normalizes either signed zero to positive zero. For any other finite
nonnegative binary64 input, source-private `sqrt_down()` binary-searches
the monotone nonnegative binary64 bit patterns for the greatest `y` satisfying
`y*y<=x`. The comparison decomposes `x` and `y` into integer significands and
binary exponents and compares the dyadics exactly with
`boost::multiprecision::cpp_int`; it never performs the potentially overflowing
floating-point square. `sqrt_up()` returns that same `y` when equality is exact
and otherwise its immediate successor. Zero and subnormal inputs follow the
same comparison, and nonfinite or negative inputs are rejected before either
helper. A complex magnitude or axis norm is obtained only by outward squaring
and summation followed by these helpers; raw `hypot` is not part of the proof
model. This cold/factory-only algorithm may allocate through `cpp_int`; ordinary
`std::bad_alloc` remains untranslated.

For isometry-backed `P=V V^dagger`, with `n=rows`, `k=columns`, define

```text
tau = omega(8*k, R^2)
h   = 2*tau
e_left = e_right = R^2*delta + 2*n*R^2*tau + n*tau^2 + tau
p   = R^2 + tau
r_row = r_column =
    add_up(mul_up(R,sqrt_up(add_up(1,delta))),
           mul_up(sqrt_up(size_to_up(n)),tau))
```

Here `tau` bounds each streamed projector-entry dot product, `h` bounds the
anti-Hermitian defect of independently generated symmetric entries. Dense
projectors take the two defects and row/column bounds from `ProjectorNumerics`.
These formulas are
computed once per shared payload/request during preparation, so certification
cost is `O(unique payload validation + d)` and storage remains constant per
shared payload.

For the exact coefficients stored by Task 14 preparation, a generated matrix is
`U=a I+b P`. With `H=P^dagger-P` and `E=P P^dagger-P`,

```text
U U^dagger - I =
  (|a|^2 - 1) I
  + a*conj(b) H
  + (2*Re(b*conj(a)) + |b|^2) P
  + |b|^2 E.
```

Select `e=e_left,r=r_row` for direct view and
`e=e_right,r=r_column` for adjoint view. The coefficient-safe entrywise bound
uses outward coefficient intervals:

```text
B0 = abs(|a|^2 - 1)
   + abs(a*conj(b))*h
   + abs(2*Re(b*conj(a)) + |b|^2)*p
   + |b|^2*e.
```

For ideal phase coefficients, `s=|exp(2 i theta)-1|` gives the sanity identity
`B0=s*h+s^2*e`; for reflection the exactly representable `a=-1,b=2` gives
`B0=2*h+4*e`. Implementation nevertheless evaluates the general expression
from the actual stored `qcomp` values, so libm coefficient error cannot be
silently cancelled.

For actual generation use
`mu=omega(6,|b|*p)+diagonal*omega(2,|a|+|b|*p)`, where `diagonal` is one
on a diagonal entry and zero otherwise; using its maximum (`diagonal=1`) for
all entries is permitted. Let `R_U=|a|+|b|*r`, and let
`R_hat=add_up(R_U,mul_up(sqrt_up(size_to_up(n)),mu))`. The filled-matrix
and QuEST-dot margins are

```text
M_fill = add_up(
    mul_up(mul_up(mul_up(2,R_U),sqrt_up(size_to_up(n))),mu),
    mul_up(size_to_up(n),square_up(mu)))
M_dot  = omega(8*n,R_hat^2)
M_sub  = omega(1,R_hat^2 + M_dot + 1)
B      = B0 + M_fill + M_dot + M_sub.
```

The factors six and two cover the four real products/two component sums of a
complex multiply and the two component additions, respectively. Isometry
`tau` is already included in `h,e,p,r` and is not counted twice. `M_sub`
conservatively covers QuEST's diagonal `elem-1` real subtraction; off-diagonal
zero subtraction is exact, but using the same maximum for every entry keeps the
predicate branch-free. Compare QuEST's squared predicate directly:
`N=up((1+gamma(3))*B*B+A(3))` through the outward interval primitives, and require
`N<=captured_epsilon`; never compare against a rounded square root.

For cached dense orientation, with stored exact-Gram bound `g` and row/column
norm bound `R`, use `D=omega(8*n,R^2)`,
`S=omega(1,R^2+D+1)`, `B=up(g+D+S)`, and the same direct `N` comparison.
Inline 2x2/4x4 matrices compute `g,R` by the same independent outward loop and
use that formula. Every inexact fixed, trigonometric, exponential, or GQSVT
coefficient is materialized in a project-owned prepared inline matrix first;
the proof and application both consume that same object. A remaining named
primitive trait is used only for exact-algebraic or bespoke semantics and makes
no certificate claim about an inaccessible QuEST translation-unit static. No
path certifies an ideal symbolic gate in place of the rounded value it applies.

For diagonal value `d`, form outward square/sum endpoints and use the
software-directed `sqrt_up`, subtract one
outward, take the maximum endpoint absolute value, and require it no greater
than epsilon. Axis validation analogously uses `sqrt_down` to form an outward
lower bound for the pinned rounded axis norm and requires that lower bound
greater than epsilon.
Failure to prove any predicate is the typed
`quest_validation_incompatible` error for that logical instruction; it never
marks an arbitrary matrix.

Pinned QuEST 4.3's `syncCompMatr()` copies host values as required and then
resets its unitary-status flag to unknown; the next dense apply otherwise
performs the cubic lazy check. Task 14 introduces a source-private capability
token and shim:

```cpp
class CertifiedCompMatrRef final {
 public:
  CertifiedCompMatrRef(CertifiedCompMatrRef const&) = delete;
  CertifiedCompMatrRef(CertifiedCompMatrRef&&) noexcept = default;
 private:
  // Stable matrix/flag/readiness/generation identities and values.
  friend struct CertificateIssuer;
};

class UnitaryCertificate final {
 public:
  UnitaryCertificate(UnitaryCertificate const&) = delete;
  UnitaryCertificate(UnitaryCertificate&&) = delete;
 private:
  int* flag_identity_{};
  std::uint64_t const* generation_identity_{};
  std::uint64_t const* ready_generation_identity_{};
  bool const* ready_identity_{};
  std::uint64_t generation_{};
  std::uint64_t epsilon_bits_{};
  NumericEnvironmentFingerprint numeric_environment_{};
  std::size_t instruction_index_{};
  UnitaryCertificate(CertifiedCompMatrRef,
                     NumericEnvironmentFingerprint,
                     std::uint64_t, std::size_t) noexcept;
  friend struct CertificateIssuer;
};

enum class CertificateIssue : std::uint8_t {
  wrong_flag,
  stale_generation,
  not_ready,
  wrong_epsilon,
  wrong_numeric_environment,
  wrong_instruction,
};

struct CertificateFailure final {
  CertificateIssue issue{};
  std::size_t instruction_index{};
};

using CertificateError = std::variant<NativeError, CertificateFailure>;

template<class Apply>
auto with_unitary_certificate(CertifiedCompMatrRef&&,
                              UnitaryProof const&, Apply&&)
    -> std::expected<void, CertificateError>;
```

There is no default/public constructor and a token cannot be copied, moved,
returned, or stored in prepared metadata. Every cache dense owner and scratch
entry contains a project-owned content-generation word adjacent to its stable
native handle. Cache generation is set only after successful initial sync and
never changes. Before the first scratch refill write, reject an exhausted
generation without mutation; otherwise clear ready, call the sole pinned
`invalidate_comp_unitary()` shim containing the project's one assignment
`*matrix.isApproxUnitary = -1`, and advance content
generation. Write/sync failure leaves the entry unready. Only a
successful sync publishes matching ready generation and returns a synchronous
`CertifiedCompMatrRef` carrying the matrix, ready/content identities and value,
and decoded instruction. No token is alive when another refill can occur, and
generation exhaustion is rejected before mutation, so a generation value can
never wrap and resurrect stale evidence.

`CertifiedCompMatrRef` has private construction, is move-only, and is consumed
as an rvalue exactly once. `CertificateIssuer` can enter
`with_unitary_certificate()` only (a) for a cache
entry whose payload identity/orientation and immutable proof match the stable
generation, or (b) for the exact decoded structured instruction returned by the
just-completed refill whose precomputed proof passed. The function constructs a
lexically scoped token, checks native flag pointer, content-generation
pointer/value/readiness, captured numeric-environment fingerprint and epsilon
bits, and logical instruction, calls the pinned
`mark_comp_unitary()` shim, and immediately invokes the supplied QuEST dense
apply before destroying the token. It exposes no callback between sync, mark,
and apply and never returns the token. A stale generation is an internal
prepared-metadata failure in the injected seam, maps to
`invalid_prepared_circuit` with its instruction index, and reaches no QuEST
call. The marking
shim contains the project's one assignment
`*matrix.isApproxUnitary = 1`; no other flag is touched. It is
invoked before every dense application, not merely once, because even a
same-value `setQuESTValidationEpsilon()` resets flags. The public execution
preflight separately requires the current epsilon value to equal the captured
value. No code disables validation, mutates epsilon, skips sync, calls
`leftapplyCompMatr`, or changes density-matrix semantics: normal QuEST apply
still performs `U rho U^dagger`.

Every `CertificateFailure` is mapped before returning from the prepared
boundary to `invalid_prepared_circuit` with its instruction index. A
`NativeError` retains the real/fake adapter treatment described above. This
keeps a defensive metadata defect distinct from a backend operation result.

This pinned private adaptation has four mandatory guards: a CMake compile/link
surface probe asserting `CompMatr::isApproxUnitary` is exactly `int*` and the
required sync/apply signatures; lexical encapsulation that keeps every mutable
flag alias inside the private certificate translation unit and permits writes
only through the two shims; an AST-aware or equivalent source check that counts
exactly two assignment expressions—one `= -1` in
`invalidate_comp_unitary()` and one `= 1` in `mark_comp_unitary()`—and rejects
any other flag write; and a runtime smoke showing the
project invalidation and QuEST's independent sync reset both produce unknown,
the
nonforgeable certified path re-marks it immediately before both state-vector
and density-matrix applications, and all other QuEST validation (matrix fields,
sync state, targets, controls, dimensions, register, and distribution) remains
active. A failed certificate returns before native application.

Execution retains the precondition that its argument is a live `Qureg` created
by QuEST. Public scalar fields cannot prove pointer ownership or liveness and
cannot detect a destroyed register. Before the first state mutation, preflight
first rejects a moved-from prepared object, then verifies that the environment
is active, and then mirrors only the audited scalar subset of pinned
`validate_quregFields()` in deterministic order:

1. reject `numQubits <= 0`;
2. reject `isDensityMatrix` outside `{0,1}`;
3. compute `exponent = (isDensityMatrix ? 2 : 1) * numQubits` with checked
   unsigned arithmetic and reject when `2^exponent` is not representable in
   `qindex`;
4. reject `numAmps != 2^exponent`.

Each failure reports `invalid_qureg` plus a typed scalar-invariant value. This
does not claim validation of pointers, allocation ownership, liveness,
`numAmpsPerNode`, rank, distribution metadata, or any broader QuEST field set.
After those checks, precedence is insufficient qubits, changed/unsupported
numeric-environment fingerprint (`numeric_environment_changed`), changed
captured validation epsilon, defensive
target/control bounds and disjointness across the complete prepared stream, and
then, only when `qureg.isDistributed!=0`, the distributed-dense condition
`2^dense_mix_targets <= qureg.numAmpsPerNode`. The node-local bound does not
apply to diagonal or bespoke non-dense instructions. Target spans preserve
QuEST's convention that
`targets[0]` addresses the least-significant matrix bit. These project-detectable
failures leave the target unchanged. Any defensive failure in a prepared table,
binding, bank offset, operand span, inline-matrix metadata, native index,
certificate identity/generation, or stored profile maps to
`invalid_prepared_circuit` with the selected logical instruction index; the
moved-from case remains indexless. Whole-stream preflight defects stop before
any target mutation. A dynamic certificate or generation defect at instruction
N stops before that instruction's QuEST call but may follow successful earlier
instructions, so it has only the documented basic guarantee. Neither is
relabelled as invalid user input. Once real QuEST application begins, a
native failure is process-fatal; only an injected fake adapter can return a
post-mutation application error with a logical instruction index and the basic
exception-safety guarantee.

The epsilon comparison is an exact `qreal` bit-pattern comparison after proving
the current value finite and nonnegative; its public code is
`validation_epsilon_changed`, not the broader and unobservable
`validation_configuration_changed`. A same-bit setter call is intentionally not
reported—QuEST exposes no mutation counter—but every dense call reasserts its
certificate mark, so the reset cache flag remains correct. Preparation and
execution never claim to detect validation-on/off changes; callers externally
synchronize those process-global changes as a documented precondition.

## Storage and execution accounting

`CircuitStorageStats` reports at least:

- unique arena segments;
- unique physical nodes and logical gate occurrences;
- node, edge, qubit-operand, control, scalar, payload-index, typed-payload-table,
  and import-handle counts and used bytes;
- graph-owned capacity bytes;
- unique unitary, isometry, diagonal, Pauli, dense-projector, and structured
  projector payload counts and logical backing bytes;
- total unique persistent host bytes;
- overflow/incomplete-accounting status.

Physical accounting covers the retained root segment and its complete import
closure, including storage retained by a segment even when a selected root does
not reference every physical record. Logical occurrence counting instead begins
at the `FrozenGraph`'s selected root.

`graph_capacity_bytes` is the one inclusive graph aggregate: one
`sizeof(FrozenGraph)`, its three semantic-summary vector capacities, and, once
per unique reachable segment, `sizeof(ArenaSegment)` plus every arena vector's
`capacity() * sizeof(T)` for nodes, all six banks, and import handles. Used-bank
byte fields are diagnostic subdivisions and are not added again. Payload
category bytes retain the established logical-backing contract from
`Payload::bytes()`: matrix/diagonal coefficients and Pauli word data. A
coordinate projector contributes exactly
`basis_indices.size() * sizeof(std::size_t)` of its own backing; its dimension
and object shell are excluded. Nested isometry or dense-projector handles are
discovered recursively and deduplicated into their own categories against
direct arena handles. Payload object shells,
shared/intrusive control blocks, allocator headers/rounding, the root `Circuit`
handle, native/prepared resources, state vectors, and RSS are excluded.
`total_unique_persistent_host_bytes` is the checked sum of the graph aggregate
and all six identity-deduplicated payload-backing categories.

Identity sets prevent double-counting imported segments and typed payloads.
Logical occurrence counting starts at the selected root and uses iterative
memoized post-order keyed privately by `(segment identity, NodeId)`: shared-edge
multiplicity is preserved without
exponential expansion, gray state detects cycles, and every node/import/slice,
registry ordinal, and payload index is bounds-checked. Arithmetic overflow
saturates affected fields to `SIZE_MAX` and sets `overflow=true` and
`complete=false`; a structural invariant failure preserves proven partial or
saturated values and sets only `complete=false`. Standalone
`logical_gate_count()` returns the same saturated count; callers needing a
certificate inspect `storage_stats()`.

Malformed-graph injection remains source-private test support for stats and
backend defensive-error tests. Task 9 may reuse the fixture, but public walk and
format APIs never accept an injected graph. The fixture may create a local
non-owning self/back-edge or inject synthetic checked limits, but never forms an
intrusive ownership cycle or mutates a published production segment.

`PreparedCircuitStats` reports instruction count, one implementation-object
category plus eight actual-capacity host categories, persistent native matrix
compilations, cache hits, logical native
host element bytes, optional modeled native device element bytes,
`structured_scratch_matrices`, resident and largest scratch element bytes, live
native handles, and total modeled prepared host bytes. The scratch count is the
number of live matrices, not allocator invocations. Its exact capacity
categories are the nine `PreparedHostCapacityBytes` fields in the public
definition above.

`implementation_object_bytes` is `sizeof(PreparedCircuit::Impl)`, including all
member shells but excluding the outer public handle.
`lowered_program_capacity_bytes` sums actual capacity times element size for the
instruction, target, control, scalar, and payload banks.
`native_binding_capacity_bytes` is the binding capacity times
`sizeof(NativeResourceRef)`, and `application_metadata_capacity_bytes` is the
prepared-instruction capacity times `sizeof(PreparedInstruction)` (including
inline optional Pauli/proof/profile metadata, but not any other vector backing).
`execution_workspace_capacity_bytes` sums every Task 14 `vector<int>` actual
capacity: normalized targets, controls, states, structural-phase controls, and
structural-phase states. `native_cache_owner_capacity_bytes` is the checked sum
of Task 12's exact dense-owner and diagonal-owner capacity-byte fields;
`native_cache_lookup_capacity_bytes` is its separate exact lookup capacity-byte
field. `scratch_entry_capacity_bytes` is Task 13's actual post-reserve entry
capacity. `coordinate_workspace_capacity_bytes` is Task 13's checked sum of its
actual control/state capacities. No planned count substitutes for an
allocator-selected capacity.

`total_modeled_prepared_host_bytes` is the checked sum of those nine disjoint
categories, logical persistent native host element bytes, and resident scratch
element bytes. Temporary plans are destroyed before publication. Payload
backing and control blocks, the outer handle, QuEST row pointers/flags,
allocator headers/rounding, state vectors, and RSS are excluded. Arithmetic
overflow saturates the affected category and total to `SIZE_MAX`, sets
`overflow=true`, and sets `host_model_arithmetic_complete=false` only when
host-category arithmetic is affected. The name promises arithmetic
completeness, not allocator-overhead or whole-process completeness.
Device-model unavailability does not change that flag.

`ExecutionStats::preparation_storage_blocks` and
`application_storage_blocks` have a closed operational definition. A
preparation block is published once for the final `PreparedCircuit::Impl` and
once for each nonempty executor-owned vector backing that becomes part of the
successful prepared object: the five lowered-program banks; native bindings;
application metadata; normalized target, control, and state workspaces;
structural control and state workspaces; dense-owner, diagonal-owner, and cache
lookup tables; scratch entries; and coordinate control and state workspaces.
A zero-capacity vector contributes zero and a nonzero-capacity vector contributes
one, irrespective of its allocator's internal history. Temporary plans, payload
control blocks, QuEST-owned matrix storage, row tables, flags, device storage,
and process-global allocations are excluded. Native compilations and scratch
matrices remain separately named counters.

An application storage block is the same kind of executor-owned backing first
published during one application. The design permits none, so prepared and cold
application both report zero. Tests snapshot `data()`, `size()`, and `capacity()`
for every owned vector plus native-handle counts before and after repeated warm
execution and require bit-identical snapshots. The hot path contains no
reserve, resize, insertion, native create/destroy, or other capacity-changing
operation. This proves stable executor storage without claiming to intercept
calls to the global allocator or hidden QuEST allocation. Cold execution reports
the ephemeral preparation block publications and native compilations merged with
its application counters; prepared execution reports zero preparation activity.
Persistent circuit storage and transient/prepared backend storage are always
presented as separate totals.

These categories do not overlap. Stats describe reachable unique storage, not
exclusive ownership. Native matrix byte fields are logical element-storage
models: `CompMatr` row-pointer tables, heap flags, allocator metadata and
rounding are excluded. Host-model arithmetic completeness and device-model
availability are separate states; unavailable device accounting does not mark
otherwise exact instruction or host-model fields incomplete. The public
`getQuESTGpuCacheSize()` value, when available, is an optional process-global
temporary-cache diagnostic and is never attributed to a prepared circuit or
included in its totals. The executor never calls `clearQuESTGpuCache()` for
measurement. State-vector storage is excluded. Model-level accounting is
reported separately from measured process RSS.

The following invariants are acceptance requirements:

- circuit copy adds no nodes or payload bytes;
- adjoint, control, and shift add no dense payload bytes;
- unique dense payload and persistent native-cache oracle bytes are independent
  of QSVT degree; fixed one-/two-qubit prepared inline metadata remains O(d);
- a payload/native-representation/orientation tuple compiles at most once per
  prepared execution;
- each structured scratch matrix is bounded by the largest structured matrix,
  while resident scratch bytes are the sum of one matrix per
  distinct arity and are less than `4/3` of the largest matrix when all lower
  arities occur;
- warm execution creates no native handle and performs no persistent native
  compilation, while every phase-dependent scratch refill and synchronization
  is reported explicitly;
- logical operation and scalar metadata growth remain O(d);
- the documented degree-100, 1024 x 1024 case remains about 64 MiB of unique
  persistent dense-oracle storage plus O(d) inline metadata rather than the
  former 12.56 GiB expanded dense matrices.

## Migration strategy

The deterministic migration is complete: production, drivers, and retained
tests consume the typed core and executor. The legacy raw-node implementation
and its process oracles are deleted, and there is no compatibility adapter.

The rollback-safe order is:

1. Remove unsupported sampling headers from the installed surface and add
   standalone compilation tests for every supported public header.
2. Add black-box characterization tests for current gates, route outputs,
   postselection, required qubits, py-qsp phase order, storage identity, and
   QuEST results.
3. Add strong values, the MP11 gate registry, generated traits, and compile-time
   coverage tests.
4. Add typed expressions, two-pass freezing, canonicalization, immutable arena
   segments, semantic traversal, and exact persistent storage stats.
5. Add the recording backend and QuEST cold/prepared executor with RAII,
   preflight, native cache, scratch reuse, and fault injection.
6. Migrate projected encodings and standard QSVT while retaining the existing
   `WxSymmetricPhases`, `WxLaurentPhases`, canonical lowering, and phase order.
7. Migrate direct-Hermitian, Hermitianized, and multiplication GQSVT routes one
   at a time, separating transform metadata from circuit storage.
8. Migrate deterministic diagnostics and Hadamard consumers to semantic
   inspection and prepared execution.
9. Migrate drivers, remove legacy raw nodes/gate bases/executor, and finalize
   the internal target split.

Each numbered slice is a green commit. Route migrations are separate commits
so one route can be reverted without destabilizing the others.

## Testing and acceptance

Compile-time tests cover:

- registry uniqueness and generated variant equality;
- fixed gate arity and immutable public access;
- exhaustive validation, adjoint, formatting, payload visitation, and backend
  lowering;
- capability intersection and rejection of unsupported composition;
- absence of `GateType`, gate inheritance, and explicit controlled gate types;
- exact public executor signatures, enum/field sets, `noexcept` movement, and
  registry-derived application coverage;
- standalone compilation and linking of all installed headers without
  incidental includes; the executor consumer constructs a circuit and calls
  both erased-backed public templates for an arbitrary capability set.

Core runtime tests cover:

- every validation error and checked arithmetic boundary;
- strict matrix-factory admission under rounding, subnormal, and FTZ/DAZ
  variants, unchanged caller FP state, exact fingerprint retention, and the
  Pauli/coordinate exemptions;
- referenced and unreferenced payload-fingerprint mismatches, preserving the
  logical instruction only for the referenced case and mapping both to
  `quest_validation_incompatible` before either planner;
- sequence and wrapper canonicalization;
- imported-segment and payload identity sharing;
- exact stats without double counting;
- dynamic sequences at degrees 1, 16, 64, 128, and 8105;
- 100,000 nested wrappers without recursion failure;
- stable semantic traversal and formatting.

Task 14 production work begins only after its complete acceptance suite is
present and fails for the missing public executor rather than for duplicate
test discovery or fixture-lifetime errors. Executor tests cover:

- every registered gate, orientation, control form, projector alternative,
  cache representation, Pauli-mask boundary, and distributed dense profile
  against independent direct-dense and QuEST references;
- exact project-owned H/T/SqrtSwap coefficients, nonideal trigonometric and
  GQSVT coefficients, controlled global phase, phase order, and proof/apply bit
  identity;
- arbitrary control states, nested controls, control-state conflicts, shifts,
  shift overflow, and adjoints;
- independent `U|psi>` and `U rho U^dagger` comparisons for state-vector and
  density-matrix registers, plus cold/prepared equivalence;
- every public and private-seam error precedence, fail-fast instruction index,
  stopped fake call sequence, and bit-identical state and density sentinels;
- native cache compilation counts for both orientations;
- real QuEST forward/adjoint dense and diagonal cache compilation with exact
  native CPU-element inspection;
- warm application with zero storage publication, capacity change, native
  creation, or recompilation, proved by repeated full storage snapshots;
- bounded structured scratch, exact scratch-matrix counts, retained prepared
  coefficients, and refill/sync accounting;
- balanced native creates/destroys under injected failure at every preparation
  step, reverse cleanup, source-circuit and payload destruction after prepare,
  move/self-move, and no live `Qureg` across environment finalization;
- cold `execute_erased()` counter merging and ephemeral-resource destruction on
  success and every failure path;
- accounting-category non-overlap, checked/saturating arithmetic, and exact
  preparation/application storage-block publication counts.

Numerical-proof tests use a higher-precision or exact-dyadic reference oracle.
They cover equality and one-ULP acceptance boundaries, the `M_sub` term,
nonideal stored coefficients, `k*u` rejection, nonfinite/overflow paths,
subnormal inputs, each supported/unsupported control state, and software
`sqrt_up()`/`sqrt_down()` across zero, subnormal, normal, exact-square, and
adjacent-square cases. Isometry fixtures independently verify the
`sqrt(||E||_1 ||E||_infinity)` operator-norm bound. Certificate tests inject
stale or wrong generation, epsilon, fingerprint, instruction, readiness, and
native-flag identity, and prove that none reaches a native apply.

The private QuEST adaptation tests include an AST-aware or equivalent source
check that finds exactly one project `isApproxUnitary = -1` assignment and
exactly one `= 1` assignment, plus
runtime re-marking after invalidation, sync, and same-bit epsilon reset for both
state-vector and density-matrix application. The existing lowering, native
resource, cache, scratch, registry, and recording suites remain mandatory; new
executor tests do not replace them.

Mathematical regression tests retain the existing standard, direct-Hermitian,
Hermitianized, and multiplication comparisons against SVD-defined or dense
references. They continue to cover square and rectangular matrices, padding,
scaling, zero and rank-deficient inputs, clustered singular values, values near
one, parity, route-specific postselection, and py-qsp symmetric/Laurent
fixtures.

Hadamard tests cover standard, matvec, inverse, modulus, controlled transform,
and both driver workflows without raw-node traversal.

## Verification

The implementation milestone is complete only after:

```bash
cmake --preset=clion-clang-debug
cmake --build out/build/clion-clang-debug \
  --target unit_tests_quest_executor quest_executor_public_header_test \
  --parallel 4
ctest --test-dir out/build/clion-clang-debug \
  -R '^unittests\.quest_executor\.' \
  --output-on-failure
cmake --build out/build/clion-clang-debug --parallel 4
ctest --preset=test-clion-clang-debug --output-on-failure
cmake --build out/build/clion-clang-debug --target qsp_oracle_validate
cmake --build out/build/clion-clang-debug --target quest-qsvt-docs
git diff --check
```

An install-tree consumer must compile using only exported targets. A source
scan must show no production use of `CircuitNode`, `CircuitNodeHandle`,
`root_handle`, `GateOperation`, `ControlledGateOperation`, `GateType`, direct
gate `.apply`, or layout stored inside `Circuit`.

A core-only configuration with QuEST disabled must compile the circuit target,
its standalone headers, and a minimal installed consumer. Public MP11 and Hana
dependencies must be present in the exported target contract. This is a final
Task 23 milestone requirement, not an intermediate Task 10 configure guarantee
while the legacy QuEST-dependent aggregate remains present.

Opt-in benchmarks record construction, freezing, cold apply, preparation, and
warm apply for degrees 1, 16, 64, and 128. The existing cavity inverse case
using `cavity-pc-16x16-i100.h5`, kappa 1500, epsilon 0.001, and the PennyLane
polynomial is rerun on the same platform/toolchain; persistent circuit storage
must retain the DAG advantage and process RSS must not regress by more than 10%
without an explained external-toolchain change.

## Deferred channel milestone

The completed deterministic `Circuit` becomes the coherent branch value used
by the later channel DAG. That design will add effect types and channel nodes
without weakening deterministic invariants. In particular, stochastic
mixtures will control individual unitary branches rather than a mixture node,
exact mixtures will use ensemble probabilities, postselected results will stay
subnormalised until explicitly conditioned, and stochastic certification will
be conditional on the Martyn-Rall premises. Those requirements do not alter
this milestone’s unitary core or QuEST fast path.
