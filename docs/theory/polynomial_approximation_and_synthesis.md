# Polynomial approximation and phase synthesis

The library separates three questions that are often blurred together:

1. **Approximation:** which polynomial represents the target function on a
   stated domain?
2. **Completion:** can that polynomial be embedded in the unitary algebra
   required by QSP or GQSP?
3. **Synthesis:** which phases or SU(2) controls realize the completed object?

A good approximation can fail completion because it is non-contractive. A
completed polynomial can fail numerical synthesis. Conversely, a syntactically
valid phase sequence is not evidence that it approximates the intended
function.

## Coefficient and support semantics

`Polynomial<Scalar, Basis>` stores coefficients in increasing basis order.
For non-Laurent bases,

\f[
 p(x)=\sum_{k=0}^{N-1}c_k B_k(x),
\f]

and the stored offset is forced to zero. The supported bases are:

| Basis | \f$B_k\f$ and parameters | Evaluation route |
|---|---|---|
| Monomial | \f$x^k\f$ | Horner evaluation. |
| Chebyshev | \f$T_k(x)\f$ | Clenshaw recurrence. |
| Hermite | Physicists' form by default; `hermite_kind=0` selects probabilists' form. | Three-term recurrence. |
| Laguerre | Generalized Laguerre with `alpha`, default \f$0\f$. | Three-term recurrence. |
| Jacobi | Jacobi with `alpha` and `beta`, both default \f$0\f$. | Three-term recurrence. |
| Laurent | \f$z^k\f$ for positive or negative integer \f$k\f$. | Shifted Horner evaluation. |

For a Laurent polynomial with offset \f$m\f$, coefficient `c[i]` multiplies
\f$z^{m+i}\f$:

\f[
 p(z)=\sum_{i=0}^{N-1}c_i z^{m+i}.
\f]

The numerical support is the exponent set whose coefficients exceed a supplied
tolerance. Trimming leading Laurent zeros advances the offset so the function
does not change. At \f$z=0\f$, negative support is a pole; the real evaluation
path reports positive infinity rather than pretending the value is finite.

The parameter comments give the mathematical domains for generalized
Laguerre/Jacobi families. Construction itself does not turn those comments
into a universal parameter certificate, so callers must not treat mere object
construction as proof that every orthogonality condition holds.

## Symmetry, parity, and conversion

Standard QSP synthesis first converts its target to Chebyshev form. It selects
the parity of the largest real coefficient, retains real coefficients in that
class, and computes an outward bound for every discarded imaginary or
opposite-parity component. The bound must not exceed the requested tolerance.
If the retained Chebyshev degree is \f$d\f$, set
\f$x=\cos\theta\f$ and \f$z=e^{2i\theta}\f$. The implementation includes the
degree carrier \f$e^{id\theta}\f$, so the correspondence is

\f[
 e^{id\theta}c_kT_k(\cos\theta)\longmapsto
 \frac{c_k}{2}
 \left(z^{(d+k)/2}+z^{(d-k)/2}\right).
\f]

This follows from \f$T_k(\cos\theta)=\cos(k\theta)\f$. The carrier shifts both
Fourier exponents into the stored analytic range, and the common parity ensures
both powers of \f$z\f$ are integers. A mixed-parity or complex component beyond
the projection-residual budget is rejected as an invalid classic-QSP target.

The general polynomial conversion layer provides direct
Chebyshev–monomial, monomial–orthogonal, and selected Laurent conversions.
Chebyshev to Laurent builds the symmetric coefficient pair implied by
\f$T_k\f$. Laurent to Chebyshev is accepted only when positive and negative
coefficients have the required symmetry. Laurent to monomial rejects negative
allocated exponents.

Conversion through monomials can become ill-conditioned at high degree.
Chebyshev evaluation therefore stays in Clenshaw form when possible, and
orthogonal-basis fitting uses an SVD solve. These are stability strategies, not
a proof that every high-degree conversion is accurate.

## Contractivity and completion

Unitary signal processing requires a bounded response. The Weiss completion
implemented here begins with a Laurent target \f$B\f$. Mathematically it
requires strict contractivity,

\f[
 \lVert B\rVert_\infty<1.
\f]

Pipeline admission uses the independent positive `required_contractivity_margin`
\f$\delta\f$. If \f$[l,u]\f$
encloses the closed-unit-disc supremum of the exact prepared analytic target,
it retains a downward-rounded lower bound \f$g\f$ on \f$1-u\f$ and requires
\f$g\geq\delta>0\f$. A lower bound \f$l\geq1\f$ proves noncontractivity.
An insufficient established gap and an inconclusive bound stopped by a resource
cap are different typed failures. A resource-limited enclosure that already
establishes the requested gap can still admit the target.

The first pass uses a rigorous coefficient bound without adaptive work. When
it is insufficient, deterministic refinement is bounded by the requested norm
policy and stops once it establishes the margin. Generic norm accuracy alone
does not establish that margin. Directed subtraction matters at a boundary:
for the floating-point number immediately above \f$1/4\f$, the exact gap is
below \f$3/4\f$ even though ordinary nearest-rounded subtraction can return
\f$3/4\f$. The public boundary and refinement regressions are in
`test/qsp_tools/solvers/contractivity_structure_tests.cpp` and
`test/qsp_tools/pipeline/admission_threshold_tests.cpp`.

`completion_tolerance` separately bounds the completion residual. The low-level
standalone Weiss API retains its historical requirement of a gap strictly
larger than its supplied tolerance; the pipeline passes its independently
admitted target to completion. No approximation-error or optimizer-stopping
bound substitutes for actual-target admission.

It samples the unit circle, forms

\f[
 r(e^{i\theta})=\tfrac12\log\left(1-|B(e^{i\theta})|^2\right),
\f]

applies a discrete Schwarz transform, exponentiates, interpolates, and retains
the completion support required for \f$A\f$. A successful pair satisfies, up to
the reported bound,

\f[
 |A(z)|^2+|B(z)|^2\approx1
 \qquad (|z|=1).
\f]

The completion report retains an outward coefficient-\f$\ell_1\f$ upper bound
on this residual over the whole unit circle. The implementation increases the
sample count on successive attempts and accepts only when that bound is no
larger than the requested tolerance. It rejects non-finite, non-contractive,
or non-convergent inputs; a value at the contractivity boundary is not silently
clipped into the open unit ball.

## Inverse nonlinear Fourier synthesis

After completion, the inverse nonlinear Fourier transform factors the paired
Laurent data into reflection coefficients. The classic path uses their real
parts, explicitly restores mirror symmetry, and accepts the scalar phases only
after bounding the response of those actual exported values. The generalized
path maps a reflection coefficient \f$\gamma_j\f$ to

\f[
 \psi_j=\arctan|\gamma_j|,
 \qquad \phi_j=\arg(\gamma_j),
\f]

and constructs explicit \f$2\times2\f$ controls

\f[
 C(\psi,\phi)=
 \begin{bmatrix}
 \cos\psi&e^{i\phi}\sin\psi\\
 -e^{-i\phi}\sin\psi&\cos\psi
 \end{bmatrix}.
\f]

The final returned control is right-multiplied by

\f[
 K=\begin{bmatrix}0&-1\\1&0\end{bmatrix},
\f]

which moves the synthesized response from the upper-right to the upper-left
entry. GQSVT control admission later removes this known final factor and checks
the structural convention.

Before the unified reflection graph, a prepared analytic target whose support
begins at \f$m\f$ is normalized by multiplication with \f$z^{-m}\f$ and the
original shift is retained as evidence. The generalized Laurent request has a
narrower admission contract: it rejects negative support and preserves positive
support by zero-padding down to exponent zero before that normalization. This
distinction is covered by focused tests and is important when interpreting
delays.

A zero generalized target produces one final \f$K\f$ control. The classic and
generalized entry points reject empty or non-finite data and propagate typed
completion and NLFT failures.

The implementation follows the SU(2) inverse-NLFT approach analysed by Ni,
Sarkar, Ying, and Lin [1]. Its use here does not imply a blanket stability
guarantee outside the validated input and parameter regime of this code.

Laneve proves the mathematical equivalence between generalized QSP and the
SU(2) nonlinear Fourier transform, including the relation between analytic and
Laurent formulations [8]. Tao and Thiele provide the broader discrete-NLFT
setting used here as background: finite sequences, forward transformation,
inverse existence and uniqueness, and rational Riemann--Hilbert problems [9].
These sources motivate the shared reflection formulation; neither is the proof
of this implementation's finite-precision termination, outward residual
bounds, or direct reconstruction certificate. Those claims come from the
implemented admission/certification paths and their tests.

## Synthesis reports and evidence scope

`admit_qsp()` returns an immutable `AdmittedSynthesisTarget<Real>` on success,
without completion or response analysis. It owns the exact prepared polynomial,
its original source and route, the disc-norm enclosure and established gap.
The phase route applies the degree-carrier lift described above; the control
route interprets the converted Chebyshev coefficient sequence as an analytic
polynomial. A real-interval bound on a Chebyshev polynomial therefore cannot
be reused for a control interpretation of the same coefficients. Admission
always certifies the resulting stored analytic polynomial on the unit disc.

The admitted phase/control request factories reuse sufficient evidence only
for the original route and a covered positive margin. They preserve coefficient
identity and reject an uncovered margin without changing the evidence.
Copies share immutable owners. Optional failure retention distinguishes the
prepared target, a completed bound, and a successfully admitted target; none
implies that Weiss completion or later response analysis succeeded.

`run_qsp()` returns a route-specific numerical result. `PhaseSynthesisResult`
and `ControlSynthesisResult` own immutable numerical endpoints and compact
admission, completion and inverse facts. Optional retention keeps the exact
source, prepared target, completed factor or reflection coefficients. Optional
analysis produces separately scoped certificate or diagnostic outcomes; it is
not an admission or numerical-success requirement.

The retained completion groups its evidence by scope. `factor()` is the
completed Laurent factor. `admission()` owns the certified norm enclosure and
contractivity-gap lower bound, `residual()` owns the unit-circle residual upper
bound, `resources()` owns the iteration, grid, workspace, and work evidence,
and `termination()` records why a successful completion stopped. The
low-level `complete()` and `interpolate_laurent()` functions return
`std::expected`; callers must handle `weiss::Error` before using either value.

Mutable `Polynomial::coeffs_dense()` and non-Laurent `coeffs()` access remains
a non-resizable Eigen view. Element updates are allowed, while support growth
uses `set_coefficient()` or a checked factory. Those routes keep the admitted
exponent range attached to the polynomial and report exponent or resource
failure without invalidating it.

A phase request first converts the input to Chebyshev form, then projects it
onto the dominant real parity class. Its numerical facts retain an outward
`projection_upper_bound` for discarded components. An explicitly requested
`PhaseResponseCertificate` bounds the actual exported symmetric phases.
Both bounds start after
ordinary basis conversion, so neither certifies conversion from the caller's
original basis.

A control request produces `ControlSynthesisResult`. Its optional
`ReflectionResponseCertificate` applies before recovered coefficients are lowered through `atan`,
`arg`, trigonometric evaluation, and matrix construction; it therefore does not
certify the returned control matrices. Generalized control action remains
numerical verification evidence.

Failures retain a stage/index location, broad failure code, typed cause, and
any partial evidence published before the failing node. No value-only solver
adapter silently discards that evidence in the 0.4 interface.

## Deterministic task graph

One public `submit_qsp()` or `run_qsp()` call assembles one HPX future/dataflow
graph on the concrete executor supplied by its caller. A function request
starts with a Remez approximation leaf whose callable type is retained by the
request; a polynomial request starts with materialization. Both then share
target preparation, certified disc-norm admission, Weiss completion, inverse
NLFT, route-specific lowering, selected reconstruction analysis and diagnostics,
and drained result publication in the same graph context. Admission executes its
coefficient-bound and bounded-refinement passes before publishing one immutable
admitted target. A reusable request attaches its existing enclosure without a
norm task. The explicit admission endpoint seals here; synthesis continues
through completion. No later stage observes a partially committed admission
step.

Forward NLFT can evaluate its left and right recursive branches concurrently.
After they join, four independent polynomial products fill indexed slots; the
additions and subtractions are then performed serially in their mathematical
order. Inverse NLFT keeps the required dependency chain:

\f[
 \mathrm{up}\rightarrow\mathrm{transformed\ inputs}\rightarrow\mathrm{down}.
\f]

Only the four-product groups around the serial recursion and combine barriers
are tasked.

Weiss tasks independent validation, demodulation, logarithm, exponential, and
residual-coefficient work. Each residual task owns one output coefficient and
sums its terms in the same fixed order as sequenced execution. FFTs, iteration
and refinement decisions, and the final outward-rounded reduction remain
ordered nodes. The automatic task thresholds are 2,048 NLFT coefficients,
16,384 Weiss pointwise samples, and 65,536 Weiss residual pair operations.

Every dependency joins before report publication. Indexed joins choose the
lowest indexed failure, and logging happens after the join. Each numerical leaf
installs the graph's captured floating-point environment and restores the
worker environment; the caller environment is restored when the joined
operation returns. HPX futures, task descriptors, executor queues, and
scheduler storage are backend-private and do not alter logical workspace or
work reports.

The graph observer is a concrete template parameter. Ordinary public and
driver execution uses `NoopObserver`; a profiling-enabled QSVT driver uses a
separately instantiated `CaliperObserver`. The CLI selects between those
concrete session types before graph construction. Observer instrumentation
therefore does not erase the Remez callable, change executor specialization,
or introduce dynamic dispatch into numerical nodes.

## Remez approximation

The Remez entry point owns one concrete callable whose point, outward-interval,
and order-two interval-autodiff evaluations represent the same function. These
operations are constrained at the template boundary and statically dispatched;
copyable lvalues are copied, while movable rvalues may carry move-only state.
For degree \f$d\f$, the solver starts from \f$d+2\f$ Chebyshev-distributed
exchange points, solves the alternating system under round-to-nearest, and
rejects rank-deficient, non-finite, or excessive-residual solves. Before
references, target evaluations, or dense allocation, it checks the
representability and configured workspace of the explicit reference vector,
square system, and right-hand side. The model is
\f$((d+2)^2+2(d+2))\operatorname{sizeof}(T)\f$ bytes; allocator metadata and
backend-private factorization scratch are excluded.

`RemezReport<Real>` remains a checked invariant-bearing value: construction
validates its bounds, alternation, termination, root-isolation evidence, and
work record. This is an ordinary scientific consistency boundary, not a
callable-erasure or report-authority mechanism. Callable-dependent exchange,
critical-point, interval, and autodiff code is instantiated with the concrete
function type, matching the static architecture on which the certified solver
was built.

Global certification is not inferred from sampled convergence. The error's
first derivative is isolated over the complete domain using outward interval
callbacks. Each live interval is processed by range rejection, extended Newton,
Krawczyk, scalar Hansen--Sengupta, and finally deterministic subdivision. The
extended Newton image retains every component of division by a derivative
interval containing zero. Work, depth, iteration, queue, or precision exhaustion
therefore returns a partial isolation report with every unresolved root-
preserving region; it never silently drops a branch.

The scalar extended interval-Newton construction follows Hansen's globally
convergent real-root method [3]. The multivariate Hansen--Sengupta contractor
uses the sequential, preconditioned Gauss--Seidel update described by Hansen
and Sengupta [5]; that citation records the algorithm's provenance, not a claim
that every extended-division variant inherits an existence theorem from that
paper.

Strict-inclusion evidence is attached only when one nonempty contractor image
lies coordinatewise in the interior of its parent. Under the documented
coherent continuously differentiable function and derivative/Jacobian contract,
with a validated nonsingular preconditioner where one is used, this is the
interval-Newton existence-and-uniqueness test treated by Krawczyk and Neumaier
[6]. Split images and images touching a parent boundary receive no such
strict-inclusion evidence.

For an interval \f$X\f$ with midpoint \f$m\f$, the first contractor starts from

\f[
 N(X)=m-\frac{f(m)}{f'(X)},\qquad m=\operatorname{mid}(X),
\f]

intersects every extended image component with the parent, and normalizes the
result without filling gaps. Independent evidence records root existence,
uniqueness, achieved width, contractor provenance, and unresolved reason.
Second-derivative classification is `LocalMinimum`, `LocalMaximum`,
`StationaryInflection`, or `Undetermined`; `Undetermined` makes no inflection
claim.

Remez evaluates the error enclosure on certified stationary boxes, unresolved
boxes, and domain boundaries. A rigorous upper bound is paired with the weakest
strict alternating lower witness. `Certified` requires complete stationary
isolation and either a certified strict-alternation gap or a certified zero-error
whole-domain bound. Otherwise the report terminates as `IterationLimit`,
`StationaryIsolationIncomplete`, or `InsufficientAlternation`; the exchange grid
only chooses the next deterministic candidate and is never a certification
substitute.

## Explicit numerical barycentric construction

`qsp_approximation_barycentric.hpp` installs the additional static strategy
`approximation::BarycentricRemez<Real>`. Pass it explicitly to `approximate()`
or to the tuple of methods in `approximate_tolerance()`. The existing certified
Remez default is unchanged. A request describes a degree-at-most space, the
physical interval, fitting set, normalization and strict slack; the strategy
receives the already scaled target. Its stored Chebyshev coefficients act on
the standard variable, and `evaluate()` preserves the physical mapping.

The supported objective is unweighted absolute error on one complete real
interval, with unrestricted parity. Requested even or odd spaces, disconnected
sets and proper subinterval fitting sets return `unsupported_request`; there
is no weighted-objective option. Observed symmetry of an unrestricted problem
does not establish support for a constrained approximation space.
Before target evaluation, the stored center/scale map must reproduce both
physical endpoints from standard coordinates `-1` and `1` under nearest
rounding. Domains that fail this representability check return
`unsupported_request`, as for FFT interpolation. This prevents endpoint-based
sampling from describing a different map from the published polynomial.

For distinct ordered references, polynomial barycentric weights and the
alternating residual amplitude cancel the highest interpolation degree in
exact arithmetic [10]. This implementation uses normalized logarithmic weights
and compensated sums. Floating-point weights may instead describe a rational
trial, so a DCT-II conversion constructs the stored Chebyshev polynomial and
observations compare that polynomial with both the target and trial evaluator.
Actual stored-polynomial residuals determine reference exchange. Extrema are
located on a finite grid and refined by a bounded golden search. This search
does not establish completeness, a uniform fitting-error bound, or a minimax
optimality certificate. `sampled_maximum` and `optimizer_stopping` remain
numerical observations; neither is contractivity admission.

`BarycentricRemezOptions` independently limits iterations, sampling, refinement,
logical work and modeled producer workspace. `resource_plan()` checks a
conservative tariff before target evaluation or producer allocation. Common
result ownership, search observations and retained candidates have additional
limits. Workspace counts explicit scalar buffers and container descriptors,
excluding allocator, executor and callable storage; it is not an RSS limit.
Both executor choices run the same ordered numerical leaf under nearest
rounding and restore the worker's incoming rounding mode.

Malformed or coalescing references produce `invalid_request`.
Unrepresentable relative weights, ill-conditioned trial evaluations,
non-finite arithmetic and excessive sampled conversion discrepancy produce
`construction_failure`. Inadequate extrema, decreasing or stalled exchange,
and iteration exhaustion produce `nonconvergence`. Stopping requires either
an observed maximum residual at most `optimizer_tolerance`, or alternating
reference residuals whose spread from the observed maximum is at most that
tolerance. This requirement concerns numerical exchange, not the presence of
a uniform or minimax proof. Representability overflow
and admitted-budget exhaustion remain `resource_overflow` and `resource_limit`.
The common explicit retry tuple governs which later strategy may run; no
implicit degree, method or precision retry is introduced. Once conversion
validation and residual observations finish, a complete polynomial can survive
a subsequent failure. Its `completion_failure()` records the unmet producer
condition. Fixed construction rejects it; search can retain it as `last` and
stops before a fitting-criterion observation, without replacing a previously
observed `best`. The function-to-synthesis convenience operation likewise
stops and retains it only when requested. Explicit resubmission of that retained
polynomial uses ordinary admission and may succeed.

Completed approximations compose with the ordinary synthesis boundary.
Classic phase synthesis still requires its projection tolerance to cover
discarded opposite-parity components. It admits the actual prepared target,
independently of the constructor's sampled fitting error and stopping rule.
Optional response analysis remains separate from numerical construction and
admission. Mixed-parity coefficients can enter
`make_polynomial_control_request(source.polynomial())` using the control
route's documented analytic-coefficient interpretation; this does not relabel
the real Chebyshev response as an identical generalized response.

The focused public tests are
`test/qsp_tools/solvers/barycentric_construction_tests.cpp`,
`barycentric_boundary_tests.cpp`, `barycentric_retention_tests.cpp` and
`barycentric_synthesis_tests.cpp`, together with the installed
consumer `test/install/qsp_fft_consumer/barycentric.cpp`. The actual-output
exporter and `test/qsp_tools/solvers/mathematics/barycentric_actual_outputs.wl`
compare representative converted coefficients against independent
high-precision equioscillation equations. These numerical comparisons are not
uniform-error proofs or performance evidence.
The focused `barycentric_mapping_tests.cpp` regression and
`mathematics/barycentric_mapping_outputs.wl` worksheet additionally check a
narrow binary64 interval with an asymmetric rounded midpoint. The worksheet
decodes actual public outputs exactly and checks finite residual observations;
it does not establish a uniform-error bound.

## Solver controls and typed failures

`PipelineOptions<Real>` owns independent approximation, preparation, norm,
completion, NLFT, lowering and transient-graph policies. Its projection tolerance
defaults to \f$10^{-12}\f$, and its independent required contractivity margin and
Weiss residual stopping budget each default to \f$2\times10^{-12}\f$.
The completion residual remains mandatory. It is not an application-response
bound.

Additional response certificates are explicitly selected under `analysis` and
have their own work, workspace and retained-association bounds. Producing a
certificate preserves its actual established bound without applying an
application tolerance. `require_certified()` separately accepts or rejects the
completed result against phase or reflection requirements; rejection retains
that result and does not repeat any numerical work.

A phase application total can compose its exported-phase response bound with
source approximation and parity projection only where those scopes support the
sum. Ordinary basis conversion has no certified conversion-error bound, so
non-Chebyshev source conversion does not gain an application-total guarantee.
Generalized controls have no lowered-control response certificate or total in
this release. Reflection evidence remains useful within its pre-lowering scope.
Disabled analysis does not validate dormant certificate resource limits.
Active numerical tolerances and resource caps retain their documented ranges.

`weiss::Options` defaults `max_grid_size` to \f$2^{20}\f$,
`max_workspace_bytes` to \f$2^{30}\f$, and `max_work` to \f$2^{33}\f$.
Its `max_iterations` controls Weiss spectral-factorization attempts only, not
disc-norm refinement or Remez exchange. Remez has its own checked
`RemezOptions<Real>` and explicit alternation-system workspace admission.

Certified norm admission retains an exact-zero coefficient tail and receives
its configured grid, workspace, and adaptive logical-work limits. Refinement
passes share that adaptive-work allowance. Each norm report describes its own
pass; admission observations count all passes, including the initial bound.
Spectral factorization receives its separate completion limits independently;
admission does not consume the completion stage's allowance. The workspace
model counts deterministic explicit buffers, not allocator metadata, backend-private FFT
scratch, or process RSS. Logical work is a deterministic arithmetic-operation
model, not a byte allowance or a process-RSS limit. A norm enclosure stopped by
a resource cap may still prove contractivity through its conservative upper
bound. Such a proven-safe target proceeds; an undecided enclosure maps its
resource dimension to a located `PipelineFailure` with the corresponding typed
Weiss cause at the norm stage.

`PipelineFailure` separates request, approximation, tolerance, polynomial,
norm, completion, NLFT, phase-convention, and infrastructure causes.
`PipelineCompletionFailure` combines the Weiss cause with available scalar
stopping/resource facts, without exposing unfinished factors. Additional
analysis has a separately typed failure outcome. A failure's stable stage/index
location identifies where the graph stopped; `available_evidence()` retains
successfully published upstream evidence. After numerical output completes,
recoverable publication or scheduling failure instead preserves that output in
the route result with a separate `execution_failure`. Requested analysis that
did not complete is unavailable; unrequested analysis remains absent.
Resource exhaustion and representability overflow use the broad
`resource_limit` code while retaining the more specific typed cause.
Generalized Laurent targets must have nonnegative support; a negative support
offset is rejected rather than removed by a phase shift. Phase preprocessing
counts explicit coefficient, recurrence-vector, and conversion-matrix buffers
and modeled conversion work, while excluding allocator metadata and Eigen/FFT
backend-private scratch.
The Weiss and critical-point layers retain more specific enums, including
sup-norm and directed-rounding failures, insufficient contractivity margin,
invalid domain, derivative/interval failures, exhausted work, and absence of
roots.

These categories describe where the computation stopped; they are not
interchangeable estimates of approximation error.

## Worked parity example

Let

\f[
 p(x)=0.2T_0(x)+0.3T_2(x).
\f]

The significant Chebyshev indices are even and \f$d=2\f$, so classic conversion
is admissible. It contributes Laurent terms at exponents \f$0,1,2\f$: the
\f$T_0\f$ contribution duplicates at exponent one and the implementation's
accumulation restores its full constant contribution. Adding a nonzero
\f$T_1\f$ coefficient whose projection residual exceeds the requested tolerance
would make the classic path reject the target before Weiss completion.

For generalized synthesis, the public polynomial payload route removes the
classic real/single-parity requirement, but it still must pass its conversion,
contractivity, completion, and inverse-NLFT checks.

There is a repository-specific coefficient convention at that entry point.
A Laurent input is used as an analytic Laurent target, subject to its
nonnegative-support rule. A non-Laurent input is first converted to Chebyshev
form and the resulting Chebyshev coefficient vector is then interpreted as the
coefficients of an analytic monomial in the GQSP variable. That is the current
implementation contract; it is not the same operation as evaluating the
Chebyshev series and relabelling its basis afterward.

## Primary sources

1. Hongkang Ni, Rahul Sarkar, Lexing Ying, and Lin Lin,
   [*Inverse nonlinear fast Fourier transform on SU(2) with applications to quantum signal processing*](https://arxiv.org/abs/2505.12615).
2. Danial Motlagh and Nathan Wiebe,
   [*Generalized Quantum Signal Processing*](https://arxiv.org/abs/2308.01501).
3. Eldon Hansen,
   [*A globally convergent interval method for computing and bounding real roots*](https://doi.org/10.1007/BF01932020),
   *BIT* 18, 415--424 (1978).
4. R. Krawczyk,
   [*Newton-Algorithmen zur Bestimmung von Nullstellen mit Fehlerschranken*](https://doi.org/10/css7z9),
   *Computing* 4, 187--201 (1969).
5. Eldon Hansen and Saumyendra Sengupta,
   [*Bounding solutions of systems of equations using interval analysis*](https://www.math.rug.nl/~gert/documents/2010/interval/hansen_sengupta.pdf),
   *BIT* 21, 203--211 (1981).
6. Rudolf Krawczyk and Arnold Neumaier,
   [*An improved interval Newton operator*](https://doi.org/10.1016/0022-247X(86)90303-3),
   *Journal of Mathematical Analysis and Applications* 118, 194--207 (1986).
7. Hermann Schichl, Ferenc Domes, Tiago Montanher, and Kevin Kofler,
   [*Interval unions*](https://doi.org/10.1007/s10543-016-0632-y),
   *BIT Numerical Mathematics* 57, 531--556 (2017).
8. Lorenzo Laneve,
   [*Generalized Quantum Signal Processing and Non-Linear Fourier Transform are equivalent*](https://arxiv.org/abs/2503.03026),
   arXiv:2503.03026v2 (2025).
9. Terence Tao and Christoph Thiele,
   [*Nonlinear Fourier Analysis*](https://arxiv.org/abs/1201.5129),
   arXiv:1201.5129v1 (2012).
10. Ricardo Pachón and Lloyd N. Trefethen,
    [*Barycentric-Remez algorithms for best polynomial approximation in the chebfun system*](https://doi.org/10.1007/s10543-009-0240-1),
    *BIT Numerical Mathematics* 49, 721–741 (2009), Theorems 2.1–2.2 and Section 3.

## Implementation evidence

Representation, evaluation, support, conversion, and norm semantics were
checked against `src/qsp_tools/utils/include/polynomial/`. Remez and interval
claims were checked against `src/qsp_tools/utils/include/remez.hpp` and
`src/qsp_tools/utils/include/critical_points/`. Completion and factorization
were checked against `src/qsp_tools/utils/include/weiss.hpp`,
`src/qsp_tools/utils/include/nlft.hpp`, and
`src/qsp_tools/solvers/include/qsp_solver.hpp`. Boundary examples and failure
behavior were checked against the route-specific tests under
`test/qsp_tools/solvers/`, `test/qsp_tools/unit_tests_poly.cpp`, and the
critical-point, Remez, and polynomial-norm tests under `test/qsp_tools/`.
