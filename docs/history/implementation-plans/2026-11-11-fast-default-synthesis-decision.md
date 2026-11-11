# Release design: correctness, evidence, and fast numerical defaults

Design policy accepted through Q28 in the release-design discussion on
2026-11-11. Concrete API names, implementation layout, and the outcomes of
the accepted experiments remain implementation work. This record describes
the intended design, not shipped behavior or completed release validation.

QuEST-QSVT serves scientific simulation on HPC systems. Mathematical
correctness, software quality, robustness, and performance govern the design.
The default execution path should perform the checks needed by its numerical
algorithm and public preconditions; additional error analysis and diagnostics
should require explicit opt-in. Mathematical error analysis must not be
framed as protection against adversarial users.

This supersedes the earlier interview recommendation to preserve mandatory
certification as the release default. The current implementation still uses
certified synthesis, as described in the
[active synthesis guide](../../guides/qsp_synthesis.md). Changing the default
and its success/evidence contract is a deliberate API change, separate from
the Laurent FFT correctness patch.

The follow-up discussion retains the numerical stopping computation required
by the iterative factorization while making additional post-synthesis response
comparisons opt-in. Extensive intermediate retention is also opt-in; essential
typed failure and stopping/resource information remains available. Preserving
evidence that was actually produced must not silently enable additional
analysis merely to populate an error.

The user explicitly distinguished contractivity from optional analysis: it is
a core method assumption. The proposed caller-precondition-only default was
not accepted. Q11 was subsequently accepted: establish the required margin
using a cheap rigorous coefficient bound first, followed by bounded adaptive
refinement when necessary. Numerical synthesis and contractivity admission
have a different role from optional final response-error analysis. The
implementation currently checks an outward lower bound on the gap against the
completion tolerance, as described in
[contractivity and completion](../../theory/polynomial_approximation_and_synthesis.md#contractivity-and-completion).

The accepted admission direction distinguishes proven noncontractivity from an
unresolved margin at a resource cap. A coefficient upper bound above one is
inconclusive. Weiss uses the admitted gap to size its initial grid, so an
overly conservative bound can increase downstream work even when it proves
admissibility. Assess admission plus factorization cost, with further
refinement allowed when it reduces downstream work. Detailed refinement
heuristics are implementation choices constrained by Q23's deterministic
policy; Q16 accepted a reusable admitted target.

The primary method assumes a global circle margin; see
[Ni, Sarkar, Ying, and Lin, section 2.3](https://arxiv.org/html/2505.12615v1#S2.SS3).
Proposed public tests distinguish cheap-bound admission, adaptive admission for
a contractive target with an inconclusive coefficient bound, proven violation,
and unresolved margin at a resource cap. Run them through `run_qsp` under both
executors, with extra response analysis disabled. No new numerical regression
has been implemented or run during this design discussion.

Inspection of `develop` at `4fc3598` found mandatory certified admission and
direct response certification, plus `collect_fast_diagnostic = true` in
`PipelineOptions`. Historical `c0d0bb8` introduces a numerical polynomial route
but rejects function requests with that numerical policy. That branch is
design evidence, not a complete implementation of this decision.

## HPX migration direction

The user requested upgrading to HPX 2.0 and using relevant new features, and
accepted Q12's staged migration and measured feature trials. This is a
release-design requirement; the checkout still discovers HPX 1.11. Migration
must cover the development package, installed-consumer
dependency contract, and execution capability probe. Feature adoption must
preserve numerical ordering, floating-point scopes, typed failures, resource
ownership, and caller-owned runtime lifetime. No dependency pins or production
execution code have been changed in this discussion.

The [HPX 2.0 migration research](../dated-audits/2026-11-11-hpx-2-migration-research.md)
verifies the release and required stdexec dependency. It identifies bulk
submission, task-size-based chunking, and selective sender composition as
candidates for measured adoption. The existing public executor/future
interface is a starting point, not a compatibility requirement.

## Public interface freedom

The user explicitly permits breaking the public API where that improves the
design. Existing names, result variants, and compatibility adapters therefore
do not constrain the next design round. A break needs a concrete design benefit
and an explicit migration explanation; this permission is not an instruction
to rewrite otherwise suitable interfaces.

## Static dispatch

The user prefers static dispatch and static polymorphism as the general rule.
Preserve concrete numerical callable, algorithm, executor, and observer types;
prefer concepts and constrained templates to virtual interfaces or erased
callbacks for numerical execution. Runtime selections at a CLI or configuration
entry point may dispatch once into a concrete implementation. Ordinary degree,
tolerance, and resource-budget values remain runtime data. Variants used to
represent alternative error causes do not imply erased numerical execution.

Control template growth by sharing numerical implementations and keeping
configuration values out of template parameters unless they alter the type
contract or provide a measured benefit. PCH remains a measured build experiment,
not a substitute for controlling template-instantiation cost.

## Accepted interface and ownership decisions

The user accepted the Q13-Q21 recommendations, with the static-dispatch
preference above:

| Question | Accepted direction |
| --- | --- |
| Q13 | Route-specific result types and separately scoped certificate objects; heterogeneous variants belong at selection boundaries. |
| Q14 | Optional analysis reports its own failure without discarding the numerical result. Explicit certified acceptance fails when its requirement is not established, retaining any computed result. |
| Q15 | Compose explicit function approximation with polynomial synthesis, retaining a convenience operation. Existing certified Remez remains selectable; selecting a new numerical default awaits the accepted comparison. |
| Q16 | Expose a reusable immutable admitted target owning the prepared polynomial, its interpretation, and established gap. Reuse requires that gap to cover the requested margin. |
| Q17 | Bound retained evidence, establish retention ownership before each producing stage, and preserve committed artifacts when a later stage or retention admission fails. Avoid large allocations during failure publication. |
| Q18 | Keep generalized-control certification explicitly reflection-only in this release. Exported matrix-product response certification is a separate future feature. |
| Q19 | Share inverse-NLFT numerical operations while leaving execution order and workspace ownership with each execution path. |
| Q20 | Share graph-result publication after drainage; retain component-specific numerical error mapping and resource-release actions. Validate against HPX 2.0 before further scheduling changes. |
| Q21 | Share campaign input/build provenance at existing meaningful checkpoints, preserving runner-specific publication behavior and excluding this work from measured numerical execution. |

## Approximation research and deterministic refinement

The user accepted Q23: use deterministic logical-work and byte estimates with
bounded refinement to decide whether tightening an already sufficient
contractivity bound is worthwhile. Keep timing-based autotuning outside a
solve. This preserves reproducible decision paths across executor choices
while leaving measured tuning to the benchmark workflow.

The user accepted the revised Q22: compare new application-specific
constructors, adaptive Chebyshev interpolation, and constrained minimax with
the existing Remez implementation. Include barycentric Remez as a targeted
improvement candidate. The first workload families are **inverses, sign,
spectral filters, and Hamiltonian simulation**. Choose what ships using
measured accuracy, construction/synthesis time, and memory. Rational
approximation remains a separately costed research direction because an
executable rational transform needs a different construction. Acceptance of
this comparison does not select a particular new algorithm or dependency.

The user also accepted Q24: worst-case error over the promised spectral set
is the common comparison objective. Explicitly distinguish inverse absolute
error, scaled-output error, and residual error. Weighted or spectrum-dependent
objectives are named alternatives. Compare polynomial degree together with
normalization and application cost.

Q25 is accepted: normalization and strict-slack policy are explicit in the
approximation request and its result. Account for scaling when reporting
approximation accuracy and application success probability. Establish the
method's required margin for the actual stored polynomial, reusing sufficient
existing evidence. This does not enable optional response analysis by default.

The [approximation comparison](../dated-audits/2026-11-11-approximation-algorithm-research.md),
[local-paper review](../dated-audits/2026-11-11-local-qsvt-literature.md)
and [general approximation review](../dated-audits/2026-11-11-general-approximation-literature.md)
identify analytic constructors, Chebyshev interpolation, barycentric Remez,
and globally constrained approximation as candidates. Mandatory admission must apply
to the actual synthesis target and domain; evidence already sufficient for
that exact immutable target can be reused. Optional error analysis must not
become a required second reconstruction or repeated admission check.

Compare normalization, application accuracy, construction and synthesis work,
and workspace alongside polynomial degree. Approximation on a promised
spectral set does not establish the norm on the entire synthesis domain.
Generalized lifts also require distinguishing the real-interval Chebyshev
polynomial from the analytic polynomial on the unit circle.

The user accepted Q26: expose distinct fixed-degree and tolerance-driven
approximation requests. Fixed-degree construction does not imply that the
application's requested accuracy can be reached at that degree. Tolerance-driven
construction accepts the first degree meeting its declared acceptance
criterion within degree, logical-work and memory limits; it does not promise
the smallest possible degree. Approximation tolerance, optimizer convergence
tolerance, and contractivity margin are separate quantities. A numerical
acceptance criterion must not be reported as a certified uniform bound.

Q27 is accepted: budget exhaustion returns typed nonconvergence and, when
retention was requested, the last fully formed candidate with its available
error information. A caller may explicitly submit that candidate for synthesis
through normal contractivity admission. Best-so-far retention is optional when
it needs additional storage. Preserve existing ownership rather than
reconstructing or copying large artifacts during failure handling.

Q28 is accepted: the default executes the selected method once. An explicitly
selected, statically dispatched strategy may retry another method or higher
precision under one shared budget. Record the method and precision that
produced the result. Retrying cannot silently relax the requested accuracy
or contractivity margin.

Exact public names and implementation layouts have not been selected;
selection of a new default approximator awaits the comparison.

## Release correctness and evidence requirements

The [development correction plan](../dated-audits/2026-11-11-development-plan-review.md)
records the source findings and focused regressions. Its correctness work is
required before release, including:

- Immutable factory-admitted payload descriptors, preserving safe copies and
  per-admission evidence; a separate correction gives `SharedExpr` copy-like
  moves so both source and destination remain usable.
- The narrow Laurent FFT exponent/residue correction from `b4e3fa8`, tested
  independently of synthesis-default and FFTW-discovery changes.
- Classic reciprocal-solve degree admission and range-safe physical-solution
  reconstruction.
- PSD square-root endpoint handling and range-safe guarantee arithmetic.
- Large-angle phase/gauge composition and generalized rotation action.
- Route-specific materialized-support admission and preservation of completed
  requested evidence through QSP failures.
- The provenance fixture correction, coherent dependency revisions, supported
  configuration/consumer/documentation/oracle validation, and reproducible
  timing/RSS release evidence on the environments actually exercised.

The historical audit's certified-default suggestion is superseded by this
separately accepted fast-default design. Its narrow correctness corrections
remain applicable. Do not import an experimental branch wholesale: the
Laurent patch and numerical-policy change have distinct contracts and tests.
Preserve unrelated working-tree dependency edits while preparing coherent
dependency changes.

Preparation must admit the support that the selected route will actually
materialize. Derive its representable coefficient count, bytes, and logical
work together before allocation, and use those admitted sizes when allocating.
Failures identify the exhausted resource with requested and available counts
in matching units. The delayed Laurent example needs 33 dense entries for one
coefficient at offset 32; a coefficient cap of 32 must not masquerade as a
workspace-byte failure.

The [failure and regression matrix](2026-11-11-release-failure-contract.md)
makes the accepted evidence contract concrete. Completed requested source,
target and Weiss evidence survives inverse planning, placement, submission,
body and infrastructure failures; attach an admitted plan only when available.
Plan information is distinct from optional final measured telemetry. The
shared publication lifecycle drains submitted work and completes observation
and required resource release before readiness, preserving deterministic error
selection and component-specific error mapping.

## Experiments and remaining implementation work

The PCH direction remains a measured experiment with **whole-build peak
memory** as an acceptance criterion, alongside build-time measurements. Use
matched compiler/options and job counts and distinguish single-translation-unit
RSS from concurrent build memory. No build-time or RAM improvement has been
established. Choosing PCH contents and enabling it depends on those results.

Likewise, selecting an approximation default and adopting individual HPX 2.0
features require the accepted correctness, time and memory comparisons.
Exact helper boundaries, type names, task thresholds and deterministic
refinement increments do not require another policy interview. Numerical
claims must remain scoped to the evidence actually obtained.

Circuit immutability, correct Laurent exponent handling, and stable arithmetic
remain correctness requirements under either synthesis policy. Public results
must distinguish numerical observations from certified bounds; disabling
additional analysis cannot preserve a guarantee that depends on it.
