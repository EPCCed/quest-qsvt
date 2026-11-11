# QuEST-QSVT

Language for quantum signal processing and singular-value transformation,
including the distinction between numerical results and certified bounds.

## Language

**Numerical QSP synthesis**:
Construction of a QSP phase sequence or generalized control sequence using
floating-point computation and numerical convergence criteria. Numerical
convergence does not by itself establish a certified response-error bound.
_Avoid_: Unchecked synthesis, certified synthesis

**Certified QSP synthesis**:
QSP synthesis accompanied by mathematical error bounds established under stated
assumptions and for an explicitly named domain and stage of the construction.
_Avoid_: Secure synthesis, globally certified result without a named scope

**Strict disc contractivity**:
The property that a synthesis target has supremum modulus strictly below one
on the complex unit disc. A positive contractivity margin is the distance
between that supremum and one.
_Avoid_: Sampled contractivity, real-interval boundedness

**Contractivity admission**:
Establishment of the contractivity margin required for the particular synthesis
target. This establishes a method precondition, not the accuracy of the final
phase or control response.
_Avoid_: Response-error certification

**Admitted synthesis target**:
An immutable prepared polynomial, its mathematical interpretation, and the
established contractivity gap permitting synthesis at the requested margin.
_Avoid_: Unchecked target, certificate detached from its polynomial

**Fitting set**:
The promised spectral set on which a polynomial approximates the requested
function. Transition regions or spectral gaps may be excluded from this set.
_Avoid_: Global admissibility domain

**Global admissibility domain**:
The entire mathematical domain on which the polynomial must satisfy the
chosen synthesis method's boundedness condition, including regions excluded
from the fitting set.
_Avoid_: Sample grid, fitting set

**Approximation normalization**:
An explicitly recorded scaling of an approximating polynomial. Its effect on
the represented function, approximation error, and application amplitude is
part of the approximation's interpretation.
_Avoid_: Unchanged target after scaling

**Approximation error**:
The difference between a polynomial and its target function on the fitting
set, measured using an explicitly named norm and scaling. A numerical estimate
and an established upper bound are distinct kinds of information about it.
_Avoid_: Optimizer convergence gap, synthesis response error

**Minimax optimality gap**:
The difference between an upper bound on a candidate's worst-case fitting
error and a lower bound on the best achievable error in the chosen
approximation space. A small gap does not imply a small fitting error.
_Avoid_: Approximation error, contractivity margin

**Reflection certificate**:
A bound on reconstruction or response for the recovered reflection
coefficients, with scope ending before phase or control lowering.
_Avoid_: Exported-control certificate

**QSP diagnostic**:
An additional observation of a synthesis calculation, such as a reconstruction
comparison, that is not itself the authority for a certified bound.
_Avoid_: Certificate, proof

**Sealed synthesis evidence**:
A completed upstream synthesis result or report whose stated scope remains
valid when a later stage fails. Its existence does not establish completion or
correctness of the later stage.
_Avoid_: Partial numerical result, end-to-end certificate
