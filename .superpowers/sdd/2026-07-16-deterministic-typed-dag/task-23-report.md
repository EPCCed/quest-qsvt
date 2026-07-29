# Task 23 report: retire the legacy deterministic IR

## Result

Removed the quarantined mutable/copying deterministic circuit family and made
the typed immutable circuit core the only production IR. The supported
`quest_qsvt::qsvt_tools` aggregate now composes the typed core, transforms,
analysis, and, when enabled, QuEST executor, diagnostics, and Hadamard targets.
No production compatibility adapter, legacy oracle process, mutable operation
vector, or raw-gate representation remains.

The final package has a truthful backend boundary. With
`quest_qsvt_ENABLE_QUEST=OFF`, configuration does not discover QuEST and the
install exports the core, transforms, analysis, and aggregate targets. With
the default `ON`, it additionally exports the executor, diagnostics, and
Hadamard targets and checks the installed QuEST 4.3 API before importing them.
The strict directed-rounding intervals dependency is now explicit and required
by the public QSP/transform surface; requesting the unsupported `OFF` state is
rejected before partial targets are created.

## Immutable graph and strict admission

`ProjectorHandle` is a nominal factory-only value. Coordinate, isometry, and
dense projector descriptors can enter the graph only after validation; no raw
`shared_ptr` or test-only production constructor bypass remains. Standard and
generalized transform factories preserve the typed encoding identity and
perform each source admission once.

The freeze planner separates compact `TopologyRef` edges from occurrence-local
semantic summaries. Sequence summaries are folded as complete children arrive,
while nested/wrapped expressions, shared/imported barriers, root-guard
intersection, and first-occurrence diagnostic paths retain their established
semantics. Distinct coordinate provenance is merged in first-program order
with logarithmic membership checks. The completed graph therefore retains no
per-edge validation summaries, and deep graph destruction remains iterative.

Focused acceptance proves:

- a degree-8105 runtime sequence freezes and records with bounded template
  depth and linear logical/scalar growth;
- repeated-coordinate summaries have constant live high-water storage and
  linear copy work;
- distinct-coordinate summaries have linear result size and copy work;
- double adjoints, cancelling shifts, nested uniform/mixed guards, shared
  expressions, and imported roots preserve exact validation behavior and
  provenance; and
- a literal 100,000-import wrapper chain freezes, inspects, prepares through
  real QuEST, and destroys without recursion failure.

## Coordinate projector compilation

Canonical coordinate projectors are compiled once per admitted projector
identity into deterministic disjoint Boolean-cube covers. Equal values with
different identities are not content-hashed. Preparation owns the validated
projector handles and cover storage; execution reuses the immutable covers and
one coordinate workspace. Empty, full, singleton, half-space, arbitrary
multi-cube, controlled, forward, and adjoint cases lower without materializing
a dense projector.

Exhaustive independent diagonal checks cover every subset through dimension
16. State-vector and density-matrix execution, noncanonical target order,
outer open/closed controls, failure rollback, warm-storage stability, and
prepared telemetry are also covered. The real Hermitianized degree-8105 path
now compiles one coordinate projector, records 16,209 cache hits, and predicts
and performs exactly 16,210 native coordinate calls. Before cover compilation,
the same structure implied approximately 4.17 million calls.

## Correctness boundary

Legacy behavior was not retained when it disagreed with the accepted
mathematical contracts. Standard QSVT remains governed by Tang--Tian's
alternating projected-unitary sequence and odd/even extraction. Direct,
Hermitianized, and multiplication GQSVT remain governed by Suenderhauf's route
identities, parity reductions, control order, and postselection layouts. The
driver preserves strong py-qsp Wx convention values and paper-native Ni GQSP
controls through typed factories.

Dense/SVD and committed py-qsp references cover standard, Direct Hermitian,
Hermitianized, and Multiplication routes. Product/Hermitianization/oracle-query
error propagation remains conditional on recorded premises; unsupported
generalized propagation remains uncertified. Postselection stays
subnormalised until explicit conditioning, and randomized empirical evidence
is never presented as a certified upper bound.

## Storage and degree-8105 performance

The model-level comparison is unchanged: a degree-100 standard transform over
a 1024 by 1024 input would retain 201 expanded 2048 by 2048 complex matrices,
or 12.5625 GiB. The immutable model retains one 67,108,864-byte (64 MiB) oracle
payload plus graph/scalar metadata. Persistent model storage, prepared host
capacity, native elements, structured scratch, QuEST register storage, and
whole-process RSS are reported as separate quantities.

The specified cavity fixture has measured condition number 3440.64301112, so
the strict automatic catalogue path correctly rejects the maximum `kappa =
1500` family. The brief's requested verbose automatic-selection log was
therefore infeasible and explicitly waived; producing it would assert a false
mathematical premise. Performance evidence instead pins the committed
degree-8105, epsilon-0.001 Chebyshev coefficients through explicit `--qsp`
input and makes no inverse-accuracy claim for this matrix.

On arm64 macOS 26.5.2, Homebrew Clang 22.1.8 Release, and QuEST 4.3.0, three
default-thread final runs measured 26.42 s / 127,729,664 B, 27.73 s /
127,434,752 B, and 26.15 s / 127,270,912 B. The 26.42 s median is 83.76%
faster than the 162.67 s historical `develop` median at commit `1fa4080`.
The final 121.531 MiB median RSS is higher than that historical 74.078 MiB
process measurement, but the final profile reconciles the new categories and
leaves only 3.1% unexplained, below the 10% acceptance gate.

The matched pre-streaming candidate used 487.016 MiB median RSS. Streaming
semantic summaries reduced this by 75.05% while improving median time by
4.10%. The controlled final `OMP_NUM_THREADS=1` run measured 24.06 s and
123.375 MiB peak RSS. Its sampled heap had no degree-shaped live-allocation
population; allocator-retained empty large regions, rather than retained DAG
paths, explain the remaining process peak. Path interning was not added because
its measured upper bound was only 208 KiB.

The ordinary degree-8105 regression freezes, records, checks storage, and
prepares once without dense execution. Its opt-in timing case uses exactly
three cold-preparation samples. The degrees 1, 16, 64, and 128 benchmark covers
construction, freeze, cold execution, preparation, and warm execution under a
narrow Task 23 tag; the unrelated cubic unitary-proof microbenchmark has a
separate explicit slow tag.

## Package and consumer acceptance

Fresh isolated core-only acceptance configured, built
`qsvt_circuit_core`, `unit_tests_circuit_core`, and `public_header_checks`, ran
111 registered core tests with only the expected arm64 x86-rounding skip,
installed, and configured, built, and ran both the direct core and aggregate
consumers. The installed config reports `quest_qsvt_WITH_QUEST=OFF`, contains
no QuEST lookup/probe, and exports no executor-bearing targets.

Fresh QuEST-enabled acceptance compiled and linked the compatibility probe
against `/Users/erich/Projects/opt/quest/lib/libQuEST.4.3.0.dylib`, built and
installed the drivers and all exported libraries, then configured, built, and
ran the installed executor consumer through real QuEST execution. The installed
config reports `quest_qsvt_WITH_QUEST=ON`, calls `find_dependency(QuEST CONFIG)`,
runs the installed 4.3 API probe, and exports all seven public targets.

The first isolated configure encountered a sandbox HTTP 403 while CPM attempted
to download its bootstrap file. The cached bootstrap matched the project's
required SHA-256 exactly; supplying it through an isolated temporary CPM cache
made both fresh configurations pass. This was an environment/network event,
not a package regression.

## Independent review

Independent freeze-planner review found the final streaming algorithm clean
for static/dynamic sequences, nested wrappers, sharing/imports, first-occurrence
provenance, root guards, and linear storage. Independent executor review found
the coordinate-cover lowering exact across phase/reflection,
forward/adjoint, controls, state/density execution, identity caching, failure
rollback, and telemetry. Independent package review passed both install modes
and consumers.

The final whole-diff review found no remaining P1/P2 code defect. Its only
findings were removal of generated Python bytecode, stronger benchmark
provenance/waiver wording, one README preset label, and malformed indentation
in two newly edited switches. All four were corrected; scoped format and
`git diff --check` gates pass.

## Final verification

```text
cmake --preset=clion-clang-debug
Result: exit 0

cmake --build out/build/clion-clang-debug \
  --target unit_tests_circuit_core unit_tests_quest_executor \
           unit_tests_qsvt unit_tests_encoding unit_tests_compat \
           unit_tests_hadamard unit_tests_qsp_solvers unit_tests_nlft \
           unit_tests_qsvt_driver unit_tests_hadamard_driver --parallel 4
Result: exit 0

ctest --preset=test-clion-clang-debug --output-on-failure
Result: 100% tests passed, 779/779 in 258.23 s; one expected x86-only
rounding test skipped on arm64

The suite includes a negative consumer compile probe proving that the former
test-only projector access name cannot bypass strict factory admission.

./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_circuit_core
All tests passed (2,187 assertions in 109 test cases)

./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_quest_executor
All tests passed (337,622 assertions in 184 test cases)

cmake --build out/build/clion-clang-debug \
  --target qsp_oracle_validate pennylane_inverse_catalog_validate --parallel 4
Result: exit 0; both committed sources match their independent generators

cmake --build out/build/clion-clang-debug \
  --target quest-qsvt-docs public_header_checks --parallel 4
Result: exit 0; repository-wide pre-existing Doxygen warnings remain

rg -n 'CircuitNode|CircuitNodeHandle|root_handle|GateOperation|\
ControlledGateOperation|GateType|QuantumGate|BasisProjectorOperation|\
LogicalSubspaceProjectorOperation|\.apply\(.*Qureg|gqsvt_layout_' \
  src/qsvt_tools src/driver
Result: no matches

git diff --check
Result: exit 0
```
