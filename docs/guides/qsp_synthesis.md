# QSP synthesis

The QSP layer turns an admitted polynomial into either a classic tagged `Wx`
phase sequence or explicit generalized two-by-two control gates. It is
backend-neutral: synthesis does not initialize QuEST and can be used in a
core-only build.

## Pick an output convention first

`NLFTSolver::find_qsp_angles()` produces `WxSymmetricPhases`. This route is for
real standard polynomials with definite parity and a response compatible with
the standard QSVT constructor. The returned type carries the convention; a
bare vector of angles is not accepted by transform construction.

`NLFTSolver::find_gqsp_control_gates()` produces explicit unitary control
matrices for generalized QSP and GQSVT. It accepts analytic targets supported
by the NLFT pipeline, including complex coefficients. The last control already
contains the fixed right multiplication that places the target polynomial in
the upper-left block used by the generalized transform implementation.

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
	using qsp_tools::polynomial::Monomial;
	using qsp_tools::solvers::NLFTSolver;

	Monomial<Scalar> target{{Scalar{0.0, 0.0}, Scalar{0.5, 0.0}}, 0};
	auto phases = NLFTSolver<Scalar>{}.find_qsp_angles(target);
	if (!phases) {
		return 1;
	}

	Eigen::MatrixXcd matrix = Eigen::MatrixXcd::Identity(2, 2);
	auto transform = qsvt_tools::create_qsvt_transform(matrix, *phases);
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
2. provide a positive finite solver tolerance and a positive iteration limit;
3. scale the target so its estimated unit-circle supremum norm is strictly
   below one; and
4. choose classic output only when the target is real and has one parity.

The solver reports `QSPError` values rather than throwing for ordinary
admission or numerical failures. Important categories distinguish invalid
parameters, an invalid polynomial, basis-conversion failure,
non-contractivity, convergence failure, and numerical instability.

For example, the analytic target \f$B(z)=z^2-0.5\f$ is not admissible: on the
unit circle its modulus reaches \f$1.5\f$. The solver rejects it instead of
silently rescaling it. A target such as \f$0.6z^2-0.3\f$ has supremum at most
\f$0.9\f$ and leaves a visible contractivity margin. This is a synthesis
precondition, not a statement about whether either polynomial is a useful
approximation for an application.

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
[file formats](../reference/file_formats.md#qsp-and-polynomial-json).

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
