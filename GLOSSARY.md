# Glossary

Terms used in the code and documentation of QuEST-QSVT, in particular to
distinguish numerical results from certified bounds. Each entry ends with terms
that should not be used for the concept, because they suggest a different or
stronger claim.

**Numerical QSP synthesis**:
Construction of a QSP phase sequence or generalized control sequence using
floating-point computation and numerical convergence criteria. Numerical
convergence does not by itself establish a certified response-error bound.
Not to be called: unchecked synthesis or certified synthesis.

**Certified QSP synthesis**:
QSP synthesis accompanied by mathematical error bounds established under stated
assumptions and for an explicitly named domain and stage of the construction.
Not to be called: secure synthesis or globally certified result without a named scope.

**Strict disc contractivity**:
The property that a synthesis target has supremum modulus strictly below one
on the complex unit disc. A positive contractivity margin is the distance
between that supremum and one.
Not to be called: sampled contractivity or real-interval boundedness.

**Contractivity admission**:
Establishment of the contractivity margin required for the particular synthesis
target. This establishes a method precondition, not the accuracy of the final
phase or control response.
Not to be called: response-error certification.

**Admitted synthesis target**:
An immutable prepared polynomial, its mathematical interpretation, and the
established contractivity gap permitting synthesis at the requested margin.
Not to be called: unchecked target or certificate detached from its polynomial.

**Fitting set**:
The promised spectral set on which a polynomial approximates the requested
function. Transition regions or spectral gaps may be excluded from this set.
Not to be called: global admissibility domain.

**Global admissibility domain**:
The entire mathematical domain on which the polynomial must satisfy the
chosen synthesis method's boundedness condition, including regions excluded
from the fitting set.
Not to be called: sample grid or fitting set.

**Approximation normalization**:
An explicitly recorded scaling of an approximating polynomial. Its effect on
the represented function, approximation error, and application amplitude is
part of the approximation's interpretation.
Not to be called: unchanged target after scaling.

**Approximation error**:
The difference between a polynomial and its target function on the fitting
set, measured using an explicitly named norm and scaling. A numerical estimate
and an established upper bound are distinct kinds of information about it.
Not to be called: optimizer convergence gap or synthesis response error.

**Minimax optimality gap**:
The difference between an upper bound on a candidate's worst-case fitting
error and a lower bound on the best achievable error in the chosen
approximation space. A small gap does not imply a small fitting error.
Not to be called: approximation error or contractivity margin.

**Reflection certificate**:
A bound on reconstruction or response for the recovered reflection
coefficients, with scope ending before phase or control lowering.
Not to be called: exported-control certificate.

**QSP diagnostic**:
An additional observation of a synthesis calculation, such as a reconstruction
comparison, that is not itself the authority for a certified bound.
Not to be called: certificate or proof.

**Sealed synthesis evidence**:
A completed upstream synthesis result or report whose stated scope remains
valid when a later stage fails. Its existence does not establish completion or
correctness of the later stage.
Not to be called: partial numerical result or end-to-end certificate.
