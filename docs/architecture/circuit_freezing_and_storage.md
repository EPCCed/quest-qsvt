# Circuit freezing, segmented storage, and identity

`freeze()` converts an owned expression tree into an immutable, compact DAG.
The public result is `Circuit<Caps>`; every planner record, arena bank, digest,
and cursor described below is source-private implementation. They explain the
observable invariants but are not supported consumer APIs.

![The freeze planner canonicalizes and validates before a separately counted emitter publishes the graph.](../figures/circuit_two_pass_freeze.svg)

## The two-pass freeze

The public template dispatcher walks expression categories in deterministic
source order. Sequence children receive path components `0, 1, ...`; every
unary wrapper contributes child component `0`. It erases registered gate data
to an ordinal, name, targets, scalars, payload handles, and any trait-validation
error, then calls the source-private planner.

The implementation can be summarized as follows:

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

“Two pass” here means that retained storage is completely planned before
emission: graph planning/canonicalization produces reachable `PlannedNode`s,
and `make_storage_plan()` derives exact bank counts and retained objects before
`Emitter` writes the arena. The emitter does not discover new topology.

### Deterministic validation and failure reporting

`FreezeError` carries a code, an `ExpressionPath`, an optional gate name,
bounded integer context, and an optional originating `BuildError`. A bad gate
reports `invalid_gate` at its source path and retains the trait-validation
cause. Qubit errors report original/resolved coordinate information. A copied
share reuses topology but rebases the saved trace path to the current
occurrence before validation, so diagnostics still identify that occurrence.

Validation has the following layers:

| Layer | Checks |
|---|---|
| Factory and `Controls` admission | Numeric environment, dimensions, finiteness, algebraic payload property, Pauli alphabet, projector structure, duplicate controls. |
| Gate traits at dispatch | Arity, duplicate/empty targets, finite scalars, payload presence, payload/target dimensions. |
| Occurrence planner | Shift arithmetic, unsigned-qubit representability, register bounds, control/target overlap, and contradictory nested root guards. |
| Storage plan | 32-bit node IDs, import slots and slice offsets/counts; pool byte-count overflow; configured test limits. |
| Semantic consumers | Defensive reference, slice, ordinal, cycle, shift, qubit, control, and instruction-limit checks, even though a successfully frozen graph satisfies them. |

No `Circuit` is published until planning, root validation, reachability
compaction, storage counting, all reserves, and emission complete. An expected
freeze failure leaves existing expressions, shared memos, imported circuits,
and caller-visible circuits unchanged. Allocation exceptions can still
propagate according to the standard containers, but the in-progress segment
is privately owned and unwinds without publishing a partial graph. This is the
strong guarantee boundary; it is not an assertion that freezing cannot
allocate or throw.

## Canonical rewrites and barriers

Canonicalization is deliberately narrow. The following table is the live rule
set, not a general algebraic optimizer.

| Input shape | Canonical result | Boundary |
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

A shared expression is canonicalized before its first root becomes a barrier;
this permits harmless identities inside the shared subtree to disappear.
Consumers outside the share cannot subsequently flatten or merge through that
root. Independently created shares remain independent even when their values
are equal. Frozen imports are never crossed by local canonicalization unless a
future live implementation rule explicitly proves that operation safe.

## Summaries and guards

Topology references intentionally do not retain semantic summaries. The
planner carries a `TracedSummary` only in live results, sequence frames, share
memos, and import-root memos; this keeps high-degree topology storage from
duplicating qubit traces.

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

At publication the path/gate provenance is discarded and the graph retains
only sorted `used_qubits`, `target_qubits`, and `root_guards`. These summaries
support compatible shape aliases and occurrence validation without opening an
imported arena.

## Reachability, exact counts, and publication

Canonical rewrites can leave provisional nodes unreachable. Before any
fixed-width limit is applied, the planner marks the local closure of the final
root, moves reachable nodes in their original child-before-parent order, and
remaps local child IDs. An imported or empty canonical root clears all
provisional local nodes. Consequently, eliminated wrappers do not consume node
IDs, flattened sequence edges are counted only in their final form, and merged
controls occupy one retained slice.

The storage plan then counts six compact pools in a fixed order: edges, qubits,
controls, scalars, payload indices, and payload-table entries. It also counts
nodes and distinct imported arena segments. Each vector receives exactly one
`reserve(planned_count)` call. The tested postcondition is that every emitted
size equals its planned count and every capacity is at least that count; the
standard library may choose a larger capacity.

Imports and the payload table are retained before node records are appended.
Only after all records exist does `finish()` allocate the immutable
`FrozenGraph` owner with its shape, `SegmentHandle`, 32-bit root ID, semantic
summary, and empty flag. If the root is solely an import, no new arena is
needed: a same-shape result returns the imported graph, while a different
compatible shape creates only a new graph shell that shares the old segment.

## Frozen graph and arena layout

![A frozen graph roots one local arena whose NodeRefs can resolve through deduplicated import slots.](../figures/circuit_segmented_dag.svg)

`FrozenGraph` is a small immutable root object. `ArenaSegment` is the retained
storage unit and owns these compact banks:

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

### Ownership and teardown

An `ArenaSegment` begins with one intrusive 64-bit atomic reference. A
pointer-sized `SegmentHandle` retains/releases that count; `FrozenGraph` owns
one handle and each import bank owns more. Retain uses relaxed atomic
increment. Release uses an acquire-release decrement and, when it reaches
zero, schedules that segment on an intrusive `release_next_` work list.

Before deleting a ready segment, release steals each imported raw pointer out
of its handle and schedules the dependency if its reference count also reaches
zero. This loop requires no recursive destructor calls and allocates no
teardown stack or heap work queue. It therefore handles deep import chains,
fan-in, diamonds, and concurrent last releases without stack growth. The
segment itself remains immutable after publication; only its ownership count
and teardown link mutate.

## Payload content identity

Every accepted identity first includes a payload-kind tag. Numerical factories
reject non-finite values; for accepted components, exact identity compares the
canonical IEEE binary64 bits. Both signs of zero map to the same zero word and
all other finite values retain their exact bits.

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

The private digest has two 64-bit lanes. It is only a lookup prefilter. A match
always runs kind-specific exact equality, including dimensions and the complete
coordinate sequence, so a collision can increase comparisons but cannot merge
unequal content.

Descriptor-pointer maps provide a fast path for repeated aliases. Within one
freeze storage plan, equal unitary, isometry, diagonal, and dense-projector
values share immutable matrix/vector content while each independently admitted
descriptor keeps its evidence. Coordinate-projector descriptors with equal
structure are pooled to one retained coordinate descriptor. Projector wrappers
over isometry/dense content are rebuilt only as needed to point to the retained
nested descriptor.

The Pauli nuance is important: the live freeze `ContentPool` does not run
independently admitted `PauliHandle`s through its exact-content pooling pass.
Repeated uses of the same Pauli descriptor alias one payload-table entry, but
two equal independently admitted Pauli descriptors can remain separately
retained by that segment. Exact storage statistics still report one logical
Pauli content identity, and the later preparation catalog does exact-content
canonicalization for Pauli words. It would be incorrect to infer from those
facts that every equal Pauli payload is freeze-pooled.

Frozen imports are not re-pooled. Importing two independent segments with
equal matrices performs no digest work and retains both physical allocations;
exact logical stats can still recognize one value identity over the retained
closure.

## Four identity domains

![Expression sharing, retained content, traversal keys, and preparation IDs have deliberately separate lifetimes.](../figures/circuit_identity_domains.svg)

| Domain | Identity and lifetime | What it must not be used for |
|---|---|---|
| Freeze-local expression sharing | Private pointer token from one `SharedExpr`; valid only in one planner build. | Cross-freeze equality or persistent naming. |
| Retained descriptors and content | Typed owning handles; descriptor identity preserves evidence, content identity is exact by kind/value. Segment identity deduplicates an import table. | A serialized or cross-process identifier. |
| Traversal-local inspection/recording | `NodeKey` names a physical `(segment,node)` first encountered by one public structural walk. `PayloadKey` names a typed descriptor alias first encountered by that walk or recording emission. | Comparison between independent walks/recordings. |
| Preparation-local content catalog | `ContentId` is assigned in exact-content first-encounter order across the complete lowering/preparation traversal on one MPI rank. | Persistence, serialization, UUID semantics, digest semantics, or cross-rank comparison. |

Preparation catalogs all six content categories, including Pauli and
coordinate projectors. Each rank builds its own deterministic kind-safe
catalog; only observable results and statistics need synchronization. A
`ContentId` is opaque and can be invalid by default. It is not placed in the
frozen graph.

## Structural, execution, and accounting traversals

![Circuit consumers deliberately traverse structural occurrences, executable instructions, or retained allocations differently.](../figures/circuit_traversal_comparison.svg)

| Consumer | Traversal and result |
|---|---|
| Public `walk()` | Iterative structural preorder. Imports are transparent and repeated edges produce repeated callbacks, while repeated physical nodes reuse the same `NodeKey`. It exposes stored local operands and wrapper nodes; it does not resolve outer shifts/controls or adjoint order. |
| `format_as()` | Iterative structural traversal producing deterministic, address-free S-expression text. It includes wrapper nodes and payload categories, not payload values or keys. |
| `logical_gate_count()` | Iterative bottom-up memoization per physical node. It counts gate occurrences through every edge, detects cycles/overflow, and does not expand a shared sub-DAG repeatedly while computing its memo. |
| Execution walk | Iterative occurrence traversal with an active-path cycle set. Adjoint reverses sequence order and toggles trait orientation; shifts resolve target/control coordinates; controls are accumulated, normalized, and checked before each gate emission. |
| `record()` | Uses the execution walk, copies resolved instruction operands, and assigns `PayloadKey`s by typed descriptor alias in emission order. The resulting recording does not retain source payload owners. |
| QuEST lowering | Uses the same execution walk and registry-derived dispatch, retaining payload handles in compact instruction operand banks. Backend-native preparation follows later. |
| `storage_stats(root)` | Walks the entire retained segment closure once by segment identity, including retained nodes not reachable from the selected root. Logical gate count still pertains to the selected root. |
| `storage_stats(roots)` | Deduplicates graph shells, segments, descriptors, and physical content across roots, while summing logical gate counts because every supplied root is an execution stage. |

During a public `walk()` callback, `NodeView`'s target, control, scalar, and
payload-key spans borrow traversal scratch or arena storage and are valid only
for that callback invocation. Copy anything needed afterward. `NodeKey` and
the keys in those spans are meaningful only for that one walk. The `walk()`
implementation pins the original graph owner for the complete traversal, so a
visitor may reassign the source `Circuit` without invalidating the current
callback sequence.

A `Recording` is different: it owns copies of targets, controls, scalars, and
payload keys, so its instruction spans remain valid with the recording. Those
keys still belong only to that recording's emission domain.

## Logical and physical storage views

`CircuitStorageStats` is a bounded accounting model, not allocator telemetry
or process resident set size. It separates:

- logical gate occurrences from unique physical nodes;
- exact-content category counts/bytes from physical retained allocations;
- payload content bytes from descriptor/evidence shell bytes; and
- emitted element sizes from vector-capacity storage in
  `graph_capacity_bytes`.

Physical accounting follows the complete retained import closure. It counts
`FrozenGraph` and `ArenaSegment` shells, capacities for every arena vector,
import handles, all payload descriptors, and each physically retained content
allocation once by typed address. Imported segments therefore remain allocated
and accounted even if an imported arena contains nodes outside the selected
root's reachable subgraph.

For a coordinate projector, exact logical category bytes use
`basis_indices.size() * sizeof(std::size_t)`. Physical retained content and the
persistent total use `basis_indices.capacity() * sizeof(std::size_t)`, so spare
capacity is counted only in the physical view. Numerical physical-content
fields exclude Pauli strings and coordinate indices by definition, while the
broader physical payload-content field includes them.

The model intentionally excludes shared-pointer control blocks, content-object
shells, allocator metadata, unmodeled container overhead/capacity, the root
`Circuit` handle, backend/prepared resources, simulator state vectors, and
process RSS. Arithmetic saturates affected fields on overflow and marks both
`overflow=true` and `complete=false`; malformed retained structures also make
the result incomplete.

## Worked lifecycle: share, freeze, import, rebase, prepare

The following sketch uses only public composition and executor entry points:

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

The copied `round` handle is planned once and referenced twice. `base` owns the
first segment. Freezing `shift(*base, 1)` does not copy that segment: the new
segment holds one shift node and one import handle, and its summary validates
the rebased target at qubit 1 against the three-qubit shape. Preparation then
walks both logical occurrences, retains the admitted descriptor, and assigns
the matrix content its preparation-local first-encounter `ContentId`. This
requires an already active QuEST environment. The inner scope guarantees that
the resulting `PreparedCircuit` is destroyed before `finalizeQuESTEnv()`.
Beyond that lifetime boundary, this example intentionally stops at preparation;
transaction, native-cache, and execution details belong to the QuEST
architecture.

## Scale evidence and limits of the evidence

Focused tests establish concrete scale boundaries without claiming universal
timings:

- a dynamic sequence of degree 8,105 has the same C++ type as degrees 1 and
  128;
- the degree-8,105 freeze fixture emits 8,106 nodes, 8,105 edges, and keeps its
  summary trace high-water bounded for the one-coordinate case;
- the storage fixture checks degrees through 8,105 and observes one retained
  matrix content while scalar/payload-index and logical counts follow the
  constructed occurrence counts;
- inspection, formatting, recording, and segment teardown traverse 100,000
  imported wrappers iteratively; and
- 4,096 independently owned shape aliases share one segment and release it
  concurrently in the ownership test.

These are regression fixtures on the checked implementation, not latency,
memory-limit, lock-freedom, or asymptotic guarantees for arbitrary user graphs.
The opt-in circuit benchmark separately records machine-readable measurements;
ordinary unit tests do not convert those measurements into product claims.

## Implementation evidence

Public contracts were checked against
`src/qsvt_tools/include/circuit/{circuit,freeze,inspection,recording,stats,payloads}.hpp`.
Source-private planner/storage behavior was checked against
`src/qsvt_tools/include/circuit/detail/freeze_impl.hpp` and
`src/qsvt_tools/src/circuit/{freeze.cpp,arena.hpp,frozen_graph.hpp,semantic_view.hpp,execution_walk.hpp,inspection.cpp,recording.cpp,stats.cpp,content_identity.hpp}`.
QuEST lowering and preparation-local identity were checked against
`src/qsvt_tools/src/backend/quest/{lowering.cpp,detail/lowering.hpp,detail/content_catalog.hpp}`.

Focused tests were
`test/qsvt_tools/circuit/{circuit_freeze_tests,circuit_content_identity_tests,circuit_inspection_tests,recording_backend_tests,circuit_stats_tests}.cpp`,
`test/qsvt_tools/executor/{quest_executor_gate_conformance_tests,quest_executor_lowering_tests,quest_executor_cache_tests,quest_executor_prepared_storage_tests}.cpp`,
and `test/qsvt_tools/benchmarks/circuit_benchmarks.cpp`. They cover rewrite
boundaries, deterministic paths, compaction and overflow precedence, exact
reserve/emission counts, digest collisions, descriptor/evidence retention,
coordinate capacity, iterative ownership, traversal order and lifetimes,
multi-root accounting, lowering coverage, and first-encounter content IDs.
