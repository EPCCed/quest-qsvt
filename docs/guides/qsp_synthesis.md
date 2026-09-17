# QSP synthesis

The QSP layer turns an admitted polynomial into either a classic tagged `Wx`
phase sequence or explicit generalized two-by-two control gates. It is
backend-neutral: synthesis does not initialize QuEST and can be used in a
core-only build.

## Pick an output convention first

`NLFTSolver::synthesize_phases()` is the primary standard-QSP entry point. It
returns a `PhaseSynthesisReport` containing tagged `WxSymmetricPhases`, the
retained NLFT reflection solve, and two outward bounds:

- `evidence().projection().upper_bound()` covers the real and
  definite-parity projection after the input has been converted to Chebyshev
  form; and
- `evidence().response().upper_bound()` covers the
  exported phase response against that converted Chebyshev polynomial.

Neither bound encloses error introduced by the ordinary basis conversion
itself. The returned phase type carries the convention; a bare vector of
angles is not accepted by transform construction.

`NLFTSolver::synthesize_controls()` is the primary generalized entry point. It
returns a `ControlSynthesisReport` containing explicit unitary control matrices
and the retained `ReflectionReport`. The bound at
`reflection().evidence().response().upper_bound()` applies only to the
normalized Laurent target and recovered NLFT reflection coefficients before
angle and matrix lowering. It does not certify the returned control matrices.
The last control already contains the fixed right multiplication that places
the target polynomial in the upper-left block used by the generalized
transform implementation.

`find_phases()` and `find_controls()` are value-only adapters. They run the
corresponding primary synthesis operation and return only the phases or
controls, discarding the report.

Both routes share Weiss completion and inverse NLFT. Their mathematical
contract and phase-lowering details are covered in
[polynomial approximation and synthesis](../theory/polynomial_approximation_and_synthesis.md)
and [QSP conventions](../theory/qsp_conventions.md).

## Automatic task execution

A synthesis call owns one synchronous task session from target admission to
the final report. With the compiled OpenMP backend, a call made outside an
OpenMP team creates one `parallel`/`single` region. A call made inside an
existing team submits child tasks to that team instead. Direct Weiss and NLFT
operations use the same rule, so they can be called independently without
requiring a caller-managed region. When OpenMP is unavailable, the same
operations use their deterministic serial fallback.

![Certified admission, Weiss completion, inverse NLFT, and forward reconstruction share one solver task session.](../figures/qsp_solver_task_session.svg)

Certified disc-norm admission is a nested subgraph of that session. Its
adaptive interval frontier, internal taskgroups, fixed result slots, and
deterministic commit points are retained; it is not flattened into the Weiss
or NLFT stages. Once admission succeeds, Weiss can task pointwise kernels at
16,384 samples or more and residual coefficients at 65,536 pair operations or
more. Forward and inverse NLFT task independent polynomial work only when the
active subproblem has more than 2,048 coefficients.

These thresholds are internal and automatic. There is no QSP-specific thread
or task option. A build with OpenMP uses the runtime's standard environment,
including `OMP_NUM_THREADS` and `OMP_DYNAMIC`; for a reproducible fixed-size
team, set `OMP_DYNAMIC=FALSE` together with an explicit `OMP_NUM_THREADS`.
OpenMP remains a private implementation dependency of `qsp_utils`, so an
installed consumer does not need `-fopenmp` to include or instantiate the NLFT
and Weiss templates. An OpenMP-enabled static package can still require its
compiled backend's OpenMP runtime at package discovery and final link. An
OpenMP-off package neither discovers nor links OpenMP.

Parallelism does not change the numerical commit order. Tasks write
preallocated indexed slots, join before the lowest-index failure is selected,
and never log or throw across the task boundary. Arithmetic combinations,
Weiss FFTs, refinement decisions, report publication, and outward final
reductions keep their specified serial order. Each interval task installs and
restores its rounding environment. Consequently serial and tasked execution
retain the same coefficients, typed error precedence, caller floating-point
environment, and logical resource evidence.

## A checked synthesis-to-transform example

The example synthesises the contractive odd target \f$P(x)=0.5x\f$, builds a
standard QSVT transform of the identity matrix, and verifies that the returned
immutable circuit has a nonzero register width. The source is compiled in the
project build and against the installed core package.

<!-- documentation-example: docs/examples/qsp_synthesis.cpp -->
```cpp
#include <circuit.hpp>
#include <qsp_solver.hpp>
#include <qsvt.hpp>

#include <complex>

#include <Eigen/Core>

int main() {
	using Scalar = std::complex<double>;
	using qsp_tools::polynomial::Chebyshev;
	using qsp_tools::solvers::NLFTSolver;

	Chebyshev<Scalar> target{{Scalar{0.0, 0.0}, Scalar{0.5, 0.0}}, 0};
	auto synthesis = NLFTSolver<Scalar>{}.synthesize_phases(target);
	if (!synthesis ||
	    synthesis->evidence().projection().upper_bound() >
	        synthesis->tolerance() ||
	    synthesis->evidence().response().upper_bound() > synthesis->tolerance()) {
		return 1;
	}

	Eigen::MatrixXcd matrix = Eigen::MatrixXcd::Identity(2, 2);
	auto transform =
			qsvt_tools::create_qsvt_transform(matrix, synthesis->phases());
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
2. provide a finite tolerance strictly between zero and one, a positive
   iteration limit, and positive resource caps;
3. scale the analytic target so its certified disc supremum-norm upper bound is
   below `1 - tolerance`; and
4. choose classic output only when the converted Chebyshev target is real and
   has one parity up to the configured tolerance; and
5. give generalized Laurent targets nonnegative support. The driver preserves
   the declared Laurent offset, and the solver rejects negative support rather
   than shifting it to a different polynomial.

The solver reports `SynthesisError` values rather than throwing for ordinary
admission or numerical failures. Important categories distinguish invalid
parameters, an invalid polynomial, basis-conversion failure,
non-contractivity, convergence failure, numerical instability, and exhausted
resources.

For example, the analytic target \f$B(z)=z^2-0.5\f$ is not admissible: on the
unit circle its modulus reaches \f$1.5\f$. The solver rejects it instead of
silently rescaling it. A target such as \f$0.6z^2-0.3\f$ has supremum at most
\f$0.9\f$ and leaves a visible contractivity margin. This is a synthesis
precondition, not a statement about whether either polynomial is a useful
approximation for an application.

`SynthesisOptions` exposes `max_grid_size`, `max_workspace_bytes`, and
`max_work` in addition to its tolerance and iteration cap. For NLFT synthesis,
`max_iterations` caps Weiss spectral-factorization attempts only; it is not a
certified-norm refinement cap. (`approximate()` uses the same field for its
Remez exchange cap, validates every shared cap, and passes
`max_workspace_bytes` to Remez's explicit alternation-system admission; the grid
and logical-work caps have no Remez stage to govern.) Certified norm admission
uses exact-zero tail semantics and receives the full grid, workspace, and work
caps. Weiss factorization then receives those limits afresh: the two stages do
not deduct from a shared or aggregate budget.

If norm admission stops at a resource boundary before deciding the strict
contractivity margin, its retained grid, workspace, or work evidence maps to
the corresponding Weiss limit and then to `SynthesisError::ResourceLimit`. A
stop at that boundary does not itself forbid synthesis: when the enclosure's
conservative upper bound already proves the target below `1 - tolerance`,
factorization may proceed with the retained evidence.

The Weiss workspace figure models explicit buffers; it excludes allocator
metadata and FFT-backend-private scratch, so it is not a process-RSS limit.
Generalized synthesis also preflights the returned gate storage against
`max_workspace_bytes`. Classic synthesis admits its explicit coefficient,
recurrence-vector, and conversion-matrix buffers plus modeled conversion work
before basis conversion. That model also excludes Eigen- and FFT-backend-private
scratch. Grid, workspace, or work exhaustion, arithmetic size overflow, and
allocation failure are reported as `SynthesisError::ResourceLimit` at the solver
boundary.

## Reading retained evidence

Both primary reports own a `ReflectionReport`. Its `completion()` report
exposes the completed Laurent `factor()`, groups certified state under
`admission()`, `residual()`, and `resources()`, and records its successful stop
reason through `termination()`. For example, the disc-norm enclosure is
available through `admission().norm_enclosure()`, the contractivity margin
through `admission().gap_lower_bound()`, and the completion residual through
`residual().upper_bound()`. The reflection report groups outward
coefficient-l1 reconstruction and target-response bounds under `evidence()`.

These bounds have deliberately different scopes. Standard synthesis verifies
the actual exported phase response and combines it with the converted
Chebyshev projection bound. Generalized synthesis currently stops its retained
evidence before reflection coefficients are lowered through `atan`, `arg`, and
the control-matrix construction. Generalized control action is therefore
tested numerically, not certified by the reflection bound.

### Migrating to 0.4

Version 0.4 deliberately shortens the QSP-pipeline API and groups evidence by
scope. There are no deprecated aliases: qualify the concise types through
`weiss`, `nlft`, or `solvers` and update call sites as one source migration.

| 0.3 spelling | 0.4 spelling |
|---|---|
| `weiss::WeissConfig` | `weiss::Options` |
| `weiss::WeissError` | `weiss::Error` |
| `weiss::WeissTermination` | `weiss::Termination` |
| `weiss::WeissCompletionReport<T>` | `weiss::CompletionReport<T>` |
| `weiss::WeissResult<T>` | `weiss::CompletionResult<T>` |
| `weiss::completion()` | `weiss::complete()` |
| `weiss::laurent_interpolation()` | `weiss::interpolate_laurent()` |
| `nlft::NLFTError` | `nlft::Error` |
| `nlft::ForwardState<T>` | `nlft::ScatteringPair<T>` |
| `nlft::InverseState<T>` | `nlft::Factorization<T>` |
| `solvers::QSPParams<T>` | `solvers::SynthesisOptions<T>` |
| `solvers::QSPError` | `solvers::SynthesisError` |
| `solvers::NLFTReflectionSolution<T>` | `solvers::ReflectionReport<T>` |
| `solvers::QSPAngleSynthesisReport<T>` | `solvers::PhaseSynthesisReport<T>` |
| `solvers::GQSPControlSynthesisReport<T>` | `solvers::ControlSynthesisReport<T>` |
| `solvers::NLFTReflectionResult<T>` | `solvers::ReflectionResult<T>` |
| `solvers::QSPAngleSynthesisResult<T>` | `solvers::PhaseResult<T>` |
| `solvers::GQSPControlSynthesisResult<T>` | `solvers::ControlResult<T>` |
| `solvers::QSPAngleResult<T>` | no alias; use the return type of `find_phases()` |
| `solvers::GQSPControlResult<T>` | no alias; use the return type of `find_controls()` |
| `synthesize_qsp()` / `synthesize_gqsp()` | `synthesize_phases()` / `synthesize_controls()` |
| `find_qsp_angles()` / `find_gqsp_control_gates()` | `find_phases()` / `find_controls()` |

Report members migrate as follows:

| 0.3 report member | 0.4 report member |
|---|---|
| `WeissCompletionReport::a()` | `CompletionReport::factor()` |
| `sup_norm_enclosure()` | `admission().norm_enclosure()` |
| `contractivity_gap_lower_bound()` | `admission().gap_lower_bound()` |
| `unit_circle_residual_upper_bound()` | `residual().upper_bound()` |
| `iterations()` | `resources().iterations()` |
| `final_grid_size()` / `peak_grid_size()` | `resources().final_grid_size()` / `resources().peak_grid_size()` |
| `final_workspace_bytes()` / `peak_workspace_bytes()` | `resources().final_workspace_bytes()` / `resources().peak_workspace_bytes()` |
| `work()` | `resources().work()` |
| `NLFTReflectionSolution::a()` | `ReflectionReport::completion().factor()` |
| `NLFTReflectionSolution::b()` | `ReflectionReport::target()` |
| `NLFTReflectionSolution::gamma()` | `ReflectionReport::reflection_coefficients()` |
| `completion_report()` | `completion()` |
| `reconstruction_residual_upper_bound()` | `evidence().reconstruction().upper_bound()` |
| `response_residual_upper_bound()` | `evidence().response().upper_bound()` |
| `source_support_shift()` | `support_shift()` |
| `requested_tolerance()` | `tolerance()` |
| `converted_chebyshev_projection_residual_upper_bound()` | `evidence().projection().upper_bound()` |
| `converted_chebyshev_phase_response_residual_upper_bound()` | `evidence().response().upper_bound()` |
| `nlft_reflection_response_residual_upper_bound()` | `reflection().evidence().response().upper_bound()` |

NLFT forward results use `ScatteringPair::a` and `ScatteringPair::b`; inverse
results use `Factorization::reflection_coefficients`, `xi`, and `eta`.
`ForwardResult`, `InverseResult`, `forward_transform()`, `inverse_transform()`,
and `NLFTSolver` retain their spellings. `PhaseResult` and `ControlResult` are
the report-bearing primary results; the value-only `find_*` operations return
their `std::expected` value types directly.
Mutation-sensitive compile probes keep representative 0.3 spellings
unavailable.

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
