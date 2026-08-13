# QSP synthesis

The QSP layer turns an admitted polynomial into either a classic tagged `Wx`
phase sequence or explicit generalized two-by-two control gates. It is
backend-neutral: synthesis does not initialize QuEST and can be used in a
core-only build.

## Pick an output convention first

`NLFTSolver::synthesize_qsp()` is the primary standard-QSP entry point. It
returns a `QSPAngleSynthesisReport` containing tagged `WxSymmetricPhases`, the
retained NLFT reflection solve, and two outward bounds:

- `converted_chebyshev_projection_residual_upper_bound()` covers the real and
  definite-parity projection after the input has been converted to Chebyshev
  form; and
- `converted_chebyshev_phase_response_residual_upper_bound()` covers the
  exported phase response against that converted Chebyshev polynomial.

Neither bound encloses error introduced by the ordinary basis conversion
itself. The returned phase type carries the convention; a bare vector of
angles is not accepted by transform construction.

`NLFTSolver::synthesize_gqsp()` is the primary generalized entry point. It
returns a `GQSPControlSynthesisReport` containing explicit unitary control
matrices and retained reflection evidence. Its
`nlft_reflection_response_residual_upper_bound()` applies only to the
normalized Laurent target and recovered NLFT reflection coefficients before
angle and matrix lowering. It does not certify the returned control matrices.
The last control already contains the fixed right multiplication that places
the target polynomial in the upper-left block used by the generalized
transform implementation.

`find_qsp_angles()` and `find_gqsp_control_gates()` remain compatibility
adapters. They run the corresponding primary synthesis operation and return
only the phases or controls, discarding the report.

Both routes share Weiss completion and inverse NLFT. Their mathematical
contract and phase-lowering details are covered in
[polynomial approximation and synthesis](../theory/polynomial_approximation_and_synthesis.md)
and [QSP conventions](../theory/qsp_conventions.md).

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
	auto synthesis = NLFTSolver<Scalar>{}.synthesize_qsp(target);
	if (!synthesis ||
	    synthesis->converted_chebyshev_projection_residual_upper_bound() >
	        synthesis->requested_tolerance() ||
	    synthesis->converted_chebyshev_phase_response_residual_upper_bound() >
	        synthesis->requested_tolerance()) {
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

The solver reports `QSPError` values rather than throwing for ordinary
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

`QSPParams` exposes `max_grid_size`, `max_workspace_bytes`, and `max_work` in
addition to its tolerance and iteration cap. For NLFT synthesis,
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
the corresponding Weiss limit and then to `QSPError::ResourceLimit`. A stop at
that boundary does not itself forbid synthesis: when the enclosure's
conservative upper bound already proves the target below `1 - tolerance`,
factorization may proceed with the retained evidence.

The Weiss workspace figure models explicit buffers; it excludes allocator
metadata and FFT-backend-private scratch, so it is not a process-RSS limit.
Generalized synthesis also preflights the returned gate storage against
`max_workspace_bytes`. Classic synthesis admits its explicit coefficient,
recurrence-vector, and conversion-matrix buffers plus modeled conversion work
before basis conversion. That model also excludes Eigen- and FFT-backend-private
scratch. Grid, workspace, or work exhaustion, arithmetic size overflow, and
allocation failure are reported as `QSPError::ResourceLimit` at the solver
boundary.

## Reading retained evidence

Both primary reports own an `NLFTReflectionSolution`. Its
`completion_report()` exposes `sup_norm_enclosure()`,
`contractivity_gap_lower_bound()`, and
`unit_circle_residual_upper_bound()`, together with the termination reason,
iteration count, final and peak grid/workspace figures, and logical work. The
reflection solution also provides outward coefficient-l1 bounds for
reconstruction of the paired Laurent responses and for the target response
alone.

These bounds have deliberately different scopes. Standard synthesis verifies
the actual exported phase response and combines it with the converted
Chebyshev projection bound. Generalized synthesis currently stops its retained
evidence before reflection coefficients are lowered through `atan`, `arg`, and
the control-matrix construction. Generalized control action is therefore
tested numerically, not certified by the reflection bound.

### Migrating to 0.3

Version 0.3 makes four source-level changes so certified state and typed
failures cannot be detached from the invariants that justify them:

- `NLFTReflectionSolution` is now an immutable evidence owner. Replace the old
  public fields `solution.a`, `solution.b`, and `solution.gamma` with
  `solution.a()`, `solution.b()`, and `solution.gamma()`. Use
  `completion_report()` for the retained norm, residual, resource, and
  termination evidence.
- Mutable `Polynomial::coeffs_dense()` and non-Laurent `coeffs()` return
  non-resizable Eigen views rather than resize-capable `Vec&` references.
  Existing element updates continue to work. Use `set_coefficient()` or the
  typed polynomial factories when an exponent range must grow; those paths
  reject exponent/resource overflow without invalidating the polynomial.
- `weiss::completion()` now returns
  `expected<WeissCompletionReport<Scalar>, WeissError>` rather than the factor
  polynomial directly. Replace `auto a = *completion(...)` with a checked
  result and read the factor through `result->a()`; the report also retains the
  certified norm, gap, residual, termination, and resource evidence.
- `weiss::laurent_interpolation()` now returns
  `expected<Laurent<Scalar>, WeissError>`. Check the result before dereferencing
  it so empty, non-finite, or unrepresentable sampling inputs remain typed
  failures rather than escaping through exceptions or invalid values.

The old `solution.a`, `solution.b`, and `solution.gamma` field spellings are
compile-failure checked independently, as is the resize-capable-reference
spelling, so later releases cannot accidentally reintroduce those unsafe
surfaces. The Weiss unit tests compile-check both new expected value types for
all supported production endpoints.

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

The live workflow may need external packages or repository data not already in
the local `uv` cache. A successful ordinary C++ test is evidence that committed
fixtures are consumed correctly; it is not evidence that a fresh live oracle
environment can be resolved. See
[testing, oracles, and benchmarks](../reference/testing_oracles_and_benchmarks.md)
for the evidence split.
