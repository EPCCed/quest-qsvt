# QSP synthesis

The QSP layer turns an admitted polynomial into either a classic tagged `Wx`
phase sequence or explicit generalized two-by-two control gates. It is
backend-neutral: synthesis does not initialize QuEST and can be used in a
core-only build.

## Choose and own a request

The 0.4 API makes the requested endpoint part of an owned request value.
`make_polynomial_phase_request()` selects classic tagged
`WxSymmetricPhases`, `make_polynomial_control_request()` selects explicit
generalized controls, and `make_function_phase_request()` adds a statically
typed Remez approximation stage before classic synthesis. The factories reject
invalid policy, domain, degree, empty data, and non-finite data before a graph
is submitted.

Pass a successful request and a concrete supported HPX executor to `run_qsp()`
for a joined result, or to `submit_qsp()` for an `hpx::future`. A phase request
returns `PhaseSynthesisResult<Real>` and a control request returns
`ControlSynthesisResult<Real>`, each inside `std::expected` with
`PipelineFailure<Real>`. There is no phase/control value variant inside the
numerical graph.

The default performs contractivity admission, Weiss residual stopping, inverse
NLFT, and phase or control lowering. Additional response certificates and fast
reconstruction diagnostics are disabled. Numerical convergence establishes no
final response-error bound. A successful result's `numerical` handle owns either
`numerical->phases` or `numerical->controls`, together with compact `facts` for
admission, completion, inverse planning and available final telemetry.

The phase value carries the `WxSymmetricPhases` convention; transform
construction does not accept a bare vector of angles. Its projection bound
begins after ordinary conversion to Chebyshev form. An explicitly requested
`PhaseResponseCertificate` covers the exported phase response against that
converted target, and owns the exact target/output association. It does not
certify basis-conversion error. An original-source total is a separately selected
certificate and can be formed only where source, projection and phase bounds
have compatible established scopes.

The control value owns explicit unitary matrices. An optional
`ReflectionResponseCertificate` ends at the normalized Laurent target and recovered
reflection coefficients, before `atan`, `arg`, trigonometric evaluation and
matrix lowering. It does not certify the returned matrices. `ControlAnalysis`
has no exported phase/control response certificate. The last control already
contains the fixed right multiplication that places the target polynomial in
the upper-left block used by the generalized transform.

Select `options.analysis.phase_certificate`,
`options.analysis.reflection_certificate`,
`options.analysis.phase_total_certificate`, or
`options.analysis.fast_diagnostic` explicitly. Each analysis has an independent
outcome: an absent optional means unrequested, a value means completed, and an
error means selected but unavailable, including failure before its producer
starts. A work-cap failure in optional analysis
preserves numerical success and the numerical owner. Certificate production
retains an established bound even if an application would reject its magnitude.
`require_certified(result, PhaseRequirements<Real>{...})` or the control
`ReflectionRequirements<Real>` overload performs acceptance without rerunning
synthesis or analysis. Rejection owns the supplied completed result. A phase
requirement cannot be applied to a control result.

The mathematical contract and phase-lowering details are covered in
[polynomial approximation and synthesis](../theory/polynomial_approximation_and_synthesis.md)
and [QSP conventions](../theory/qsp_conventions.md).

## Admit and reuse an exact target

`admit_qsp(executor, polynomial_request)` prepares the selected phase or control
interpretation and returns `std::expected<AdmittedSynthesisTarget<Real>,
PipelineFailure<Real>>`. It stops before Weiss completion, inverse NLFT,
response analysis, and lowering. This operation needs no response certificate.
Ordinary `run_qsp()` uses the same admission before proceeding to synthesis.

The immutable admitted value shares ownership of its `source()`, exact
`polynomial()`, and completed `norm_enclosure()`. Its `route()` identifies the
phase lift or analytic-control interpretation; the enclosure states the closed
unit disc through `center()` and `radius()`. Copies and moves preserve those
owners. The original support shift and projection bound remain available.
The gap concerns the stored prepared polynomial, including conversion and
rounding already performed; it does not certify error relative to another
basis representation or the source function.

Admission first tries a rigorous coefficient bound with no adaptive work.
An inconclusive bound triggers deterministic refinement within `options.norm`.
Refinement stops once the requested margin is established, or returns a typed
failure. No elapsed-time measurement selects the refinement policy.
`required_contractivity_margin` is a positive gap requirement, independent of
`completion_tolerance`, which controls the Weiss residual. Both default to
`2e-12`, but callers can set them independently. If the enclosure is `[l, u]`,
`gap_lower_bound()` is a downward-rounded lower bound on `1 - u`; equality with
the requested positive margin is sufficient.

| Admission outcome | Failure code and typed cause |
|---|---|
| The norm lower bound is at least one | `non_contractive_target`, `weiss::Error::InvalidPolynomial` |
| A completed enclosure cannot establish the requested gap | `convergence_failure`, `weiss::Error::InsufficientContractivityMargin` |
| Refinement is still inconclusive at a resource cap | `resource_limit`, with `weiss::Error::GridLimit`, `WorkspaceLimit`, or `WorkLimit` |

A resource-limited enclosure can still establish a sufficient gap; its resource
termination alone does not forbid admission. An insufficient or unresolved
bound is never promoted to an admitted value.

Pass an admitted value to `make_admitted_phase_request()` or
`make_admitted_control_request()` with new `PipelineOptions`, then use
`run_qsp()` or `submit_qsp()` as usual. The factory checks the original route,
covered margin and any tighter projection budget. A covered margin reuses the
exact target and bound without another norm computation. An uncovered margin is rejected explicitly; the
immutable evidence is unchanged. To request new refinement, admit the original
polynomial again with the new policy.

Reuse still admits its dense execution copy against the preparation caps:
`N` stored coefficients, `N * sizeof(std::complex<Real>)` payload bytes, and `N`
copy operations. Failure-retention ownership has a separate cumulative cap.
The installed phase and control consumers in `test/install/qsp_graph_consumer/`
exercise this boundary under both supported executors.

## Standalone fixed-degree approximation

Include `qsp_approximation.hpp` through the installed `quest_qsvt::qsp_utils`
target to construct and inspect an approximation independently. In namespace
`qsp_tools::approximation`, `FixedDegreeRequest<Real>::create()` validates
the physical interval, degree, normalization, slack, and requested later
contractivity margin. `approximate(executor, CertifiedRemez<Real>{}, function,
request)` explicitly selects the existing certified Remez constructor. A fixed
degree selects an approximation space; it does not promise application accuracy.

Choose a concrete constructor explicitly. All headers below are exported by
`quest_qsvt::qsp_utils`, and all methods return the same immutable
`ChebyshevApproximation<Real>` at their native scalar type. The linked method
pages describe supported requests, numerical limits, and focused implementation
evidence. These choices leave the existing `make_function_phase_request()`
Remez route unchanged.

| Static constructor | Installed header | Target | Construction evidence |
|---|---|---|---|
| [`CertifiedRemez<Real>`](../theory/polynomial_approximation_and_synthesis.md) | `qsp_approximation.hpp` | Interval and interval-autodiff callable; whole physical interval, unrestricted parity. | Uniform fitting bound and minimax evidence when established; optimizer termination is recorded separately. |
| [`FftChebyshev<InterpolationGrid::extrema, Real>` / `FftChebyshev<InterpolationGrid::roots, Real>`](fft_interpolation.md) | `qsp_approximation_interpolation.hpp` | Point callable on the whole physical interval. | No fixed-degree fitting-error claim; explicit search can add sampled acceptance. |
| [`BarycentricRemez<Real>`](../theory/polynomial_approximation_and_synthesis.md) | `qsp_approximation_barycentric.hpp` | Point callable; whole physical interval, unrestricted parity. | Sampled fitting error and numerical optimizer stopping; no uniform or minimax certificate. |
| [`ConstrainedMinimax<ConstrainedMethod::simplex>` / `ConstrainedMinimax<ConstrainedMethod::active_set>`](../development/constrained_minimax_comparison.md) | `qsp_approximation_constrained.hpp` | Point callable on declared physical fitting pieces; binary64. | Sampled fitting error and numerical stopping, with separate sampled global constraints; no contractivity evidence. |
| [`ErfSign<Real>`, `GaussianSign<Real>`, `ErfWindow<Real>`, `GaussianWindow<Real>`, `LinTongIsolated<Real>`](analytic_filters.md) | `qsp_approximation_filters.hpp` | `SignTarget<Real>`, `WindowTarget<Real>`, or `IsolatedTarget<Real>`. | Formula-based numerical coefficients; source bounds do not certify rounded coefficients. |
| [`SunderhaufReciprocal<Real>` / `WindowedInverse<Real>`](reciprocal_approximation.md) | `qsp_approximation_reciprocal.hpp` | `ReciprocalTarget<Real>` on a physical spectrum separated from zero. | No construction fitting bound, minimax gap, or sampled error; explicit search can add sampled acceptance. |
| [`JacobiAnger<Real>`](../development/hamiltonian_comparison.md) | `qsp_approximation_hamiltonian.hpp` | `HamiltonianCosine<Real>` or `HamiltonianSine<Real>` with signed physical time. | Numerical truncated-series coefficients; no uniform fitting bound. |

The Jacobi–Anger factorial and Kapteyn degree selectors concern an **unscaled
exact-series tail estimate**. Their selected degree does not certify the rounded
stored coefficients or the later synthesis response. Subsequent synthesis
still uses ordinary admission of its actual prepared target.

`ChebyshevApproximation` keeps stable Chebyshev coefficients and evaluates them
using the recorded physical-to-standard affine map. Its fitting set is in
physical coordinates; its global real admissibility domain is the entire
standard interval `[-1, 1]`. Those are separate meanings even when the fitting
interval covers the physical domain. This result represents a real Chebyshev
transformation, not the analytic unit-circle polynomial obtained by interpreting
the same coefficients as monomials.

`fitting_set` accepts ordered disjoint closed physical intervals within the
physical domain, including singleton intervals. An empty list selects the whole
physical domain. Parity requirements refer to the standard Chebyshev variable.
The existing Remez adapter supports the whole physical interval with unrestricted
parity; it reports `unsupported_request` for other combinations. A constructor
must honor requested parity exactly: the common boundary rejects contrary
coefficients rather than projecting them.

`FixedDegreeConstructor` preserves concrete constructor, callable, and executor
types. A caller-supplied numerical constructor has a `constexpr` static `name`
and returns `std::expected<NumericalConstruction<Real>, Failure>` when called
with the executor, scaled target, and fixed-degree request. It supplies exactly
`degree + 1` increasing-order Chebyshev coefficients, plus optional sampled error
and optimizer stopping information. A point callable is sufficient for this
path; interval and interval-autodiff capabilities belong specifically to
`CertifiedRemez`. Numerical constructors remain explicit choices.

A numerical constructor can attach `completion_failure` to a complete
coefficient vector when a required producer contract remains unmet. This is
separate from an optimizer diagnostic or the absence of a minimax proof.
Fixed `approximate()` propagates that failure. Tolerance search can retain the
validated complete vector as `last`, then stops before evaluating its fitting
criterion or replacing an observed `best`. The immutable result exposes the
same `completion_failure()`. Existing Remez optimizer stopping continues to be
independent of its fitting-criterion acceptance.

When `run_function_qsp()` selects `CertifiedRemez`, a completed report whose
optimizer did not converge can likewise survive a requested and admitted
`retain_approximation_on_failure` policy. The retained compact approximation
keeps its coefficients, available fitting bound and optimizer termination,
and records `nonconvergence` in `completion_failure()`; synthesis does not
start. Plain fixed `approximate()` and `CertifiedRemez::operator()` still
reject that report. Explicit tolerance search retains its separate criterion
acceptance rules.

The stored `output_scale()` is the actual floating-point multiplier computed
from `(1 - strict_slack) / normalization`. Construction approximates that
multiplier times the original function. The coefficient values, fitting errors,
and desired application amplitude therefore describe the scaled output;
dividing the represented output by the multiplier restores the original target
units and divides its fitting-error bound by the same positive multiplier.
There is no rescaling after certification. Scaling alone does not establish
contractivity, and `required_contractivity_margin` records a later synthesis
requirement rather than an established gap.

`error().uniform_upper_bound` bounds worst-case absolute fitting error for the
scaled target. `error().minimax_gap` instead bounds distance from the best error
in the chosen approximation space. `optimizer_stopping()` records the
optimizer's absolute and relative stopping tolerances. These values are distinct
from one another and from synthesis response certificates. A finite sampled
maximum, when supplied by a numerical constructor, has its own optional field
and is never promoted to a uniform bound.
`precision_digits()` identifies the stored coefficient scalar precision.
For Remez results, `optimizer_termination()` and `minimax_proof_kind()` preserve
the actual constructor termination and optional minimax proof classification.

The compact result reserves its owner before construction, moves the completed
coefficient storage, and retains scalar evidence rather than nested Remez root
histories. `max_result_bytes` limits the modeled result payload and owner;
constructor workspace is separately controlled by the selected algorithm.
`modeled_storage_bytes()` is deterministic accounting, not measured peak memory.
It includes the result state, coefficient payload, and fitting-interval payload;
shared-control-block and allocator overhead are excluded. Method names have
static storage, and the result owns its fitting-set copy before construction.
The existing `remez_approximation()` API remains available when a full Remez
report is needed.

## Tolerance-driven approximation

Include `qsp_approximation_search.hpp` through `quest_qsvt::qsp_utils` to search
for an approximation meeting an explicit accuracy criterion. Create a
`ToleranceRequest<Real>` and call `approximate_tolerance()` with a concrete
executor, `CertifiedRemez<Real>`, and target. Search starts at
`construction.degree` and defaults to additive progression by the positive
`degree_step`. Selecting `DegreeSchedule::doubling` through `degree_schedule`
visits twice the previous degree; degree zero advances to one. The degree cap
does not insert an off-schedule final candidate. History capacity and resource
preflight use the selected finite schedule. This choice controls degree
progression and does not itself cache samples or select an approximator. Search returns
the first visited degree meeting the criterion within the declared limits;
it does not promise the smallest possible degree or retry another method.

This example approximates `x/4`, starting with an insufficient constant and
accepting the linear candidate. Sequenced execution needs no HPX runtime.

<!-- documentation-example: docs/examples/qsp_tolerance_search.cpp -->
```cpp
#include <qsp_approximation_search.hpp>

#include <hpx/modules/executors.hpp>

#include <variant>

int main() {
	namespace approximation = qsp_tools::approximation;
	auto request = approximation::ToleranceRequest<double>::create(
			{.construction = {.degree = 0},
			 .criterion = {.tolerance = 1e-10},
			 .limits = {.max_degree = 2},
			 .retention = approximation::CandidateRetention::last_complete});
	if (!request) {
		return 1;
	}
	auto target = []<typename Scalar>(Scalar const& x) -> Scalar {
		return x / Scalar{4};
	};
	auto result = approximation::approximate_tolerance(
			hpx::execution::sequenced_executor{},
			approximation::CertifiedRemez<double>{}, target, *request);
	if (!result.result || result.failure || !result.accepted_error) {
		return 2;
	}
	auto const* bound = std::get_if<approximation::UniformUpperBound<double>>(
			&*result.accepted_error);
	return bound != nullptr && bound->value <= request->criterion().tolerance &&
	               result.result->requested_degree() == 1
						 ? 0
						 : 3;
}
```

The criterion measures maximum absolute error against `output_scale() * target`
on the construction request's physical fitting set. Its `evidence` selects an
established `uniform_bound` or `equispaced_samples`. Sampling uses
`samples_per_interval` points per closed fitting interval, including both
endpoints. `accepted_error` preserves the corresponding `UniformUpperBound` or
`SampledMaximum` classification; a sampled acceptance establishes no uniform
bound. The immutable result also retains the constructor's original evidence.
Optimizer convergence, minimax proof, fitting accuracy, and the later required
contractivity margin remain separate facts. A complete noncertified Remez
candidate can meet the declared fitting criterion without acquiring a minimax
proof.

`SearchLimits` independently caps `max_degree`, `max_work`, and
`max_resident_bytes`. The fixed request's `max_result_bytes` and the Remez
constructor's workspace cap also apply. Search checks arithmetic and admits each
attempt before creating its output owner or invoking the target. A limit failure
names the exhausted `Resource` and its requested/available quantities;
`resource_overflow` reports unrepresentable resource calculations. No partial
candidate is manufactured after an incomplete producer.

Work is a conservative prepaid logical tariff, not measured runtime or the
partial `RemezWork` counters. Earlier termination does not refund an admitted
attempt. The memory cap covers modeled payload: known numerical workspaces,
request and result storage, simultaneously retained old/new candidates, and
optional history. `planned_peak_bytes` reports the greatest admitted estimate.
Unused capacity, allocator/control-block overhead, runtime/callback internals,
and additional opaque backend scratch are excluded. These limits do not bound
process RSS or elapsed time.

Retention defaults to `CandidateRetention::none`. `last_complete` preserves the
last fully formed candidate; `last_and_best` also preserves the candidate with
the lowest comparable observation under the same criterion. Ties keep the
earlier best. Each distinct immutable owner counts toward the shared byte cap,
including overlap with the next producer; shared last/best owners count once.
`last_error` and `best_error` belong to their respective candidates. An
incomplete observation leaves `last_error` absent and cannot replace the best.
Later resource or allocation failure returns already owned candidates without
copying their coefficients.

Set `retain_history` to reserve compact observation records for the finite
degree schedule before the first producer. Records contain degree, method,
precision, actual optimizer termination, criterion error, and acceptance status;
they contain no coefficients or nested Remez histories. Only completed
observations add records, so `attempts` can exceed `history.size()`. History
shares the same work and memory budgets; the default allocates no history.

A failed search is still failed when it retains a usable candidate. Explicitly
pass `last` or `best` to `make_approximation_phase_request()` to request synthesis
through ordinary contractivity admission. Search never submits a candidate
automatically, relaxes its required margin, or changes failed tolerance
satisfaction into success.

## Explicit approximation retries

Pass a nonempty `std::tuple` of concrete constructors to
`approximate_tolerance()` to select a retry strategy. For example,
`std::tuple{CertifiedRemez<float>{}, CertifiedRemez<double>{}}` declares a native
float attempt followed by a native double attempt. Each entry runs its declared
degree schedule. The first accepted candidate stops the strategy; numerical
`nonconvergence` or exhaustion of that schedule permits the next entry. Other
typed failures, including work or memory exhaustion, stop immediately. The
single-constructor overload accepts `CertifiedRemez<Real>`; other supported
methods use a tuple, including a one-element tuple when no retry is wanted.
For example, `std::tuple{BarycentricRemez<double>{},
FftChebyshev<InterpolationGrid::extrema, double>{}}` explicitly permits a
barycentric-to-FFT retry on a target supported by both methods. No method is
chosen implicitly.

All entries consume the original `SearchLimits`. Previously charged work is
not reset, and memory admission includes retained candidates, optional history,
compact method outcomes, and overlapping request-promotion storage. The same
modeled-payload exclusions described above apply. Concrete custom constructors
must provide the resource-plan and complete-candidate interfaces documented on
the overload; a one-shot constructor alone does not establish a bounded retry
contract. `CertifiedRemez` supplies the audited plan.

Native precision may remain equal or increase. This compares radix, significand
digits, exponent range, and subnormal support rather than type names or object
sizes. Each entry must cover both the original request and the preceding
precision. Promotion preserves the stored physical map, fitting set, output
scale, normalization, strict slack, requested fitting accuracy, and required
contractivity margin. If rebuilding a request would change its stored map or
output scale, the strategy returns `unsupported_request` before invoking that
entry's target. A callable used at several precisions must represent the same
mathematical function at each precision.

`StrategyResult::result`, `last`, and `best` contain native candidate variants;
inspect the selected alternative with `std::visit` or `std::get_if`. Methods
using the same native scalar type share one candidate alternative; the variant
does not add an alternative per method. Observations and history likewise
deduplicate repeated native types.
`producing_precision()` and `stored_precision()` identify the actual native
representation, while `method()` identifies its constructor. The strategy does
not convert candidate coefficients or transfer evidence to a rounded
polynomial. Observations and optional history retain their associated native
types. Only the first `stage_count` entries of `outcomes` were entered; each
records the selected method and precision, producer-attempt count, and typed
failure or acceptance.

A later failed entry preserves previously committed owners under the selected
retention policy. An incomplete observation can supply a new `last` without
replacing the earlier `best`. A failed strategy remains failed even when a
retained candidate is useful. Explicitly submit a selected native candidate
through `make_approximation_phase_request()` to establish its ordinary synthesis
admission; its fitting observation does not establish contractivity or change
the strategy outcome.

## Explicit constrained construction

Include `qsp_approximation_constrained.hpp` through `quest_qsvt::qsp_utils`.
`ConstrainedMinimax<ConstrainedMethod::simplex>` and
`ConstrainedMinimax<ConstrainedMethod::active_set>` are explicit binary64
strategies for degrees through 128. Their names are `constrained_lp` and
`constrained_exchange`. Both implement fixed construction and the resource
plan required by an explicit tuple passed to `approximate_tolerance`.
They accept a point callable on the declared physical fitting intervals,
including singletons, and enforce the requested coefficient parity. An odd
degree-zero request is unsupported.

Both methods minimize the finite maximum fitting error subject to a separate
bound `options.global_bound` on global Chebyshev sample rows. The bound must
be strictly between zero and one and applies to the stored normalized
polynomial. It is independent of `normalization`, `strict_slack`, and the
later required contractivity margin. No post-construction retraction or
rescaling occurs. Fitting rows use the callable at its original physical
nodes before mapping basis arguments, preserving isolated-point targets.

The simplex method uses free coefficients split into positive and negative
parts; the independent active-set method uses rank-revealing QR. Both add
sampled constraint witnesses and restart the finite solve. The separation
grid and optimizer residual are numerical termination criteria. Success
supplies a sampled fitting-error observation and optimizer stopping tolerance,
with no uniform fitting bound, certified minimax gap, or contractivity
evidence. A fitting grid can miss a between-node violation. Ordinary synthesis
admission still checks the actual prepared target.

For active normals collected as columns of `A`, column-pivoted QR gives
`A P = Q R`. The descent direction is projected using the trailing coordinates
of `Q^T direction`, followed by multiplication by `Q`. Thus a full active rank
has exactly zero nullspace coordinates, without subtracting nearly equal
vectors through an ill-conditioned triangular solve. The separate multiplier
solve still controls active-row release; rank, finite-value, feasibility and
stopping checks remain required. The dense-grid explicit retry regression in
`constrained_retention_tests.cpp` exercises the formerly failing adjacent-row
case under both executors.

When a permitted separation pass finds a violated required global row and
the pass budget is exhausted, the completed polynomial can be retained with
`completion_failure()`. For example, the degree-three coarse sign candidate
`(2/3)T1 - (1/6)T3` exceeds a requested construction bound of `1/2` at `3/4`,
while its coefficient absolute sum is `5/6`. Construction therefore fails
that bound even though an explicit later submission may satisfy ordinary
synthesis admission. The pipeline neither silently relaxes the construction
bound nor automatically submits its unsuccessful candidate.

`ConstrainedOptions` controls initial and separation node counts, cumulative
optimizer iterations, separation passes, and producer work/payload budgets.
`resource_plan()` prepays the declared worst-case tariff for every permitted
restart and optimizer iteration before evaluating the callable. This may
reject a request whose early-converging execution would use less work.
The modeled payload includes sample storage, coefficient overlap, finite
matrix, simplex or QR workspace, and object descriptors. Allocator overhead,
unused capacity, runtime and callable memory remain outside that model.
Neither budget is a wall-time or RSS measurement. Search and retention
accounting adds the common immutable owners and observations separately.

The formulation and primary references are recorded in
[Constrained minimax formulation](../development/constrained_minimax_comparison.md).
The independent degree-one inverse example has polynomial `(3/4)T1` and
fitting error `5/8`. Public regression coverage is in
`test/qsp_tools/remez/constrained_tests.cpp`; installed consumption is exercised
by `test/install/qsp_graph_consumer/constrained_approximation.cpp`.
The focused `constrained_actual_output` exporter and
`test/qsp_tools/remez/mathematics/constrained_actual_outputs.wl` compare actual
coefficients with independent inverse, soft-peak, physical-singleton and
constant-cosine references, plus rounded-node collisions and the dense bounded
sign problem. The checker also verifies exact orthogonal-projection identities
and a positive dual witness for the finite sign problem. The dedicated
`constrained_boundary_tests.cpp` checks resource admission before callbacks,
worker rounding restoration and insufficient requested contractivity margins.
These checks make no performance claim and do not select a default method.

## Compose approximation with synthesis

Include `qsp_approximation_synthesis.hpp` through the installed
`quest_qsvt::qsp_solver` target. In namespace `qsp_tools::solvers`,
`make_approximation_phase_request(approximation, pipeline_options)` creates an
owned request accepted by `run_qsp()` and `submit_qsp()`. It shares the existing
immutable polynomial; creating this request does not copy its coefficients or
perform another admission algorithm. Normal polynomial preparation checks the
materialized support and synthesis establishes the required global margin.

`run_approximation_qsp(executor, approximation, options)` returns an
`ApproximationSynthesisResult` containing the completed approximation and the
polynomial-stage `synthesis` result. `run_function_qsp(executor, algorithm,
function, fixed_request, options)` composes the same operations as two joined
stages. The constructor remains explicit and executes once. Configure its
optimizer through the selected algorithm; `options.pipeline` governs polynomial
synthesis. Its legacy `remez` field is unused by this polynomial route.

An unmet numerical producer contract stops `run_function_qsp()` before
synthesis. A complete validated approximation is returned on that failure
only when its retention was requested and its byte budget admitted before
production. The metadata is part of the common modeled owner payload.
Explicit `run_approximation_qsp()` still permits submission of such a retained
polynomial and establishes its ordinary target admission independently.

The polynomial acts on the standard variable
`t = (x - domain_map().center()) / domain_map().scale()`. The physical block
encoding must use this same variable. Approximation fitting errors concern the
recorded physical fitting set, while the nested synthesis certificates and
explicit phase acceptance requirements concern the polynomial's response. The new
composition does not automatically combine these into a function-response
certificate, and a sampled fitting observation supplies no uniform guarantee.

Set `options.retain_approximation_on_failure` to preserve the completed compact
approximation when preparation or a later synthesis stage fails. Its
`max_retained_approximation_bytes` cap uses the same modeled payload/owner scope
as `modeled_storage_bytes()`. The convenience operation admits that retention
before invoking the constructor; downstream failure shares the existing owner.
Successful operations return both stages normally, independently of this
failure-retention selection. The nested `options.pipeline.retention` separately
controls source, normalized-target, norm-bound, admitted-target, and completion
history.

The adapter requests the larger of the approximation's
`required_contractivity_margin` and `options.pipeline.required_contractivity_margin`.
It leaves `completion_tolerance` unchanged. Approximation error and optimizer
stopping tolerances supply no contractivity evidence: admission checks the
actual prepared polynomial against that independent margin.

The [installed consumer](../reference/cmake_and_targets.md), in
`test/install/qsp_graph_consumer/main.cpp`, exercises
a concrete point-only degree-one constructor and composition under sequenced
execution without a runtime and scheduled execution with a caller-owned runtime.
It links only the supported installed `quest_qsvt::qsp_solver` target. A separate
consumer executable builds and runs the exact tolerance-search example above
against installed `quest_qsvt::qsp_utils`. Existing
`make_function_phase_request()` callers may keep that API; use the explicit
operations when approximation inspection, reuse, or bounded compact failure
evidence is needed. Full nested Remez history remains a separate retention
contract.

## Caller-owned HPX execution

One request is assembled as one future/dataflow DAG on the executor supplied by
the caller. The graph context owns that concrete executor together with its
floating-point environment, transient-workspace admission, stable graph
identity, and observer. A legacy `make_function_phase_request()` adds Remez as
the approximation node; the same context then carries materialization and preparation, mandatory
disc-norm admission, Weiss completion, inverse NLFT, route-specific lowering,
optional response analysis and diagnostics, and drained result publication. A polynomial request enters at
materialization and follows the same tail.

![Remez when requested, mandatory admission and numerical synthesis, followed by selected additional analysis in one HPX dependency graph.](../figures/qsp_solver_task_session.svg)

The admission stage runs the coefficient-bound and, when needed, bounded
refinement passes before publishing the immutable admitted target. Reused
requests attach their existing bound without a norm task. `admit_qsp()` seals
its result at this boundary; a synthesis request continues to Weiss using the
same bound. Once admission succeeds, Weiss can task pointwise kernels at
16,384 samples or more and residual coefficients at 65,536 pair operations or
more. Forward and inverse NLFT task independent polynomial work only when the
active subproblem has more than 2,048 coefficients.

These thresholds are internal and automatic. The installed API does not start
or resize a run-time: callers choose
`qsp_tools::execution::SequencedExecutor` or construct the supported
`qsp_tools::execution::ScheduledExecutor` with
`qsp_tools::execution::make_scheduled_executor()` and an already-owned HPX
thread pool. The pool and its run-time must outlive every submitted future. The
build-tree drivers provide the convenience policy `--qsp-workers auto|N`.
Effective one-worker execution uses `hpx::execution::sequenced_executor` and
does not start HPX; a larger local request starts one stock local HPX runtime,
uses its `default` pool with the `local-priority-fifo` scheduler, and stops it
after all QSP submissions have joined. Distributed QuEST execution currently
admits one QSP worker only.

Parallelism does not change the numerical commit order. Tasks write
preallocated indexed slots, join before the lowest-index failure is selected,
and never log or throw across the task boundary. Arithmetic combinations,
Weiss FFTs, refinement decisions, report publication, and outward final
reductions keep their specified serial order. Each interval task installs and
restores its rounding environment. Consequently serial and tasked execution
retain the same coefficients, typed error precedence, caller floating-point
environment, and logical resource evidence.

### Explicit Weiss block dispatch

`weiss::Options::block_execution` selects the installed
`qsp_tools::execution::BlockExecution` policy. Synthesis callers set the same
field through `PipelineOptions<Real>::completion`. The default
`BlockDispatch::individual` keeps the existing leaf scheduling. Explicit
`BlockDispatch::bulk` runs the original blocks in one scheduled inline bulk
batch. `BlockDispatch::chunked` schedules groups of at most
`blocks_per_chunk` original blocks, running an inline bulk sender inside each
group. The chunk size must be positive; invalid policy values are rejected.
The sequenced executor accepts every policy without starting an HPX runtime.
The scheduled executor uses the caller's pool, with parallelism across chunks.

The policy applies only to the independent Weiss interpolation validation,
demodulation, logarithm, exponential, and residual-coefficient batches. It
changes neither the original numerical block boundaries nor the operations
within a block. Every original block installs and restores its own captured
floating environment; no sender submission or wait occurs inside that scope.
FFT execution, norm refinement, NLFT, and ordered residual reductions retain
their existing dispatch. Work attribution and transient admission remain per
original block. These Weiss batches request zero transient scratch because
their numerical buffers are already owned and budgeted by the completion
plan. Scheduler descriptors, futures, and chunk ownership are outside that
explicit-buffer model, as they are for individual leaves.

The selective sender chain is `just`/`bulk`/`then`, inside the recoverably
scheduled chunk. HPX's [default bulk receiver](https://github.com/TheHPXProject/hpx/blob/v2.0.0/libs/core/execution/include/hpx/execution/algorithms/bulk.hpp)
runs that scheduler-free input synchronously. Error and stopped channels become the existing typed
infrastructure failure before conversion to an HPX future; this does not add
a public cancellation token. Successful joins wait for every sibling and
select the lowest original block index on failure. Registration or join
construction failure retains the existing join-node infrastructure precedence.
Both successful and failed batch futures wait until accepted callbacks and
all captured numerical owners are released, including partial registration.
The caller's runtime-lifetime obligation remains unchanged.

This boundary deliberately avoids detached scheduler bulk execution. The
pinned HPX 2.0
[thread-pool bulk implementation](https://github.com/TheHPXProject/hpx/blob/v2.0.0/libs/core/executors/include/hpx/executors/thread_pool_scheduler_bulk.hpp)
registers workers referencing one operation state; its registration exception
path can send an error before previously accepted workers finish. The
[future receiver](https://github.com/TheHPXProject/hpx/blob/v2.0.0/libs/core/execution/include/hpx/execution/algorithms/make_future.hpp)
also terminates on an unnormalized stopped channel. The narrower inline
sender boundary avoids relying on those paths for production recovery.
`test/qsp_tools/weiss_block_policy_tests.cpp`,
`test/qsp_tools/graph/bulk_policy_tests.cpp`, and the installed
`test/install/qsp_graph_consumer/` exercise the supported policies and their
numerical, failure, lifetime, and resource contracts. No speedup or preferred
policy is claimed; performance comparisons are deferred.

### Static observation and optional Caliper output

Observation is also a concrete template parameter of the graph context.
Ordinary execution instantiates `NoopObserver`; a profiling-enabled QSVT driver
instantiates `CaliperObserver`. The driver makes one run-time choice between
those already compiled session types at the CLI edge. The request type,
Remez callable, executor specialization, and every numerical node remain
statically dispatched: profiling introduces no virtual call, erased callable,
or dynamic numerical policy.

Caliper observes graph/task/edge events and the stage, semantic node, outcome,
stable root coordinates, worker policy, logical-work, and transient-workspace
admission-weight fields attached to them. Observer calls preserve the native
floating-point environment. The profile window closes only after the complete graph and any
ordered catalog retry have joined; QuEST preparation and execution are outside
that QSP profile scope.

### Eigen FFT backend and nested parallelism

All QSP FFT paths continue to use `Eigen::FFT`; configuration selects exactly
one backend for the whole build and its consumers. `POCKETFFT` is the
header-only default. `FFTW` selects Eigen's FFTW backend and requires the
double-, float-, and long-double FFTW packages. The selected
`EIGEN_POCKETFFT_DEFAULT` or `EIGEN_FFTW_DEFAULT` definition is exported by
`qsvt_config`, so an installed inline template cannot silently use a different
backend from the library. This is a deterministic configuration contract, not
a claim that PocketFFT and FFTW produce bit-identical floating-point values;
each configured backend must satisfy the same numerical certificates and
focused tests.

HPX owns the recursive and pointwise task parallelism. The project does not
create a nested FFT worker team inside each HPX task. NLFT uses a byte-bounded
pool of exclusive Eigen FFT lanes, and a serial subtree holds at most one lane.
With FFTW, one process-local authority serializes planning, warm-up, and
destruction while preserving the submitter's floating-point environment;
prepared lane execution does not retain that global lock. This separates
scheduler parallelism from FFT plan lifecycle and avoids task-team/FFT-team
oversubscription.

## A checked synthesis-to-transform example

The example admits and then synthesises the contractive odd target
\f$P(x)=0.5x\f$, builds a standard QSVT transform of the identity matrix, and verifies that the returned
immutable circuit has a nonzero register width. The source is compiled in the
project build and against the installed core package.

<!-- documentation-example: docs/examples/qsp_synthesis.cpp -->
```cpp
#include <circuit.hpp>
#include <qsp_solver.hpp>
#include <qsvt.hpp>

#include <hpx/modules/executors.hpp>

#include <complex>
#include <utility>

#include <Eigen/Core>

int main() {
	using Scalar = std::complex<double>;
	using qsp_tools::polynomial::Chebyshev;

	auto request = qsp_tools::solvers::make_polynomial_phase_request(
			Chebyshev<Scalar>{{Scalar{0.0, 0.0}, Scalar{0.5, 0.0}}, 0});
	if (!request) {
		return 1;
	}
	auto admitted = qsp_tools::solvers::admit_qsp(
			hpx::execution::sequenced_executor{}, std::move(*request));
	if (!admitted) {
		return 1;
	}
	auto reuse = qsp_tools::solvers::make_admitted_phase_request(*admitted);
	if (!reuse) {
		return 1;
	}
	auto synthesis = qsp_tools::solvers::run_qsp(
			hpx::execution::sequenced_executor{}, std::move(*reuse));
	if (!synthesis) {
		return 1;
	}

	Eigen::MatrixXcd matrix = Eigen::MatrixXcd::Identity(2, 2);
	auto transform =
			qsvt_tools::create_qsvt_transform(matrix, synthesis->numerical->phases);
	if (!transform || transform->degree() == 0U ||
	    qsvt_tools::circuit::required_qubits(transform->circuit()) == 0U) {
		return 2;
	}

	return 0;
}
```

Link this program to `quest_qsvt::transforms`. That target carries the public
QSP solver and circuit dependencies. Applications that need synthesis without
transform construction may instead link `quest_qsvt::qsp_solver`.

## Polynomial admission

The public polynomial types support Monomial, Chebyshev, Hermite, Laguerre,
Jacobi, and Laurent bases. Before synthesis:

1. make every coefficient finite;
2. provide finite tolerances and a required contractivity margin strictly
   between zero and one, a positive iteration limit, and positive resource caps;
3. choose an analytic target whose certified gap can meet
   `required_contractivity_margin`; and
4. choose classic output only when the converted Chebyshev target is real and
   has one parity up to the configured tolerance; and
5. give generalized Laurent targets nonnegative support. The driver preserves
   the declared Laurent offset, and the solver rejects negative support rather
   than shifting it to a different polynomial.

The request factories and graph return `PipelineFailure<Real>` rather than
throwing for ordinary admission or numerical failures. The broad code and
typed cause distinguish invalid requests, approximation, polynomial and norm
failures, non-contractivity, NLFT and direct-certificate failures, tolerance
violations, and exhausted resources.

For example, the analytic target \f$B(z)=z^2-0.5\f$ is not admissible: on the
unit circle its modulus reaches \f$1.5\f$. The solver rejects it instead of
silently rescaling it. A target such as \f$0.6z^2-0.3\f$ has supremum at most
\f$0.9\f$ and leaves a visible contractivity margin. This is a synthesis
precondition, not a statement about whether either polynomial is a useful
approximation for an application.

`PipelineOptions<Real>` keeps policies and tolerances scoped by stage. It owns
the Remez policy, independent preparation, norm, Weiss completion, NLFT,
direct-certificate, lowering, and graph-transient-workspace limits. In
particular, `weiss::Options::max_work` defaults to \f$2^{33}\f$ logical
arithmetic operations. The norm, preparation, lowering, and direct-certificate
policies also default their own logical-work caps to \f$2^{33}\f$; NLFT has a
separate plan policy.

Preparation admits both stored input and the dense support required by the
selected route before conversion or target allocation. For example, one
nonzero Laurent coefficient at exponent 32 requires 33 dense control-target
entries. The coefficient limit counts entries; the workspace limit counts
bytes; the work limit counts logical operations, including padding. Direct
Chebyshev and Laurent routes use a conservative envelope of seven complex
vectors and eight logical operations per admitted entry; other bases also
account for conversion storage and work. Each exhausted cap reports its own
typed cause and requested/available quantities in those units. A count that
cannot be represented by polynomial storage is an index-overflow failure,
independently of those caps.

Source snapshot admission retains its existing stored-input boundary. A later
preparation rejection preserves an already retained source without claiming a
materialized target. Requested normalized-target retention uses the admitted
target extent, including positive-delay padding and excluding unused trailing
zeros in Laurent controls. Public phase/control cap regressions and a bounded
target-allocation test in `unit_tests_qsp_solvers` cover these boundaries.

`weiss::Options::max_iterations` caps spectral-factorization attempts only; it
is not a certified-norm refinement cap. Certified norm admission uses
exact-zero tail semantics and receives its own grid, workspace, and work
policy. Its adaptive-work cap is cumulative across refinement passes; each
completed norm report retains the scope of that pass, while the admission
stage's logical-work observation includes all coefficient and refinement
passes. Weiss factorization receives its independent policy afresh.

If norm admission stops at a resource boundary before deciding the strict
contractivity margin, its retained grid, workspace, or work evidence appears
in the typed cause of a norm-stage failure. A stop at that boundary does not
itself forbid synthesis: if the enclosure already establishes the requested
gap, factorization may proceed using that evidence.

The Weiss `max_work` figure is logical arithmetic work, not bytes, resident
memory, elapsed time, or an HPX task count. Workspace evidence models explicit
buffers and excludes allocator metadata and FFT-backend-private scratch, so it
is not a process-RSS limit. The control route also preflights returned gate
storage. The phase route admits its explicit coefficient, recurrence-vector,
and conversion-matrix buffers plus modeled conversion work before basis
conversion. Grid, workspace, or work exhaustion, arithmetic size overflow,
and allocation failure are retained as a stage-specific `PipelineFailure`.

## Reading retained evidence

The successful route result owns its numerical endpoint before optional
analysis begins. Required output/publication storage is admitted under
`options.lowering.max_output_bytes`; it is independent of
`options.retention.max_bytes`. Setting the latter to zero while selecting no
extensive retention does not disable ordinary numerical output.

`result.retained` contains selected source, prepared target, norm, admitted
value, completion or reflection artifacts. It also carries completed numerical
output needed for late-failure publication. Inspect a selected handle before
dereferencing it. A completion report exposes its completed factor and its
admission, residual, resource and termination evidence; unfinished iteration
state is never presented as a completion report.

The named optional certificate objects retain shared exact target/output
associations. `analysis.max_owned_bytes` accounts for the content kept alive by
those associations, separately from direct-certificate scratch/work caps and
optional upstream retention. Fast reconstruction remains diagnostic evidence.
No analysis is enabled merely to populate a failure.

A certificate can finish while a later continuation submission fails. After
graph drainage, publication preserves the completed certificate and its scope,
while the route result's separate `execution_failure` and retained failure facts
keep the original indexed execution cause. A completed certificate is not discarded
or relabeled as unavailable solely because subsequent publication work failed.
A root/publication failure after numerical completion also appears in this field
when no analysis was selected. Such a result still owns valid numerical output;
applications deciding whether an operation completed cleanly must inspect the
execution failure separately. Requested analysis missing because its planner
failed becomes a typed unavailable outcome with the original indexed cause;
unrequested analysis remains absent.

The QSVT and Hadamard CLI drivers require clean graph execution before using
the numerical output. A post-numerical execution failure becomes a driver
error with its original stage/index, cause and resource facts. Optional-analysis
failure alone does not prevent numerical output from being used.

A failed graph returns `PipelineFailure<Real>` with a stable stage/index
location, a broad code, and a typed cause even when extensive retention is
disabled. For polynomial requests, `options.retention` selects bounded
upstream evidence. Every selection defaults to `false`; selecting retention does not enable
response analysis or fast diagnostics.

| Selection | Retained evidence and prerequisites |
|---|---|
| `source` | Original polynomial snapshot |
| `normalized_target` | Exact prepared Laurent polynomial, shift and projection bound |
| `norm_bound` | Latest completed disc-norm enclosure and its exact normalized target |
| `admitted_target` | Reusable admitted value together with source, normalized target and norm bound |
| `completion` | Completed Weiss report |
| `reflection_coefficients` | Completed inverse-NLFT reflection coefficients |

`retention.max_bytes` bounds their cumulative admitted storage independently
of the numerical stage budgets. Selecting a prerequisite explicitly as well as
through another selection does not duplicate its reservation. A completed norm
bound can survive a rejected admission without an `admitted_target` or scalar
gap. An admitted value can survive a later completion failure without a
completed factor; the retained value can then create another synthesis request.
The scalar `admitted_gap_lower_bound` accompanies requested upstream evidence
once admission succeeds, independently of full admitted-value retention.

Each requested artifact receives an ownership slot and a conservative byte
admission before its producer runs. The charge includes the payload bound,
ownership slot, and evidence envelope; allocator bookkeeping and process RSS
are outside this model. A retention cap or ownership-allocation rejection
reports `retention_limit` or `retention_allocation_failure`, with the attempted
cumulative byte charge and cap. Earlier committed artifacts remain available.
Completed payloads move into immutable shared ownership, so publication of a
planning or later graph failure shares existing polynomials and reports
without copying them or allocating another payload. The failure can outlive
the request and all stage-local objects.

In particular, a positive `nlft.max_resident_bytes` of one byte rejects inverse
planning after Weiss completion for the small nonzero targets covered by
`test/qsp_tools/pipeline/numerical_evidence_tests.cpp`.
The failure retains the requested source, exact normalized target, explicit
`admitted_gap_lower_bound`, and completed Weiss report, while preserving the
original NLFT resource cause and stage/index. A prepared target alone does not
assert admission; a completed Weiss factor does not certify lowered phases or
control matrices. No admitted NLFT plan is attached when planning fails.

After inverse planning succeeds, the admitted plan summary accompanies the
requested upstream artifacts through placement, setup, submission, task-body,
and recoverable infrastructure failures. Root-future exception translation
also retains the latest committed artifacts. The fallback preserves richer
evidence already attached by a stage and leaves the original typed cause and
stage/index unchanged. Public readiness follows drainage of submitted graph
work, required lease release, and completion of graph observation. Controlled
regressions in `test/qsp_tools/pipeline/` exercise these boundaries under the
sequenced and scheduled executors, including reversed sibling completion
orders. Fault injection remains an internal test seam.

`PipelineNlftEvidence::final_telemetry` is optional. It is populated only after
the workspace measurements are captured; an absent measurement differs from
a measured value of zero. The other NLFT fields describe an admitted plan,
including its estimated resource requirements, rather than measured execution.

`make_function_phase_request()` remains a certified-Remez approximation
convenience operation followed by the numerical polynomial tail. It supports
selective `source`, `normalized_target`, `norm_bound`, `admitted_target`,
`completion`, and `reflection_coefficients` retention with the prerequisites
listed above. Selecting `admitted_target` includes the full function source even
when `source` is false. Selecting only `norm_bound` retains its normalized target
without selecting source or completion evidence.

Source retention admits a conservative bound for the full Remez report,
including nested root histories, and reserves its owner before Remez runs. A
complete report is sealed even when the optimizer terminates without
certification; requested source evidence and the approximation failure share
that report. Later stages retain earlier completed evidence without
reconstructing it. The declared `retention.max_bytes` applies cumulatively to
this report and all explicitly selected pipeline artifacts.

All-false retention flags select no extensive history, including for this
convenience operation; `retention.max_bytes = 0` therefore permits numerical
output. Select the required history explicitly. When neither `source` nor
`admitted_target` is selected, approximation failure records actual completed
optimizer termination without retaining the full report; preproduction failure
has neither report nor termination. The separately composed approximation APIs
above retain their own approximation owner and error scope.

Reusing a retained function-derived target through
`make_admitted_phase_request()` applies the new request's retention cap to the
explicitly selected full source report and downstream evidence. The source
charge uses the same conservative report bound and source owner as the initial
function request, plus its reuse ownership slot and evidence envelope. Sharing
the report avoids copying its payload but still keeps that payload alive. An
insufficient selected-source cap rejects at preparation before publishing that
source under the new request. The function retention and reuse tests in
`test/qsp_tools/solvers/` check these caps and the shared source identity.

Infrastructure acquisition remains a distinct outer driver error, so an HPX
life-cycle failure is not converted into a numerical failure or an
inverse-catalog retry.

### Migrating to numerical synthesis defaults

This default and result-type change is separate from the Laurent FFT
exponent/residue correction. A caller wanting ordinary numerical synthesis can
keep its request factory and executor. Replace outcome-variant inspection with
`result->numerical->phases` or `result->numerical->controls`. The immutable
numerical handle is shared by successful results, retained late-failure
evidence and rejected acceptance results.

| Earlier boundary | Numerical-default boundary |
|---|---|
| `PipelineReport<Real>` and `outcome()` variant | Route-specific `PhaseSynthesisResult` or `ControlSynthesisResult` |
| Always-produced reflection and phase certificates | Explicit `options.analysis` selection and independently typed outcomes |
| `collect_fast_diagnostic` | `analysis.fast_diagnostic`, disabled by default |
| Direct-certificate policy on the numerical request | `analysis.direct_certificate`, checked as an analysis-local policy when selected |
| Response tolerances and `max_outward_response_error` on the numerical request | Explicit certified acceptance requirements |
| Always-retained `source()` and `reflection()` payloads | Selected shared handles in `retained`, plus compact numerical facts |
| Outer failure after completed numerical output | Route result `execution_failure`, alongside preserved output and separate analysis outcomes |
| Enum-only completion rejection | `PipelineCompletionFailure` with available stopping/resource facts |

A phase-response certificate concerns the normalized target. It shares that
exact target and the numerical phase owner, and does not retain a full Remez
report merely because the request came from a function. Request
`analysis.phase_total_certificate` when an original-source total is needed.
That selection includes the phase proof as a prerequisite and produces the
separate `analysis.total_certificate` outcome. Its owned source association
and phase proof are charged under `analysis.max_owned_bytes`, independently of
explicit history retention. Insufficient total-certificate ownership leaves a
completed target-scoped phase certificate usable. A non-Chebyshev conversion
with no certified source-to-target scope has no original-source total.

Use `PhaseRequirements::max_total_error` to require that separately selected
total. Selecting only a target-scoped phase certificate does not establish it.
This separation prevents an application interested only in final phase response
from retaining an unrelated full approximation history, and prevents an
original-source total from outliving the source evidence supporting its claim.

`PipelinePartialEvidence::source`, `normalized_target`, `norm_bound`,
`admitted_target`, `completion`, and `reflection_coefficients` hold
`shared_ptr<const T>`: test pointer
presence, then use `*` or `->`. `PipelineNlftEvidence::final_telemetry` is
optional; absence differs from a measured zero. Completion failure facts also
use optional fields where no residual or completed iteration/grid exists.
Charged logical work can include admitted work that later failed; modeled
workspace is not a measured RSS value.

Benchmark consumers record this numerical-only timing and validation contract
as `full_pipeline_numerical`. Its independent sampled action check is not a
response certificate, and unavailable reconstruction metrics remain null.
Historical `full_pipeline` records include certification work and cannot be
pooled with this scope. The `completion_inverse` scope is unchanged. A result
with `execution_failure` retains its numerical data in the API, but campaign
classification records the indexed failure and excludes its duration from
successful timing statistics.

Low-level `weiss::complete()`, `weiss::interpolate_laurent()`, and NLFT
forward/inverse operations remain available for component work. The standalone
Weiss error enum is unchanged. Application synthesis should use the owned
request graph so admission, completion, inverse, lowering, selected analysis
and drained publication share the supplied executor.

For JSON polynomial payloads, the driver performs the same construction. The
schema is:

```json
{
  "coefficients": [0.0, 0.5],
  "basis": "Monomial",
  "parameters": [],
  "minimum_order": 0
}
```

`coefficients` must be non-empty at the driver boundary. `basis` defaults to
`Chebyshev`, `parameters` defaults to an empty list, and `minimum_order`
defaults to zero. The parameter rules are deliberately narrow:

| Basis | Parameters used by the driver |
|---|---|
| Hermite | Optional first value, rounded to the integer Hermite kind. |
| Laguerre | Optional first value as \f$\alpha\f$. |
| Jacobi | Two required values, \f$\alpha\f$ and \f$\beta\f$. |
| Monomial, Chebyshev, Laurent | No basis parameter is used. |

Extra parameters are ignored with a warning. `minimum_order` is used only as
the Laurent coefficient offset. Other bases are constructed with offset zero.
The complete JSON grammar and reader boundary are in
[file formats](../reference/file_formats.md).

## Importing phase data

Classic JSON must state the convention instead of relying on an angle order:

```json
{
  "convention": "pyqsp-wx-symmetric",
  "angles": [0.1, -0.2, 0.1]
}
```

The supported tags are `pyqsp-wx-symmetric` and `pyqsp-wx-laurent`. The reader
requires non-empty finite angles. The symmetric factory additionally verifies
symmetry modulo \f$2\pi\f$. Generalized input uses paper-native `phi` and `psi`
arrays; old `theta` or `lambda` keys are rejected rather than silently
reinterpreted.

Convention conversion can preserve the represented response while changing
phase values and order. Compare action on sample points, not raw angle vectors,
when checking two tools.

## Numerical verification

Ordinary C++ tests consume committed JSON oracle fixtures without invoking
Python synthesis tools. They check dense-grid response, phase convention
lowering, generalized control action, invalid inputs, and selected inverse
catalog families.

When the locked Python environment is available, validate the committed
fixtures against the external oracle generators with:

```bash
cmake --build out/build/unix-clang-debug --target qsp_oracle_validate
```

Regeneration is an explicit maintainer operation:

```bash
cmake --build out/build/unix-clang-debug --target qsp_oracle_regen
```

The Nix development environment provides the pinned external oracle packages.
Realize that environment before validation; the validation commands themselves
do not download dependencies. Live validation checks inputs and metadata exactly
and permits only computed results to differ by 64 binary64 machine epsilons of
absolute or relative roundoff across native math-library builds. It does not
rewrite fixtures. A successful ordinary C++ test is evidence that
committed fixtures are consumed correctly; it does not replace a live oracle
validation run. See
[testing, oracles, and benchmarks](../reference/testing_oracles_and_benchmarks.md)
for the evidence split.
