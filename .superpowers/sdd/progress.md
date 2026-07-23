# Subagent-Driven Development Progress

Plan: `docs/superpowers/plans/2026-07-16-deterministic-typed-dag.md`
Branch: `codex/deterministic-typed-dag`
Plan checkpoint: `264779b`

Task 1: complete (commits `264779b..134a52a`, review clean).

Final-review note: consider hashing generated public-header check target names to
prevent future `string(MAKE_C_IDENTIFIER)` collisions for paths such as
`a-b.hpp` and `a/b.hpp`; Task 1 reviewer classified this as Minor.

Plan clarification `f958261`: local `/Users/erich/Projects/QuEST` is the
user-confirmed 4.3 development API despite stale 4.2.0 package metadata; Task 10
will record its source revision and use an exhaustive API compile probe.

Task 2: complete (commits `f958261..886c65a`, review clean).

Task 2 theorem correction: the non-Hermitian degree-2 regression exposed the
legacy even route as left-left `A A^dagger`; Tang--Tian requires right-right
`A^dagger A`. Commit `886c65a` corrects only the even standard sequence.

Task 3: complete (commits `886c65a..814ff6d`, review clean).

Future-review checks: Task 23 must prove `qsvt_circuit_core` participates in the
installed export set. Freeze-error construction must keep its mandated
non-owning gate name backed by static/owned storage.

Task 4 design clarification `ac19c5c`: user approved directly constructible
immutable records, explicit validation traits, orientation-only adjoints, exact
context mappings, and pulling `circuit/capabilities.hpp` forward from Task 5.

Task 4: complete (commits `ac19c5c..cc70cf5`, review clean).

Task 5: complete (commit `ce33b42`, fresh post-commit review approved).

Task 5 lifetime correction: pre-commit review found dangling inspection from
temporary wrappers and accidental moves through temporary borrowed views. The
implementation added lvalue-qualified non-owning accessors, borrowed-view
copying, owned-rvalue-vector transfer, and focused negative/runtime regressions
before commit. Documentation clarification `da046df` binds the exact category,
accessor, lifetime, and range-materialization contract.

Final-review note: fixed scalar gate records are not currently literal types,
so non-empty gate expressions cannot be constant-evaluated even though the
static combinators are `constexpr`. The Task 5 reviewer classified this as a
non-blocking Minor because Tasks 4-5 require compile-time typing and constexpr
combinator signatures, not constexpr gate construction.

Task 6: complete (commits `434e35e`, `e8a23b0`; independent review approved
with no Critical or Important findings).

Task 6 design clarification `ec6f67f`: two independent read-only audits approved
the bound segmented-arena contract. It fixes the frozen category and capability
SFINAE, public-template/private-planner boundary, compact record/payload banks,
segment versus root identity, occurrence-specific shared validation, semantic
summary rules, Task 6/7 normalization boundary, deterministic errors, checked
overflow injection, two-pass publication, and snapshot-only private tests.

Task 6 final verification: 404 focused assertions across 16 cases, 819 full
core assertions across 48 cases, 48/48 CTest discoveries, and clean public
header checks. Review Minor 1 was closed by exercising failed-freeze inertia
after valid imported and payload-bearing nodes were already planned. Review
Minor 2, a private fixture for distinct roots in one segment, is deferred to
Task 8's defensive graph fixtures.

Task 7: complete (commits `d15c3a8`, `5acc77c`, and `52e1c89`; fresh
post-follow-up review approved with no findings). The slice covers persistent
canonical rewrites, explicit-share/import barriers, reachability compaction,
64-bit internal net shifts, total Circuit rvalue semantics, and allocation-free
intrusive segment teardown. Post-review tests prove canonicalization occurs
before an explicit share becomes a memoization barrier and concurrently release
4,096 distinct graph aliases over one segment. The portable test target now
links `Threads::Threads`. Final verification is green at 112 canonical
assertions, 29 deep-ownership assertions, 917 full-core assertions, and 54/54
CTest cases; both changed cases also passed 20 consecutive runs.

Task 8 preflight: clarification commit `9c7cdcc` binds pointer-free structural
inspection, traversal-scoped NodeKey/PayloadKey values, complete non-overlapping
arena accounting, six payload categories, memoized logical counts, and safe
synthetic invariant/overflow fixtures. Independent documentation review found
no Critical, Important, or Minor issue.

Task 8 implementation preflight confirmed the source-private semantic adapter
must provide bounds-checked cursor/child/payload access, while public traversal
remains iterative logical pre-order with zero-based first-discovery keys.

Task 9 preflight found that the arena cannot safely produce the current
`OrientedGateView<G>{G const&,...}` without reconstructing a temporary gate.
Before Task 8 implementation, bind a borrow-only typed lowering view and a
cursor-capable `semantic_view_v1` handoff, plus execution-order traversal,
recording ownership, exhaustive SFINAE-safe coverage, and structured errors.

Task 8/9 boundary clarification committed as `59114ba`. It binds the private
bounds-checked cursor, zero-based structural keys and exact format grammar,
retained-closure accounting, the phantom typed recording view, SFINAE-safe
registry coverage, structured recording errors, and one iterative
`execution_walk_v1` shared by recording and QuEST preparation. Root's
independent read-through found no contradictory or unimplementable contract.

Task 8 implementation started from `59114ba` under the test-first brief at
`.superpowers/sdd/task-8-brief.md`.

Task 8: complete (commits `dd7b3a9`, `278b535`, and `7a44dfa`; two fresh
independent rereviews approved with no Critical, Important, or Minor findings).
The final slice pins graph lifetime across reentrant visitor reassignment,
distinguishes exact `SIZE_MAX` from saturation, uses allocation-free per-field
checked accounting, proves recursive direct/nested payload deduplication, and
derives overflow depth from `numeric_limits<size_t>::digits`. Final evidence is
69 inspection assertions, 243 stats assertions, 69/69 circuit-core CTest cases,
and clean public-header, formatting, dependency, threading, and diff checks.

Task 9 implementation preflight found no blocking contradiction. Clarification
commit `0e4a143` binds the exact recording grammar, failure precedence/context,
and a backend-neutral source-private emission channel: recording maps typed
payload identity to keys while Task 10 borrows the same cursor's payload
handles. Both policies dispatch validated runtime ordinals through one
registry-generated constexpr table without reconstructing gate objects.

Task 10-14 QuEST 4.3 preflight: local revision
`187e93669f4fd25e76d307fbb5980d3f40626df8` and installed package
`/Users/erich/Projects/opt/quest` expose the modern API despite stale 4.2.0
metadata. The source build-tree package is incomplete; use a fresh install of
the pinned checkout or the installed prefix after verifying byte-identical
public headers and exact linked symbols. The source-build and installed dylibs
are not byte-identical, so a fresh install is required for strict binary
provenance. Bind before Task 10: compile and link exact overloaded signatures
and the `double` precision contract; use distinct `CompMatr`/`DiagMatr` owners,
caches, and strong indices; and narrow real-backend expected errors because
create returns a handle while sync/apply return `void` and native failure is
process-fatal. Keep fallible fake operations for RAII/basic-guarantee tests.

Preparation captures the QuEST validation epsilon and execution rejects a
change before mutation. Whole-program preflight covers a live QuEST-created
register, defensible fields, qubits/indices, dense distributed node-local
limits, exact target order, matrix/axis validation, and external environment
lifetime synchronization. Prepare one scratch per structured arity, but refill
and synchronize phase-dependent scratch during warm execution with separate
counters. Coordinate lowering uses arbitrary-state-controlled `DiagMatr1`, not
nonunitary QuEST projector APIs. Host logical-element completeness, optional
device modeling, process-global GPU-cache diagnostics and RSS remain distinct.
Tasks 10-13 remain source-private; the complete executor header and every fully
defined `prepare`/`execute` method are first published in Task 14.

Fresh-install evidence: `/tmp/quest43-preflight-187e9366-20260716/install` was
built from the pinned checkout. An exact compile-and-link probe loaded that
prefix's dylib and passed every required signature at runtime with
`qreal=double`, `qcomp=std::complex<double>`, `qindex=long long`, and optional
GPU-cache bytes equal to zero. Task 10 should point its local copied preset at
this prefix while it exists; if temporary storage has been cleared, recreate an
equivalent fresh install from the pinned revision rather than falling back to
the incomplete source-build package.

Task 10 dependency-staging correction: the still-present legacy aggregate,
drivers, and tests make QuEST a required configure dependency through Task 22.
Task 10 removes the old fallback, keeps unversioned
`find_package(QuEST CONFIG REQUIRED)`, runs the pinned exact API probe, and
creates only the internal new executor/lowering target. It continues
source/header and concrete-target dependency scans for the QuEST-free circuit
core, but does not introduce or test `quest_qsvt_ENABLE_QUEST=OFF`. Task 23 first
adds that option and verifies the complete core-only configure, install, and
consumer path after legacy removal.

Task 10 typed-failure correction: lowering retains Task 9
`ExecutionFailureV1` unchanged as one `LoweringError` variant alternative,
including semantic/cycle/shift/range/conflict/overlap/instruction-overflow,
`SemanticFailure`, optional instruction, gate `string_view`, and fixed
four-`int64_t` context plus size. The distinct `OperandBankOverflow` carries a
strong targets/controls/scalars/payloads bank and exact current-size,
append-count, instruction and gate fields; all bank growth is checked before
any append. Task 14 visits/formats these typed values into public
`PrepareError`; it never parses private strings.

Task 14 Qureg correction: a live QuEST-created register remains a precondition,
and scalar checks do not prove pointer ownership or liveness. After environment
active, mirror only pinned `validate_quregFields()` in order: nonpositive
`numQubits`, invalid density flag, expected-amplitude exponent not representable
in `qindex`, then `numAmps` mismatch. Continue with insufficient qubits,
changed epsilon, defensive target/control checks, then distributed-dense node
capacity. Exact typed sentinel tests cover every scalar invariant and combined
failure precedence without claiming broader field or pointer validation.

Task 9: complete (commits `521f513` and `1191053`). The source-private
execution walker and public exhaustive recording backend preserve registry
order, adjoint/shift/control semantics, typed traversal failures, deterministic
payload keys, and graph/payload lifetime boundaries. Final evidence is 497
recording assertions across 16 cases, 85/85 circuit-core CTest entries, a
100,000-wrapper iterative traversal, standalone public-header checks, and an
independent approval with no remaining Critical, Important, or Minor findings.

Task 9 acceptance correction: commit `cec8dd4` adds the plan's missing
controlled-global-phase coverage using a one-target `DiagonalUnitary`
`diag(exp(i phi), exp(i phi))` under a state-zero structural control. A
one-target `MultiQubitPhaseShift` remains a distinct `diag(1, exp(i phi))`
relative phase. The focused recording slice is green at 507 assertions across
17 cases.

Task 10 complete at commit `39e3d0b`. The first intentional configure failed
at the absent API module. The fresh pinned QuEST install then passed
category-separated
compile-and-link executable probes, including `qreal=double`,
`qcomp=complex<double>`, `qindex=long long`, lifecycle, matrix, named-gate,
Pauli, and seed signatures. Dedicated success, wrong-signature, and
missing-symbol CMake fixtures prove compile and link rejection respectively;
the optimized missing-Pauli fixture proves symbol retention and the
list-forwarding fixture covers universal-architecture values. Final evidence
is 13/13 focused tests, 604 lowering assertions across eight cases, the
100,000-wrapper path, runtime loading of the selected fresh dylib with ABI
sizes 8/16/8 and GPU cache zero, public-header and dependency-boundary checks,
and independent CMake/lowering approvals with no remaining findings.

Task 11 preflight binds a typed source-private `NativeError`, stable-address API
lifetime, exact cross-API owner moves, active-environment destruction
preconditions, strong fake handles, allocation-free destroy tracing, and
test-only Task 11 write/sync transactions. Injected `operation_failed` remains
internal and is not mapped to a public recoverable QuEST error; production
cache compilation repeats exhaustive fault injection in Task 12.

Task 11 contract clarification is complete at commit `9af5e93`. Independent
review found no Critical, Important, or Minor issues after checking the pinned
QuEST signatures, exact concepts, stable-address ownership, cross-API moves,
arity narrowing, fault-sweep boundary, and filtered QuEST-aware Catch2
discovery. Implement from `.superpowers/sdd/task-11-brief.md` and keep every
new production header/source private to `qsvt_quest_executor`.

Task 11 is complete at commit `fb299cf`. The private real/fake native adapters
and strong dense/diagonal RAII owners encode stable API identity, exact
cross-API move routing, inactive-environment rejection, and release-safe
exact-once cleanup. Both final reviews report zero findings. Root evidence is
31/31 uniquely discovered lowering/resource tests, 533 resource assertions,
604 lowering assertions, the pinned real-QuEST lifecycle smoke, public-header
checks, clang-format dry-run, and `git diff --check`.

Task 12 preflight found five Important contract gaps before implementation:
up-front cache planning/reservation, a typed cache error distinct from fake-only
`NativeError`, factory-issued indices with same-cache provenance, transactional
cache statistics for Task 14, and an explicit payload-key lifetime contract.
Bind these in the tracked design before dispatching Task 12 implementation.

Task 12 documentation clarification is in progress from base `fb299cf`. The
accepted contract binds a checked upper-bound cache plan, typed size versus
planner-invariant failures, private representation-strong indices, stable API
and payload-key lifetimes, explicit per-table reverse teardown, transactional
saturating stats, and allocation-safe hit/miss publication order. The local
implementation handoff is `.superpowers/sdd/task-12-brief.md`; commit the two
tracked documents and obtain a fresh contract review before dispatching code.

Task 12 cache contract clarification is complete at commit `8dda842`. The final
review reports zero findings after binding the pure lowered-program planner,
deterministic issue precedence/evidence, source-private injected limit probes,
constexpr saturating arithmetic, no-throw publication prerequisites, strong
index and payload lifetimes, reverse teardown, and a real QuEST cache smoke.
Implement test-first from `.superpowers/sdd/task-12-brief.md`.

Task 12 follow-up review additionally binds one pure reusable
`plan_native_cache()` scan, exact issue precedence/evidence, a directly tested
constexpr saturating-add helper, nothrow publication prerequisites, and a real
QuEST forward/adjoint dense/diagonal smoke. The implementation brief requires a
source-private injected limit/probe seam which exercises otherwise unreachable
count, vector-`max_size`, next-index, and native-arity branches through the same
production helpers without enormous allocations.

Task 13 documentation preflight found six Important gaps and one Minor test-
discovery gap before implementation: missing refill/coordinate/counter
interfaces; size/planner failures conflated with `NativeError`; unspecified API
lifetime/movement/reservation/teardown; incomplete coordinate mathematics and
control order; ambiguous stats/failure/warm semantics; duplicated generated-
operator mathematics for validation; and incomplete filtered discovery/prior
regressions.

Task 13 documentation clarification is complete locally from tracked base
`8dda842`, pending root diff review and commit after the concurrent Task 12
source slice settles. The design and plan now bind typed `ScratchIssue` versus
`NativeError` mappings, pure structured-only LoweredProgram planning,
canonical sorted/deduplicated arities, direct supplied-plan rejection,
deterministic arithmetic/vector/buffer evidence with injected limits, stable-
API noncopyable/nothrow-move owners, reserve-before-create and reverse teardown,
allocation-free shared projector generation, staged refill/sync statistics,
actual vector-capacity accounting, exact `DiagMatr1` metadata, and complete
coordinate pivot/control/phase/reflection semantics. Task 14 mappings,
preparation order, generated validation, capacity-byte accounting, and fail-fast
execution are explicit. Implement only after the reviewed Task 12 completion
commit, using `.superpowers/sdd/task-13-brief.md`.

Task 14 contract correction is complete locally, pending root review and the
reviewed Task 13 source checkpoint. The tracked design and plan now bind the
opaque owning semantic view, registry-generated checked preparation/application
dispatch, source-private real/fake execution API, staged stable-address
preparation transaction, exact QuEST gate/profile mapping, five immutable warm
workspaces, Pauli-mask/order checks, typed cold-preparation provenance, exact
Qureg/epsilon preflight, and state-vector plus density semantics. Numerical
authorization uses independent upward-rounded payload evidence, explicit
source/fill/QuEST-dot/diagonal-subtraction/norm margins, and a generation-bound
noncopyable certificate that cannot escape the synchronous mark-and-apply
scope. Accounting has nine disjoint host categories—the implementation object
plus eight actual-capacity categories—and separates persistent cache elements
from scratch. Use
`.superpowers/sdd/task-14-brief.md` only after Task 13 is reviewed and committed;
do not stage `.superpowers/` handoff files.

The consolidated Task 13/14 contract clarification is committed as `3b4088c`.
It also records the final Task 12 integration requirements used by the source
slice; the two tracked documentation files are no longer left dirty.

Task 12 is complete at commit `1f7af1d`. The identity/orientation native cache
uses pure checked planning, representation-strong indices, stable payload-key
lifetimes, reserve-before-create publication, reverse teardown, saturating
transactional statistics, and one real QuEST forward/adjoint cache smoke. The
reviewed cache slice remains green within the root-run 51/51 prior executor
regression set.

Task 13 is complete at commit `1140d50`. Independent spec, mathematical, and
code-quality reviews found no Critical or Important issue. Both Minor review
items were closed before commit: the factory now clamps admission to the
concrete scratch-entry vector `max_size()`, and prepared-payload indices are
derived at compile time with Boost.MP11. Root verification after those fixes
passed 1,018 scratch assertions in 27 cases, 27/27 scratch CTest discoveries,
51/51 lowering/resource/cache regressions, 356 registry assertions in 11
cases, 513 recording assertions in 18 cases, 78 unique focused executor
discoveries, clang-format dry-run, private-source placement, and
`git diff --check`. No `.superpowers/` handoff file or copied user preset was
staged.

Task 14 corrected design checkpoint is `fe20144`; the user approved that
contract. The reconciled test-first implementation plan and the typed
referenced/unreferenced numerical-fingerprint mapping are committed at
`308ccd1`. Task 14 now executes as four reviewed slices: 14A strict factory
admission/evidence, 14B one-pass lowered validation, 14C exact prepared
certification, and 14D complete public cold/prepared execution.

Task 14A: in progress from base `308ccd1`. Preserve the pre-existing untracked
public executor RED fixtures for Slice 14D and do not stage `.superpowers/`.

Task 14A: complete (commits `308ccd1..994a767`, review clean after one fix
loop). Final evidence: 189 numerical assertions, 177 payload assertions, 1,945
full circuit-core assertions, 2,527 executor assertions, public headers, QSP
oracle validation, formatting, and diff checks. The reviewer confirmed the
legacy Frobenius/magnitude/projector admission predicates are preserved while
independent fingerprinted evidence remains the only certificate input. The
reported Catch2/Python warnings are unchanged third-party diagnostics, not a
Slice 14A gap.

Task 14B: in progress from base `994a767`. Implement only the one-pass
`ValidatedLoweredProgram` capability, shared native classification, planner
replacement, typed issue mapping, and validation-order tests.

Task 14B implementation checkpoint: committed as `035b2ca`. The first green
pass recorded 86 focused validation assertions, 2,660 full executor
assertions, 1,945 circuit-core assertions, 63/63 focused discoveries, public
headers, oracle validation, formatting, and diff checks. Independent review
found no Critical issue and four Important items to close before Slice 14C:
the explicit QuEST Pauli-mask bound, asserted program/capability lifetime
leases with rvalue rejection, compile-time-complete gate validation traits,
and full negative precedence plus actual planner-invocation tests. The
reviewer also requested removal of the premature AxisRotation numerical check
from this structural slice and correction of the untracked report wording.
Task 14B remains in progress through this test-first fix/re-review loop.

Task 14B: complete at `3b88e58` after the review-fix commit. The final
independent re-review closed every prior finding with no Critical, Important,
or Minor issue. Final evidence: 405 validation assertions in 16 cases, 39
scratch lease-scope assertions, 2,979 full executor assertions in 95 cases,
1,945 circuit-core assertions, 72/72 focused discoveries, public headers,
oracle validation, formatting, and diff checks. The accepted boundary now has
the actual QuEST Pauli-mask limit, lvalue-only transfer leases, a closed MP11
gate-validation registry, full typed precedence/nested-projector coverage,
and injected actual planner callables.

Task 14C: in progress from base `3b88e58`. Implement only exact prepared
application values, directed numerical proofs, immutable payload evidence,
unitary certificates, and the two-write QuEST unitary-flag audit. Do not
publish the Slice 14D executor API or touch its four untracked fixtures.

Task 14C: complete at `80ae2fc` after three independent review/fix loops.
The implementation checkpoint `8114da2` materializes exact prepared values,
corrects direct versus adjoint Gram semantics, proves the prescribed directed
unitarity bounds, and certifies the exact native object. Review fixes
`776296b`, `68ac79d`, `3749bb1`, and `80ae2fc` make certification genuinely
single-use, permit consecutive warm applications, retain an independently
captured opaque flag identity, and close the finite source-audit boundary
across phase-two splices, included fragments, token-paste digraphs, immutable
read replacement, CMake-named fragments, keyword macros, and every identifier
in an allowlisted expression. Final independent correctness and architecture
reviews report no Critical, Important, or Minor finding and approve 14D.
Final evidence: 3,759 executor assertions across 115 cases, 1,945 circuit-core
assertions across 97 cases, 214/214 combined CTest cases, both audit CTests,
the pinned QuEST 4.3 compile/link probe, public headers, QSP oracle validation,
strict clang-format, and clean diff checks. The copied user preset and all four
public 14D fixtures remain untracked and unstaged.

Task 14D: in progress from reviewed base `80ae2fc`. Normalize and register the
four reserved public fixtures, record the three intentional public-surface RED
states, then publish only the complete cold/prepared executor and verify its
storage, lifetime, preflight, state-vector, and density-matrix contracts.

Task 14D RED sequence recorded on 2026-07-23 without an intermediate commit.
RED 1: configure exited 1 because `quest_qsvt::quest_executor` was absent.
RED 2: after alias/export-only wiring, the public consumer build exited 1
because `<backend/quest_executor.hpp>` was absent. RED 3: after adding the exact
complete declarations, opaque owning semantic view, registry-derived lowering,
PUBLIC QuEST dependency, and header file set, both fixtures compiled and the
public consumer link exited 1 only for `PreparedCircuit::~PreparedCircuit()`
and `QuESTExecutor::prepare_erased(...)`. Implementation is now proceeding as
one uncommitted GREEN transaction.
