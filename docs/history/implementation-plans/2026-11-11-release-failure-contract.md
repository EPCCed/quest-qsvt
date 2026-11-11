# Release failure contract and regression matrix

Design status: accepted direction from the 2026-11-11 release interview,
consolidated after Q28. This expands the
[release design](2026-11-11-fast-default-synthesis-decision.md); it is not a
claim that the implementation or proposed regressions are complete. Source
observations refer to `develop` at `4fc3598`.

## Common rule

A later failure does not invalidate a completed upstream artifact within its
stated mathematical scope. Preserve artifacts whose retention was requested
and admitted, without enabling additional analysis to populate an error.
Every result still provides the essential typed stage/cause and relevant
stopping/resource facts. Extensive iteration history remains opt-in.

Establish retention ownership and budget before the producing stage runs.
Once committed, an artifact survives subsequent stage or retention-admission
failure. Failure publication moves or shares already owned immutable data;
it must not depend on reconstructing or copying large polynomials. A last
fully formed approximation candidate is usable evidence, but does not claim
convergence, contractivity, or completion of later stages.

Distinguish:

- A completed polynomial or report from an unfinished numerical state.
- A prepared target from an admitted target with a sufficient established gap.
- A planned resource bound from a measured high-water mark.
- An absent measurement from a measured value of zero.
- Numerical success from optional analysis success and explicit certified
  acceptance.

## Failure matrix

All retained artifacts below are subject to the caller's declared retention
policy. Existing evidence keeps its original scope and association with its
exact polynomial; no row promotes a partial result into a certificate.

| Failure boundary | Preserve | Public regression or controlled seam |
| --- | --- | --- |
| Approximation budget or convergence limit | Last fully formed candidate and available error information when requested; method, precision, termination cause and relevant resource facts | Fixed-degree and tolerance-driven cap cases. Explicit resubmission of a candidate must pass ordinary admission. Best-so-far retention is separately selected when it needs extra storage. |
| Preparation/materialized-support rejection | Previously completed source/approximation evidence; typed count, byte or logical-work cause; no claim of a successfully materialized target | Delayed Laurent support: exact-cap acceptance, one-under rejection, and independent count/byte/work caps through `run_qsp`. |
| Contractivity violation or unresolved margin | Exact prepared target and any completed bound report; distinguish proven violation from insufficient established margin/resource exhaustion | Noncontractive target, inconclusive coefficient bound requiring refinement, and capped refinement. No admitted-target claim on failure. |
| Completion rejection or nonconvergence | Admitted target and completed stopping/resource evidence; optional completed intermediate reports within their scope | Independent completion work/grid/iteration limits through public requests. Do not fabricate a completed Weiss factor. |
| Inverse plan rejection after successful completion | Source, exact target, admitted gap and completed Weiss evidence | Small nonzero contractive target with positive `nlft.max_resident_bytes = 1`; zero is an invalid configuration. No admitted inverse plan or final telemetry. |
| Inverse placement rejection after successful planning | All preceding artifacts and the admitted plan summary | Private placement seam for an invalid placement range. Do not force astronomical public allocations to simulate it. |
| Inverse setup or submission failure | All committed artifacts and available plan; no unmeasured final telemetry | Controlled workspace/allocation/submission seam. Drain any already submitted work before publication. |
| Inverse task-body or recoverable infrastructure failure | Same completed upstream evidence; deterministic original indexed cause; final telemetry only if actually captured | Private graph fault seams with multiple sibling completion orders; compare the supported executors where the trigger permits. |
| Phase/control lowering rejection | Completed reflection result and upstream evidence; no lowered result when lowering did not complete | Natural public lowering workspace cap. Preserve any separately completed certificate only within its actual scope. |
| Optional response analysis failure | Completed numerical result plus the analysis failure | Independent analysis work cap. Explicit certified acceptance may fail while retaining the numerical result. |
| Retention budget or allocation failure | All earlier committed artifacts and the typed retention failure | Retention cap before a producer, plus a private allocation seam where necessary. Do not run a producing stage whose requested retention ownership was not established. |

## Public inverse-NLFT regression

Use the audit's `0.25*T1` phase request and set the positive inverse resident
cap to one byte. Require failure at inverse NLFT after successful completion,
then assert:

1. The typed cause identifies inverse resident-resource rejection, with the
   original stage/location rather than a generic completion failure.
2. Requested source, normalized target, established gap and completed Weiss
   evidence are retained and correspond to the request.
3. No admitted inverse plan or final measured telemetry is manufactured when
   planning did not succeed.
4. Sequenced and scheduled execution agree on the failure and evidence scope.

At the inspected revision the existing public mapping is `inverse_nlft`,
index zero, `resource_limit`, with `nlft::Error::ResourceLimit` as its cause.
API spelling may change under the accepted design; the semantic assertions
remain. Repeat the retention contract for the generalized-control route using
a small contractive request. These proposed inverse-cap regressions have not
yet been run.

Current plan, placement and submission branches omit completed evidence, while
the inverse body mapper retains preparation evidence and loses the completed
Weiss report. Infrastructure conversion also omits partial evidence. Current
failure helpers allocate and copy reports; they do not satisfy the newly
accepted ownership-before-production rule. See the
[inverse pipeline stage](../../../src/qsp_tools/solvers/include/detail/qsp_pipeline_graph.hpp)
and [public evidence types](../../../src/qsp_tools/solvers/include/detail/qsp_pipeline.hpp).

## Test boundaries and publication

Exercise ordinary resource and mathematical failures through public
`run_qsp` under sequenced and scheduled execution. Current public executor
constraints admit those concrete executor types; an invented fault executor
cannot simply be passed to the public API. Use existing private graph seams
for otherwise unforceable placement, submission and asynchronous failures.
Keep those seams source-private.

Relevant existing tests and targets:

| Evidence | Existing location |
| --- | --- |
| Preparation counts and resources | [request validation](../../../test/qsp_tools/solvers/request_validation_resource_tests.cpp) |
| Contractivity outcomes | [structure tests](../../../test/qsp_tools/solvers/contractivity_structure_tests.cpp) and [norm/resource tests](../../../test/qsp_tools/solvers/lowering_norm_resource_tests.cpp) |
| Approximation failure evidence | [Remez request tests](../../../test/qsp_tools/solvers/remez_request_evidence_tests.cpp) |
| Lowering resource failure with upstream artifacts | [lowering tests](../../../test/qsp_tools/solvers/lowering_norm_resource_tests.cpp) |
| Independent response-analysis cap | [numerical evidence tests](../../../test/qsp_tools/pipeline/numerical_evidence_tests.cpp) |
| Drainage and root-future translation | [graph lifecycle tests](../../../test/qsp_tools/pipeline/graph_lifecycle_observer_tests.cpp) |
| Deterministic failure selection after sibling completion | [dataflow tests](../../../test/qsp_tools/graph/dataflow_tests.cpp) |

Build/test through `unit_tests_qsp_solvers`, `unit_tests_qsp_pipeline`, and
`unit_tests_qsp_graph_execution`; use configured preset paths under
`out/build/<preset>/test/qsp_tools/`. Existing tests demonstrate available
seams, not that the new contracts already pass.

The shared graph lifecycle records the outcome, drains submitted work,
finishes observation and required resource release, then publishes readiness.
Keep domain-specific error mapping and lease-release actions explicit.
Final telemetry is optional unless actually captured by that lifecycle.

Do not invent a recoverable observer or promise-publication failure. At this
revision public submission uses `NoopObserver`, internal observer operations
are required to be `noexcept`, and specified instrumentation-rounding or final
promise-publication contract violations terminate. Ordinary recoverable graph
failures and exceptional root-future translation have separate tested paths.
This design adds no public failure outcome for an internal operation whose
contract prohibits recovery.

## Verification status

This document consolidates source inspection and accepted design decisions.
It introduces no production code, fault injector or numerical regression.
Implementation must reproduce the original failures, apply focused changes,
and run the named public and private-boundary checks before claiming the
contract is implemented. Additional response/error analysis used by tests or
benchmarks remains optional in production.
