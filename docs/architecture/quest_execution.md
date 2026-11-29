# QuEST preparation and execution

The QuEST backend does not execute a frozen circuit's storage directly. It
lowers the circuit into a program of instructions, validates it and plans every
native resource, proves the exact values that will be passed to QuEST, and only
then returns a prepared object, which can be moved but not copied. Later
executions use this prepared state without repeating any preparation.

![Preparation validates and proves host metadata before publishing native owners.](../figures/quest_preparation_transaction.svg)

Two kinds of execution are described: execution of a general unitary circuit,
which may act on state-vector or density-matrix registers, and execution of a
generalized transform, which interprets postselection metadata and is
restricted to state vectors.

## Preparing a circuit

`QuESTExecutor::prepare()` either returns a complete prepared circuit or has no
effect. Its steps, in the order in which the code performs them, are:

1. **Capture the numerical environment.** Preparation requires an active QuEST
   environment. It creates the observer of the native interface, records a
   fingerprint of the floating-point environment and reads QuEST's validation
   tolerance, rejecting one that is negative or non-finite; the exact bits of
   the tolerance are kept.
2. **Lower the circuit.** The immutable `SemanticCircuitView` is traversed
   iteratively into a compact `LoweredProgram`, in which the order of adjoints,
   resolved shifts, accumulated controls, gate ordinals, operand ranges and
   payload handles are explicit in each instruction.
3. **Validate.** The gate ordinals, operand ranges, qubits, controls, payload
   kinds and dimensions, projector requirements, and the agreement between the
   fingerprint and the payloads' evidence are checked. A
   `ValidatedLoweredProgram`, which can be moved but not copied, records that
   the validation still holds.
4. **Plan caches and scratch storage.** While that record is held, the plans
   for the native matrix cache and the scratch storage of structured projectors
   are computed. No QuEST matrix is created yet.
5. **Reserve storage and deduplicate content.** Cache and storage objects are
   created with their capacity reserved only. Every payload of the lowered
   program is catalogued by exact content, in order of first appearance, and the
   plans for coordinate covers, the maximum number of structural controls, all
   requests for host capacity and the buffer copies are checked against the
   limits.
6. **Compile coordinate covers.** The plans become reusable covers by disjoint
   Boolean cubes, with a host workspace of fixed size, and the record of storage
   is completed.
7. **Build the prepared instructions.** A first dispatch pass selects the exact
   native values, application keys, cover indices and prepared instruction
   records. It does not yet permit unitarity to be asserted to QuEST.
8. **Prove the selected values.** A second pass over the same dispatch verifies
   the value chosen for every application and binds a `UnitaryProof` to the
   identity of its instruction and application.
9. **Release the validated program.** The `ValidatedLoweredProgram` goes out of
   scope, and the code checks that no such record remains before any native
   resource is created.
10. **Create dense and diagonal matrices.** Each prepared occurrence either
    compiles a matrix into the planned native cache or finds it there, and the
    binding records receive their native objects.
11. **Discard the catalogue and create scratch matrices.** The content catalogue
    is discarded once the dense and diagonal matrices exist. Only then does the
    scratch pool create one reusable native dense matrix for each arity of
    structured projector in use; the accounting is completed and the
    `PreparedCircuit` returned.

The catalogue is released between the compilation of the native caches and
the creation of the scratch matrices, so native resources are not all created
in a single final step.

### Failure during preparation

Until the prepared circuit is returned, all state is held privately by a
`unique_ptr<Impl>` and its RAII members. A capacity failure, a mismatched proof
or a failure to create a native resource unwinds this state: native matrices
already created are destroyed exactly once, and no partially populated
`PreparedCircuit` is returned. No native resource is created before the
storage has been reserved and the validated program released.

## Content and application identity

Preparation has its own notion of identity and does not reuse the keys of
frozen storage.

### `ContentId`

The content catalogue is divided by kind of payload. An identical descriptor
pointer is recognized at once, and a private two-part digest narrows the
candidates, but every match is confirmed by an exact comparison appropriate to
the kind. Signed zeros are normalized. Equality takes into account the
dimensions and every bit of the canonical values of matrices and vectors, the
whole Pauli string, or the dimension and full sorted index sequence of a
coordinate projector.

`ContentId` numbers distinct contents in order of first appearance across all
six catalogues. It is local to one preparation and one rank, and is not a
digest, an identifier for serialization or for frozen graphs, nor a value that
may be compared across MPI ranks. The lowered program keeps the payloads after
the catalogue has been discarded.

### Native keys versus application keys

`NativeMatrixKey` identifies a compiled matrix by its `ContentId`, native
representation and orientation. It is distinct from the tagged
`ApplicationKey`, which identifies the meaning of one application:

| Application alternative | Identity fields |
|---|---|
| Dense or diagonal | Content and orientation. |
| Structured projector | Content, normalized phase, orientation, view, and transform. |
| Coordinate projector | Content, normalized phase, orientation, and transform. |
| Pauli application | Content, normalized phase, orientation, and application mode. |
| Inline gate | Gate ordinal, orientation, normalized parameter count, and parameter words. |

Signed zeros in parameter words are normalized, and the alternatives remain
distinct even when some of their fields happen to share a bit pattern.

## Applying matrices with unitarity proofs

A `UnitaryProof` records the required tolerance, the fingerprint of the
floating-point environment, the identity of the instruction and the exact
`ApplicationKey`. A reference to a prepared native matrix additionally records
the identity of the matrix, of QuEST's unitarity flag, of its content and of the
generation at which it became ready, together with its current generation.

Applying a certified matrix consumes a freshly bound `CertifiedCompMatrRef`,
which can be moved but not copied. The backend checks all these bindings,
creates a private `UnitaryCertificate` for the duration of the call only, marks
that particular QuEST matrix as unitary and applies it. A reference that has
been moved from is empty and cannot be used again.

`UnitaryProof` itself can be copied and is kept with the prepared instruction.
Repeated executions reuse the proof, but each application obtains a new
reference and checks the proof against its current binding. Refilling a scratch
matrix advances its generation, so a reference to older contents is rejected
even when presented with the same proof.

These internal types do not claim that QuEST has verified the matrix
independently. They ensure that a proof established for one value, tolerance,
environment, instruction and application cannot accidentally authorize a
different native object.

## Resources for projectors

Dense and diagonal payloads use persistent keyed native caches. Other
projectors avoid one native dense matrix per occurrence:

- An isometry- or dense-backed structured projector uses one native dense
  scratch matrix per target arity. The backend refills and synchronizes it for
  each application, then proves and consumes that generation.
- A coordinate projector is compiled into a cover of disjoint Boolean cubes
  over selected basis states. Equal coordinate content reuses the cover by
  `ContentId`. A pre-sized workspace supplies controls and states, avoiding a
  dense \f$2^k\times2^k\f$ scratch matrix.

The wrappers of native matrices, diagonals and state vectors keep the
interface object needed to destroy them, and their move and unwinding
behaviour ensures that each is destroyed exactly once, even when preparation
fails.

## Single and repeated execution

The convenience function `execute(circuit, qureg)` prepares the circuit,
executes it once and discards the preparation before returning. It suits a
single call, but repeats the native preparation each time.

A retained `PreparedCircuit` can be executed repeatedly. Before modifying the
register, every run checks the active environment, the scalar representation
and dimension of the register, the number of qubits required, the
floating-point fingerprint, the exact validation tolerance, the instruction
ranges, the resolved qubits, the separation of controls from targets, and the
feasibility of distributed dense operations. It then applies the resident
caches, coordinate covers and workspace, and structured scratch matrices.

A repeated execution compiles no native matrices and creates no native objects,
and its working buffers have fixed sizes. This is a statement about the
backend's own preparation work, not about the process allocator or about
allocations inside QuEST's functions.

Execution of a unitary circuit accepts both state-vector and density-matrix
registers, and the checks allow for the doubled exponent of a density register.
In a distributed register the target dimension of every dense native operation
must fit within the amplitudes held on one node; larger operations are rejected
before the register is modified.

## Generalized transform preparation

`prepare(executor, GQSVTTransform)` adds staging on top of the preparation of
circuits:

1. It validates the transform, its stages and postselection contract, and all
   logical layouts.
2. It gathers the main circuit and the optional continuation into one sequence,
   freezes it once, and prepares the combined circuit once as a
   `PreparedCircuit`.
3. It records half-open ranges of instructions for the main stage and the
   continuation, instead of preparing two separate native programs.
4. It compiles all logical projectors, again either completely or not at all.
   Layouts are cached by the identity of the layout object and native projector
   data by the identity of the immutable descriptor, so the input, bridge and
   output share resources whenever they share these objects.

An internal controlled and relocated form, used by the Hadamard layer, places
the stage circuits and layouts under the control of an outer branch. It also
holds two scratch state-vector registers, so that a non-unitary projection can
leave the inactive branch of the interferometer intact.

## Transform execution and conditioning

Every circuit range and logical projector is checked before the state is first
modified. A successful run proceeds in this fixed order:

```text
input projection (when requested)
read absolute input probability
main instruction range
bridge projection (when a continuation exists)
continuation instruction range
output projection (when present)
read absolute output probability
```

When no input projection is requested, the initial total norm is taken as the
input probability. `PostselectionResult` records absolute probabilities: its
success probability is the absolute probability of the output, not a value
silently normalized by the input projection.

`condition(qureg, result)` is a separate operation. It checks the register,
that the probabilities and tolerance are finite, and that the output probability
is not below the tolerance; it then reads the current norm of the register again
and requires it to agree, absolutely or relatively, with the recorded output.
Only when every check has passed does it scale by the inverse square root of
that probability. The comparison prevents conditioning a register that has
changed since execution, and every rejection before scaling leaves the register
unchanged.

`PreparedTransform` accepts state-vector registers only, since its projection,
probability, scaling and branch operations are defined for pure states. This
does not affect the support for density matrices of `PreparedCircuit`.

## Environment ownership and synchronization

![Prepared owners and registers borrow one continuous active environment and must die before finalization.](../figures/quest_ownership_lifetime.svg)

`PreparedCircuit`, `PreparedTransform` and the prepared Hadamard workflows own
their native resources but rely on the QuEST environment, which they do not
own. The caller must keep a single environment active from preparation through
every execution to destruction, and must destroy every prepared object and every
register before calling `finalizeQuESTEnv()`.

The immutable circuit may be read concurrently. Initialising and finalising the
QuEST environment, preparing, executing, moving or destroying prepared objects,
and changing QuEST's validation settings or error handler all require external
synchronization; the interface installs no process-wide lock.

Each MPI rank lowers, catalogues, proves and prepares its own native resources
independently, and `ContentId` values and cache identities derived from
addresses never cross ranks. The MPI test compares observable statistics and
amplitudes across ranks, not preparation identifiers. The arity of distributed
dense matrices is limited by the amplitudes held on one node, even when the
dimension of the whole register would allow more.

## Diagnostics

The optional `quest_diagnostics` target prepares a logical map and compares it
with a validated dense reference or a polynomial applied through the SVD. For
small logical dimensions the map is applied to every basis vector and the
spectral norm computed densely; for larger ones a randomized power iteration
with a fixed seed is used, recording the numbers of probes and iterations. Both
results are empirical observations, not certified bounds. See [Transforms and analysis](transforms_and_analysis.md)
for the reference and route constraints.

## Three accounting layers

![Frozen storage, prepared resources, and per-run activity are separate accounting models.](../figures/quest_accounting_layers.svg)

Three related but distinct accounting models are provided:

1. `CircuitStorageStats` describes immutable frozen storage: the logical
   categories and the physical capacity retained by segments, graph
   structures, descriptors and content, according to the circuit model.
2. `PreparedCircuitStats` and `PreparedTransformStats` describe the modelled
   host capacity and native resources: prepared instructions, keys, covers,
   workspaces, compiled matrix elements and handles, scratch matrices,
   projector caches and the activity of the preparation caches.
3. `ExecutionStats` describes one run: the instructions and applications
   performed, the projector and probability work, and the number of native
   compilations, which is zero for a repeated execution.

These are models of bounded scope, not exact allocator accounting, process
memory or a measurement of QuEST's internal allocations. Adding fields from
different models would count the same computation more than once.

## Sources in the code

The behaviour of general preparation and execution was checked against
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

The tests are in `test/qsvt_tools/executor/` (lowering, execution, gate
conformance, numerical selection and the two-rank MPI test),
`test/qsvt_tools/transforms/` and, for controlled staging,
`test/qsvt_tools/hadamard/`.
