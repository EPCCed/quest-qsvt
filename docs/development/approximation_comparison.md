# Approximation comparison campaigns

The opt-in `approximation_bench_harness` and its Python runner compare declared
approximation problems with stable coefficient fixtures and the current Remez
adapter. They are build-tree experimental tooling, not installed APIs. The
versioned input and result contracts live under
`test/qsp_tools/benchmarks/approximation/`. No timing benchmark is registered
with CTest. The backend-neutral, test-tree-only option
`quest_qsvt_ENABLE_CAMPAIGN_TESTS` defaults to `OFF` and is independent of QuEST
and the circuit benchmark option. With it `ON`, CTest adds
`tooling.approximation_campaign_contract`, the two NLFT Python contracts,
the native campaign Catch2 tests, and the two NLFT describe probes. These check
protocol behavior without running timing campaigns. The three native targets
`nlft_bench_harness`, `nlft_bench_input_generator`, and
`unit_tests_nlft_bench_campaign` remain explicitly buildable when the option is
`OFF`, with `EXCLUDE_FROM_ALL` and no corresponding CTest registrations;
`ON` includes them in `ALL`. See the
[target reference](../reference/cmake_and_targets.md#useful-build-targets-and-availability)
for the exact registrations. The explicit approximation harness and
method-validation tools retain their separate availability.

The [constrained minimax experiments](constrained_minimax_comparison.md)
document their shared fitting/global-bound problem, numerical optimizer
evidence and separate SOS dependency assessment.
The separate [FFT interpolation experiment](interpolation_experiment.md)
documents its point-callable adapters, sampled acceptance, explicit resource
model and versioned comparison manifest. It does not change the frozen baseline
or select an approximation default.

## Frozen problems and comparisons

`baseline-v1.json` contains nineteen primary cases: geometric and catalog
inverses with spectral gaps, sign transitions, central/endpoint/shifted bands,
an isolated central peak under an affine map, and Hamiltonian effective times
zero, minus one, one, four and sixteen. Ten cases belong to the small smoke
profile. Every omitted candidate remains a `not_run_budget` row. The isolated
case minimizes a soft peak-and-stopband error; it is a different objective
from the hard central-value constraint in Lin–Tong, Lemma 2
([primary paper](https://doi.org/10.22331/q-2020-11-11-361)).

Each case fixes its physical map, fitting pieces including their endpoints,
parity, normalization, strict slack and required admission margin. Coefficients
remain in increasing Chebyshev order, with the full constant coefficient.
Exact rational algebra materializes the geometric, binomial and Taylor
fixtures offline, followed by binary64 rounding. Catalog imports retain their
source file hashes and explicit amplitude arithmetic. Materialization is input
preparation; these fixtures do not claim minimax optimality or constructor
performance. `materialize_baseline.py` reproduces their bytes.

The current Remez adapter cannot represent the primary cases' parity or
restricted fitting sets. The runner exercises that capability boundary and
retains `unsupported_request` results. Two separate, continuous, unrestricted
sine/cosine problems exercise supported Remez and matching Taylor fixtures.
Their results do not substitute for a parity-constrained primary workload.
Future concrete construction adapters enter at the native configuration
boundary; numerical callables and executors remain statically dispatched.
The current native producer supports binary64 only and exports exact hexadecimal
scalars. It does not narrow a higher-precision result into a binary64 claim.

The independent analysis emits two comparison lanes. Matched-degree groups
require equal actual stored degrees, precision, route, problem and canonical
output scale; trailing-zero padding cannot make degrees match. The
matched-normalized-application-accuracy lane selects the first executed frozen
candidate per method that meets the fixed sampled fitting and application
thresholds, with an independently checked response. This is bounded fixture
screening, not a tolerance solver or a smallest-degree proof. A group with
fewer than two accepted methods says so explicitly. Component cost records
remain separate; no default method or speedup is selected by the smoke run.

## Barycentric exchange comparison

`barycentric-v1.json` separately pairs `barycentric_remez` with
`certified_remez` for unrestricted sine and cosine on `[-1,1]`, at requested
degrees 1, 4, 6 and 8. Both use binary64, normalization 2, strict slack `1/16`,
and output scale `15/32`. The independent normalized fitting and application
threshold is `1e-6`. The baseline profile also includes a degree-32768 resource
failure pair; that pair cannot supply an accuracy or speed comparison.
`materialize_barycentric.py` reproduces these input bytes. The qualified
`baseline-v1.json` and its request identities remain separate.

The build-tree barycentric prototype follows the polynomial leveling and
reference-exchange formulation of Pachón and Trefethen,
[Section 3](https://doi.org/10.1007/s10543-009-0240-1).
It uses signed logarithmic weights and rejects coalesced references,
unrepresentable relative weights, and excessive evaluator cancellation.
Rounded weights can describe a rational evaluator. Each trial is therefore
sampled into stored Chebyshev coefficients by a DCT-II, and conversion
discrepancy is observed separately. The residual and derivative of the stored
polynomial determine reference updates. A finite grid and derivative
sign-change refinement provide numerical extrema observations.

`construction_barycentric` records the leveled amplitude, sampled fitting
error, sampled conversion discrepancy, stopping gap, evaluation conditioning,
iteration count and validation evaluations. These fields provide no uniform
error or minimax certificate. Numerical convergence is distinct from the
application accuracy threshold. Parity constraints, positive weights and
disconnected fitting sets are unsupported. Optional initial references use
the standard coordinate; their geometry does not change the requested
approximation space. The Wolfram checks beside the harness independently
exercise leveling, representation failure witnesses, low-degree minimax
solutions and Chebyshev differentiation.

Construction timing includes reference generation, all leveling and extrema
work, every stored conversion, and conversion validation. The certified
comparator includes its existing interval and optimality analysis in its
construction cost. Its raw absolute-plus-relative stopping tolerance and the
barycentric method's normalized absolute stopping tolerance are recorded
separately in the manifest. Acceptance and comparison use the same independent
stored-polynomial and response checks. Target point counts for the barycentric
method include real scalar target and analytic-derivative calls. Modeled
workspace covers explicit vectors; allocator metadata and library scratch
remain outside that model and within the separate process-RSS observation.

After preparing a fresh build receipt as below, select this manifest with
`--manifest test/qsp_tools/benchmarks/approximation/barycentric-v1.json` and
`--profile baseline`. Run independent accuracy in a separate process, as for
the baseline campaign. Retain failures, actual stored degrees, construction
and synthesis samples, and paired RSS observations when forming a recommendation.
The common four-family smoke verifier applies to `baseline-v1.json`; its
four-family coverage requirement does not describe this targeted comparison.

## Reproduce the smoke protocol

Use the pinned development environment and a fresh build directory when changing
the compiler or dependency variant. One possible backend-neutral configuration
is:

```bash
cmake --preset=system-debug \
  -Dquest_qsvt_ENABLE_QUEST=OFF \
  -DCMAKE_DISABLE_FIND_PACKAGE_OpenMP=ON \
  -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
python3 test/qsp_tools/benchmarks/approximation/prepare_build.py \
  --build-directory out/build/system-debug \
  --harness out/build/system-debug/test/qsp_tools/approximation_bench_harness \
  --output out/approximation-build-receipt.json --jobs 1
python3 test/qsp_tools/benchmarks/approximation/approximation_campaign.py \
  --harness out/build/system-debug/test/qsp_tools/approximation_bench_harness \
  --build-directory out/build/system-debug \
  --build-receipt out/approximation-build-receipt.json \
  --output-directory out/approximation-smoke \
  --profile smoke --executors sequenced,hpx --hpx-workers 2 \
  --rss --stage-profile
```

The receipt path and campaign output directory must be new, and the implementation
committed and clean before configuring. Reconfigure after changing the committed
source identity. `prepare_build.py` runs the ordinary incremental
`cmake --build` for the exact harness target, with one job by default. It then
checks the compiled identity and records the successful command and bound
source, graph, object, header, library and executable bytes. Failed builds preserve
a separate `.failed-build.json` record and publish no successful receipt. A stale
compiled identity or changed source also prevents receipt publication. Run this
explicit build step under the same external resource guards as any other build;
the campaign never invokes it implicitly.
The runner records the exact invocation, source identities, binary digest,
native compiler/HPX/FFT description, CMake cache and compile-command hashes,
CPU, affinity, selected environment and input hashes outside measured calls.
It matches the compiled configure-time commit/tree and source/build paths to
the clean checkout and CMake cache. The required successful preflight receipt
establishes ordinary incremental-build freshness. A Ninja dry run cannot supply
that evidence when CMake's unconditional glob check causes simulated manifest
regeneration: Ninja exits before inspecting the requested target
([Ninja 1.13.2 source](https://github.com/ninja-build/ninja/blob/v1.13.2/src/ninja.cc#L1744-L1758)).
The shared campaign provenance helpers retain ordered compile commands,
compiler wrapper inputs, object files, consumed headers and resolved library
inputs, and rehash these with the receipt and source snapshot around every child.
The receipt also binds its preflight implementation and shared helper sources. These
observations associate the current binary and build tree; they do not attest a
controlled rebuild, the historical build environment, complete dependency-prefix
closure or the process loader's library binding. Configure-time Git identity
alone is not a complete native build attestation.
`campaign.json` is published after each candidate; raw input, output, stdout,
stderr and process receipts remain beside it. The baseline profile expands the
candidate schedule and replication, without changing a case's problem.

Invoke accuracy in a different process:

```bash
python3 test/qsp_tools/benchmarks/approximation/approximation_accuracy.py \
  --manifest out/approximation-smoke/manifest.json \
  --campaign out/approximation-smoke/campaign.json \
  --output out/approximation-smoke/accuracy.json
```

This process reads exact exported scalar values and uses 60-digit Decimal
Clenshaw and explicit two-by-two matrix products. It includes fitting endpoints,
transition-adjacent points and isolated peaks. These are sampled observations,
not uniform certificates. Constructor fitting bounds, minimax gaps, optimizer
termination, actual-target admission and independent observations occupy
separate fields. Native response artifacts and campaign inputs are joined by
hash; an execution-failed retained numerical artifact is excluded from clean
comparisons.

The recorded smoke evidence can then be checked without launching another solve:

```bash
python3 test/qsp_tools/benchmarks/approximation/verify_smoke.py \
  --manifest out/approximation-smoke/manifest.json \
  --campaign out/approximation-smoke/campaign.json \
  --accuracy out/approximation-smoke/accuracy.json \
  --output out/approximation-smoke/verification.json \
  --require-rss --require-stage-profile
```

This checks four-family coverage under both executors, exact normalized fixture
coefficients, actual-target admission, response observations, profile association
and RSS pairing. It does not require a crude baseline fixture to meet a tighter
application threshold than it achieves; such candidates remain rejected by the
accuracy comparison lane.

## Cost scopes and missing values

| Record | Included scope |
| --- | --- |
| Construction duration | The actual Remez `approximate` call, including normalization and constructor-required evidence; unavailable for fixture imports. |
| Materialization duration | Native fixture normalization/materialization, or polynomial request materialization after a constructor. |
| Admission duration | The public `admit_qsp` call, including preparation and norm admission of its exact stored target. |
| Reused synthesis duration | The admitted-target request and `run_qsp`, including required execution-copy preparation, completion, inverse NLFT and lowering. |
| Whole numerical duration | The preceding operations in one component invocation, before output serialization. |
| Separate stage profile | An explicitly instrumented child using the existing build-tree graph observation seam; task-body service, interval union and first-start-to-last-finish span per stage. |
| RSS pair | Fresh control and one-solve children, including process setup, serialization and retained-output residency, with no accuracy analysis. |

The stage profile measures completion, inverse and lowering task intervals in
a separate execution. Task-body elapsed time may include waits; it is not CPU
time. Spans can overlap and exclude some submission/drainage work. The full
instrumented call and admitted solve retain their own wall times. Never add
stage spans to obtain serial latency or replace the uninstrumented headline
samples with the profile. A bounded, preallocated observer reports dropped
events explicitly; incomplete profiles are unavailable. The headline
completion/inverse/lowering wall-time fields remain null because that run has
no per-stage observer.

Essential numerical facts record charged work, completion stopping, modeled
workspace and inverse planning independently of wall time. A rejected workspace
model is distinct from peak admitted workspace. Backend scratch, allocator
high-water marks and absent counters remain null; zero is reserved for observed
zero. `final_enclosure_work` describes the last public norm-enclosure call;
cumulative `admission_charged_work` remains unavailable because that public
report excludes earlier admission passes and refinements. Scalar facts describe
the last attempt, while raw durations and statuses
cover every attempted sample. Optional phase, total, reflection and diagnostic
analysis remains disabled in all numerical and RSS children.

GNU Time supplies raw case/control process peaks in bytes. Pair launch order
alternates, and the signed case-minus-control difference is preserved. That
difference is an observation, not algorithm heap usage. Missing tools, failed
children and artifact mismatches invalidate the corresponding pair. Root or
operator resource guards and a quiet measurement host remain necessary when
qualifying performance; the smoke profile establishes correctness and protocol
behavior only.

## Application interpretation

The separate [Hamiltonian constructor comparison](hamiltonian_comparison.md)
adds Jacobi–Anger prototypes, explicit tail-degree requests, and physical
coherent-circuit validation of saved phase artifacts.

The reference applies the reconstructed response to a small diagonal Hermitian
operator in the declared physical coordinates. Filter inputs place half their
population on selected points when both selected and rejected points exist.
Classic phases use the repository's imaginary `00` readout. Generalized controls
use the same gates at opposite signal orientations, whose arithmetic average
recovers the real-interval Chebyshev response; taking the conjugate of a value
is not the general complex-coefficient identity. See
[QSP conventions](../theory/qsp_conventions.md) and Sünderhauf, Appendix C
([primary paper](https://arxiv.org/abs/2312.00723)).

For Hamiltonian simulation, effective time is `tau = alpha*t`, with `alpha=2`.
The cosine-minus-imaginary-sine equal-weight combination has `rho=1/2`; its
normalization is separately `s=15/32`. Ideal success mass is `225/4096`.
The analysis reports raw output error, error divided by the recorded `rho*s`,
conditioned-state error and success mass separately, without global-phase
alignment. An identically zero ideal output has no conditioned-state error.
The leakage field is the modeled complement of the selected-output mass, not a
hardware leakage measurement. Inverse absolute, scaled-output and residual
errors are separate metrics, consistent with the distinction in Sünderhauf et
al., Theorem 1 and the normalization discussion
([primary paper](https://arxiv.org/abs/2507.15537)).

`signal_queries` uses the explicitly chosen model of two separately controlled
orientation or quadrature branches: twice the sum of component degrees. It is
not a minimum-query theorem or a measured `GQSVTTransform` count; GQET
qubitization permits a different degree-many-query construction under its
assumptions (Sünderhauf, Appendix C.2). Independent-repeat expected queries are
reported as this model's queries divided by success mass. Zero success has no
finite value; amplitude amplification and physical QuEST execution are not
modeled.

Admission is associated with the serialized prepared target, its support,
enclosure center/radius and required native margin. A closed-unit-disc label
requires the admitted target's nonnegative support and unit-disc enclosure.
A bound on a real fitting interval never substitutes for admission of an
analytic generalized target.

## Reproduce the symbolic checks

Prepare the original Wolfram checks against the current manifest, outside the
source tree:

```bash
python3 test/qsp_tools/benchmarks/approximation/prepare_mathematics.py \
  --output-directory out/approximation-mathematics
```

In a fresh Wolfram kernel, run
`TestReport["out/approximation-mathematics/approximation-checks.wlt"]` from the
repository root. The preparation receipt binds the manifest, check sources and
exact rational fixture data. The checks independently recover the 68 noncatalog
component coefficient vectors and their nearest-even binary64 rounding, and
retain the primary-paper identities and counterexamples described in the
adjacent mathematics README. The five catalog imports, later native scaling,
actual synthesized responses and performance require their separate campaign
checks. A preparation receipt alone is not a successful Wolfram run.
