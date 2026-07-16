# Deterministic Typed Circuit DAG and QuEST Executor — Design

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
negated projector phase. This preserves payload identity and makes the native
cache key `(payload identity, representation, orientation)` sufficient.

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

Validation preserves target order and reports the first deterministic failure:
arity/emptiness, first duplicate target, first nonfinite scalar, null payload,
payload/target dimension mismatch, then gate-specific axis, Pauli, or
projector constraints. Context fields use these stable meanings:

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

qsvt_analysis and qsvt_hadamard
  deterministic diagnostics and overlap pipelines
  depend on qsvt_transforms and quest_executor

qsvt_tools
  supported umbrella target preserving quest_qsvt::qsvt_tools
```

Backend-neutral installed headers do not include `<quest.h>` or expose
`Qureg`. QuEST-specific APIs live under a backend header and link QuEST
publicly where their declarations require it. Every installed header receives
a standalone compile test.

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
read-only traversal interface supplies validated node views. This prevents
Hadamard, tests, or future backends from creating their own raw-node walkers.

## QuEST 4.3 execution

The QuEST backend targets the API-complete QuEST `devel` revision
`187e93669f4fd25e76d307fbb5980d3f40626df8`. Its package metadata still reports
4.2.0, so compatibility is established by compiling and linking exact function
pointer signatures against `QuEST::QuEST`, not by a semantic-version check. The
source build-tree package is incomplete; development uses either a fresh
installation of that pinned revision or the installed prefix
`/Users/erich/Projects/opt/quest` after verifying its public headers and linked
symbols. The probe also requires `qreal` to be `double` and `qcomp` to be
`std::complex<double>` because immutable circuit payloads use that precision.
Optional GPU-cache diagnostics are probed separately from the required executor
surface.

During the staged migration, QuEST remains required at configure time because
the legacy aggregate, drivers, and tests still depend on it. Task 10 removes the
old fallback, applies the pinned API probe, and creates only the internal new
executor/lowering target. It continues source/header and concrete-target scans
which prove the new circuit core is QuEST-free, but does not introduce or test a
project-wide QuEST-disabled configuration. Task 23 first adds
`quest_qsvt_ENABLE_QUEST` after legacy removal and verifies the complete
core-only configure, build, install, and consumer workflow.

The backend borrows the already-active QuEST process environment. It never
initializes or finalizes QuEST, never changes the process-global input-error
handler or validation configuration, and uses no hidden `thread_local` state.
It provides cold and prepared paths through a separate executor object:

```cpp
class QuESTExecutor {
 public:
  [[nodiscard]] auto execute(Circuit const& circuit, Qureg& target)
      -> std::expected<ExecutionStats, ExecutionError>;

  [[nodiscard]] auto prepare(Circuit const& circuit)
      -> std::expected<PreparedCircuit, PrepareError>;
};

class PreparedCircuit {
 public:
  PreparedCircuit(PreparedCircuit&&) noexcept;
  auto operator=(PreparedCircuit&&) noexcept -> PreparedCircuit&;
  PreparedCircuit(PreparedCircuit const&) = delete;

  [[nodiscard]] auto execute(Qureg& target)
      -> std::expected<ExecutionStats, ExecutionError>;
};
```

This is the completed executor surface and is first published when execution is
implemented. The earlier lowering, resource-owner, cache, and scratch slices
remain source-private and testable through private seams; they do not install an
undefined `execute()`/`prepare()` member, publish a partially functional
`PreparedCircuit`, or return a misleading `not_implemented` domain error.

The cold `execute` creates an ephemeral prepared representation and releases
all native resources before returning. `PreparedCircuit` is move-only,
non-thread-safe, and must be destroyed before `finalizeQuESTEnv()`. The source
`Circuit` remains immutable and concurrently readable. `Circuit` itself has no
`apply(Qureg&)` member and the core remains usable when QuEST is unavailable.
The caller externally synchronizes preparation, execution, destruction,
environment finalization, and validation-configuration changes. Execution
requires a live `Qureg` created by QuEST; public struct fields can support
defensive checks but cannot prove pointer ownership.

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
```

`operation_failed` is emitted only by an injected fake adapter. It remains an
internal preparation/application result and is never mapped to a public
recoverable native-failure code. The real adapter returns success after a
native call returns normally and does not catch or translate either QuEST's
default terminating path or an exception thrown by a caller-installed foreign
error handler. `environment_inactive` is the only real-path `NativeError`: the
owner factory reports it before invoking native creation so the final public
boundary can map it to the existing environment error.

Preparation performs all graph traversal, wrapper accumulation, instruction
allocation, persistent payload-matrix compilation, and structured-scratch
allocation. It emits a contiguous instruction stream containing resolved
target/control slices, orientation, and immutable payload references. Warm
execution performs no graph traversal, gate reconstruction, persistent native
compilation, native handle creation/destruction, or executor-owned host
allocation. A structured projector instruction necessarily refills its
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
Structured projector phase/reflection lowering prepares one dense RAII scratch
matrix per distinct target arity. Coordinate-projector phases and reflections
instead use arbitrary-state-controlled `DiagMatr1` operations and no dense
scratch matrix. QuEST's projector/postselection operations are never used as
unitary circuit lowering.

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

using NativeCacheError = std::variant<NativeError, NativeCacheIssue>;

struct NativeCachePlan final {
  std::size_t dense_entries{};
  std::size_t diagonal_entries{};
  auto operator==(NativeCachePlan const&) const -> bool = default;
};

[[nodiscard]] auto plan_native_cache(LoweredProgram const&) noexcept
    -> std::expected<NativeCachePlan, NativeCacheIssue>;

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
  std::size_t live_native_handles{};
  bool overflow{};
  auto operator==(NativeMatrixCacheStats const&) const -> bool = default;
};
```

The pure planner scans `LoweredProgram::payloads` once without allocation. It
counts only `UnitaryHandle` alternatives as dense requests and
`DiagonalHandle` alternatives as diagonal requests; all isometry, Pauli,
projector, and structured-projector payload alternatives are ignored. It does
not identity-deduplicate. Task 14 calls this one planner rather than duplicating
the scan or count rules.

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
mapping, while fake-only `operation_failed` remains private.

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

Preparation captures `getQuESTValidationEpsilon()` and validates every
persistent or generated native operator with QuEST-compatible predicates:
every dense entry of `U * adjoint(U) - I` has squared magnitude at most epsilon,
every diagonal magnitude differs from one by at most epsilon, and a rotation
axis has norm greater than epsilon. Epsilon zero disables numerical validation.
Because QuEST exposes no validation-enabled getter, this project conservatively
enforces those numerical predicates whenever the captured epsilon is nonzero.

Execution retains the precondition that its argument is a live `Qureg` created
by QuEST. Public scalar fields cannot prove pointer ownership or liveness and
cannot detect a destroyed register. Before the first state mutation, preflight
first verifies that the environment is active and then mirrors only the audited
scalar subset of pinned `validate_quregFields()` in deterministic order:

1. reject `numQubits <= 0`;
2. reject `isDensityMatrix` outside `{0,1}`;
3. compute `exponent = (isDensityMatrix ? 2 : 1) * numQubits` with checked
   unsigned arithmetic and reject when `2^exponent` is not representable in
   `qindex`;
4. reject `numAmps != 2^exponent`.

Each failure reports `invalid_qureg` plus a typed scalar-invariant value. This
does not claim validation of pointers, allocation ownership, liveness,
`numAmpsPerNode`, rank, distribution metadata, or any broader QuEST field set.
After those checks, precedence is insufficient qubits, changed captured
validation epsilon, defensive target/control bounds and disjointness, and then
the distributed-dense condition
`2^num_targets <= qureg.numAmpsPerNode`. The node-local bound does not apply to
diagonal instructions. Target spans preserve QuEST's convention that
`targets[0]` addresses the least-significant matrix bit. These project-detectable
failures leave the target unchanged. Once real QuEST application begins, a
native failure is process-fatal; only an injected fake adapter can return a
post-mutation application error with a logical instruction index and the basic
exception-safety guarantee.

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

`PreparedCircuitStats` reports instruction bytes, persistent native matrix
compilations, cache hits, logical native host element bytes, optional modeled
native device element bytes, scratch allocations, resident and largest scratch
element bytes, live native handles, and total modeled prepared host bytes.
`ExecutionStats` reports instruction applications, executor-owned host
allocations, persistent native compilations, scratch refills, and scratch
synchronizations for that call. Persistent circuit storage and
transient/prepared backend storage are always presented as separate totals.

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
- unique host matrix bytes are independent of QSVT degree;
- a payload/native-representation/orientation tuple compiles at most once per
  prepared execution;
- each structured scratch allocation is bounded by the largest structured
  matrix, while resident scratch bytes are the sum of one allocation per
  distinct arity and are less than `4/3` of the largest matrix when all lower
  arities occur;
- warm execution creates no native handle and performs no persistent native
  compilation, while every phase-dependent scratch refill and synchronization
  is reported explicitly;
- logical operation and scalar metadata growth remain O(d);
- the documented degree-100, 1024 x 1024 case remains about 64 MiB of unique
  persistent matrix storage rather than the former 12.56 GiB expansion.

## Migration strategy

The new core and executor coexist internally with the current implementation
until deterministic consumers are migrated. The legacy path is retained only
as a differential test oracle and is not exposed through a compatibility
adapter.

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
- standalone compilation of all installed headers without incidental includes.

Core runtime tests cover:

- every validation error and checked arithmetic boundary;
- sequence and wrapper canonicalization;
- imported-segment and payload identity sharing;
- exact stats without double counting;
- dynamic sequences at degrees 1, 16, 64, 128, and 8105;
- 100,000 nested wrappers without recursion failure;
- stable semantic traversal and formatting.

Executor tests cover:

- every registered gate against direct dense and existing QuEST references;
- exact matrices including controlled global phase;
- arbitrary control states, nested controls, control-state conflicts, shifts,
  shift overflow, and adjoints;
- preflight rejection before state mutation, verified with sentinel states;
- cold/prepared execution equivalence;
- native cache compilation counts for both orientations;
- real QuEST forward/adjoint dense and diagonal cache compilation with exact
  native CPU-element inspection;
- warm application with zero backend allocation or recompilation;
- bounded structured scratch;
- balanced native creates/destroys under injected failure at every preparation
  step.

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
