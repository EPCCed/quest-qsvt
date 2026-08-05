# QuEST preparation and execution

The QuEST backend does not execute the frozen arena directly. It lowers an
immutable circuit into a semantic program, validates and plans every native
resource transactionally, proves the exact values that will be sent to QuEST,
and only then publishes a move-only prepared owner. Warm execution consumes
that resident state without repeating preparation.

![Preparation validates and proves host metadata before publishing native owners.](../figures/quest_preparation_transaction.svg)

This page distinguishes generic unitary-circuit execution from generalized
transform execution. The former can apply a circuit to state-vector or density
registers. The latter interprets postselection metadata and is intentionally
state-vector-only.

## Generic preparation transaction

`QuESTExecutor::prepare()` is a strong publication boundary. The actual source
order is:

1. **Capture the numerical environment.** Preparation requires an active QuEST
   environment, creates the native API observer, captures the floating-point
   environment fingerprint, reads QuEST's validation epsilon, and rejects an
   epsilon that is negative or non-finite. The exact epsilon bits are retained.
2. **Lower iteratively.** The immutable `SemanticCircuitView` is traversed into
   a compact `LoweredProgram`. Adjoint order, resolved shifts, accumulated
   controls, gate ordinals, operand slices, and retained payload handles become
   explicit instructions.
3. **Validate under a move-only lease.** Instruction ordinals, slices, qubits,
   controls, payload kinds and dimensions, projector contracts, and the
   fingerprint/evidence relationship are checked. A move-only
   `ValidatedLoweredProgram` lease records that this validation is live.
4. **Plan caches and scratch.** Still under that lease, preparation computes the
   native matrix-cache plan and the structured-projector scratch plan. No
   QuEST matrix owner is created.
5. **Admit storage and canonicalize content.** Reserve-only cache/storage
   factories are created. Every payload in the complete lowered traversal is
   catalogued by exact content in first-encounter order. Coordinate cover plans,
   maximum structural controls, all host-capacity requests, and buffer copies
   are checked and admitted before publication.
6. **Compile coordinate covers.** The admitted plans become reusable disjoint
   Boolean-cube covers and a pre-sized host workspace. The storage snapshot is
   finalized.
7. **Materialize prepared instructions.** The first application-dispatch pass
   selects exact native values, application keys, cover indices, and prepared
   instruction records. It does not yet grant permission to assert unitarity to
   QuEST.
8. **Prove the selected values.** A second pass over the same dispatch verifies
   the numerical value chosen for every application and binds a `UnitaryProof`
   to its instruction and application identity.
9. **Release the validation lease.** The move-only validated-program owner goes
   out of scope. The implementation explicitly observes that no validation
   lease remains before native ownership publication.
10. **Publish dense and diagonal owners.** Prepared occurrences compile or hit
    the planned native caches, and binding records receive their native owners.
11. **Release temporary identity state, then publish scratch.** The content
    catalog is discarded after dense/diagonal compilation. Only then does the
    structured scratch pool create one reusable native dense matrix for each
    used structured-projector arity. Accounting is finalized and the
    `PreparedCircuit` is published.

The content-catalog release between native cache compilation and structured
scratch creation is deliberate source order. It is not accurate to describe
all native resources as appearing in one undifferentiated final step.

### Transactionality and rollback

Until the final owner exists, all state is private to a `unique_ptr<Impl>` and
RAII subobjects. Capacity failure, a proof mismatch, or any injected native
creation failure unwinds that state. Already created native matrices are
destroyed exactly once; no half-populated `PreparedCircuit` escapes. Fault
tests cover failure at each native creation position and assert that no native
creation happens before final storage admission and validation-lease release.

## Content and application identity

Preparation has its own identity domain; it does not reuse frozen-arena keys.

### `ContentId`

The content catalog is split by payload kind. A typed descriptor pointer is an
alias fast path, and a private two-lane digest narrows candidates, but every
match is confirmed by kind-specific exact comparison. Signed zero is
normalized. Matrix and vector dimensions and every finite canonical value bit,
the complete Pauli string, or the coordinate-projector dimension and full
sorted index sequence participate in equality.

`ContentId` is one global first-encounter ordinal across the six typed
catalogs. It is preparation-local and rank-local. It is not a digest, UUID,
serialization key, frozen-graph ID, or value that may be compared across MPI
ranks. The lowered program retains payload owners after the temporary catalog
has been released.

### Native keys versus application keys

`NativeMatrixKey` selects a compiled matrix by `ContentId`, native
representation, and orientation. It must not be conflated with the tagged
`ApplicationKey`, which binds the semantics of one application:

| Application alternative | Identity fields |
|---|---|
| Dense or diagonal | Content and orientation. |
| Structured projector | Content, normalized phase, orientation, view, and transform. |
| Coordinate projector | Content, normalized phase, orientation, and transform. |
| Pauli application | Content, normalized phase, orientation, and application mode. |
| Inline gate | Gate ordinal, orientation, normalized parameter count, and parameter words. |

Parameter words normalize signed zero. The tagged alternatives remain
disjoint even when some fields happen to have the same bit pattern.

## Proof-bound native application

A `UnitaryProof` retains the required epsilon, numerical fingerprint,
instruction identity, and exact `ApplicationKey`. Prepared native matrix
references additionally bind matrix identity, QuEST's unitary-flag identity,
content and ready-generation identities, and the current generation.

Applying a certified matrix consumes a freshly bound, move-only
`CertifiedCompMatrRef`. The backend checks all of those bindings, constructs a
private non-copyable `UnitaryCertificate` only for the duration of the call,
marks the exact QuEST matrix instance as unitary, and applies it. A moved-from
native-reference capability is empty and cannot be replayed.

`UnitaryProof` itself is copyable and retained with the prepared instruction.
Repeated warm executions reuse that proof value, but each application obtains
a new native-reference capability and rechecks the proof against its current
binding. Refilling a scratch matrix advances its generation, so a capability
for older contents fails even when presented with the same reusable proof.

These source-private proof/capability types do not claim that QuEST has proved
the matrix independently. They ensure that the factory proof admitted for one
value, epsilon, environment, instruction, and application cannot accidentally
authorize a different selected native object.

## Projector resource strategies

Dense and diagonal payloads use persistent keyed native caches. Other
projectors avoid one native dense matrix per occurrence:

- An isometry- or dense-backed structured projector uses one native dense
  scratch matrix per target arity. The backend refills and synchronizes it for
  each application, then proves and consumes that generation.
- A coordinate projector is compiled into a cover of disjoint Boolean cubes
  over selected basis states. Equal coordinate content reuses the cover by
  `ContentId`. A pre-sized workspace supplies controls and states, avoiding a
  dense \f$2^k\times2^k\f$ scratch matrix.

Native matrix, diagonal, and state-vector wrappers preserve the API instance
needed for destruction. Their move and rollback behavior ensures exact-once
teardown even when preparation fails or a test uses multiple native API
observers.

## Cold and warm execution

The cold `execute(circuit, qureg)` convenience path prepares one owner,
executes it once, and destroys that owner before returning. It is useful for a
single call, not for amortizing native preparation.

A retained `PreparedCircuit` can execute repeatedly. Every run preflights the
active environment, register scalar representation, register dimension,
required qubits, numerical fingerprint, bit-exact validation epsilon,
instruction slices, resolved qubits, control/target separation, and
distributed dense-target feasibility before mutation. It then applies the
resident caches, coordinate covers/workspace, and structured scratch.

Warm execution performs no preparation-time native matrix compilation or
owner creation, and its working buffers are pre-sized. This boundary does not
turn execution statistics into a statement about the process allocator or
about allocations internal to an opaque QuEST call; it specifically excludes
the backend's preparation work between repeated executions.

Generic unitary execution accepts both pure-state and density-matrix `Qureg`s.
Preflight accounts for QuEST's doubled amplitude exponent for a density
register. In a distributed register, any dense native application must fit its
target dimension within the node-local amplitude count; oversized candidates
are rejected before mutation.

## Generalized transform preparation

`prepare(executor, GQSVTTransform)` adds a staging layer above generic
preparation:

1. It validates the transform, its stage and postselection contract, and all
   logical layouts.
2. It gathers the main circuit and optional continuation into one sequence and
   freezes that sequence once. The one combined immutable circuit is prepared
   once as a `PreparedCircuit`.
3. It records half-open instruction ranges for the main stage and continuation
   rather than preparing two independent native programs.
4. It compiles all logical projectors transactionally. Layouts are cached by
   logical-layout owner identity; native logical projector data is cached by
   immutable descriptor identity. Input, bridge, and output therefore share
   exact resources when their owners are shared.

An internal controlled/relocated form, used by the Hadamard layer, shifts stage
circuits and layouts under an outer branch control. It also owns two
state-vector scratch registers so that a non-unitary projection can preserve
the inactive interferometer branch.

## Transform execution and conditioning

All circuit ranges and all logical projectors are preflighted before the first
state mutation. A successful run has this fixed order:

```text
input projection (when requested)
read absolute input probability
main instruction range
bridge projection (when a continuation exists)
continuation instruction range
output projection (when present)
read absolute output probability
```

With no requested input projection, the initial total norm becomes the input
probability. `PostselectionResult` records absolute probabilities; its success
probability is the absolute output mass, not a value silently normalized by the
input projection.

`condition(qureg, result)` is a separate mutation. It validates the
state-vector register, finite probabilities and tolerance, rejects an output
mass below tolerance, rereads the current register norm, and requires
absolute-or-relative agreement with the recorded output. Only after every
check passes does it scale by the inverse square root of that mass. This stale
result check prevents conditioning a register that changed after execution,
and every rejection before scaling leaves the register unchanged.

`PreparedTransform` accepts state-vector registers only. Its projectors use
left-projector probability, total-probability, scaling, and branch-scratch
operations whose contract is explicitly pure-state. This restriction does not
remove density-matrix support from the generic unitary `PreparedCircuit`.

## Environment ownership and synchronization

![Prepared owners and registers borrow one continuous active environment and must die before finalization.](../figures/quest_ownership_lifetime.svg)

`PreparedCircuit`, `PreparedTransform`, and prepared Hadamard workflows are
move-only owners of native resources but borrowers of the QuEST environment.
The caller must keep one continuous environment active from preparation
through every execution and destruction. Every prepared owner and every Qureg
must be destroyed before `finalizeQuESTEnv()`.

The immutable source circuit can be read concurrently. QuEST environment
initialization/finalization, prepare, execute, move/destruction of prepared
owners, validation-configuration changes, and error-handler changes require
external synchronization. The API does not install a process-wide lock for the
caller.

Each MPI rank independently lowers, catalogs, proves, and prepares its native
resources. `ContentId` and pointer-shaped cache identities never cross ranks.
MPI acceptance compares observable statistics and numerical amplitudes across
ranks, not preparation IDs. Distributed dense-matrix arity is constrained by
node-local amplitudes even when the global register dimension is sufficient.

## Diagnostics

The optional `quest_diagnostics` target prepares a logical map and compares it
with a validated dense or SVD-polynomial reference. Small logical dimensions
use complete basis application followed by a dense spectral norm. Larger
dimensions use deterministic-seed randomized power iteration with recorded
probe and iteration counts. Both are empirical observations and explicitly not
certified upper bounds. See [Transforms and analysis](transforms_and_analysis.md)
for the reference and route constraints.

## Three accounting layers

![Frozen storage, prepared resources, and per-run activity are separate accounting models.](../figures/quest_accounting_layers.svg)

The project exposes three related but non-interchangeable views:

1. `CircuitStorageStats` describes immutable frozen storage. Its logical
   categories and physical retained capacities account for segments, graph
   structures, descriptors, and exact content according to the circuit model.
2. `PreparedCircuitStats` and `PreparedTransformStats` describe modeled host
   capacities plus native resources: prepared instructions, keys, covers,
   workspaces, compiled matrix elements/handles, scratch matrices, projector
   caches, and preparation cache activity.
3. `ExecutionStats` describes one run: instructions and applications performed,
   projector/probability work, and the expected zero preparation-time native
   compilations on a warm path.

These are bounded engineering models, not allocator-exact accounting, process
RSS, or a measurement of QuEST's hidden allocations. Summing fields across
layers would double count different views of the same computation.

## Implementation evidence

Generic public contracts were checked against
`src/qsvt_tools/include/backend/quest_executor.hpp`. Transaction order,
lowering, validation, planning, proof dispatch, caches, covers, scratch, and
rollback were checked against `src/qsvt_tools/src/backend/quest/{executor.cpp,detail/}`,
especially `preparation_transaction.hpp`, `content_catalog.hpp`,
`application_key.hpp`, `apply_instruction.hpp`, and the native RAII owners.

Transform staging and conditioning were checked against
`src/qsvt_tools/include/backend/quest_transforms.hpp` and
`src/qsvt_tools/src/backend/quest/{transform_execution.cpp,detail/transform_transaction.hpp}`.
Diagnostics were checked against
`src/qsvt_tools/include/backend/quest_diagnostics.hpp` and
`src/qsvt_tools/src/backend/quest/diagnostics.cpp`.

Focused evidence is in `test/qsvt_tools/executor/`, including preparation
transaction, application-key, proof/certificate, scratch, execution,
gate-conformance, RAII, transform, fault-injection, and two-rank MPI tests.
Hadamard-controlled staging is covered under `test/qsvt_tools/hadamard/`.
Source-private seams are available only through the exact non-installed
executor and Hadamard test-access targets.
