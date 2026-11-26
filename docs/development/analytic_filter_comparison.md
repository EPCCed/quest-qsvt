# Analytic filter comparison prototypes

The analytic constructors in `test/qsp_tools/benchmarks/approximation/` are
bounded build-tree experiments. Their requests fix a degree, physical fitting
set, polynomial coordinate, normalization, strict slack and synthesis route.
They produce Chebyshev coefficients for the existing approximation boundary;
they are not installed constructor APIs or default algorithm selections.

## Objectives and coordinates

Sign fitting excludes a nonzero interval around its discontinuity. Window
fitting has a central passband and two stopbands, separated by excluded
transitions. The Lin–Tong isolated filter instead minimizes stopband amplitude
subject to an ideal raw central value of one. This hard equality differs from
the soft peak-error objective in `baseline-v1.json`.

Stored coefficients use `y=(x-map_center)/map_radius` and the full coefficient
of `T_0=1`. A shifted analytic family uses

\[
z=\frac{x-\text{center}}{r},\qquad
r=\text{map_radius}+|\text{map_center}-\text{center}|.
\]

This contains the full physical domain within the family's real interval.
Widths and gaps in the request are physical quantities; the formulas below use
`a=half_width/r` and `delta=gap/r`. Affine substitution remains in the Chebyshev
basis. Centered sign polynomials have exact odd parity; centered windows and
isolated filters have exact even parity. A shift generally gives mixed parity
in y, so its request must declare unrestricted parity. A real-interval source
bound does not establish contractivity of a generalized analytic lift.

## Fixed-degree constructions

For odd degree N, the Rule sign polynomial has coefficients

\[
c_j=\frac{4(-1)^{(j-1)/2}}{\pi j}
       e^{-j^2/(4k^2)}\quad(j\text{ odd}),
\]

and zero even coefficients. For an even central-pass window,

\[
c_0=\frac{2\arcsin a}{\pi},\qquad
c_j=-\frac{4\sin(j\arccos a)}{\pi j}
       e^{-j^2/(4k^2)}\quad(j>0\text{ even}).
\]

The window is the complement of Rule's exterior-pass step, so both the
constant and the nonconstant signs matter. The definitions follow
[Rule, Eqs. (22)–(23)](https://arxiv.org/html/2607.12190v1#S2).

The established integrated-Gaussian comparison uses the odd polynomial

\[
E_m(k;z)=\frac{2k e^{-\beta}}{\sqrt\pi}
\left[I_0(\beta)z+\sum_{j=1}^{m}(-1)^j I_j(\beta)
\left(\frac{T_{2j+1}(z)}{2j+1}-\frac{T_{2j-1}(z)}{2j-1}\right)\right],
\qquad \beta=k^2/2.
\]

Its degree is `2m+1`. A degree-N even window takes the half difference of a
degree-N+1 odd polynomial at `(z+a)/(1+a)` and `(z-a)/(1+a)`, using internal
smoothing `k*(1+a)`. This keeps both arguments in [-1,1] and cancels the odd
terms structurally. The source is
[Low–Chuang, Appendix A, Eq. (70)](https://arxiv.org/abs/1707.05391).
Rule's printed Eq. (19) has the sum/difference orientation reversed relative
to Eq. (9): the central-pass window requires the difference, and sign at a=0
requires the sum. Independent exact parity and low-degree checks retain this
correction.

The Lin–Tong polynomial of degree `2*l` is

\[
R_l(z;\delta)=
\frac{T_l((2z^2-1-\delta^2)/(1-\delta^2))}
     {T_l(-(1+\delta^2)/(1-\delta^2))}.
\]

Its exact raw peak is one, and its exact stopband norm is
`sech(2*l*atanh(delta))`. The implementation uses a normalized Chebyshev
recurrence with `q=(1-delta)/(1+delta)` to avoid forming an overflowing
denominator. The source's simpler exponential bound has an additional gap
restriction; the prototype does not silently extend it. See
[Lin–Tong, Lemma 2 and Appendix E](https://doi.org/10.22331/q-2020-11-11-361).

All three families require explicit positive strict slack. The stored scaling
is the nearest-rounding binary64 value `(1-strict_slack)/normalization`, whose
exact hexadecimal value is exported. Request creation and constructor arithmetic
restore the caller's rounding mode. The mathematical raw unit peak is not an
equality promised for stored or normalized coefficients: even degree-two
rounding can move it above one. Every synthesis still uses ordinary admission
of the actual stored target at the requested margin.

## Independent error observations

The error-function surrogate for the established sign is `erf(k*z)`, while
Rule's smooth sign surrogate is `erf(k*asin(z))`. Windows use the corresponding
half differences around a. Equal numerical k values therefore do not imply
equal smoothing accuracy. Rule's infinite Gaussian-damped series also differs
from its smooth arcsine surrogate.

Keep smoothing error on the fitting set, infinite-series discrepancy on the
global domain, finite truncation, and normalized coefficient effects separate.
The integrated-Gaussian construction has no additional Rule-type series
discrepancy; Lin–Tong's finite polynomial has no smoothing or series truncation.
For ideal finite coefficients c, native stored coefficients b and the exact
serialized scale s, an independent high-precision calculation reports
`sum(abs(b-s*c))`. A numerical evaluation of that expression is not an
outward-rounded bound. It includes coefficient evaluation, affine composition
and normalization arithmetic; no unexported raw native coefficient vector is
inferred.

Sampled polynomial and reconstructed-response errors are different observations.
The independent [campaign analysis](approximation_comparison.md) reports scaled
output error, error divided by the recorded scale, and conditioned application
error separately. Mathematical reference checks do not establish native
correctness, admission, or measured performance.

## Versioned inputs and cost scope

`analytic-filters-v1.json` preserves eight cases: wide and narrow sign
transitions, central, endpoint-adjacent and shifted windows, and central,
narrow-gap and shifted isolated filters. Each has two fixed degrees and two
methods. Isolated cases compare Lin–Tong with an exact-rational binomial
hard-peak fixture; fixture materialization is not a measured constructor.

`analytic-filters-v2.json` retains every v1 candidate and appends eight
additional candidates per executor. Their degrees and smoothing values were
screened by 60-digit public-formula sampling in
`mathematics/analytic-filter-screening.wl`; this does not replace native checks.
The v2 baseline has 80 numerical candidate rows and 16 explicit unsupported
Remez rows across the two executors, with no adaptive search and degree at most
63. The original difficult candidates remain in both versions. Reproduce inputs
with `materialize_filters.py --version 1` or `--version 2` and use the chosen
file as the campaign runner's `--manifest` argument.

The prototype caps requested degree at 512. Smoothing is at most 64, and the
integrated-Gaussian internal smoothing is at most 32, keeping beta at most 512.
Boost Bessel evaluation has an explicit 100000-iteration series policy and
reports numerical failures. Charged construction work is a conservative model
of the outer coefficient operations, counting an elementary or special-function
call as one logical operation. It is not a processor-instruction count or a
bound on the library's internal iterations. Modeled workspace covers live
scalar buffers; process RSS is measured independently. Neither model is a
cross-algorithm speed comparison.

Use the common harness to measure construction, actual-target admission,
synthesis and whole numerical duration, with separate profile and RSS children.
Use both matched-degree and matched-normalized-application-accuracy lanes.
Failed admission, construction failures and incomparable objectives remain
explicit outcomes. These prototypes make no default-adoption decision.
