# Prepare QuEST-QSVT for public release with correct, fast numerical synthesis

Historical specification snapshot for Beads epic `quest-qsvt-ewh`, published
on 2026-11-11 with the `ready-for-agent` label after the accepted release-design
interview. Beads is the durable task source of truth; this document is a
historical copy of the specification, not a parallel task tracker. It describes
required work, not already implemented behavior.

## Problem Statement

Researchers need QuEST-QSVT to produce mathematically correct, reproducible
simulation results on workstation and national HPC systems. The current
implementation has concrete correctness defects, including mutable payload
descriptors that can change a frozen circuit's action, moved-from shared
expressions that can crash during freezing, and Laurent FFT sampling that
loses accuracy for large exponents.

The QSP pipeline can discard completed upstream evidence when inverse NLFT
planning, placement, submission, or execution fails. Users then lose useful
work and cannot reliably distinguish what succeeded, what failed, and what
was never measured. Some resource failures also identify the wrong resource.

The current certified synthesis default performs analysis beyond what every
scientific workload needs. Users need a fast numerical default that retains
the mathematical preconditions and convergence checks required by the method,
with additional response-error analysis, diagnostics, and extensive history
available explicitly. Contractivity is a core mathematical assumption and
must remain established, independently of optional analysis.

Preparing for release also requires a coherent HPX 2.0 migration, measured
evaluation of new approximation algorithms, accurate public contracts, and
reproducible performance and compilation-memory evidence. Historical branches,
plans, and isolated probes do not establish release readiness or speedups.

## Solution

Deliver a release architecture in which immutable circuit values preserve
their action, numerical corrections are covered through supported public
interfaces, and synthesis results distinguish numerical output, established
bounds, optional diagnostics, and completed upstream evidence.

Make function approximation, polynomial preparation, contractivity admission,
completion, inverse NLFT, and phase/control lowering explicit composable
stages, retaining a convenience operation. Reuse an immutable admitted
synthesis target when its established gap satisfies the requested margin.
Preserve requested completed artifacts across downstream failures through
bounded ownership established before their production.

Compare application-specific constructors and general approximation methods
on inverses, sign, spectral filters, and Hamiltonian simulation. Select new
shipping methods from measured accuracy, normalization, construction and
synthesis cost, and workspace. Upgrade to HPX 2.0 and adopt useful features
based on equivalent correctness and performance evidence. Evaluate PCH using
whole-build peak memory as well as elapsed build time.

Use modern C++23, static dispatch, functional/declarative composition, stable
numerical representations, and explicit ownership. Public API changes are
permitted where they improve the design and have a documented migration.

## User Stories

1. As a simulation researcher, I want a frozen circuit's action to remain unchanged, so that repeated execution represents the same experiment.
2. As a library user, I want safe copies of admitted payload descriptors, so that sharing values does not expose mutation of frozen circuits.
3. As a library user, I want moved-from shared expressions to remain usable, so that ordinary value movement cannot cause a later freeze to crash.
4. As a numerical researcher, I want Laurent FFT sampling to preserve signed exponents and aliasing correctly, so that large offsets do not introduce avoidable phase error.
5. As a linear-system user, I want reciprocal solves to reject incompatible phase parity, so that a successful command has the documented mathematical interpretation.
6. As a linear-system user, I want physical solution scaling to avoid avoidable overflow and underflow, so that representable results are not silently replaced by zero.
7. As a block-encoding user, I want PSD square roots to preserve small positive eigenvalues and handle the admitted negative boundary correctly, so that encoded operators retain their intended action.
8. As a user of error guarantees, I want range-safe normalization and robustness arithmetic, so that representable conservative bounds are not lost to intermediate arithmetic.
9. As a circuit user, I want large finite phases and gauge corrections to preserve action, so that finite admitted angles remain meaningful.
10. As an HPC researcher, I want numerical synthesis to run only the checks required by its algorithm and public preconditions by default, so that optional analysis does not dominate ordinary computation.
11. As a QSP user, I want strict contractivity established for the actual synthesis target, so that completion and inverse NLFT receive inputs satisfying their assumptions.
12. As a QSP user, I want a cheap rigorous coefficient bound attempted first, so that easily admitted targets avoid unnecessary refinement.
13. As a QSP user, I want bounded adaptive refinement when that bound is inconclusive, so that useful contractive targets are not rejected by a loose estimate.
14. As a QSP user, I want proven noncontractivity distinguished from an unresolved margin, so that I can change the target or the resource budget appropriately.
15. As a repeated-solve user, I want reusable immutable admitted targets, so that sufficient established bounds are not recomputed unnecessarily.
16. As a performance researcher, I want deterministic refinement decisions, so that executor timing does not silently change the numerical path.
17. As a numerical user, I want optional diagnostics and certificates with explicit scope, so that observations cannot be confused with proofs.
18. As a numerical user, I want successful numerical output retained when optional analysis fails, so that an analysis budget failure does not discard useful computation.
19. As a user requesting certified acceptance, I want failure when the requested guarantee is not established while retaining computed output, so that failure is honest and recoverable.
20. As a generalized-transform user, I want reflection certificates identified as such, so that I do not mistake them for guarantees about lowered controls or final circuit action.
21. As a synthesis user, I want completed requested source, target, and Weiss evidence retained after inverse planning fails, so that downstream resource rejection does not erase upstream work.
22. As a synthesis user, I want the same preservation rule for placement, submission, task-body, and recoverable infrastructure failures, so that error handling is consistent across execution paths.
23. As a synthesis user, I want admitted plans distinguished from final measured telemetry, so that an unavailable measurement is not reported as zero.
24. As a debugging researcher, I want deterministic indexed causes after submitted work drains, so that failure reporting does not depend on a scheduling race.
25. As a memory-constrained user, I want retention budgeted before artifacts are produced, so that failure handling does not require large unexpected copies.
26. As a resource-constrained user, I want limits checked against materialized support with precise requested and available counts, so that I can adjust the resource that actually prevented execution.
27. As an approximation user, I want function approximation separate from polynomial synthesis, so that I can inspect, reuse, or supply polynomials independently.
28. As an inverse-workload researcher, I want explicit reciprocal and bounded-window constructors compared with numerical optimizers, so that I can choose based on accuracy and full application cost.
29. As a sign-workload researcher, I want transition bands and odd parity represented explicitly, so that approximation accuracy is requested on the intended spectral set.
30. As a filtering researcher, I want isolated-eigenstate and pass/stop-band filters compared under their respective objectives, so that unrelated optimality claims are not conflated.
31. As a Hamiltonian-simulation researcher, I want direct Chebyshev/Bessel construction and reliable tail-based degree selection, so that known target structure reduces avoidable classical work.
32. As a general approximation user, I want adaptive Chebyshev, constrained minimax, and barycentric Remez evaluated against the existing method, so that improvements are supported by relevant comparisons.
33. As an approximation user, I want the fitting set distinguished from the global admissibility domain, so that accuracy on a promised spectrum does not imply an unsupported global bound.
34. As an approximation user, I want worst-case error on the promised spectral set to be the common comparison objective, so that algorithms are compared on the same application requirement.
35. As an inverse user, I want absolute error, scaled-output error, and residual error named separately, so that reported tolerances have an unambiguous meaning.
36. As a user of spectral information, I want weighted or spectrum-dependent objectives explicitly selected, so that their benefits do not change the default accuracy contract silently.
37. As an approximation user, I want normalization and strict-slack policy recorded in the request and result, so that their effects on error and application amplitude remain visible.
38. As an approximation user, I want fixed-degree and tolerance-driven requests, so that I can control either circuit cost or a desired accuracy criterion.
39. As a tolerance-driven user, I want a bounded search for the first acceptable degree, so that work remains predictable without a promise of finding the mathematical minimum degree.
40. As an optimization user, I want optimizer convergence tolerance separate from approximation tolerance and contractivity margin, so that near-optimality is not mistaken for sufficient accuracy.
41. As an approximation user, I want typed nonconvergence with a retained fully formed candidate when requested, so that I can make an explicit decision about using that candidate.
42. As a memory-constrained user, I want best-so-far candidate retention to be optional when it requires extra storage, so that ordinary failures remain inexpensive.
43. As an approximation user, I want algorithm and precision retries explicitly selected under one budget, so that a request cannot unexpectedly expand its work or weaken its accuracy requirement.
44. As a library maintainer, I want static dispatch for numerical methods, callables, executors, and observers, so that abstraction does not require dynamic dispatch in numerical execution.
45. As a library maintainer, I want shared inverse-NLFT numerical kernels with execution-specific scheduling and workspace ownership, so that mathematical fixes reach both execution paths.
46. As an asynchronous API user, I want readiness published after drainage and required resource release, so that a completed operation has the documented lifetime semantics.
47. As an HPC operator, I want HPX 2.0 and its dependencies integrated consistently, so that library builds and installed consumers use a supported runtime stack.
48. As a performance researcher, I want new HPX features adopted through controlled comparisons, so that a newer API is not mistaken for a demonstrated improvement.
49. As an application owner, I want runtime lifetime to remain caller-owned, so that library operations fit existing applications and shutdown correctly.
50. As a build engineer, I want PCH evaluated using whole-build peak memory and elapsed time, so that faster individual compilations do not hide higher concurrent memory demand.
51. As a package consumer, I want backend-neutral and QuEST-enabled configurations verified independently, so that optional execution support does not compromise core use.
52. As a benchmark maintainer, I want shared input/build provenance checked at existing meaningful checkpoints outside timing, so that timing and RSS results remain comparable.
53. As a release maintainer, I want compiler, dependency, backend, hardware, and sampling conditions recorded, so that published performance claims can be reproduced.
54. As a project contributor, I want historical branches treated as evidence for specific ideas, so that useful corrections can be adopted without importing unrelated policy changes.
55. As a public API user, I want numerical results and guarantees documented with migration guidance, so that justified API improvements remain understandable.
56. As a release maintainer, I want focused regressions and explicit coverage gaps, so that release readiness is based on observed behavior rather than unchecked historical plans.

## Implementation Decisions

1. **Scientific correctness and execution policy.** The default is numerical synthesis with required method preconditions, valid resource sizing, and numerical stopping checks. Additional response reconstruction, certification, diagnostics, and extensive history are opt-in. Mathematical error analysis is not a cybersecurity boundary, and the design assumes ordinary scientific users.
2. **Core immutability.** Remove assignment and destructive moves from factory-admitted payload descriptor values while preserving safe copying, handle ownership, and per-admission evidence. Give shared expressions copy-like moves consistent with circuit values. Frozen graphs must preserve their exact action and content identity.
3. **Narrow Laurent correction.** Port the polynomial-only correction from the identified historical commit using integer exponent residue placement and alias folding. Keep this change independently reviewable from numerical-default policy, FFTW discovery, and precision-availability changes.
4. **Remaining correctness prerequisites.** Correct reciprocal-solve degree admission, range-safe physical reconstruction, PSD square-root endpoints, normalization and robustness arithmetic, large-angle convention/gauge composition, and generalized rotation action. Preserve representable small results and report unrepresentable requested results through existing typed error conventions.
5. **Stage composition.** Separate approximation, route-specific preparation, contractivity admission, completion, inverse NLFT, and lowering, with a convenience composition. Route-specific result types retain concrete mathematical meaning; runtime variants belong at heterogeneous configuration and CLI boundaries.
6. **Materialized-support admission.** Derive the actual route-specific representable coefficient count, byte requirement, and logical work before allocation. Allocate using the same admitted sizes. Resource failures identify the resource, requested quantity, and available quantity in consistent units; compact input storage is not the materialized-support requirement.
7. **Mandatory contractivity.** Establish the required margin for the exact prepared polynomial and its mathematical interpretation. Try a cheap rigorous coefficient bound first, then bounded adaptive refinement when needed. A coefficient bound above one is inconclusive. Distinguish proven noncontractivity, an insufficient established margin, and an unresolved margin at a resource cap.
8. **Reusable admission.** An immutable admitted synthesis target owns the prepared polynomial, interpretation, and established gap. Reuse it when the gap covers the requested margin. Constructor evidence is reusable only when it covers the actual stored polynomial, including relevant rounding; exact-arithmetic or sampled statements do not automatically do so.
9. **Deterministic refinement.** Use bounded logical-work and byte estimates to decide whether tightening an already sufficient bound can reduce total admission-plus-completion work. Do not use timing-based autotuning within a solve. Concrete thresholds are implementation choices to be evaluated by the accepted experiments.
10. **Evidence ownership.** Establish requested retention ownership and budget before each producer. Preserve committed artifacts through later failures by transferring or sharing existing immutable ownership. Do not allocate large snapshots or reconstruct polynomials during failure publication. Essential stage, cause, and relevant stopping/resource facts remain available without extensive history.
11. **Evidence scope and availability.** A completed artifact retains only its original mathematical scope. Separate preparation from successful admission, completed output from unfinished state, and planned resource bounds from optional measured final telemetry. Represent absence explicitly rather than using zero as an unavailable measurement.
12. **Inverse failure preservation.** Planning, placement, submission, inverse-body, and recoverable infrastructure failures retain all completed requested upstream source, normalized target, admission, and Weiss evidence. Include the admitted inverse plan only when available. Preserve deterministic indexed failure selection and original causes across supported executors.
13. **Analysis and numerical results.** Optional analysis has its own outcome and cannot erase a completed numerical result. Explicit certified acceptance fails if its requirement is not established while retaining computed output. Generalized certificates remain reflection-scoped for this release; they do not certify lowered controls or arbitrary final matrix action.
14. **Approximation comparison.** Compare analytic inverse, sign/window, spectral-filter and Chebyshev/Bessel Hamiltonian constructors; adaptive Chebyshev interpolation; constrained minimax; and a barycentric Remez improvement against existing Remez. Select shipping methods using accuracy, normalization, degree, application cost, construction/synthesis time, and workspace. The comparison is committed scope; a particular winner or solver dependency is not preselected.
15. **Approximation interpretation.** Preserve the fitting set, physical-variable mapping, parity where applicable, basis, coefficient interpretation, normalization, and strict-slack policy. A real-interval Chebyshev series and the analytic unit-circle polynomial with the same coefficients are different functions. Avoid ill-conditioned high-degree basis conversion merely to unify interfaces; retain stable representations and evaluation.
16. **Accuracy objectives.** Use worst-case error over the promised spectral set as the common comparison objective. Explicitly name inverse absolute error, scaled-output error, and residual error. Weighted or spectrum-dependent objectives are separately selected alternatives. Account for normalization and slack when interpreting error and application success probability.
17. **Approximation request modes.** Support fixed-degree construction and tolerance-driven construction with degree, logical-work, and memory limits. A tolerance-driven request accepts the first degree meeting its declared acceptance criterion, with no minimal-degree guarantee. Approximation tolerance, optimizer convergence tolerance, and contractivity margin are separate. A numerical acceptance criterion must not be described as a certified uniform bound.
18. **Approximation nonconvergence.** Return typed nonconvergence and, when requested, the last fully formed candidate with its available error information. Permit explicit caller resubmission through ordinary admission. Best-so-far retention is optional if it requires extra storage; candidate availability is not a claim that the requested tolerance was met.
19. **Explicit retries.** Execute the selected method once by default. An explicitly selected, statically dispatched composite strategy may retry a different method or higher precision under one shared budget. Report the producing method and precision. Retries cannot silently weaken accuracy or the required margin.
20. **C++ design.** Use C++23 concepts, constrained templates, RAII ownership, and functional/declarative composition. Prefer suitable STL and range-v3 algorithms and the project's established fmt, spdlog, HPX, Boost.Mp11, Boost.Hana, constexpr and metaprogramming facilities. Keep numerical callable, algorithm, executor and observer types concrete. Keep ordinary tolerances, degrees and budgets as runtime values; control template growth. Preserve established optional/expected error paths and Eigen lifetime/aliasing discipline.
21. **Inverse numerical kernels.** Share singleton factorization, midpoint crop/shift, and output composition between sequenced and scheduled execution. Keep recursive dependencies, gamma-only root omissions, scheduling, and workspace leases with their execution paths. Do not parallelize dependent inverse-recursion branches as though they were independent.
22. **Graph publication.** Share the lifecycle that records the outcome, drains submitted work, finishes observation and required resource release, then publishes readiness. Preserve component-specific error projection and release actions. Do not invent recoverable statuses for observer or final promise operations whose existing internal contracts prohibit recovery.
23. **HPX 2.0.** Upgrade development packaging, dependency discovery, capability checks, installed-consumer requirements, and documentation consistently, including the required stdexec dependency. Preserve caller-owned runtime lifetime, typed errors, numerical ordering, directed-rounding scopes and resource ownership. Initially validate existing future/executor behavior, then measure bulk submission, task-size chunking and selective sender composition. Public API compatibility does not prohibit a justified improvement; feature adoption requires evidence.
24. **Build-memory experiment.** Compare PCH off/on using matched compiler, standard library, flags, configuration and job counts. Measure whole-build peak memory and build time, distinguishing them from single-compilation RSS. Select PCH contents and enablement from measured benefit against the compilation-memory goal. Do not assume that PCH reduces RAM.
25. **Benchmark provenance.** Share common build/generator and input identity handling at existing meaningful launch/resume checkpoints. Keep timing and RSS measurement/publication behavior distinct and provenance work outside measured numerical execution. No extra kernel rechecks are introduced for this consolidation.
26. **Release and API integration.** Public API breaks are permitted when they improve design and receive an explicit migration explanation. Preserve established architectural boundaries and installed-consumer contracts; do not expose production-private symbols or build-tree driver/IO targets as installed API. Keep dependency revisions coherent, use matching compiler/runtime/backend configurations, and preserve unrelated working-tree changes.
27. **Scope management.** Correctness corrections are release prerequisites. Optional consolidation and feature adoption require demonstrated design or measured benefit. Historical branches provide provenance for individual ideas, not authority to import unrelated changes wholesale. New default approximators, exact public type names, and implementation thresholds are resolved by implementation and experiments rather than another policy interview.

## Testing Decisions

1. **Test observable contracts.** Prefer supported public behavior and independent numerical references over implementation mirroring. Public type-trait checks are appropriate for the promised immutability/value semantics. Do not add checks to production hot paths merely to support testing.
2. **Use the agreed seams.** Use public `run_qsp` for ordinary synthesis, mathematical rejection, and resource failures; public circuit factories/freezing and QuEST preparation/execution for action; CLI/driver interfaces for solve behavior; installed-consumer fixtures for package contracts; and existing campaign interfaces for provenance. Private graph seams are reserved for otherwise unforceable asynchronous, placement or allocation failures. These seams were settled during the design interview and do not require another interview.
3. **Circuit immutability.** Reproduce retained-payload mutation with identity versus Pauli X action through supported public headers and execution. Check that descriptor mutation/destructive movement is unavailable, safe copies preserve admitted content, and both source and destination shared expressions freeze and execute after move construction and assignment. Reuse existing content-identity, circuit-core, executor and installed-core consumer coverage.
4. **Laurent FFT regression.** Test a unit coefficient at the minimum signed exponent on a 32,768-point roots-of-unity grid, the half-grid alternating-sign case, positive/negative offsets, wraparound and alias folding with grids shorter than stored support. Compare FFTW and PocketFFT where configured, and rerun relevant completion tests. The historical probe's approximately 5.26e-7 drift is a reproduction target, not an acceptable tolerance.
5. **Solve and arithmetic corrections.** Test invalid even and degree-zero explicit reciprocal responses while retaining valid odd solve and even embedded behavior. Test extreme physical scales and representable subnormal output. Check PSD roots on small positive eigenvalues, the admitted negative endpoint and values below it. Check unrepresentable normalization products and representable robustness terms whose naive intermediates underflow. Include ordinary values and exact zero.
6. **Phase action.** Test large finite angles such as 1e20 against independent trigonometric/action references, including convention corrections, conjugate responses and controlled generalized rotations. Passing unitarity alone is insufficient to establish the intended action. Preserve existing ordinary-angle oracle behavior.
7. **Materialized support.** Extend the delayed Laurent regression where one coefficient at offset 32 needs 33 dense entries. Test exact-cap acceptance, one-under rejection, and independent coefficient/byte/logical-work limits. Assert the typed cause and requested/available quantities through public requests.
8. **Contractivity.** Cover cheap-bound admission, a contractive target with an inconclusive coefficient bound, proven violation, insufficient established margin, and resource-limited unresolved refinement. Run both supported executors with additional response analysis disabled. Test reuse of sufficient admitted targets without recomputation and rejection of reuse for an uncovered requested margin.
9. **Inverse planning after completion.** Use a small nonzero contractive request, including the established 0.25 times first-Chebyshev-polynomial example, with a positive inverse resident-byte limit of one. Assert the inverse stage and resource cause, preserved source/target/gap/Weiss evidence, and absence of an admitted plan or final measurements. Exercise phase and generalized-control routes under sequenced and scheduled execution.
10. **Late inverse failures.** Extend existing private graph lifecycle, dataflow and fault seams for placement, workspace/submission, task-body and recoverable infrastructure failures. Assert committed evidence survives, sibling completion orders select the same deterministic cause, and readiness follows drainage and required release. Do not manufacture enormous allocations or broaden public executor interfaces merely to induce faults.
11. **Lowering and optional analysis.** Reuse existing public lowering workspace and independent certificate-work cap tests. Verify retained reflection/upstream artifacts on lowering failure. Verify numerical output remains available after optional analysis failure, and explicitly certified acceptance reports unmet requirements while preserving that output. Keep generalized certificate scope reflection-only.
12. **Retention and telemetry.** Test retention admission before production and preservation of earlier commits after later retention failure. Use controlled allocation seams where necessary. Distinguish absent final telemetry from zero-valued measurements and plans from measurements. Verify ownership behavior through observable retained values and bounded test instrumentation rather than large failure-time snapshots.
13. **Approximation requests.** Test fixed-degree and tolerance-driven requests separately, including their different termination meanings, maximum degree/work/memory, last-complete-candidate retention, explicit downstream use, optional best-so-far storage, and explicit method/precision retry budgets. Ensure no result claims a certified bound based only on sampled or heuristic resolution.
14. **Workload comparison.** Cover inverse spectral gaps and normalization, sign transition boundaries, bands near interval endpoints, isolated-eigenstate unit peaks, and zero/negative/increasing effective Hamiltonian times. Test polynomial conventions/parity and composed action against independent small-matrix references. Do not request uniform approximation across a true discontinuity.
15. **Fair numerical experiments.** Compare at matched application accuracy and declared normalization, recording target evaluations, degree, precision, admitted gap, construction/admission/completion/inverse work, peak workspace and application query/postselection costs. Run optional high-accuracy validation separately from timed fast-path measurements. Literature complexity and timings are hypotheses or provenance until reproduced for this project.
16. **HPX and build validation.** Compile/link/run the HPX 2.0 capability probe and installed consumers, then test the same numerical and failure contracts under both executors. Use fresh build configurations when compiler, standard library or QuEST variant changes. Test both backend-neutral and QuEST-enabled configurations. Measure PCH with controlled whole-build memory and time experiments; do not widen unrelated test matrices.
17. **Provenance and packaging.** Reuse existing fake-harness campaign fixtures to test preflight rejection, resume and input/build drift while preserving timing-row and RSS-sidecar publication rules. Correct the platform-specific provenance fixture. Verify public headers, installed consumers/data, documentation and figures; run maintainer QSP oracle and inverse-catalog checks separately. Exercise MPI/GPU only on matching hardware and variants, and record gaps honestly.
18. **Completion evidence.** Reproduce each correctness defect before its focused correction and rerun its relevant existing targets. Publish dated, reproducible timing/RSS evidence after correctness validation. Successful documentation checks or isolated probes do not substitute for numerical, package, hardware or performance validation.

## Out of Scope

- Treating scientific users as adversaries, introducing cybersecurity checks, or enabling redundant numerical rechecks in the default hot path.
- Making additional response analysis, certification, tracing, or extensive iteration history mandatory for ordinary numerical success.
- Removing mandatory contractivity admission or claiming that a sampled polynomial maximum proves the required global bound.
- Claiming end-to-end generalized-control or final-circuit certification from a reflection certificate.
- Promising a universally optimal approximation algorithm, the minimum possible acceptable degree, guaranteed convergence for every numerical optimizer, or a uniform-error proof for an arbitrary point callable from samples alone.
- Implementing a rational quantum transform within the polynomial approximation work. Rational methods remain a separately costed research/comparison direction with their own operator and denominator conditions.
- Adding stochastic/channel QSVT, unrelated algorithm families, a wholesale C++ modules rewrite, or a wholesale HPX sender rewrite without a separate demonstrated need.
- Automatically retrying algorithms or precision, silently changing targets, or relaxing accuracy/contractivity requirements without an explicitly selected policy.
- Publishing source-private internals or build-tree integration targets as installed API, or renaming package targets/layout without a specific justified compatibility task.
- Claiming PCH memory savings, HPX speedups, GPU/MPI coverage, or public-release readiness without the corresponding measurements and tests.
- Implementing the production changes as part of generating this specification.

## Further Notes

This is an umbrella release specification synthesized from the completed
design interview through Q28. It can be implemented as independently
reviewable corrections, contract changes, migration work and experiments
while preserving the acceptance criteria above. No additional triage is
required before applying the intended `ready-for-agent` label.

Production code and tests define implemented behavior; the active manual
defines supported theory and workflows; primary papers support mathematical
claims; historical plans and branches provide provenance. The accepted fast
numerical default supersedes the historical recommendation to retain mandatory
certification, while the narrow correctness corrections remain independently
applicable.

The literature comparison includes:

- [Matrix inversion polynomials for the quantum singular value transformation](https://arxiv.org/abs/2507.15537).
- [Nearly optimal polynomial approximations for the quantum singular value transform](https://arxiv.org/abs/2607.12190).
- [Optimal polynomial based quantum eigenstate filtering with application to solving quantum linear systems](https://doi.org/10.22331/q-2020-11-11-361).
- [Improved constant factors for qubitized Hamiltonian simulation](https://arxiv.org/abs/2608.02734).
- [Constrained minimax approximation for quantum signal processing](https://doi.org/10.48550/arXiv.2608.30937).
- [The barycentric-Remez algorithm for best polynomial approximation in the Chebyshev sense](https://doi.org/10.1007/s10543-009-0240-1).
- [Inverse nonlinear fast Fourier transform on SU(2) with applications to quantum signal processing](https://doi.org/10.48550/arXiv.2505.12615).

The recent approximation preprints are candidates to assess, not guarantees
of finite-precision behavior or project performance. In particular, an
exact-arithmetic counterexample disproves the reciprocal paper's printed
equispaced-algebraic-grid norming claim. The cited trigonometric argument
requires the corresponding angular/Chebyshev grid. This affects that stated
normalization certificate, not the reciprocal approximation theorem.

Research and design-document checks have been performed; the production
corrections, new numerical regressions, HPX migration, and performance/PCH
experiments are not complete. Existing Beads task `quest-qsvt-nzx` tracks
documentation SVG reproducibility: the setup workflow's pinned check on
2026-11-11 reported 17 stale SVGs. That supersedes the earlier unpinned
tool-version obstacle as the current recorded figure-verification issue.
Reuse that task rather than create a duplicate. Figure verification and any
hardware/runtime coverage gaps must be reported rather than counted as
passing release evidence.
