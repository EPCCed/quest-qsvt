# QSP synthesis

The QSP layer converts a polynomial that has passed admission into either a
classic phase sequence in the tagged `Wx` convention or a sequence of explicit
two-by-two generalized control gates. It does not depend on QuEST and is
available in a backend-neutral build.

## Requests and results

A request value records both the input and the kind of output required.
`make_polynomial_phase_request()` requests classic phases
(`WxSymmetricPhases`), `make_polynomial_control_request()` requests generalized
controls, and `make_function_phase_request()` precedes classic synthesis with a
Remez approximation of a function. The factories reject invalid options,
domains, degrees, empty inputs and non-finite values before any computation is
scheduled.

A request is executed by `run_qsp()`, which returns the result, or
`submit_qsp()`, which returns an `hpx::future`; both take one of the supported
HPX executors. A phase request yields `PhaseSynthesisResult<Real>` and a
control request `ControlSynthesisResult<Real>`, each wrapped in
`std::expected` with `PipelineFailure<Real>` as the error type.

By default, synthesis checks that the target is contractive, completes it by
Weiss's method until the residual tolerance is met, applies the inverse
nonlinear Fourier transform (NLFT), and lowers the result to phases or
controls. Response certificates and the fast reconstruction diagnostic are
disabled by default; numerical convergence alone gives no bound on the final
response error. A successful result's `numerical` member holds either
`numerical->phases` or `numerical->controls`, together with summary `facts`
about admission, completion, inverse planning and, where available, the final
telemetry.

The phases carry their `WxSymmetricPhases` convention, and transform
construction does not accept a bare vector of angles. The projection bound
refers to the target after its ordinary conversion to Chebyshev form. A
requested `PhaseResponseCertificate` bounds the response of the exported phases
against that converted target and records which target and output it refers
to; it does not cover the error of the basis conversion itself. A bound
relative to the original source is a separate certificate, available only when
the source, projection and phase bounds have compatible scopes.

The controls are explicit unitary matrices. An optional
`ReflectionResponseCertificate` covers the computation up to the normalized
Laurent target and the recovered reflection coefficients, that is, before the
`atan`, `arg` and trigonometric evaluations and the construction of the
matrices; it does not certify the matrices themselves, and `ControlAnalysis`
offers no certificate for the control response. The last control already
includes the fixed right multiplication that places the target polynomial in
the upper-left block used by the generalized transform.

Each optional analysis is enabled separately through
`options.analysis.phase_certificate`, `options.analysis.reflection_certificate`,
`options.analysis.phase_total_certificate` or `options.analysis.fast_diagnostic`,
and reports its own outcome: an empty optional means it was not requested, a
value means it completed, and an error means it was requested but could not be
produced. If an optional analysis exceeds its work limit, the numerical result
is still returned. A certificate reports whatever bound it establishes, even
when that bound is too large for a particular application; acceptance is a
separate step. `require_certified(result, PhaseRequirements<Real>{...})`, or the
overload taking `ReflectionRequirements<Real>` for controls, checks a completed
result against stated requirements without repeating any computation. A
rejection returns the result to the caller, and phase requirements cannot be
applied to a control result.

The mathematics and the lowering to phases are described in
[Polynomial approximation and synthesis](../theory/polynomial_approximation_and_synthesis.md)
and [QSP conventions](../theory/qsp_conventions.md).

## Admitting and reusing a target

`admit_qsp(executor, polynomial_request)` performs only the admission step for
the requested phase or control interpretation, returning
`std::expected<AdmittedSynthesisTarget<Real>, PipelineFailure<Real>>`. It stops
before Weiss completion, the inverse NLFT, response analysis and lowering, and
requires no certificate. `run_qsp()` performs the same admission before
synthesis.

The admitted value is immutable and shares ownership of its `source()`, its
prepared `polynomial()` and the completed `norm_enclosure()`. Its `route()`
identifies the interpretation used, either the phase lift or analytic
controls; the enclosure refers to the closed unit disc with the stated
`center()` and `radius()`. The original support shift and projection bound
remain available. The established gap refers to the stored polynomial, after
any conversion and rounding; it says nothing about the error relative to
another basis representation or to the source function.

Admission first tries a rigorous bound computed directly from the
coefficients. If that bound is inconclusive, deterministic refinement proceeds
within the limits in `options.norm`, stopping as soon as the requested margin is
established or returning a failure. The refinement never depends on elapsed
time. `required_contractivity_margin`, the required gap below one, is
independent of `completion_tolerance`, which controls the Weiss residual; both
default to `2e-12`. If the enclosure is `[l, u]`, `gap_lower_bound()` is a
downward-rounded lower bound on `1 - u`, and a gap equal to the required margin
is sufficient.

| Admission outcome | Failure code and cause |
|---|---|
| The lower bound on the norm is at least one | `non_contractive_target`, `weiss::Error::InvalidPolynomial` |
| A completed enclosure does not establish the required gap | `convergence_failure`, `weiss::Error::InsufficientContractivityMargin` |
| Refinement reaches a resource limit while still inconclusive | `resource_limit`, with `weiss::Error::GridLimit`, `WorkspaceLimit` or `WorkLimit` |

An enclosure computed under a resource limit may still establish a sufficient
gap, and is then accepted. An insufficient or undecided bound is never
accepted.

An admitted value can be passed, with new `PipelineOptions`, to
`make_admitted_phase_request()` or `make_admitted_control_request()`, and the
request run with `run_qsp()` or `submit_qsp()` as usual. The factory checks
that the route matches, that the established gap covers the new margin, and
that any tighter projection budget is met. When the margin is covered, the
stored target and bound are reused without recomputing the norm; otherwise the
request is rejected and the admitted value is unchanged. To refine further,
admit the original polynomial again with the new limits.

Reuse still counts the dense copy made for execution against the preparation
limits: `N` stored coefficients, `N * sizeof(std::complex<Real>)` bytes and `N`
copy operations. Results retained on failure have a separate cumulative limit.

## Fixed-degree approximation

An approximation can be constructed and inspected on its own through
`qsp_approximation.hpp`, which is part of the installed `quest_qsvt::qsp_utils`
target. In namespace `qsp_tools::approximation`,
`FixedDegreeRequest<Real>::create()` validates the physical interval, the
degree, the normalization, the slack and the contractivity margin that later
synthesis will require. `approximate(executor, CertifiedRemez<Real>{},
function, request)` then constructs the approximation with the certified Remez
method. A fixed degree chooses the approximation space; it does not by itself
guarantee any accuracy.

The constructor is always chosen explicitly. Every header below is exported by
`quest_qsvt::qsp_utils`, and every method returns the same immutable
`ChebyshevApproximation<Real>` in its native scalar type. The linked pages
describe the supported requests and numerical limits of each method. None of
these choices affects the Remez route used by `make_function_phase_request()`.

| Constructor | Header | Target | What the result establishes |
|---|---|---|---|
| [`CertifiedRemez<Real>`](../theory/polynomial_approximation_and_synthesis.md) | `qsp_approximation.hpp` | Interval and interval-autodiff callable on the whole physical interval; any parity. | A uniform fitting bound and minimax evidence where they can be established; optimizer termination is recorded separately. |
| [`FftChebyshev<InterpolationGrid::extrema, Real>`, `FftChebyshev<InterpolationGrid::roots, Real>`](fft_interpolation.md) | `qsp_approximation_interpolation.hpp` | Point callable on the whole physical interval. | No fitting-error claim at a fixed degree; a tolerance search can add sampled acceptance. |
| [`BarycentricRemez<Real>`](../theory/polynomial_approximation_and_synthesis.md) | `qsp_approximation_barycentric.hpp` | Point callable on the whole physical interval; any parity. | A sampled fitting error and the optimizer's stopping state; no uniform or minimax certificate. |
| [`ConstrainedMinimax<ConstrainedMethod::simplex>`, `ConstrainedMinimax<ConstrainedMethod::active_set>`](constrained_minimax.md) | `qsp_approximation_constrained.hpp` | Point callable on declared physical fitting pieces; binary64. | Sampled fitting error and sampled global constraints, with the optimizer's stopping state; no contractivity evidence. |
| [`ErfSign<Real>`, `GaussianSign<Real>`, `ErfWindow<Real>`, `GaussianWindow<Real>`, `LinTongIsolated<Real>`](analytic_filters.md) | `qsp_approximation_filters.hpp` | `SignTarget<Real>`, `WindowTarget<Real>` or `IsolatedTarget<Real>`. | Coefficients computed from closed-form expressions; the analytic bounds do not cover rounding. |
| [`SunderhaufReciprocal<Real>`, `WindowedInverse<Real>`](reciprocal_approximation.md) | `qsp_approximation_reciprocal.hpp` | `ReciprocalTarget<Real>` on a spectrum separated from zero. | No fitting bound, minimax gap or sampled error at construction; a tolerance search can add sampled acceptance. |
| [`JacobiAnger<Real>`](hamiltonian_simulation.md) | `qsp_approximation_hamiltonian.hpp` | `HamiltonianCosine<Real>` or `HamiltonianSine<Real>` with signed physical time. | Truncated-series coefficients computed numerically; no uniform fitting bound. |

The factorial and Kapteyn degree selectors for Jacobi–Anger expansions concern
an estimate of the tail of the **unscaled exact series**. The degree they choose
says nothing about the rounded stored coefficients or the response of the
synthesized sequence, and synthesis still admits the polynomial actually
prepared.

`ChebyshevApproximation` stores Chebyshev coefficients, which are numerically
stable, and evaluates them through the recorded affine map from physical to
standard coordinates. Its fitting set is expressed in physical coordinates,
whereas the domain on which it must be bounded for synthesis is the whole
standard interval `[-1, 1]`; the two are distinct even when the fitting set
covers the physical domain. The result represents a real Chebyshev polynomial,
not the analytic polynomial on the unit circle obtained by reading the same
coefficients as monomial coefficients.

`fitting_set` accepts ordered, disjoint, closed intervals within the physical
domain, including single points; an empty list stands for the whole physical
domain. Parity requirements refer to the standard Chebyshev variable. The Remez
adapter supports only the whole physical interval with unrestricted parity and
reports `unsupported_request` otherwise. Every constructor must honour a
requested parity exactly: coefficients of the wrong parity are rejected rather
than projected away.

`FixedDegreeConstructor` preserves the concrete types of the constructor, the
callable and the executor. A user-supplied numerical constructor has a
`constexpr` static `name` and, when called with the executor, the scaled target
and the fixed-degree request, returns
`std::expected<NumericalConstruction<Real>, Failure>`. It supplies exactly
`degree + 1` Chebyshev coefficients in increasing order, optionally with a
sampled error and the optimizer's stopping information. A point callable is
sufficient; the interval and interval-autodiff capabilities are needed only by
`CertifiedRemez`. Numerical constructors are never selected implicitly.

A numerical constructor may attach a `completion_failure` to a complete
coefficient vector when one of its own requirements is not met. This differs
both from an optimizer diagnostic and from the absence of a minimax proof.
`approximate()` passes the failure on. A tolerance search can retain the
complete vector as `last`, but then stops without evaluating its fitting
criterion or replacing the `best` candidate; the immutable result exposes the
same `completion_failure()`. The stopping state of the Remez optimizer remains
independent of whether its fitting criterion is met.

When `run_function_qsp()` uses `CertifiedRemez` and the optimizer of a
completed report has not converged, the report can likewise be kept under a
requested `retain_approximation_on_failure` policy. The retained approximation
keeps its coefficients, any fitting bound and the optimizer's termination, and
records `nonconvergence` in `completion_failure()`; synthesis does not start.
`approximate()` and `CertifiedRemez::operator()` still reject such a report, and
a tolerance search applies its own acceptance rules.

`output_scale()` is the floating-point multiplier `(1 - strict_slack) /
normalization`, and the construction approximates this multiplier times the
original function. The coefficients, fitting errors and intended amplitude
therefore refer to the scaled output; dividing by the multiplier recovers the
original units and divides the fitting-error bound by the same factor. Nothing
is rescaled after certification. Scaling does not by itself make a polynomial
contractive, and `required_contractivity_margin` records what later synthesis
will require, not a gap that has been established.

`error().uniform_upper_bound` bounds the worst-case absolute fitting error of
the scaled target, whereas `error().minimax_gap` bounds the distance from the
best possible error in the chosen space. `optimizer_stopping()` records the
optimizer's absolute and relative tolerances. These quantities are distinct
from each other and from the synthesis response certificates. A maximum over
samples, when a numerical constructor provides one, is stored in its own
optional field and is never treated as a uniform bound. `precision_digits()`
gives the precision of the stored coefficients. For Remez results,
`optimizer_termination()` and `minimax_proof_kind()` record how the
constructor terminated and which kind of minimax proof, if any, was obtained.

The result reserves its storage before construction, takes over the completed
coefficient storage, and keeps scalar summaries rather than the Remez root
histories. `max_result_bytes` limits the modelled size of the result; the
workspace used during construction is limited separately by each algorithm.
`modeled_storage_bytes()` is a deterministic account of the result state, the
coefficients and the fitting intervals, not a measurement of peak memory, and
excludes shared control blocks and allocator overheads. The full Remez report
remains available through `remez_approximation()`.

## Tolerance-driven approximation

`qsp_approximation_search.hpp`, also part of `quest_qsvt::qsp_utils`, searches
for an approximation that meets a stated accuracy criterion. Create a
`ToleranceRequest<Real>` and call `approximate_tolerance()` with an executor,
`CertifiedRemez<Real>` and the target. The search starts at
`construction.degree` and by default increases the degree by the positive
`degree_step`; `DegreeSchedule::doubling` instead doubles it each time, with
degree zero followed by one. The search does not add a final candidate at the
degree limit if the schedule does not reach it exactly, and the history and
resource limits are planned for the chosen schedule. The schedule determines
only the sequence of degrees; it neither caches samples nor selects a method.
The result is the first degree in the schedule that meets the criterion within
the limits, which need not be the smallest such degree, and no other method is
tried.

The following example approximates `x/4`: the constant candidate is
insufficient, and the linear one is accepted. Sequenced execution needs no HPX
runtime.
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

The criterion measures the maximum absolute error against
`output_scale() * target` over the physical fitting set of the construction
request. Its `evidence` field chooses between an established `uniform_bound`
and `equispaced_samples`, the latter using `samples_per_interval` points on each
closed fitting interval, endpoints included. `accepted_error` records which of
the two, `UniformUpperBound` or `SampledMaximum`, justified acceptance; a sampled
acceptance establishes no uniform bound. The result also keeps the
constructor's own evidence. Convergence of the optimizer, a minimax proof, the
fitting accuracy and the contractivity margin required later are separate
facts: a complete Remez candidate without a certificate can meet the fitting
criterion without acquiring a minimax proof.

`SearchLimits` bounds `max_degree`, `max_work` and `max_resident_bytes`
independently; the request's `max_result_bytes` and the workspace limit of the
Remez constructor also apply. Each attempt is checked against the limits before
its output is allocated or the target is evaluated. A limit failure names the
exhausted `Resource` with the requested and available quantities, and
`resource_overflow` reports a resource calculation that would overflow. No
candidate is constructed from an incomplete attempt.

Work is a conservative count of logical operations charged in advance; it is
neither a measured run time nor the partial `RemezWork` counters, and an attempt
that ends early is not refunded. The memory limit covers the modelled payload:
known numerical workspaces, request and result storage, old and new candidates
held at the same time, and the optional history. `planned_peak_bytes` reports
the largest admitted estimate. Unused capacity, allocator and control-block
overheads, the internals of the runtime and of callbacks, and opaque backend
storage are excluded, so these limits do not bound process memory or elapsed
time.

By default no candidate is retained (`CandidateRetention::none`).
`last_complete` keeps the last complete candidate, and `last_and_best` also
keeps the candidate with the smallest comparable error under the same
criterion, the earlier one winning a tie. Every distinct retained candidate
counts against the shared byte limit, including while it overlaps with the
next attempt; a candidate that is both last and best counts once. `last_error`
and `best_error` belong to their respective candidates. An incomplete
observation leaves `last_error` empty and cannot replace the best candidate. If
a later resource or allocation failure occurs, the candidates already held are
returned without copying their coefficients.

Setting `retain_history` reserves, before the first attempt, a compact record
for each degree in the schedule. A record holds the degree, method, precision,
optimizer termination, criterion error and acceptance status, but no
coefficients or Remez histories. Only completed observations are recorded, so
`attempts` can exceed `history.size()`. The history shares the work and memory
budgets, and none is allocated by default.

A search that fails remains a failure even when it retains a usable candidate.
To synthesize from such a candidate, pass `last` or `best` explicitly to
`make_approximation_phase_request()`, which applies the ordinary contractivity
admission. A search never submits a candidate for synthesis itself, never
relaxes the required margin, and never turns an unmet tolerance into success.

## Retrying with other methods

Passing a non-empty `std::tuple` of constructors to `approximate_tolerance()`
defines a retry strategy. For example,
`std::tuple{CertifiedRemez<float>{}, CertifiedRemez<double>{}}` first attempts
the search in single precision and then in double precision. Each entry runs
its own degree schedule. The first accepted candidate ends the strategy;
numerical `nonconvergence`, or reaching the end of an entry's schedule, moves on
to the next entry, while any other failure, including exhaustion of work or
memory, ends it at once. The overload taking a single constructor accepts only
`CertifiedRemez<Real>`; other methods are passed as a tuple, with one element if
no retry is wanted. Thus
`std::tuple{BarycentricRemez<double>{}, FftChebyshev<InterpolationGrid::extrema, double>{}}`
permits a retry with FFT interpolation after the barycentric method, for a
target that both support. No method is ever chosen implicitly.

All entries draw on the same `SearchLimits`: work already charged is not reset,
and the memory account includes retained candidates, the optional history, the
per-method outcomes and the storage used while a request is rebuilt at a higher
precision. The exclusions described above still apply. A user-supplied
constructor must provide the resource-planning and complete-candidate
interfaces documented on the overload; a constructor that can only be called
once does not give a bounded retry. `CertifiedRemez` provides both.

The native precision may stay the same or increase from one entry to the next.
Precision is compared by radix, significand digits, exponent range and support
for subnormals, not by type name or size, and each entry must be at least as
precise as both the original request and the preceding entry. Raising the
precision preserves the physical map, fitting set, output scale,
normalization, strict slack, requested accuracy and required contractivity
margin. If rebuilding a request would change its map or output scale, the
strategy returns `unsupported_request` before evaluating that entry's target. A
callable used at several precisions must represent the same function at each.

`StrategyResult::result`, `last` and `best` hold variants over the native
candidate types, to be inspected with `std::visit` or `std::get_if`. Methods
with the same scalar type share one alternative, and observations and history
are likewise grouped by type. `producing_precision()` and `stored_precision()`
identify the native representation, and `method()` the constructor. The
strategy never converts coefficients between precisions or transfers evidence
to a rounded polynomial. Only the first `stage_count` entries of `outcomes` were
reached; each records the method, the precision, the number of attempts and the
failure or acceptance.

When a later entry fails, candidates already retained under the chosen policy
are kept. An incomplete observation may provide a new `last` without replacing
an earlier `best`. A failed strategy remains a failure even if a retained
candidate is useful. To synthesize from such a candidate, submit it explicitly
through `make_approximation_phase_request()`: its fitting error does not
establish contractivity, and submitting it does not change the outcome of the
strategy.

## Constrained construction

`qsp_approximation_constrained.hpp`, part of `quest_qsvt::qsp_utils`, provides
`ConstrainedMinimax<ConstrainedMethod::simplex>` and
`ConstrainedMinimax<ConstrainedMethod::active_set>`, named `constrained_lp` and
`constrained_exchange`. Both work in binary64 for degrees up to 128, support
fixed-degree construction, and supply the resource plan needed to take part in
a retry strategy passed to `approximate_tolerance`. They accept a point callable
on the declared physical fitting intervals, which may be single points, and
enforce the requested parity; an odd request of degree zero is unsupported.

Both methods minimize the largest fitting error over a finite set of points,
subject to the separate bound `options.global_bound` on the polynomial at
global Chebyshev sample points. The bound must lie strictly between zero and
one and applies to the stored normalized polynomial, independently of
`normalization`, `strict_slack` and the contractivity margin required later;
nothing is rescaled after construction. The callable is evaluated at the
original physical nodes before they are mapped to the standard variable, so
that targets at isolated points are preserved.

The simplex method splits each free coefficient into positive and negative
parts, while the active-set method uses rank-revealing QR. Both add violated
constraints found by sampling and solve the finite problem again. The sampling
grid and the optimizer residual are numerical stopping criteria: success
provides a sampled fitting error and the optimizer's tolerance, but no uniform
fitting bound, certified minimax gap or evidence of contractivity, and a
violation between sample points can be missed. Synthesis still admits the
polynomial actually prepared.

With the normals of the active constraints as the columns of `A`,
column-pivoted QR gives `A P = Q R`. The descent direction is projected by
taking the trailing coordinates of `Q^T direction` and multiplying by `Q`, so
that a full-rank active set has exactly zero null-space component, without
subtracting nearly equal vectors in an ill-conditioned triangular solve. A
separate solve for the multipliers decides when an active constraint is
released, and the checks on rank, finite values, feasibility and stopping
remain in place.

If a separation pass finds a violated global constraint after the pass budget
is exhausted, the completed polynomial can be retained with
`completion_failure()`. For example, the coarse degree-three sign candidate
`(2/3)T1 - (1/6)T3` exceeds a requested bound of `1/2` at `3/4`, while the sum
of the absolute values of its coefficients is `5/6`. The construction therefore
fails that bound, even though the polynomial might pass synthesis admission if
submitted explicitly. The construction bound is never relaxed, and an
unsuccessful candidate is never submitted automatically.

`ConstrainedOptions` sets the numbers of initial and separation nodes, the
total number of optimizer iterations, the number of separation passes, and the
work and storage budgets of the construction. `resource_plan()` charges, before
the callable is first evaluated, the worst case for every permitted restart and
iteration, so a request may be rejected even though a run that converged early
would have used less. The modelled storage includes the samples, the
coefficients held during replacement, the finite matrix, the simplex or QR
workspace and the object descriptors; allocator overheads, unused capacity and
the memory of the runtime and callable are excluded. Neither budget measures
time or process memory, and the search and retention accounting is added
separately.

The formulation, the meaning of each result field and the primary references
are given in [Constrained minimax approximation](constrained_minimax.md). The
tests are `test/qsp_tools/remez/constrained_tests.cpp` and
`constrained_boundary_tests.cpp`.

## Composing approximation with synthesis

`qsp_approximation_synthesis.hpp`, part of the installed `quest_qsvt::qsp_solver`
target, connects the two stages. In namespace `qsp_tools::solvers`,
`make_approximation_phase_request(approximation, pipeline_options)` creates a
request for `run_qsp()` or `submit_qsp()` that shares the approximation's
immutable polynomial, without copying its coefficients or running another
admission algorithm. The usual preparation checks the support of the
polynomial, and synthesis establishes the required margin.

`run_approximation_qsp(executor, approximation, options)` returns an
`ApproximationSynthesisResult` holding both the approximation and the
`synthesis` result for the polynomial. `run_function_qsp(executor, algorithm,
function, fixed_request, options)` performs construction and synthesis as two
consecutive stages, running the chosen constructor exactly once. The optimizer
is configured through the algorithm and synthesis through `options.pipeline`;
the older `remez` field is not used on this route.

If the numerical constructor does not meet its own requirements,
`run_function_qsp()` stops before synthesis. The complete approximation is
returned with the failure only if its retention was requested and its storage
budget was reserved before construction. `run_approximation_qsp()` can still
submit such a retained polynomial, in which case admission is applied to it in
the ordinary way.

The polynomial acts on the standard variable
`t = (x - domain_map().center()) / domain_map().scale()`, and the physical block
encoding must use the same variable. The fitting error of the approximation
refers to the physical fitting set, whereas the synthesis certificates and
phase acceptance requirements refer to the response of the polynomial. The two
are not combined automatically into a certificate for the response to the
function, and a sampled fitting error gives no uniform guarantee.

Setting `options.retain_approximation_on_failure` keeps the completed
approximation when preparation or a later synthesis stage fails. The limit
`max_retained_approximation_bytes` uses the same storage model as
`modeled_storage_bytes()` and is reserved before the constructor runs; a later
failure shares the existing approximation rather than copying it. A successful
run returns both stages whatever this setting. The retention of the source,
normalized target, norm bound, admitted target and completion history is
controlled separately by `options.pipeline.retention`.

The required margin passed to synthesis is the larger of the approximation's
`required_contractivity_margin` and
`options.pipeline.required_contractivity_margin`; `completion_tolerance` is
unchanged. Neither the approximation error nor the optimizer's tolerance is
evidence of contractivity, which admission checks for the prepared polynomial
against that margin.

`make_function_phase_request()` remains available. The explicit operations are
preferable when the approximation is to be inspected or reused, or when a
bounded summary of a failure is wanted; the full Remez history has its own
retention option.

## Execution on caller-supplied HPX executors

Each request becomes a single graph of futures and dataflow operations on the
executor supplied by the caller. The graph context holds that executor together
with its floating-point environment, the admission of transient workspace, a
stable identity for the graph, and an observer. A request from
`make_function_phase_request()` begins with a Remez node; a polynomial request
begins with materialization. Both then pass through preparation, the
mandatory disc-norm admission, Weiss completion, the inverse NLFT, lowering for
the chosen route, any requested analysis and diagnostics, and finally the
publication of the result once all tasks have finished.

![Remez when requested, mandatory admission and numerical synthesis, followed by selected additional analysis in one HPX dependency graph.](../figures/qsp_solver_task_session.svg)

The admission stage computes the coefficient bound and, if necessary, bounded
refinement passes before producing the immutable admitted target; a reused
target supplies its existing bound without a norm task. `admit_qsp()` returns
at this point, whereas a synthesis request continues to Weiss completion with
the same bound. After admission, Weiss completion runs pointwise kernels as
separate tasks from 16,384 samples and residual coefficients from 65,536
pair operations; the forward and inverse NLFT create tasks for independent
subproblems only above 2,048 coefficients.

These thresholds are internal. The installed interface never starts or resizes
a runtime: the caller chooses `qsp_tools::execution::SequencedExecutor`, or
creates a `qsp_tools::execution::ScheduledExecutor` with
`qsp_tools::execution::make_scheduled_executor()` from an HPX thread pool that it
already owns, and the pool and its runtime must outlive every submitted future.
The command-line programs offer the convenience option
`--qsp-workers auto|N`. With one effective worker they use
`hpx::execution::sequenced_executor` and do not start HPX; with more, they start
a local HPX runtime, use its `default` pool with the `local-priority-fifo`
scheduler, and stop it once all QSP work has finished. With distributed QuEST
execution only one QSP worker is currently allowed.

Parallel execution does not change the order in which numerical results are
committed. Tasks write to preallocated indexed slots and are all joined before
the failure with the lowest index is selected; they never log or throw across
a task boundary. Arithmetic combinations, Weiss FFTs, refinement decisions,
report publication and the final outward-rounded reductions keep their serial
order, and every interval task sets and restores its rounding mode. Serial and
parallel execution therefore give the same coefficients, the same precedence
of errors, the same floating-point environment for the caller and the same
resource accounting.

### Weiss block dispatch

`weiss::Options::block_execution` selects a
`qsp_tools::execution::BlockExecution` policy, set for synthesis through
`PipelineOptions<Real>::completion`. The default, `BlockDispatch::individual`,
schedules each block as its own task. `BlockDispatch::bulk` runs all the
blocks of a batch as one scheduled inline bulk operation, and
`BlockDispatch::chunked` schedules groups of at most `blocks_per_chunk` blocks,
each run as an inline bulk operation. The chunk size must be positive, and
invalid policies are rejected. The sequenced executor accepts every policy
without starting HPX; the scheduled executor runs chunks in parallel on the
caller's pool.

The policy affects only the independent Weiss batches: interpolation
validation, demodulation, logarithms, exponentials and residual coefficients.
It changes neither the block boundaries nor the operations within a block.
Each block sets and restores its own floating-point environment, and no
submission or wait takes place inside that scope. FFTs, norm refinement, the
NLFT and the ordered residual reductions are dispatched as before. Work is
still attributed, and transient storage admitted, per block; these batches
request no transient scratch, because their buffers are already owned and
budgeted by the completion plan. Scheduler descriptors, futures and chunk
bookkeeping fall outside that buffer model, as they do for individual tasks.

Within each scheduled chunk the sender chain is `just`, `bulk` and `then`.
HPX's [default bulk receiver](https://github.com/TheHPXProject/hpx/blob/v2.0.0/libs/core/execution/include/hpx/execution/algorithms/bulk.hpp)
runs this scheduler-free input synchronously. The error and stopped channels
are converted to the existing infrastructure failure before the result becomes
an HPX future, so no public cancellation token is introduced. A successful join
waits for every block, and on failure the block with the lowest index is
reported; failures while registering or joining keep their existing
precedence. Whether a batch succeeds or fails, its future completes only after
every accepted callback has finished and every captured buffer has been
released, including after a partial registration.

Detached bulk execution on the scheduler is avoided on purpose. In the pinned
HPX 2.0
[thread-pool bulk implementation](https://github.com/TheHPXProject/hpx/blob/v2.0.0/libs/core/executors/include/hpx/executors/thread_pool_scheduler_bulk.hpp)
workers share one operation state, and an exception during registration can
signal an error before workers already accepted have finished; the
[future receiver](https://github.com/TheHPXProject/hpx/blob/v2.0.0/libs/core/execution/include/hpx/execution/algorithms/make_future.hpp)
also terminates on an unhandled stopped signal. The inline sender avoids
relying on either path for recovery. `test/qsp_tools/weiss_block_policy_tests.cpp`
checks that every policy produces the same reports; no policy is claimed to be
faster.

### Observation and optional Caliper output

The observer is a template parameter of the graph context. Ordinary execution
uses `NoopObserver`; a QSVT driver built with profiling support uses
`CaliperObserver`, choosing between the two precompiled variants once, when
the command line is parsed. The request type, Remez callable, executor and
every numerical node remain statically dispatched, so profiling adds no
virtual calls, type-erased callables or run-time numerical policy.

Caliper records events for graphs, tasks and edges, together with the stage,
node, outcome, stable root coordinates, worker policy, logical work and
transient-workspace weights attached to them. Observer calls preserve the
floating-point environment. The profiling window closes only once the whole
graph, including any catalogue retry, has finished; QuEST preparation and
execution are outside it.

### FFT backend and nested parallelism

All FFTs in the QSP code use `Eigen::FFT`, and the configuration selects a
single backend for the build and its consumers. `POCKETFFT`, the default, is
header-only; `FFTW` selects Eigen's FFTW backend and requires the FFTW packages
for double, single and long-double precision. The corresponding
`EIGEN_POCKETFFT_DEFAULT` or `EIGEN_FFTW_DEFAULT` definition is exported by
`qsvt_config`, so that templates instantiated in an application use the same
backend as the library. The two backends are not claimed to give bit-identical
results; each must satisfy the same certificates and tests.

HPX provides the recursive and pointwise parallelism, and no FFT thread team is
created inside an HPX task. The NLFT draws on a pool of exclusive Eigen FFT
lanes bounded in bytes, and a serial subtree holds at most one lane. With FFTW,
planning, warm-up and destruction of plans are serialized by a single lock that
preserves the caller's floating-point environment, while execution on a
prepared lane does not hold that lock. This keeps scheduler parallelism
separate from the life cycle of FFT plans and avoids oversubscribing the cores.

## Example: from synthesis to a transform

The example admits and synthesizes the contractive odd target
\f$P(x)=0.5x\f$, builds a standard QSVT transform of the identity matrix, and
checks that the resulting circuit has a non-zero register width. The source is
`docs/examples/qsp_synthesis.cpp`.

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

Link this program to `quest_qsvt::transforms`, which brings in the QSP solver
and the circuit libraries. An application that needs synthesis but not
transforms can link `quest_qsvt::qsp_solver` instead.

## Polynomial admission

Polynomials may be given in the monomial, Chebyshev, Hermite, Laguerre, Jacobi
or Laurent basis. Before synthesis:

1. every coefficient must be finite;
2. the tolerances must be finite, the required contractivity margin must lie
   strictly between zero and one, and the iteration limit and resource limits
   must be positive;
3. the analytic target must have a certified gap that can meet
   `required_contractivity_margin`;
4. classic output requires the converted Chebyshev target to be real and of a
   single parity, to within the configured tolerance; and
5. generalized Laurent targets must have non-negative support. The driver keeps
   the declared Laurent offset, and the solver rejects negative support rather
   than shifting it, which would change the polynomial.

The request factories and the graph return `PipelineFailure<Real>` rather than
throwing for ordinary admission or numerical failures. Its code and cause
distinguish invalid requests; failures of approximation, of polynomial
handling and of the norm computation; non-contractive targets; failures of the
NLFT and of the direct certificate; violated tolerances; and exhausted
resources.

For example, the analytic target \f$B(z)=z^2-0.5\f$ is not admissible, since
its modulus on the unit circle reaches \f$1.5\f$; the solver rejects it rather
than rescaling it. The target \f$0.6z^2-0.3\f$, whose supremum is at most
\f$0.9\f$, leaves a clear margin. This is a precondition of synthesis and says
nothing about whether either polynomial is a useful approximation.

`PipelineOptions<Real>` groups policies and tolerances by stage: Remez,
preparation, norm, Weiss completion, NLFT, the direct certificate, lowering and
the transient workspace of the graph each have their own limits. In
particular, `weiss::Options::max_work` defaults to \f$2^{33}\f$ logical
arithmetic operations, as do the work limits of the norm, preparation,
lowering and direct-certificate stages; the NLFT has its own plan policy.

Preparation checks both the stored input and the dense support needed by the
chosen route before any conversion or allocation of the target. For example, a
single non-zero Laurent coefficient at exponent 32 needs 33 dense entries. The
coefficient limit counts entries, the workspace limit counts bytes, and the
work limit counts logical operations, padding included. The Chebyshev and
Laurent routes use a conservative estimate of seven complex vectors and eight
operations per entry; other bases also account for the storage and work of
conversion. Each exhausted limit reports its own cause together with the
requested and available quantities, in these units. A count too large to
represent in polynomial storage is reported as an index overflow,
independently of the limits.

A retained source snapshot covers the stored input as before. If preparation
is later rejected, an already retained source is kept, but no materialized
target is claimed. Retention of the normalized target uses the admitted extent
of the target, including padding for a positive delay and excluding unused
trailing zeros of Laurent controls.

`weiss::Options::max_iterations` limits only the number of spectral
factorization attempts and does not limit refinement of the certified norm.
The certified norm treats coefficients below the threshold as exact zeros and
has its own grid, workspace and work limits. Its adaptive work limit is
cumulative over refinement passes: each norm report describes its own pass,
while the work recorded for the admission stage includes every coefficient
and refinement pass. Weiss factorization then starts with its own, separate
budget.

If the norm computation reaches a resource limit before deciding whether the
margin holds, its grid, workspace or work evidence is reported in the cause of
a norm-stage failure. Reaching the limit does not in itself prevent synthesis:
if the enclosure already establishes the required gap, factorization proceeds
with it.

The Weiss `max_work` figure counts logical arithmetic operations, not bytes,
memory, time or HPX tasks. The workspace figures model explicit buffers and
exclude allocator metadata and the private storage of the FFT backend, so they
do not limit process memory. The control route also checks the storage of the
returned gates in advance, and the phase route accounts for its coefficient,
recurrence and conversion-matrix buffers and the modelled conversion work
before converting the basis. Exhausted grid, workspace or work limits,
overflow in size calculations and allocation failures are all reported as a
`PipelineFailure` for the stage concerned.

## Retained evidence

A successful result owns its numerical output before any optional analysis
begins. The storage for that output is admitted under
`options.lowering.max_output_bytes`, independently of
`options.retention.max_bytes`, so setting the latter to zero without selecting
any retention still allows ordinary numerical output.

`result.retained` holds whichever of the source, prepared target, norm,
admitted value, completion and reflection data were selected, together with
the numerical output needed if a late failure has to be reported. Check that a
selected handle is present before dereferencing it. A completion report gives
the completed factor and its admission, residual, resource and termination
data; the state of an unfinished iteration is never presented as a completion
report.

The optional certificates keep shared references to the exact target and
output to which they refer. `analysis.max_owned_bytes` accounts for the data
kept alive in this way, separately from the scratch and work limits of the
direct certificate and from any retention selected upstream. The fast
reconstruction remains a diagnostic, and no analysis is ever enabled merely to
enrich a failure report.

A certificate may complete even though work submitted after it fails. Once the
graph has finished, the completed certificate and its scope are kept, and the
result's `execution_failure`, with the retained failure facts, records the
original cause and its location. A completed certificate is not discarded or
marked unavailable merely because later work failed. A failure of the root or
of publication after the numerical output is complete is reported in the same
field even when no analysis was requested; such a result still holds valid
numerical output, so an application that needs to know whether the operation
completed cleanly must also check `execution_failure`. A requested analysis
that could not be planned is reported as unavailable with the original cause;
an analysis that was not requested is simply absent.

The QSVT and Hadamard programs use the numerical output only if the graph
completed cleanly. A failure after the numerical stages becomes a driver error
carrying the original stage, index, cause and resource data. A failure of
optional analysis alone does not prevent the numerical output from being used.

A failed graph returns `PipelineFailure<Real>` with a stable stage and index, a
broad code and a specific cause, even when retention is disabled. For
polynomial requests, `options.retention` selects bounded upstream data to keep.
Every selection defaults to `false`, and selecting retention does not enable
response analysis or the fast diagnostic.

| Selection | Data retained, with prerequisites |
|---|---|
| `source` | Snapshot of the original polynomial |
| `normalized_target` | Prepared Laurent polynomial, its shift and its projection bound |
| `norm_bound` | Latest completed disc-norm enclosure and its normalized target |
| `admitted_target` | Reusable admitted value, with its source, normalized target and norm bound |
| `completion` | Completed Weiss report |
| `reflection_coefficients` | Completed reflection coefficients of the inverse NLFT |

`retention.max_bytes` bounds the cumulative storage of these selections,
independently of the budgets of the numerical stages, and a prerequisite
selected both directly and through another selection is reserved only once. A
completed norm bound can survive a rejected admission without an
`admitted_target` or scalar gap, and an admitted value can survive a later
completion failure without a completed factor and then be used for a new
synthesis request. Once admission succeeds, the scalar
`admitted_gap_lower_bound` accompanies any requested upstream data, whether or
not the full admitted value is retained.

Each requested item is allocated a slot and charged a conservative number of
bytes before the stage that produces it runs. The charge covers the payload,
the slot and the surrounding bookkeeping, but not allocator overheads or
process memory. If the retention limit is exceeded, or allocating a slot fails,
the result reports `retention_limit` or `retention_allocation_failure` with the
attempted cumulative charge and the limit; items committed earlier remain
available. Completed payloads are moved into shared immutable storage, so a
failure report shares the existing polynomials and reports without copying
them or allocating further, and may outlive the request and every stage.

For example, setting `nlft.max_resident_bytes` to one byte rejects inverse
planning after Weiss completion for small non-zero targets. The failure keeps
the requested source, the normalized target, the `admitted_gap_lower_bound` and
the completed Weiss report, together with the original NLFT resource cause and
its location. A prepared target does not by itself imply admission, and a
completed Weiss factor does not certify the lowered phases or controls. No NLFT
plan is attached when planning fails.

Once inverse planning has succeeded, a summary of the admitted plan accompanies
the requested upstream data through failures in placement, setup, submission,
task bodies and recoverable infrastructure, and exceptions raised by the root
future are converted without losing the latest committed data. Richer data
already attached by a stage is kept, and the original cause and location are
unchanged. The result becomes available only after all submitted work has
finished, every required resource has been released and observation of the
graph is complete.

`PipelineNlftEvidence::final_telemetry` is optional and is filled in only after
the workspace measurements have been taken; an absent measurement is not the
same as a measured zero. The other NLFT fields describe the admitted plan,
including its estimated resource requirements, rather than measured execution.

`make_function_phase_request()` remains a convenience operation that performs a
certified Remez approximation followed by numerical synthesis. It supports
selective retention of `source`, `normalized_target`, `norm_bound`,
`admitted_target`, `completion` and `reflection_coefficients`, with the
prerequisites above. Selecting `admitted_target` retains the full function
source even when `source` is false, and selecting only `norm_bound` retains its
normalized target without the source or the completion.

Source retention reserves, before Remez runs, a conservative bound on the full
Remez report, including the nested root histories. A complete report is kept
even when the optimizer stops without a certificate, and the retained source
and the approximation failure then share it; later stages keep earlier data
without reconstructing it. `retention.max_bytes` applies cumulatively to this
report and every other selected item.

With all retention flags false, no history is kept, for this operation too, so
`retention.max_bytes = 0` still permits numerical output; history must be
selected explicitly. When neither `source` nor `admitted_target` is selected, an
approximation failure records how the optimizer terminated without retaining
the full report, and a failure before construction has neither. The separately
composed approximation interfaces described earlier keep their own
approximation and error scope.

When a retained function-derived target is reused through
`make_admitted_phase_request()`, the new request's retention limit applies to
the selected full source report and the downstream data. The source is charged
with the same conservative bound as in the original request, plus its slot and
bookkeeping for reuse. Sharing the report avoids copying it but keeps it alive,
and if the limit for the selected source is too small, preparation rejects the
request before the source is attached to it.

Failure to acquire infrastructure, such as an HPX runtime, remains a separate
driver error and is never turned into a numerical failure or an
inverse-catalogue retry.

### Changes from earlier releases

The switch to numerical synthesis by default, and the new result types, are
independent of the correction to Laurent FFT exponents and residues. A caller
that wants ordinary numerical synthesis keeps its request factory and executor
and reads `result->numerical->phases` or `result->numerical->controls` instead
of inspecting an outcome variant. The same immutable numerical result is shared
by successful results, by data retained after a late failure and by results
rejected at acceptance.

| Earlier interface | Current interface |
|---|---|
| `PipelineReport<Real>` and the `outcome()` variant | `PhaseSynthesisResult` or `ControlSynthesisResult` for the route |
| Reflection and phase certificates always produced | Chosen through `options.analysis`, each with its own outcome |
| `collect_fast_diagnostic` | `analysis.fast_diagnostic`, disabled by default |
| Direct-certificate policy on the numerical request | `analysis.direct_certificate`, checked only when that analysis is selected |
| Response tolerances and `max_outward_response_error` on the request | Explicit certified acceptance requirements |
| `source()` and `reflection()` always retained | Selected shared handles in `retained`, plus summary numerical facts |
| Outer failure after the numerical output completed | `execution_failure` on the result, alongside the output and the analysis outcomes |
| Completion rejection reported only as an enumeration | `PipelineCompletionFailure` with the available stopping and resource facts |

A phase-response certificate refers to the normalized target. It shares that
target and the numerical phases, and does not keep a full Remez report merely
because the request came from a function. When a bound relative to the
original source is needed, request `analysis.phase_total_certificate`. This
includes the phase certificate as a prerequisite and produces the separate
`analysis.total_certificate` outcome; its reference to the source and its phase
proof are charged against `analysis.max_owned_bytes`, independently of history
retention. If that storage is insufficient, the target-scoped phase certificate
remains usable. A conversion from a basis other than Chebyshev without a
certified source-to-target bound has no total bound.

`PhaseRequirements::max_total_error` requires the separately selected total
bound; a target-scoped certificate alone does not provide it. The separation
means that an application concerned only with the final phase response need not
retain an unrelated approximation history, and that a bound relative to the
source cannot outlive the data that supports it.

`PipelinePartialEvidence::source`, `normalized_target`, `norm_bound`,
`admitted_target`, `completion` and `reflection_coefficients` hold
`shared_ptr<const T>`; test that a pointer is present before using `*` or `->`.
`PipelineNlftEvidence::final_telemetry` is optional, and its absence differs from
a measured zero. Completion failure facts also use optional fields where no
residual, iteration or grid was completed. The charged logical work may include
work that was admitted and then failed, and the modelled workspace is not a
measurement of memory.

The lower-level `weiss::complete()`, `weiss::interpolate_laurent()` and the
forward and inverse NLFT operations remain available for work on individual
components, and the Weiss error enumeration is unchanged. Applications should
use the request graph, so that admission, completion, inversion, lowering,
analysis and publication all run on the supplied executor.

For polynomial payloads in JSON, the driver constructs the polynomial in the
same way, from the following schema:

```json
{
  "coefficients": [0.0, 0.5],
  "basis": "Monomial",
  "parameters": [],
  "minimum_order": 0
}
```

The driver requires `coefficients` to be non-empty. `basis` defaults to
`Chebyshev`, `parameters` to an empty list and `minimum_order` to zero. Basis
parameters are interpreted as follows:

| Basis | Parameters used by the driver |
|---|---|
| Hermite | Optional first value, rounded to the integer Hermite kind. |
| Laguerre | Optional first value as \f$\alpha\f$. |
| Jacobi | Two required values, \f$\alpha\f$ and \f$\beta\f$. |
| Monomial, Chebyshev, Laurent | No basis parameter is used. |

Additional parameters are ignored with a warning. `minimum_order` is used only
as the offset of a Laurent polynomial; polynomials in other bases have offset
zero. The full JSON format is specified in
[File formats](../reference/file_formats.md).

## Importing phase data

Classic phases in JSON must state their convention rather than rely on the
order of the angles:

```json
{
  "convention": "pyqsp-wx-symmetric",
  "angles": [0.1, -0.2, 0.1]
}
```

The supported tags are `pyqsp-wx-symmetric` and `pyqsp-wx-laurent`. The angles
must be finite and non-empty, and symmetric phases must also be symmetric
modulo \f$2\pi\f$. Generalized controls use the `phi` and `psi` arrays of the
original paper; the older `theta` and `lambda` keys are rejected rather than
reinterpreted.

Converting between conventions can preserve the response while changing the
values and order of the phases. When comparing two tools, compare their action
at sample points rather than the angle vectors themselves.

## Verification against external tools

The C++ tests read committed reference results produced by external QSP tools,
without running those tools. They check the response on dense grids, the
lowering of phase conventions, the action of generalized controls, the
rejection of invalid inputs, and selected families of the inverse catalogue.

The reference results are regenerated deliberately, inside the pinned
environment, which provides py-qsp and nlft-qsp:

```bash
cmake --build --preset debug --target qsp_oracle_regen
```

Review the resulting changes as one would numerical source data: the native
mathematics libraries can alter the last few bits of the computed angles from
one platform to another. The test programs are described in
[Testing](../reference/testing.md).
