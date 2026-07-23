# QuEST 4.3 executor preflight

Read-only audit date: 2026-07-16.

## Authority

- Source: `/Users/erich/Projects/QuEST`
- Revision: `187e93669f4fd25e76d307fbb5980d3f40626df8`
- Describe: `v4.0.0-85-g187e9366`
- Installed development package: `/Users/erich/Projects/opt/quest`
- Audited fresh install: `/tmp/quest43-preflight-187e9366-20260716/install`
- Target: `QuEST::QuEST`

Installed public headers are byte-identical to the source checkout. Metadata is
stale at 4.2.0, but the symbol/header surface is the user-confirmed development
4.3 API. The source `build/QuESTConfig.cmake` is not usable because its referenced
`QuESTTargets.cmake` is absent; use the installed prefix or make a fresh install
of the pinned source. The source-build and installed dylibs are not
byte-identical, despite exporting the audited symbols, so prefer a fresh install
when strict source-to-binary provenance matters.

The audited fresh install was built from the pinned checkout. Its exact
compile-and-link probe loaded that prefix's dylib and passed all required
signatures at runtime with `qreal=double`, `qcomp=std::complex<double>`,
`qindex=long long`, and optional GPU-cache bytes equal to zero. Use that prefix
for Task 10 while it exists, or recreate it after temporary-storage cleanup.

There is no published QuEST 4.3 tag. The pinned `devel` lineage is the authority,
and its history includes `a0d478ad Create v4.3 release candidate (#776)`. Do not
use `find_package(QuEST 4.3 ...)`, fetch a guessed tag, or trust the stale package
version over an exact compile-and-link probe.

Task 10 keeps unversioned `find_package(QuEST CONFIG REQUIRED)` unconditional.
The legacy aggregate, drivers, and tests still require QuEST, so this task does
not introduce `quest_qsvt_ENABLE_QUEST` or verify a project-wide OFF configure.
Continue source/header and concrete-target scans showing the new circuit core is
QuEST-free. Task 23 first introduces the option and verifies the full core-only
configure/install consumer after legacy removal.

## Modern API

- Environment: `initQuESTEnv`, `finalizeQuESTEnv`, `syncQuESTEnv`,
  `isQuESTEnvInit`, `getQuESTEnv`.
- Registers: `createQureg`, `createDensityQureg`, `createCloneQureg`,
  `destroyQureg`, `syncQuregToGpu`, `syncQuregFromGpu`.
- Dense: `CompMatr`, `createCompMatr`, `destroyCompMatr`, `syncCompMatr`.
- Diagonal: `DiagMatr`, `createDiagMatr`, `destroyDiagMatr`, `syncDiagMatr`.
- Fixed forms: `CompMatr1`, `CompMatr2`, `DiagMatr1`, `DiagMatr2`.
- Dynamic arbitrary-state control:
  `applyMultiStateControlledCompMatr{1,2,}` and
  `applyMultiStateControlledDiagMatr{1,2,}`.
- Named arbitrary-state operations cover S/T/H, Swap/SqrtSwap, Pauli X/Y/Z,
  Rotate X/Y/Z/axis, phase gadget, Pauli string, and Pauli gadget.
- Stack-only Pauli descriptor: `getPauliStr`.
- Seeds: `setQuESTSeeds`, `setQuESTSeedsToDefault`, `getQuESTSeeds`,
  `getQuESTNumSeeds`.

Do not require deprecated `ComplexMatrixN`, `DiagonalOp`, `SubDiagonalOp`,
version macros, full-state diagonal resources, PauliStrSum, or private memory
helpers.

## Required plan corrections before Task 10

1. `createCompMatr(int)` and `createDiagMatr(int)` return their native handles by
   value. Their sync/destroy functions and all application APIs return `void`.
   Validation normally exits; allocation/internal failure may terminate. The
   process-global input-error handler has no getter/reset, and returning from it
   is unsafe. Prevalidate all predictable conditions and document native
   failures as process-fatal. Keep recoverable `std::expected` failure injection
   in the fake API only unless QuEST itself gains a recoverable error boundary.
2. Model dense `CompMatr` and diagonal `DiagMatr` with distinct RAII owners and
   cache paths. One `Api::Matrix`/`create_matrix(qubits)` is insufficient. Use
   strong dense and diagonal native indices so instructions cannot address the
   wrong resource table.
3. Native cache accepts both `UnitaryHandle` and `DiagonalHandle`; dense adjoints
   stream conjugate-transposed elements and diagonal adjoints stream conjugates.
4. If fake write/fill failure is required, fake write returns expected; a
   `noexcept void write` concept cannot inject it.
5. Execution requires a live QuEST-created `Qureg`; scalar fields cannot prove
   ownership/liveness or detect a destroyed register. After environment-active,
   mirror only pinned `validate_quregFields()` scalar checks in order: reject
   `numQubits <= 0`; reject `isDensityMatrix` outside `{0,1}`; checked-compute
   `(isDensityMatrix ? 2 : 1) * numQubits` and reject when that power of two is
   not representable in `qindex`; then reject `numAmps` unequal to the expected
   power. Do not claim broader pointer, allocation, rank, distribution, or field
   validation. Subsequent precedence is insufficient qubits, changed epsilon,
   defensive target/control checks, then the distributed-dense-only condition
   `2^numTargets <= qureg.numAmpsPerNode`. Diagonal operations are exempt.
   Preserve QuEST target order exactly: `targets[0]` is the least-significant
   matrix bit.
6. Capture `getQuESTValidationEpsilon()` during preparation. Validate every
   persistent and generated matrix with QuEST-compatible predicates: dense
   `std::norm((U U^dagger - I)(r,c)) <= epsilon`, diagonal
   `abs(abs(d[i])-1) <= epsilon`, and rotation-axis norm greater than epsilon.
   Epsilon zero disables numerical validation. Reject an epsilon change before
   execution with a pre-mutation `validation_configuration_changed` error.
7. Allocate dense structured scratch once per distinct arity needed by the
   prepared program. Warm execution refills and synchronizes the phase-dependent
   scratch before each structured application. Report refill/sync counts
   separately from persistent native compilation; do not use a single
   grow-and-recreate scratch contract or precompile O(d) dense matrices.
8. Native memory stats report logical host element bytes. `CompMatr` row-pointer
   tables, heap flags and allocator overhead are excluded. Device-model
   availability is separate from host-model completeness. The public GPU-cache
   getter reports process-global temporary cache bytes, not prepared-circuit
   VRAM; never include it in circuit totals or clear it for measurement.
9. The executor borrows the active global environment. It never initializes,
   finalizes, changes validation, or changes the global error handler. Prepared
   resources are destroyed before finalization, and the caller externally
   synchronizes preparation/execution/destruction against finalization and
   validation changes.

## Projector lowering

QuEST has no unitary projector-phase/reflection primitive. Never use the
nonunitary projector/postselection operations.

- Coordinate phase: controlled baseline `exp(-i phi) I`, then relative
  `exp(2 i phi)` on selected coordinate patterns.
- Coordinate reflection: controlled baseline `-I`, then relative `-1` on
  selected patterns.
- Use one pivot target with `applyMultiStateControlledDiagMatr1`; represent the
  other coordinate bits as state-selected controls and preallocate combined
  control/state buffers. Preserve target order from least to most significant.
- Dense/isometry projector phase scratch is
  `exp(-i phi) I + (exp(i phi)-exp(-i phi)) P`.
- Dense/isometry reflection scratch is `2P-I`.

## Adjoint lowering

- S/T adjoints: conjugated `DiagMatr1`.
- SqrtSwap adjoint: conjugated `CompMatr2`.
- Rotations, axis rotations, phase shifts, gadgets: negate angle.
- Dense matrices: stream matrix or conjugate transpose directly.
- Diagonal matrices: stream values or conjugates.
- Self-adjoint gates use forward orientation.

## CMake probes

Compile and link exact function-pointer signatures against `QuEST::QuEST`, with
separate diagnostic probes for:

1. environment/register lifecycle;
2. modern dense/diagonal create/destroy/sync;
3. fixed matrix applications;
4. dynamic dense/diagonal arbitrary-state applications;
5. named gate dispatch;
6. `getPauliStr`;
7. seed APIs;
8. optional GPU-cache statistics.

Use `static_cast<ExactSignature>(&overload)` and ODR-use the pointer so missing
symbols fail at link time. Require `qreal == double` and
`qcomp == std::complex<double>`. Optional GPU-cache diagnostics are a separate
probe and do not reject the required executor surface. The probe, not the stale
version string, is the compatibility authority.

## Error and accounting boundary

- Task 10 `LoweringError` is a variant whose traversal alternative retains
  Task 9 `ExecutionFailureV1` unchanged: semantic/cycle/shift/range/conflict/
  overlap/instruction-overflow category, semantic payload, optional logical
  instruction, static gate `string_view`, fixed four-`int64_t` context and size.
  Its distinct `OperandBankOverflow` alternative carries strong bank
  targets/controls/scalars/payloads plus exact current size, append count,
  would-be instruction and gate. Check all bank growth before appending any.
- Task 14 maps and formats those typed alternatives into public `PrepareError`
  with visitation and enum switches; it never parses a Task 10 string.
- Public prepare errors cover inactive environment, lowering, checked-size and
  QuEST-validation incompatibility.
- Public execution errors cover inactive environment, invalid register,
  insufficient qubits, distributed dense node-local overflow, changed
  validation configuration and cold-path preparation failure.
- `native_create_failed`, `native_sync_failed` and `application_failed` are not
  real-adapter public promises. Injected fake failures retain internal errors
  and logical instruction indices for cleanup/basic-guarantee tests.
- Persistent payload compilation occurs at most once per payload identity,
  representation and orientation. Structured scratch refill/sync is execution
  work and has its own counters.
- `largest_scratch_element_bytes` describes the largest one allocation;
  `resident_scratch_element_bytes` is the sum of one matrix per arity and is less
  than `4/3` of the largest when all lower arities occur.
- Host model completeness, device model availability and arithmetic overflow are
  independent states. Process RSS and QuEST state-vector storage remain separate.

Exact Qureg sentinel tests cover every scalar invariant and its typed reason:
nonpositive qubits, both invalid density directions, first unrepresentable
`qindex` amplitude exponent, and one-off state-vector/density `numAmps`
mismatches. Multi-invalid sentinels prove the prescribed order. These tests do
not relax the live QuEST-created-register precondition.
