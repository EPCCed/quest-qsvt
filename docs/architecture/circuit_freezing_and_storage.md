# Circuit freezing, segmented storage, and identity

`freeze()` converts an expression tree into a compact, immutable directed
acyclic graph. The public result is a `Circuit<Caps>`; the planner records,
storage banks, digests and cursors described below are internal. They explain
the behaviour that can be observed, but are not part of the supported
interface.

![The freeze planner canonicalizes and validates before a separately counted emitter publishes the graph.](../figures/circuit_two_pass_freeze.svg)

## The two-pass freeze

The public template dispatcher visits the expression in a deterministic order.
The children of a sequence receive the path components `0, 1, ...`, and every
unary wrapper contributes the component `0` for its child. Each gate is reduced
to its ordinal, name, targets, scalars, payload handles and any error from its
traits, and passed to the internal planner.

In outline, the implementation is:

```text
plan(expression, shape):
    dispatch depth first in source order
    for each gate or completed wrapper:
        validate the occurrence and update traced semantic summaries
        apply only the live local canonical rewrites
        memoize an explicit share by its transient token
        represent a frozen circuit by an opaque segment/root reference
        append children before the resulting local parent
    validate the completed root summary
    mark local nodes reachable from the canonical root
    compact reachable nodes and remap local references
    return planned topology, root, semantic summary, and empty flag

emit(planned):
    count reachable nodes and every compact-bank element
    deduplicate imported segments and index retained payload descriptors
    canonicalize eligible exact payload content within this build
    reject fixed-width element, slot, and byte overflows
    allocate one new ArenaSegment
    reserve nodes, imports, and every bank once to the exact planned count
    retain imports and payload descriptors
    emit local nodes in topological order
    publish FrozenGraph(shape, segment, root, summary, empty)
```

"Two passes" means that the storage is planned completely before anything is
written: planning and canonicalization produce the reachable `PlannedNode`s,
`make_storage_plan()` derives the exact size of every bank and the objects to be
retained, and only then does the `Emitter` write the storage. The emitter never
discovers new structure.

### Validation and errors

A `FreezeError` carries a code, an `ExpressionPath`, an optional gate name, a
bounded amount of integer context and, optionally, the `BuildError` from which it
arose. An invalid gate reports `invalid_gate` at its path, with the cause
reported by its traits, and qubit errors give both the original and the
resolved coordinates. A copied shared expression reuses its structure, but its
recorded path is rebased to the current occurrence before validation, so that
the diagnostic identifies that occurrence.

Validation takes place at several levels:

| Layer | Checks |
|---|---|
| Factories and `Controls::make()` | Floating-point environment, dimensions, finiteness, algebraic property of the payload, Pauli alphabet, projector structure, repeated controls. |
| Gate traits at dispatch | Arity, duplicate/empty targets, finite scalars, payload presence, payload/target dimensions. |
| Occurrence planner | Shift arithmetic, unsigned-qubit representability, register bounds, control/target overlap, and contradictory nested root guards. |
| Storage plan | 32-bit node identifiers, import slots, and the offsets and lengths of ranges; overflow of byte counts. |
| Consumers of the graph | Defensive checks of references, ranges, ordinals, cycles, shifts, qubits, controls and instruction limits, although a successfully frozen graph always passes them. |

No `Circuit` is returned until planning, validation of the root, removal of
unreachable nodes, counting of storage, every reservation and the emission have
all completed. A freeze that fails with an error leaves existing expressions,
shared memos, imported circuits and the caller's circuits unchanged. Allocation
failures can still raise the exceptions of the standard containers, but the
segment under construction is owned privately and is released without exposing
a partial graph. This is the strong exception guarantee; freezing may still
allocate and may throw.

## Canonical rewrites and barriers

Canonicalization is intentionally limited. The table lists every rule
implemented; there is no general algebraic optimization.

| Input | Canonical result | Scope |
|---|---|---|
| Empty sequence or a wrapper around an empty expression | Empty result; a whole empty circuit is represented by one reachable empty node. | Local. |
| Singleton sequence | Its one child. | Local. |
| Nested sequence | Flattened when the nested root is local and unbarriered. | Does not flatten through a share/import. |
| `adjoint(adjoint(x))` | `x`. | Only when the inner adjoint root is local and unbarriered. An adjoint of a sequence remains structural. |
| Empty control set | Child. | Local. |
| Direct nested controls | Merge, sort by `(qubit,state)`, and remove compatible duplicates. | Does not merge through a share/import; conflicts are rejected. |
| Zero shift | Child. | Local. |
| Direct nested shifts | Add in signed 64-bit planning space; remove if the sum is zero. | Does not combine through a share/import; overflow is rejected. |
| Weakened expression | Child topology with the weakened compile-time capability type. | Always transparent. |
| Repeated copy of one `SharedExpr` | First canonical root reused by another edge. | The memoized root becomes a rewrite barrier. |
| Frozen circuit expression | Segment/root reference. | Opaque rewrite barrier; imported nodes are not traversed or rebuilt. |

![Local rewrites stop at explicit shared roots and frozen-import roots.](../figures/circuit_rewrite_barriers.svg)

A shared expression is canonicalized before its root becomes a barrier, so that
harmless identities inside the shared subtree can still be removed; the
enclosing expression cannot afterwards flatten or merge through that root.
Shared expressions created independently remain distinct even when their values
are equal. Local canonicalization never crosses a frozen import, unless a rule is
added in future that is proved safe for that case.

## Summaries and guards

References to structure do not carry summaries of their qubits. The planner
keeps a `TracedSummary` only in its current results, sequence frames and the
memos for shared and imported roots, so that the stored structure of
high-degree circuits does not duplicate the qubit traces.

| Expression | `used` and `targets` | Root guards |
|---|---|---|
| Gate | Every target appears in both sets. | None. |
| Sequence | Stable coordinate union over non-empty children. | Intersection: only a compatible guard present at every logical child remains a root guard. |
| Adjoint | Unchanged from child. | Unchanged. |
| Control | Controls are added to `used`; child targets and guards are checked first. | Admitted controls are added and exact duplicates removed. |
| Shift | Every used, target, and guard coordinate is shifted with checked arithmetic. | Shifted with the child. |
| Shared occurrence | Memoized traces are path-rebased and revalidated under the occurrence's outer shift. | Preserved. |
| Frozen import | Reconstructed from the imported graph's compact `SemanticSummary`; the imported nodes stay opaque. | Preserved. |
| Empty | Empty. | Empty. |

When the graph is completed, the record of paths and gates is discarded and only
the sorted `used_qubits`, `target_qubits` and `root_guards` are kept. These
summaries allow compatible aliases with a new shape, and the validation of
occurrences, without inspecting an imported segment.

## Reachability, counts and completion

Canonical rewrites can leave provisional nodes unreachable. Before any
fixed-width limit is applied, the planner marks the nodes reachable from the
final root, moves them in their original order (children before parents) and
renumbers their local references; a root that is imported or empty discards all
provisional local nodes. Wrappers that were eliminated therefore use no node
identifiers, flattened sequences are counted only in their final form, and
merged controls occupy a single stored range.

The storage plan then counts six compact pools in a fixed order (edges, qubits,
controls, scalars, payload indices and payload-table entries), together with the
nodes and the distinct imported segments. Each vector receives exactly one call
of `reserve(planned_count)`; every emitted size equals its planned count, and
every capacity is at least that count, the standard library being free to choose
more.

Imports and the payload table are stored before the node records are appended.
Only once all records exist does `finish()` allocate the immutable `FrozenGraph`,
with its shape, `SegmentHandle`, 32-bit root identifier, summary and flag for
emptiness. If the root is just an import, no new storage is needed: with the same
shape the imported graph itself is returned, and with a different compatible
shape a new graph object sharing the old segment is created.

## Frozen graph and arena layout

![A frozen graph roots one local arena whose NodeRefs can resolve through deduplicated import slots.](../figures/circuit_segmented_dag.svg)

`FrozenGraph` is a small immutable root object. `ArenaSegment` is the unit of
storage and owns the following compact banks:

| Bank | Element | Role |
|---|---|---|
| `nodes` | `NodeRecord` | Kind-specific fixed record. |
| `edges` | `NodeRef` | Ordered children for sequence nodes. |
| `qubits` | `Qubit` | Gate target slices. |
| `controls` | `Control` | Control-node slices. |
| `scalars` | `double` | Gate scalar slices in trait order. |
| `payload_indices` | `std::uint32_t` | Gate-local references into the segment payload table. |
| `payloads` | Six-alternative `PayloadValue` | Retained admitted descriptors: unitary, isometry, diagonal, Pauli, dense projector, or projector. |
| `imports` | `SegmentHandle` | Deduplicated retained imported segments. |

Important widths are explicit: `NodeKind` is an 8-bit enum, the gate ordinal is
16-bit, `NodeId` and `SegmentSlot` are 32-bit, and every bank `Slice32` uses a
32-bit offset and count. A compact `NodeRef` is `(SegmentSlot, NodeId)`.
Segment slot zero resolves in the current arena; slot `n > 0` resolves through
`imports[n-1]` and then uses the referenced node ID. Shift records retain a
signed 64-bit canonical offset even though the public one-step `QubitOffset`
is 32-bit.

Each local node's children have already been emitted, so local IDs are
topological. Sequence nodes use an edge slice; adjoint, control, and shift use
the fixed `child` field. Empty and gate nodes have no children. The root need
not be inferred from vector position: it is an explicit `FrozenGraph::root()`.
This matters for graph aliases and source-private test fixtures that select a
subroot while retaining a larger arena allocation.

### Ownership and destruction

An `ArenaSegment` holds an intrusive 64-bit atomic reference count, which
pointer-sized `SegmentHandle`s increment and decrement; a `FrozenGraph` holds one
handle and each import bank holds others. Incrementing uses a relaxed atomic
operation. Decrementing uses an acquire–release operation and, when the count
reaches zero, places the segment on an intrusive work list linked through
`release_next_`.

Before deleting a segment from the list, the release loop takes the raw pointer
out of each of its import handles and adds the imported segment to the list if
its count has also reached zero. The loop involves no recursive destructor calls
and allocates neither a stack nor a work queue, so deep chains of imports,
shared imports, diamonds and concurrent final releases are handled without
growth of the call stack. A segment is immutable once completed; only its
reference count and its link in the release list change.

## Payload content identity

Every identity begins with a tag for the kind of payload. Numerical factories
reject non-finite values, and the identity of accepted components compares their
canonical IEEE binary64 bits: both signs of zero map to the same word, and every
other finite value keeps its exact bits.

| Payload kind | Exact content identity |
|---|---|
| Unitary matrix | Kind, row count, column count, and every complex entry in row-major digest/comparison order. |
| Isometry matrix | Kind, row count, column count, and every complex entry. |
| Diagonal vector | Kind, vector length (with the vector shape marker) and every complex entry. |
| Dense projector matrix | Its distinct kind, dimensions, and every complex entry. |
| Pauli word | Pauli kind, string length, and the complete exact `I/X/Y/Z` byte sequence. |
| Coordinate projector | Coordinate kind, full dimension, index count, and the complete factory-sorted basis-index sequence. |
| Isometry-backed projector | Projector alternative plus exact content identity of the nested isometry. |
| Dense-projector-backed projector | Projector alternative plus exact content identity of the nested dense projector. |

The private digest has two 64-bit parts and serves only to narrow the search: a
match is always confirmed by an exact comparison appropriate to the kind,
including the dimensions and the full coordinate sequence, so a collision can
cost extra comparisons but can never merge unequal content.

Maps keyed by descriptor address recognize repeated uses of the same
descriptor quickly. Within the storage plan of one freeze, equal unitary,
isometry, diagonal and dense-projector values share their immutable content,
while each descriptor validated independently keeps its own evidence.
Coordinate-projector descriptors with equal structure are merged into a single
stored descriptor, and projectors backed by an isometry or a dense projector
are rebuilt only where necessary to refer to the stored inner descriptor.

Pauli words are an exception: the freeze `ContentPool` does not merge
`PauliHandle`s validated independently. Repeated uses of the same Pauli
descriptor share one entry of the payload table, but two equal descriptors
validated independently can both be stored in the segment. The storage
statistics nevertheless report one logical Pauli content, and the preparation
catalogue later deduplicates Pauli words by their exact content; neither fact
implies that equal Pauli payloads are merged when freezing.

Frozen imports are not merged again. Importing two independent segments with
equal matrices involves no digest computation and keeps both allocations,
although the logical statistics still recognize a single value across the
stored closure.

## Four notions of identity

![Expression sharing, retained content, traversal keys, and preparation IDs have separate lifetimes.](../figures/circuit_identity_domains.svg)

| Notion | Identity and lifetime | Must not be used for |
|---|---|---|
| Sharing within one freeze | A private token derived from the address held by one `SharedExpr`; valid only while one planner builds one graph. | Equality between freezes or persistent naming. |
| Stored descriptors and content | Typed owning handles; the identity of a descriptor preserves its evidence, and the identity of content is exact by kind and value. The identity of a segment deduplicates the import table. | Identifiers for serialization or between processes. |
| One inspection or recording | `NodeKey` names a physical `(segment, node)` in the order of first visit by one public walk, and `PayloadKey` a descriptor in the order of first visit by that walk or recording. | Comparison between separate walks or recordings. |
| One preparation | `ContentId` numbers exact contents in the order of first appearance during lowering and preparation on one MPI rank. | Persistence, serialization, use as a digest or comparison between ranks. |

Preparation catalogues all six kinds of content, Pauli words and coordinate
projectors included. Each rank builds its own deterministic catalogue, and only
observable results and statistics need to agree between ranks. A `ContentId` is
opaque, is invalid when default-constructed, and is never stored in the frozen
graph.

## Traversals

![Different operations traverse structural occurrences, executable instructions, or retained allocations differently.](../figures/circuit_traversal_comparison.svg)

| Operation | Traversal and result |
|---|---|
| Public `walk()` | Iterative structural preorder. Imports are transparent and repeated edges produce repeated callbacks, while repeated physical nodes reuse the same `NodeKey`. It exposes stored local operands and wrapper nodes; it does not resolve outer shifts/controls or adjoint order. |
| `format_as()` | Iterative structural traversal producing deterministic, address-free S-expression text. It includes wrapper nodes and payload categories, not payload values or keys. |
| `logical_gate_count()` | Iterative bottom-up memoization per physical node. It counts gate occurrences through every edge, detects cycles/overflow, and does not expand a shared sub-DAG repeatedly while computing its memo. |
| Execution walk | Iterative occurrence traversal with an active-path cycle set. Adjoint reverses sequence order and toggles trait orientation; shifts resolve target/control coordinates; controls are accumulated, normalized, and checked before each gate emission. |
| `record()` | Uses the execution walk, copies resolved instruction operands, and assigns `PayloadKey`s by typed descriptor alias in emission order. The resulting recording does not retain source payload owners. |
| QuEST lowering | Uses the same execution walk and registry-derived dispatch, retaining payload handles in compact instruction operand banks. Backend-native preparation follows later. |
| `storage_stats(root)` | Walks the entire retained segment closure once by segment identity, including retained nodes not reachable from the selected root. Logical gate count still pertains to the selected root. |
| `storage_stats(roots)` | Deduplicates graph shells, segments, descriptors, and physical content across roots, while summing logical gate counts because every supplied root is an execution stage. |

During a callback of the public `walk()`, the spans of targets, controls,
scalars and payload keys in a `NodeView` refer to scratch storage or to the
graph's storage and are valid only for that call, so anything needed later must
be copied; `NodeKey` and the keys in those spans have meaning only within that
walk. `walk()` keeps the original graph alive for the whole traversal, so a
visitor may assign a new value to the source `Circuit` without disturbing the
remaining callbacks.

A `Recording`, by contrast, holds its own copies of targets, controls, scalars
and payload keys, so its instruction spans remain valid as long as the
recording; its keys still have meaning only within that recording.

## Logical and physical storage views

`CircuitStorageStats` is an accounting model of limited scope, not a
measurement of the allocator or of process memory. It separates:

- logical gate occurrences from unique physical nodes;
- exact-content category counts/bytes from physical retained allocations;
- payload content bytes from descriptor/evidence shell bytes; and
- emitted element sizes from vector-capacity storage in
  `graph_capacity_bytes`.

The physical account follows the whole closure of stored imports. It counts the
`FrozenGraph` and `ArenaSegment` objects, the capacity of every storage vector,
the import handles, every payload descriptor, and each stored content allocation
once, by typed address. Imported segments are therefore counted in full, even
when they contain nodes that cannot be reached from the selected root.

For a coordinate projector, exact logical category bytes use
`basis_indices.size() * sizeof(std::size_t)`. Physical retained content and the
persistent total use `basis_indices.capacity() * sizeof(std::size_t)`, so spare
capacity is counted only in the physical view. Numerical physical-content
fields exclude Pauli strings and coordinate indices by definition, while the
broader physical payload-content field includes them.

The model excludes the control blocks of shared pointers, the objects wrapping
content, allocator metadata, unmodelled container overhead and capacity, the
root `Circuit` handle, prepared and backend resources, simulator state vectors
and process memory. On overflow the affected fields saturate and both
`overflow=true` and `complete=false` are set; malformed stored structures also
make the result incomplete.

## Example: sharing, freezing, importing, shifting and preparing

The following sketch uses only the public composition and executor
interfaces:

```cpp
auto admitted = qsvt_tools::circuit::make_unitary(
        Eigen::Matrix2cd::Identity());
if (!admitted) {
    return;
}

auto round = qsvt_tools::circuit::share(qsvt_tools::circuit::sequence(
        qsvt_tools::circuit::gate(qsvt_tools::gates::DenseUnitary{
                {qsvt_tools::circuit::Qubit{0U}}, *admitted}),
        qsvt_tools::circuit::gate(qsvt_tools::gates::RotateZ{
                qsvt_tools::circuit::Qubit{0U},
                qsvt_tools::circuit::Radians{0.25}})));

auto base = qsvt_tools::circuit::freeze(
        qsvt_tools::circuit::sequence(round, round),
        qsvt_tools::circuit::RegisterShape{2U});
if (!base) {
    return;
}

auto rebased = qsvt_tools::circuit::freeze(
        qsvt_tools::circuit::shift(*base,
                                   qsvt_tools::circuit::QubitOffset{1}),
        qsvt_tools::circuit::RegisterShape{3U});
if (!rebased) {
    return;
}

initQuESTEnv();
auto const prepared_ok = [&] {
    qsvt_tools::backend::quest::QuESTExecutor executor;
    auto prepared = executor.prepare(*rebased);
    return prepared.has_value();
}(); // PreparedCircuit, if present, is destroyed before finalization.
finalizeQuESTEnv();
if (!prepared_ok) {
    return;
}
```

The copied `round` handle is planned once and referenced twice, and `base` owns
the first segment. Freezing `shift(*base, 1)` does not copy that segment: the new
segment holds one shift node and one import handle, and its summary validates
the shifted target, qubit 1, against the three-qubit shape. Preparation then
visits both logical occurrences, keeps the validated descriptor, and assigns the
matrix content its `ContentId`. Preparation requires an active QuEST
environment, and the inner scope ensures that the `PreparedCircuit` is destroyed
before `finalizeQuESTEnv()`. The example stops at preparation; the remaining
stages are described in [QuEST execution](quest_execution.md).

## Sources in the code

The public behaviour was checked against
`src/qsvt_tools/include/circuit/{circuit,freeze,inspection,recording,stats,payloads}.hpp`.
The internal planner and storage were checked against
`src/qsvt_tools/include/circuit/detail/freeze_impl.hpp` and
`src/qsvt_tools/src/circuit/{freeze.cpp,arena.hpp,frozen_graph.hpp,semantic_view.hpp,execution_walk.hpp,inspection.cpp,recording.cpp,stats.cpp,content_identity.hpp}`.
QuEST lowering and the identities used during preparation were checked against
`src/qsvt_tools/src/backend/quest/{lowering.cpp,detail/lowering.hpp,detail/content_catalog.hpp}`.

The tests are
`test/qsvt_tools/circuit/{circuit_freeze_tests,circuit_inspection_tests,recording_backend_tests}.cpp`
and `test/qsvt_tools/executor/{quest_executor_gate_conformance_tests,quest_executor_lowering_tests}.cpp`.
They cover rewrite boundaries, deterministic error paths, traversal order,
recording semantics, and lowering coverage.
