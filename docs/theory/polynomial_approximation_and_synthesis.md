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

The documentation of the generalized Laguerre and Jacobi parameters gives
their mathematical domains, but constructing a polynomial does not verify every
orthogonality condition, and successful construction should not be taken as
proof that they hold.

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
used here starts from a Laurent target \f$B\f$ and requires, mathematically,
strict contractivity,

\f[
 \lVert B\rVert_\infty<1.
\f]

Admission uses a separate positive margin \f$\delta\f$, the
`required_contractivity_margin`. If \f$[l,u]\f$ encloses the supremum of the
prepared analytic target over the closed unit disc, admission computes a
downward-rounded lower bound \f$g\f$ on \f$1-u\f$ and requires
\f$g\geq\delta>0\f$, while \f$l\geq1\f$ proves that the target is not
contractive. A gap that is established but too small and a bound left
inconclusive by a resource limit are reported as different failures; an
enclosure computed under a resource limit that already establishes the
required gap admits the target.

The first attempt uses a rigorous bound computed from the coefficients,
without adaptive work. If it is insufficient, deterministic refinement
proceeds within the limits of the norm policy and stops as soon as the margin
is established; accuracy of the norm in general does not establish the margin.
Directed subtraction matters near the threshold: for the floating-point number
immediately above \f$1/4\f$ the exact gap is below \f$3/4\f$, although
subtraction rounded to nearest can return \f$3/4\f$. These cases are tested in
`test/qsp_tools/solvers/contractivity_structure_tests.cpp` and
`test/qsp_tools/pipeline/admission_threshold_tests.cpp`.

`completion_tolerance` bounds the residual of the completion separately. The
standalone low-level Weiss interface keeps its original requirement of a gap
strictly larger than the supplied tolerance, while the pipeline passes the
target it has admitted to the completion. No bound on the approximation error
or on the optimizer's stopping substitutes for admission of the actual target.

The completion samples the unit circle, forms

\f[
 r(e^{i\theta})=\tfrac12\log\left(1-|B(e^{i\theta})|^2\right),
\f]

applies a discrete Schwarz transform, exponentiates, interpolates, and keeps
the support of \f$A\f$ that the completion requires. A successful pair
satisfies, to within the reported bound,

\f[
 |A(z)|^2+|B(z)|^2\approx1
 \qquad (|z|=1).
\f]

The completion report records an outward-rounded upper bound on this residual
over the whole unit circle, obtained from the \f$\ell_1\f$ norm of the
coefficients. The number of samples increases on successive attempts, and a
completion is accepted only when the bound does not exceed the requested
tolerance. Non-finite, non-contractive and non-convergent inputs are rejected;
a value on the boundary of contractivity is not silently moved into the open
unit ball.

## Inverse nonlinear Fourier synthesis

After completion, the inverse nonlinear Fourier transform factors the pair of
Laurent polynomials into reflection coefficients. The classic route uses their
real parts, restores the mirror symmetry explicitly, and accepts the scalar
phases only after bounding the response of the values actually exported. The
generalized route maps each reflection coefficient \f$\gamma_j\f$ to

\f[
 \psi_j=\arctan|\gamma_j|,
 \qquad \phi_j=\arg(\gamma_j),
\f]

and constructs the \f$2\times2\f$ controls

\f[
 C(\psi,\phi)=
 \begin{bmatrix}
 \cos\psi&e^{i\phi}\sin\psi\\
 -e^{-i\phi}\sin\psi&\cos\psi
 \end{bmatrix}.
\f]

The last control is multiplied on the right by

\f[
 K=\begin{bmatrix}0&-1\\1&0\end{bmatrix},
\f]

which moves the synthesized response from the upper-right to the upper-left
entry. When a GQSVT transform is constructed, this known factor is removed and
the convention checked.

Before the reflection stage, a prepared analytic target whose support begins
at \f$m\f$ is normalized by multiplying by \f$z^{-m}\f$, and the original shift
is recorded. Generalized Laurent requests are more restricted: negative support
is rejected, and positive support is padded with zeros down to exponent zero
before this normalization. The difference matters when interpreting delays.

A zero generalized target yields a single control, \f$K\f$. Both the classic and
the generalized entry points reject empty and non-finite data, and report
failures of the completion and of the NLFT.

The implementation follows the SU(2) inverse-NLFT approach analysed by Ni,
Sarkar, Ying and Lin [1]. Its use here implies no general stability guarantee
beyond the inputs and parameters for which this code has been validated.

Laneve proves the equivalence of generalized QSP and the SU(2) nonlinear
Fourier transform, including the relation between the analytic and the
Laurent formulations [8]. Tao and Thiele provide the wider setting of the
discrete NLFT used here as background: finite sequences, the forward transform,
existence and uniqueness of the inverse, and rational Riemann–Hilbert problems
[9]. These works motivate the common reflection formulation, but neither proves
this implementation's termination in finite precision, its outward-rounded
residual bounds or its direct reconstruction certificate; those claims rest on
the admission and certification code and its tests.

## Synthesis results and the scope of their evidence

On success, `admit_qsp()` returns an immutable `AdmittedSynthesisTarget<Real>`,
without completion or response analysis. It holds the prepared polynomial, its
original source and route, the disc-norm enclosure and the established gap. The
phase route applies the degree-carrier lift described above, whereas the
control route reads the converted Chebyshev coefficients as an analytic
polynomial; a bound for a Chebyshev polynomial on the real interval therefore
cannot be reused when the same coefficients are interpreted as controls. In
either case admission certifies the stored analytic polynomial on the unit
disc.

The factories for admitted phase and control requests reuse this evidence only
for the original route and a margin that it covers. They keep the coefficients
unchanged, and reject a margin that is not covered without altering the
evidence. Optional retention on failure distinguishes a prepared target, a
completed bound and an admitted target; none of them implies that Weiss
completion or any later analysis succeeded.

`run_qsp()` returns a result specific to the route. `PhaseSynthesisResult` and
`ControlSynthesisResult` hold the immutable numerical output together with
summary facts about admission, completion and inversion. Optional retention
keeps the source, the prepared target, the completed factor or the reflection
coefficients, and optional analysis produces certificates or diagnostics, each
with its own scope; neither is required for admission or for numerical
success.

The retained completion groups its evidence by scope: `factor()` is the
completed Laurent factor, `admission()` holds the certified norm enclosure and
the lower bound on the gap, `residual()` the upper bound on the residual over
the unit circle, `resources()` the iteration, grid, workspace and work data, and
`termination()` records why the completion stopped. The low-level `complete()`
and `interpolate_laurent()` functions return `std::expected`, and callers must
handle `weiss::Error` before using the value.

`Polynomial::coeffs_dense()`, and `coeffs()` for bases other than Laurent,
return views that allow coefficients to be modified but not resized. The
support is extended through `set_coefficient()` or a checked factory, which
keep the admitted exponent range attached to the polynomial and report
exponent or resource failures without invalidating it.

A phase request first converts its input to Chebyshev form and then projects it
onto the dominant real parity class, recording an outward-rounded
`projection_upper_bound` on the discarded part. A requested
`PhaseResponseCertificate` bounds the response of the symmetric phases actually
exported. Both bounds start after the conversion of basis, so neither covers
the conversion from the caller's original basis.

A control request produces a `ControlSynthesisResult`. Its optional
`ReflectionResponseCertificate` applies before the recovered coefficients pass
through `atan`, `arg`, trigonometric evaluation and the construction of the
matrices, and therefore does not certify the returned controls; the action of
generalized controls is verified numerically.

A failure records its stage and index, a broad failure code, a specific cause
and any partial evidence produced before the failing step, and no interface
discards that evidence.

## The task graph

A call of `submit_qsp()` or `run_qsp()` builds one HPX graph of futures and
dataflow operations on the executor supplied by the caller. A function request
starts with a Remez approximation, whose callable type the request retains,
and a polynomial request with materialization; both then share preparation of
the target, certified disc-norm admission, Weiss completion, the inverse NLFT,
lowering for the route, any selected reconstruction analysis and diagnostics,
and publication of the result once all work has finished. Admission runs the
coefficient bound and the bounded refinement passes before producing a single
immutable admitted target, and a reused request supplies its existing
enclosure without a norm task. `admit_qsp()` returns at this point, whereas
synthesis continues with the completion; no later stage sees a partially
completed admission.

The forward NLFT may evaluate its left and right recursive branches
concurrently. Once they have joined, four independent polynomial products fill
indexed slots, and the additions and subtractions are then performed serially
in their mathematical order. The inverse NLFT keeps the required chain of
dependencies,

\f[
 \mathrm{up}\rightarrow\mathrm{transformed\ inputs}\rightarrow\mathrm{down},
\f]

and only the groups of four products around the serial recursion and
combination steps run as separate tasks.

Weiss completion runs validation, demodulation, logarithms, exponentials and
residual coefficients as independent tasks. Each residual task computes one
output coefficient, summing its terms in the same fixed order as sequenced
execution; the FFTs, the decisions about iteration and refinement, and the
final outward-rounded reduction remain ordered steps. Tasks are created only
above 2,048 NLFT coefficients, 16,384 Weiss pointwise samples and 65,536 Weiss
residual pair operations.

Every dependency is joined before the result is published. Indexed joins
report the failure with the lowest index, and logging takes place after the
join. Each numerical task sets the floating-point environment captured by the
graph and restores the worker's environment afterwards, and the caller's
environment is restored when the operation returns. HPX futures, task
descriptors, executor queues and scheduler storage are private to the backend
and do not enter the workspace or work figures.

The observer is a template parameter of the graph. Ordinary execution uses
`NoopObserver`, and a QSVT driver built with profiling uses a separately
instantiated `CaliperObserver`, chosen before the graph is constructed.
Instrumentation therefore neither erases the type of the Remez callable nor
changes the executor or introduces dynamic dispatch into the numerical steps.

## Remez approximation

The Remez entry point takes a single callable whose point, outward-rounded
interval and second-order interval-autodiff evaluations represent the same
function. These requirements are expressed as template constraints and
dispatched statically; copyable lvalues are copied, and movable rvalues may
carry state that can only be moved. For degree \f$d\f$, the solver starts from
\f$d+2\f$ exchange points distributed as Chebyshev points, solves the
alternating system with rounding to nearest, and rejects rank-deficient,
non-finite or inaccurate solves. Before evaluating the target or allocating
dense storage, it checks that the reference vector, the square system and the
right-hand side are representable and fit the configured workspace, modelled as
\f$((d+2)^2+2(d+2))\operatorname{sizeof}(T)\f$ bytes, excluding allocator
metadata and the private scratch of the factorization.

`RemezReport<Real>` checks its own invariants: construction validates the
bounds, the alternation, the termination, the evidence from root isolation and
the work record. The exchange, critical-point, interval and autodiff code that
depends on the callable is instantiated with its concrete type, in keeping with
the static design of the certified solver.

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

## Barycentric construction

`qsp_approximation_barycentric.hpp` provides a further strategy,
`approximation::BarycentricRemez<Real>`, which is passed explicitly to
`approximate()` or within the tuple of methods given to
`approximate_tolerance()`; the certified Remez default is unchanged. A request
describes the space of polynomials of at most the given degree, the physical
interval, the fitting set, the normalization and the strict slack, and the
strategy receives the target already scaled. The stored Chebyshev coefficients
act on the standard variable, and `evaluate()` applies the physical map.

The supported objective is the unweighted absolute error on a single complete
real interval, with unrestricted parity. Even or odd spaces, disconnected sets
and fitting sets that are proper subintervals return `unsupported_request`, and
there is no weighted objective. Symmetry observed in an unrestricted problem
does not imply support for a restricted space. Before the target is evaluated,
the stored centre and scale must reproduce both physical endpoints from the
standard coordinates `-1` and `1` under rounding to nearest; otherwise the
request returns `unsupported_request`, as for FFT interpolation. This prevents
sampling at the endpoints from describing a different map from that of the
stored polynomial.

For distinct ordered reference points, the polynomial barycentric weights and
the alternating residual amplitude cancel the highest interpolation degree in
exact arithmetic [10]. The implementation uses normalized logarithmic weights
and compensated sums. Since weights in floating point may instead describe a
rational trial function, the stored Chebyshev polynomial is constructed by a
DCT-II, and observations compare that polynomial with both the target and the
trial evaluator; the exchange of reference points is driven by the residuals of
the stored polynomial. Extrema are located on a finite grid and refined by a
bounded golden-section search, which establishes neither completeness, nor a
uniform bound on the fitting error, nor minimax optimality. `sampled_maximum` and
`optimizer_stopping` remain numerical observations and do not amount to
contractivity admission.

`BarycentricRemezOptions` limits the iterations, the sampling, the refinement,
the logical work and the modelled workspace independently, and
`resource_plan()` checks a conservative charge before the target is evaluated or
any storage allocated. The shared storage of results, search observations and
retained candidates has its own limits. The workspace counts explicit scalar
buffers and container descriptors, excluding the storage of the allocator, the
executor and the callable, and does not limit process memory. With either
executor the same ordered computation runs with rounding to nearest, and the
worker's previous rounding mode is restored.

Malformed or coinciding reference points give `invalid_request`. Relative weights
that cannot be represented, ill-conditioned evaluations of the trial function,
non-finite arithmetic and an excessive discrepancy in the sampled conversion give
`construction_failure`. Inadequate extrema, a decreasing or stalled exchange and
exhausted iterations give `nonconvergence`. Stopping requires either an observed
maximum residual of at most `optimizer_tolerance`, or alternating residuals at
the reference points whose spread from the observed maximum is within that
tolerance; this is a criterion for the numerical exchange, not a uniform or
minimax proof. Overflow in size calculations and exhausted budgets give
`resource_overflow` and `resource_limit`. Later strategies run only as permitted
by the retry tuple, and no degree, method or precision is retried implicitly.

Once the conversion has been validated and the residuals observed, a complete
polynomial can be kept after a later failure, with `completion_failure()`
recording the requirement that was not met. A fixed construction rejects it; a
search can keep it as `last`, stopping before its fitting criterion is evaluated
and without replacing an earlier `best`, and the operation composing a function
with synthesis likewise stops and keeps it only if requested. Such a polynomial
can still be submitted explicitly, is then admitted in the ordinary way, and may
succeed.

Completed approximations enter synthesis in the ordinary way. Classic phase
synthesis still requires its projection tolerance to cover the discarded
components of the opposite parity, and admits the prepared target
independently of the constructor's sampled error and stopping rule; optional
response analysis is separate from both construction and admission.
Coefficients of mixed parity can be passed to
`make_polynomial_control_request(source.polynomial())`, which reads them as
analytic coefficients, as documented for the control route; this does not turn
the real Chebyshev response into an identical generalized response.

The tests are `test/qsp_tools/solvers/barycentric_construction_tests.cpp`,
`barycentric_mapping_tests.cpp` (a narrow binary64 interval with an asymmetric
rounded midpoint) and `barycentric_synthesis_tests.cpp`.

## Solver options and failures

`PipelineOptions<Real>` holds separate policies for approximation,
preparation, the norm, completion, the NLFT, lowering and the transient storage
of the graph. The projection tolerance defaults to \f$10^{-12}\f$, and the
required contractivity margin and the Weiss residual tolerance each default to
\f$2\times10^{-12}\f$. The completion residual bound is always enforced; it is
not a bound on the response of the application.

Response certificates are requested under `analysis` and have their own limits
on work, workspace and retained references. A certificate reports the bound it
establishes without applying any application tolerance. `require_certified()`
then accepts or rejects the completed result against phase or reflection
requirements; a rejection returns the result without repeating any numerical
work.

A total bound for a phase application may combine the bound on the exported
phase response with the source approximation and the parity projection, but
only where their scopes allow the sum. Ordinary basis conversion has no
certified bound on its error, so a conversion from a basis other than Chebyshev
does not yield a total guarantee. In this release generalized controls have
neither a certificate for the lowered controls nor a total bound; the
reflection evidence remains useful within its scope before lowering. The limits
of an analysis that is disabled are not validated, whereas the tolerances and
limits of the numerical stages always are.

`weiss::Options` sets `max_grid_size` to \f$2^{20}\f$, `max_workspace_bytes` to
\f$2^{30}\f$ and `max_work` to \f$2^{33}\f$ by default. Its `max_iterations`
limits only the attempts at spectral factorization, not the refinement of the
disc norm or the Remez exchange; Remez has its own `RemezOptions<Real>` and its
own workspace check for the alternation system.

The certified norm treats coefficients below the threshold as exact zeros and
has its own grid, workspace and adaptive work limits, shared by its refinement
passes. Each norm report describes its own pass, while the figures recorded for
admission cover every pass, including the initial bound. Spectral
factorization has separate limits, and admission does not draw on them. The
workspace model counts explicit buffers, not allocator metadata, private FFT
scratch or process memory, and logical work counts arithmetic operations, not
bytes. A norm enclosure stopped by a resource limit may still prove
contractivity through its conservative upper bound, in which case synthesis
proceeds; an enclosure that leaves the question undecided becomes a
`PipelineFailure` at the norm stage, with the corresponding Weiss cause.

`PipelineFailure` distinguishes causes in the request, approximation,
tolerances, polynomial handling, the norm, completion, the NLFT, phase
conventions and infrastructure. `PipelineCompletionFailure` combines the Weiss
cause with whatever stopping and resource facts are available, without exposing
unfinished factors, and optional analysis reports its failures separately. The
stage and index of a failure identify where the graph stopped, and
`available_evidence()` returns the evidence produced before that point. Once the
numerical output is complete, a recoverable failure of publication or scheduling
instead leaves the output in the result, with a separate `execution_failure`.
Requested analysis that did not complete is reported as unavailable, and
analysis that was not requested is absent. Exhausted resources and overflow in
size calculations share the broad code `resource_limit` but keep their specific
causes. Generalized Laurent targets must have non-negative support; a negative
offset is rejected rather than removed by a phase shift. Phase preprocessing
counts its coefficient, recurrence and conversion-matrix buffers and the
modelled conversion work, excluding allocator metadata and the private scratch
of Eigen and the FFT backend. The Weiss and critical-point layers have more
specific error enumerations, covering among others failures of the sup norm
and of directed rounding, an insufficient contractivity margin, invalid
domains, failures of derivatives and interval evaluation, exhausted work and
the absence of roots.

These categories describe where a computation stopped; they are not
interchangeable estimates of approximation error.

## A worked parity example

Let

\f[
 p(x)=0.2T_0(x)+0.3T_2(x).
\f]

The significant Chebyshev indices are even and \f$d=2\f$, so classic conversion
is admissible. It contributes Laurent terms at exponents \f$0,1,2\f$: the
\f$T_0\f$ contribution is duplicated at exponent one, and the accumulation
restores its full constant term. A non-zero \f$T_1\f$ coefficient whose
projection residual exceeded the requested tolerance would make the classic
route reject the target before Weiss completion.

For generalized synthesis, the polynomial route removes the requirement of a
real target of a single parity, but the target must still pass conversion,
contractivity admission, completion and the inverse NLFT.

At that entry point the library uses its own convention for coefficients. A
Laurent input is used directly as an analytic Laurent target, subject to the
rule on non-negative support. Any other input is first converted to Chebyshev
form, and the resulting Chebyshev coefficients are then read as the
coefficients of an analytic monomial expansion in the GQSP variable. This is
not the same as evaluating the Chebyshev series and relabelling its basis
afterwards.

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

## Sources in the code

Representation, evaluation, support, conversion, and norm semantics were
checked against `src/qsp_tools/utils/include/polynomial/`. Remez and interval
claims were checked against `src/qsp_tools/utils/include/remez.hpp` and
`src/qsp_tools/utils/include/critical_points/`. Completion and factorization
were checked against `src/qsp_tools/utils/include/weiss.hpp`,
`src/qsp_tools/utils/include/nlft.hpp`, and
`src/qsp_tools/solvers/include/qsp_solver.hpp`. Boundary examples and failure
behaviour were checked against the route-specific tests under
`test/qsp_tools/solvers/`, `test/qsp_tools/unit_tests_poly.cpp`, and the
critical-point, Remez, and polynomial-norm tests under `test/qsp_tools/`.
