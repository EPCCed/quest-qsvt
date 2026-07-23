# Task 9 implementation brief

Base: `0e4a143` on `codex/deterministic-typed-dag`.

Authority:

- `docs/superpowers/specs/2026-07-16-deterministic-typed-dag-design.md`
- Task 9 in `docs/superpowers/plans/2026-07-16-deterministic-typed-dag.md`
- Task 9 preflight recorded in `.superpowers/sdd/progress.md`

Implement the compile-time-exhaustive recording backend and the one
source-private execution-order walker that Task 10 will reuse. Do not start
QuEST lowering or Task 10 in this slice.

## Required files and boundaries

Create `circuit/backend.hpp`, `circuit/recording.hpp`,
`src/circuit/execution_walk_v1.hpp`, `src/circuit/recording.cpp`, and
`recording_backend_tests.cpp`. Modify only the registry, Circuit friend
boundary, semantic cursor, private malformed/limit fixture, and CMake files
listed by Task 9 unless a compilation dependency requires a narrowly justified
addition.

Remove the obsolete gate-owning `gates::OrientedGateView`. The installed
`circuit::OrientedGateView<G>` is phantom typed and borrows only orientation,
scalars, and payload keys for the duration of `lower`. No public signature
may expose `FrozenGraph`, segment/node references, ownership handles, payload
handles, or pointer identity. Core remains independent of QuEST and spdlog.

Preserve `Threads::Threads`, keep all public headers in the installed file set,
and never stage `.superpowers/`.

## Test-first sequence

1. Add RED standalone/public-header and type-level tests for the exact public
   records, removal of the old gate-owning view, const spans, and absence of
   graph/arena/ownership/pointer access.
2. Add RED backend-coverage tests. Missing `error_type`, missing
   `supported_gates`, malformed `int`/`std::array` lists, duplicates, missing
   gates, extra gates, missing lowering, wrong value type, and mismatched error
   type must all evaluate false without a hard error. Include `error_type=void`:
   libc++ hard-errors if a compound requirement forms `expected<void, void>`
   before guarding the error type. Reject `std::unexpected<E>` before any
   `sizeof(E)` completeness probe, then validate a complete, non-abstract,
   non-array, non-cv object with a nonthrowing destructor before forming
   `std::expected`. Include abstract and `unexpected<Incomplete>` poison cases.
   The complete recording
   backend must evaluate true. Define its `lower<G>` template in an installed
   header so downstream instantiations link.
3. Add 22 explicit gate samples with no catch-all/default-construction factory.
   Prove runtime ordinal dispatch, target order, scalar order, payload-key
   order, and the exact stable gate name for every registry entry.
4. Add RED execution-order tests: forward sequence order; adjoint reversal;
   oriented versus self-adjoint gates; both shift/control nesting directions;
   normalized controls/states; compatible duplicates; conflicts; resolved
   target overlap; and controlled single-target `MultiQubitPhaseShift` so a
   conditionally global phase is retained.
5. Add payload/lifetime tests: execution-emission-order zero-based keys;
   repeated shared/imported identity reuse; distinct equal-valued handles get
   distinct keys; projector outer-then-nested trait order; repeated logical
   instructions; source graph pinned during record; returned recording survives
   circuit/external-handle destruction while weak payloads expire.
6. Add exact `(recording ...)` formatting tests from `0e4a143`, including empty,
   `:.17g` scalars, multiple instructions, `payload#N`, and negative address /
   ownership tokens. Grammar symbol `Q` is a decimal qubit value, not a literal
   output prefix.
7. Extend the source-private fixture and add RED structured-error tests for
   invalid reference/root/import/child/kind, every invalid slice category,
   ordinal, payload index, local cycle, shift overflow, target/control bounds,
   control conflict, overlap, and artificial instruction overflow. Bind the
   committed precedence, optional instruction/gate rules, and exact contexts.
   Do not create intrusive import cycles or mutate published production graphs.
8. Add the 100,000-wrapper imported case and prove one emitted instruction with
   no recursive traversal.

## Implementation constraints

- Generate ordinal dispatch directly from `gates::gate_registry` as a constexpr
  array of raw function pointers such as `dispatch_gate<Policy, G>`. Validate
  the ordinal through `SemanticViewV1` before indexing. Never use `G{}` or
  reconstruct a gate.
- Keep policies at namespace scope. `execution_walk_v1` is backend-neutral and
  emits the validated private cursor/node, resolved target/control spans,
  orientation, and would-be instruction index. `RecordingPolicy` maps typed
  payload identity to `PayloadKey`; Task 10 must be able to use the same cursor
  to borrow actual immutable handles through `lowering_traits<G>`.
- Keep traversal failures source-private and map them in the outer backend
  adapter. The walker must not name or return `RecordingError`; Task 10 needs to
  map the same failures to `PrepareError`. Keep policy-specific emission errors
  separate from traversal failures.
- Use iterative enter/leave frames and an active-path set keyed by physical
  cursor identity. Never use a global visited set: every DAG occurrence emits.
  Forward sequences schedule left-to-right; adjointed sequences execute in
  reverse. Only `gate_traits<G>::adjoint_orientation` decides final gate
  orientation.
- Accumulate shifts with checked `int64_t` arithmetic. Resolve wrapper controls
  at wrapper entry with the current shift, restore them at leave, and avoid
  copying a full control vector into every frame. Normalize one reusable
  emission scratch by ascending resolved qubit, collapse compatible same-state
  duplicates, and report a conflict with the earlier active occurrence as
  `first_state`.
- Assign payload keys in execution emission order, not public structural-walk
  order. Key by `(typed category, shared-handle identity)` and keep raw identity
  only in the transient recording policy.
- Give `RecordingBackend` sole ownership of its vector and publish only through
  `finish() &&`. `record` pins a local graph snapshot for the complete call.
  A returned `Recording` owns only copied operands/keys and no payload handles.
- The configured Clang accepts the opaque friend shape: forward-declare
  `Recording`, `RecordingError`, and the exact `record` template in
  `circuit.hpp`; friend it in `Circuit`; complete the types and define `record`
  in `recording.hpp` as a local `graph_` snapshot plus synchronous erased
  source worker. Prefer this over any installed graph-access helper.
- Use an artificial source-private instruction limit for deterministic overflow
  testing. Standard `std::bad_alloc` propagates; it is not a recording-domain
  error.
- Map semantic failures exactly as committed: null/root/node/import/child/kind
  to `invalid_node_ref`; slices to `invalid_slice`; ordinal and payload failures
  to their codes; active-path repetition to `cycle`.
- Map slice fields explicitly. Private `SemanticField` currently has `none=0`
  and targets through controls at 1 through 5, while the committed public error
  context is targets through controls at 0 through 4. A direct enum cast is an
  off-by-one bug.

## Verification

Run at minimum:

```bash
cmake --build out/build/clion-clang-debug \
  --target unit_tests_circuit_core public_header_checks --parallel 4
./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_circuit_core \
  '[circuit][recording]'
ctest --test-dir out/build/clion-clang-debug --output-on-failure \
  -R '^unittests\.circuit_core\.'
git diff --check
```

Also run clang-format/check, the core QuEST/spdlog dependency scan, and any
standalone-header checks affected by the new installed files. Commit only the
tracked Task 9 implementation as:

`feat(circuit): add exhaustive recording backend`

Report the RED evidence, final assertions/cases, registry coverage evidence,
deep traversal evidence, public-header evidence, and any deliberate deviation
before claiming completion.
