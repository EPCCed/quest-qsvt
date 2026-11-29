# Circuit expressions and capabilities

The circuit layer keeps three tasks apart: validating values, describing a
computation, and storing an immutable graph. A caller first obtains validated
payload handles, composes ordinary C++ expression values, and then calls
`freeze()` to obtain an opaque `Circuit<Caps>`. Expressions are never executed
and offer no backend operations.

![Circuit values move from factory admission through expressions and freezing to immutable consumers.](../figures/circuit_expression_lifecycle.svg)

This page describes the installed expression interface. The planner, arena and
storage records mentioned in passing are internal, and are described in
[Circuit freezing and storage](circuit_freezing_and_storage.md).

## Values and payloads

Circuits are composed from distinct types rather than bare integers and
floating-point numbers:

| Type | Representation | Meaning |
|---|---:|---|
| `Qubit` | `std::uint32_t` | A register coordinate. |
| `QubitOffset` | `std::int32_t` | A relocation requested by an expression. |
| `Radians` | `double` | An angle, distinct from a qubit or offset. |
| `Control` | `Qubit` plus `bool` | A positive (`true`) or negative (`false`) guard. |
| `Controls` | Owned sorted vector | A factory-validated set with no repeated qubit. |
| `RegisterShape` | `std::uint32_t` | The qubit extent against which freezing validates coordinates. |

`Controls::make()` sorts the controls by qubit, keeping the state of each, and
rejects a repeated qubit even when the two states differ. The gate traits later
check the number of targets, repeated targets, the finiteness of scalar
parameters and the agreement between payload and target dimensions.

Large or certified values enter gates only through immutable handles.
`make_unitary()`, `make_isometry()`, `make_diagonal()`,
`make_dense_projector()`, `make_pauli_word()` and the three overloads of
`make_projector()` return `std::expected`. The matrix factories check the
dimensions, finiteness, the relevant algebraic property and that the
floating-point environment supports the proof, before returning a handle. A
coordinate projector must have a power-of-two dimension and distinct indices
within bounds, which are then sorted.

The descriptor returned for a numerical payload holds two distinct things:

- the immutable numerical content, behind a shared content object; and
- the evidence from validation, including the fingerprint of the
  floating-point environment and the proof bounds for that kind of payload,
  held in the descriptor itself.

Equal values validated with different evidence are therefore distinct
descriptors; freezing may share their content without discarding either
descriptor's evidence. Pauli descriptors hold the exact string but no
numerical proof. A `ProjectorHandle` holds a descriptor produced by a factory,
backed by coordinates, an isometry or a dense projector; callers cannot wrap an
unchecked value in such a handle.

## The gate registry

`gates::gate_registry` in `src/qsvt_tools/include/gates/registry.hpp` is the
definitive ordered list of the 22 gate types, and its order gives each gate its
compact ordinal. Documentation and backends should refer to the registry rather
than maintain their own copies of the list.

For every registry member, `gate_traits<G>` supplies:

- fixed or minimum dynamic target arity;
- the capability set and adjoint rule;
- the stable gate name;
- ordered scalar names and scalar extraction;
- payload visitation; and
- gate validation.

Compile-time checks require the registry to contain no duplicates and every
trait specialization to be complete. `Gate` is the same type list turned into a
`std::variant`, and the Hana tuple used for iteration is generated from it.
`backend_covers_registry_v<Backend>` accepts a backend only if its normalized
`supported_gates` list is exactly the registry and every `lower()` has the
signature `std::expected<void, error_type>`; the recording backend satisfies
it.

QuEST is checked at compile time in two ways. Its generic
`lowering_traits<Gate>` applies to every `UnitaryGate`, so the
`lowering_covers_registry` assertion checks only the ordinals and the common
route for appending instructions, not the native behaviour of each gate. The
per-gate check is provided by `application_traits<Gate>` in
`application_traits.hpp`, whose primary template is left undefined on purpose:
every gate in the registry must have a specialization defining its shape,
preparation and application. `apply_instruction.hpp` derives the dispatch tables
for preparation and application from `gate_registry`, so adding a gate without
its QuEST specialization fails to compile rather than silently falling back to
generic behaviour.

## Expression categories

Every public expression type is a final value type with access through
`const` lvalues only; accessors that would return a reference into a temporary
are deleted. Apart from shared and frozen expressions, each wrapper holds its
child by value.

| Category | Constructed by | Ownership and semantics |
|---|---|---|
| Gate | `gate(g)` | Owns one registered immutable gate value. |
| Static sequence | `sequence(e...)` | Owns a heterogeneous `std::tuple`; arity and child types are compile-time facts. The zero-child form is the empty expression. |
| Dynamic sequence | `sequence(range)` | Materializes an owned `std::vector<Round>` of one expression type. An exact rvalue vector transfers its storage; borrowed and other ranges are copied/materialized. Degree changes the vector length, not template depth or expression type. |
| Adjoint | `adjoint(e)` | Owns one child and requires adjoint capability. |
| Controlled | `control(e, controls)` | Owns one child and an admitted `Controls` value; requires control capability. |
| Shifted | `shift(e, offset)` | Owns one child and a signed offset; requires shift capability. |
| Shared | `share(e)` | Owns `E const` through `std::shared_ptr`; copies of this handle expose the same private pointer token during one freeze. |
| Weakened view | `weaken<Caps>(e)` | Owns one child and exposes only the requested subset of capabilities. It does not change circuit semantics. |
| Frozen import | an existing `Circuit<Caps>` | Owns a frozen graph. Because `Circuit` itself satisfies `Expression`, it can be composed and frozen again as an opaque import. |

Static sequences suit short circuits with children of different types.
Dynamic sequences keep the template depth bounded for synthesized degrees such
as 8,105. Both preserve the order of their children and freeze to the same kind
of sequence; they differ in their C++ storage and types, not in their
meaning.

![Explicit sharing and frozen imports create rewrite barriers; ordinary local wrappers remain canonicalizable.](../figures/circuit_rewrite_barriers.svg)

## Capabilities

The capability universe is
`{adjoint_capability, control_capability, shift_capability}`. Gate traits
currently grant all three. `Expression`, `Adjointable`, `Controllable`, and
`Relocatable` are compile-time concepts derived from `expression_traits`.

A static sequence receives the set intersection of all child capabilities. A
dynamic sequence inherits its round type's set. Adjoint, control, shift, and
share preserve the child's exact capability set. `weaken<Caps>()` can remove
capabilities only: `Caps` must be a subset of the child's set. A frozen
`Circuit<Caps>` preserves the exact unique type-list container that was frozen.

These rules make unsupported compositions fail to compile, rather than fail at
run time. For example, an adjoint-only weakened expression cannot be
controlled or shifted, and a weakened expression cannot be strengthened back
to the full unitary set. A heterogeneous sequence containing an adjoint-only
child and a shift-only child has no capability in common.

Weakening states which operations remain available and adds no node to the
graph; freezing passes straight through a weakened expression.

## Sharing

`share(expr)` explicitly requests sharing in the graph; there is no general
elimination of common subexpressions. Its token is the address of the immutable
child held by that `SharedExpr`.

- Copying a `SharedExpr` copies its owner. All copies have the same token, so a
  single freeze plans the child once and emits repeated edges to the same local
  node.
- Calling `share()` twice creates two owners and two tokens. Equal-looking
  expressions in those independent handles are planned as distinct nodes.
- Tokens have meaning only while one planner is building one graph. They are
  transient keys derived from addresses, are never stored, and cannot be
  compared between freezes.
- The first occurrence is canonicalized internally before it is memoized, and
  its root is then marked as a barrier: canonicalization of the enclosing
  expression may not flatten a shared sequence or merge an outer control or
  shift through it.
- A reused shared subtree keeps the summary of its first occurrence, but the
  planner rebases the diagnostic paths and validates the qubits at every
  occurrence, so a bad shifted occurrence can fail without altering the
  successful memo or any existing circuit.

A frozen circuit is a second, stronger barrier. Freezing an existing `Circuit`
again imports its segment, root and stored summary, without traversing the
imported nodes or rebuilding their payloads, and imports are deduplicated by
segment in the import table of the new segment. Local rewrites stop at the
imported root unless the code has an explicit rule outside that barrier. When
the imported circuit is the whole expression, freezing with the same shape
returns the same graph, and with a compatible new shape returns a lightweight
alias of the same segment and root.

## The public interface

`Circuit<Caps>` is opaque, immutable and inexpensive to copy, and has no
default constructor. Moving behaves like copying and leaves the source valid,
so that a circuit can always be used again as an expression. The public
operations give the shape, emptiness, structural inspection, logical counts,
formatting, recording and storage statistics; the graph, segments, nodes, root
handle and execution machinery remain private.

Backends access a circuit through an owning `SemanticCircuitView` rather than
through the storage records, so the circuit remains immutable while a backend
lowers or prepares its data.

## Sources in the code

The behaviour described here was checked against
`src/qsvt_tools/include/circuit/{values,payloads,capabilities,expression,circuit,freeze,backend}.hpp`
and `src/qsvt_tools/include/gates/{gates,traits,registry}.hpp`. Validation in the factories,
and the separation of descriptors from content, were checked against
`src/qsvt_tools/src/circuit/{payloads.cpp,payload_factory_access.hpp,content_identity.hpp}`.
The internal freeze dispatch and barriers were checked against
`src/qsvt_tools/include/circuit/detail/freeze_impl.hpp` and
`src/qsvt_tools/src/circuit/freeze.cpp`.

The tests are
`test/qsvt_tools/circuit/{circuit_values_tests,circuit_payload_tests,circuit_expression_tests,gate_registry_tests,circuit_freeze_tests,recording_backend_tests}.cpp`
and `test/qsvt_tools/executor/quest_executor_gate_conformance_tests.cpp`, which
cover the registered gates, the intersection of capabilities, copied and
independent sharing, rewrite barriers and the semantics of recording.
