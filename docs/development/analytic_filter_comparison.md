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

\f[
z=\frac{x-\text{center}}{r},\qquad
r=\text{map_radius}+|\text{map_center}-\text{center}|.
\f]

This contains the full physical domain within the family's real interval.
Widths and gaps in the request are physical quantities; the formulas below use
`a=half_width/r` and `delta=gap/r`. Affine substitution remains in the Chebyshev
basis. Centered sign polynomials have exact odd parity; centered windows and
isolated filters have exact even parity. A shift generally gives mixed parity
in y, so its request must declare unrestricted parity. A real-interval source
bound does not establish contractivity of a generalized analytic lift.

## Fixed-degree constructions

For odd degree N, the Rule sign polynomial has coefficients

\f[
c_j=\frac{4(-1)^{(j-1)/2}}{\pi j}
       e^{-j^2/(4k^2)}\quad(j\text{ odd}),
\f]

and zero even coefficients. For an even central-pass window,

\f[
c_0=\frac{2\arcsin a}{\pi},\qquad
c_j=-\frac{4\sin(j\arccos a)}{\pi j}
       e^{-j^2/(4k^2)}\quad(j>0\text{ even}).
\f]

The window is the complement of Rule's exterior-pass step, so both the
constant and the nonconstant signs matter. The definitions follow
[Rule, Eqs. (22)–(23)](https://arxiv.org/html/2607.12190v1#S2).

The established integrated-Gaussian comparison uses the odd polynomial

\f[
E_m(k;z)=\frac{2k e^{-\beta}}{\sqrt\pi}
\left[I_0(\beta)z+\sum_{j=1}^{m}(-1)^j I_j(\beta)
\left(\frac{T_{2j+1}(z)}{2j+1}-\frac{T_{2j-1}(z)}{2j-1}\right)\right],
\qquad \beta=k^2/2.
\f]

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

\f[
R_l(z;\delta)=
\frac{T_l((2z^2-1-\delta^2)/(1-\delta^2))}
     {T_l(-(1+\delta^2)/(1-\delta^2))}.
\f]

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
reports numerical failures. Charged construction work uses `8*(N+1)^2` as a
degree-based coefficient-work budget, with unit-cost elementary and
special-function evaluation. It is not a processor-instruction count or a
bound on the library's internal iterations. Modeled workspace covers live
scalar buffers; process RSS is measured independently. Neither model is a
cross-algorithm speed comparison.

Use the common harness to measure construction, actual-target admission,
synthesis and whole numerical duration, with separate profile and RSS children.
Use both matched-degree and matched-normalized-application-accuracy lanes.
Failed admission, construction failures and incomparable objectives remain
explicit outcomes. These prototypes make no default-adoption decision.

## Measured comparison, 26–27 November 2026

The frozen v2 baseline was run at commit
`e01f168c37fc50ef1f384e9267735514a5e9f604` on a four-vCPU Linux VM reporting
an Intel Xeon Cascadelake model, with GCC 16.2.0, HPX 2.0.0 and pocketfft.
The ordinary pinned Nix build used `system-release` with explicit
`CMAKE_BUILD_TYPE=Release`. QuEST, OpenMP, MPI, PCH, unity, IPO and compiler
caches were disabled. The two policies were sequenced and HPX with two workers.
Builds and documentation work drained before measurement.

All 96 declared rows ran: 80 produced stored polynomials, passed actual-target
admission and completed synthesis; 16 reported the declared unsupported Remez capability. The
separate Decimal accuracy analysis accepted **20 of the 80 completed rows**,
ten under each policy. Acceptance required both normalized fitting error and
normalized application error at most 0.25, plus response error at most `1e-7`.
The largest observed response error was `2.09e-14`. Numerical completion did
not establish approximation accuracy. Every row, including all accuracy
misses and unsupported requests, remains in the evidence.

The following are sampled fitting errors divided by the recorded scale
`s=15/32`. Both policies produced the same stored coefficient vectors and
accuracy results. Sign rows exclude their declared transition band; no error
claim covers a discontinuity.

| Fitting case | Degree N | Smoothing k | Rule | Integrated Gaussian |
| --- | ---: | ---: | ---: | ---: |
| Wide sign, excluded interval (-1/4, 1/4) | 15 | 4 | 0.151853 | 0.155383 |
| Narrow sign, excluded interval (-1/32, 1/32) | 63 | 6 | 0.790849 | 0.790882 |
| Central window | 32 | 8 | 0.231064 | 0.243536 |
| Endpoint-adjacent window | 32 | 10 | 0.212770 | 0.433775 |
| Shifted window, center 1/4 | 32 | 8 | 0.211986 | 0.247446 |

The screened wide-sign, central-window and shifted-window candidates met the
declared criterion for both methods. Only Rule met it for the endpoint window.
The retained lower-degree/original-smoothing sign and window candidates missed
the criterion. Equal k values compare different smooth surrogates, so this
endpoint result does not establish that every erf construction is inferior.

| Hard-peak isolated case | Degree N | Lin–Tong | Binomial fixture |
| --- | ---: | ---: | ---: |
| Center 0, gap 1/2 | 8 | 0.0246876 | 0.316406 |
| Center 0, gap 1/2 | 16 | 0.000304832 | 0.100113 |
| Center 0, gap 1/64 | 32 | 0.886802 | 0.996101 |
| Center 1/4, gap 1/8 | 16 | 0.386063 | 0.922745 |

For the central gap-1/2 case, the first frozen qualifying degrees were eight
for Lin–Tong and sixteen for the binomial fixture. Neither tested method met
the criterion for the narrow-gap or shifted isolated cases. These are finite
candidate comparisons, not minimum-degree searches or a transfer of Lin–Tong
minimax optimality to an altered physical fitting set.

### Construction, synthesis and memory

Each completed row has three timing samples, no warmups, one separate profile
child and one case/control RSS pair. The campaign retained 336 native child
outputs. The table reports sample medians in microseconds for selected
qualifying candidates; the complete raw samples remain available.

| Candidate | Sequenced construction | Sequenced synthesis | Sequenced whole call | HPX whole call |
| --- | ---: | ---: | ---: | ---: |
| Wide sign, Rule N=15, k=4 | 6.05 | 1163 | 1317 | 2028 |
| Wide sign, erf N=15, k=4 | 15.2 | 1110 | 1296 | 3369 |
| Central window, Rule N=32, k=8 | 12.7 | 2344 | 2517 | 2838 |
| Central window, erf N=32, k=8 | 56.0 | 2017 | 2225 | 2320 |
| Shifted window, Rule N=32, k=8 | 18.7 | 1910 | 2054 | 3618 |
| Shifted window, erf N=32, k=8 | 58.6 | 1719 | 1910 | 1656 |
| Central isolated, Lin–Tong N=8 | 6.70 | 1047 | 1196 | 1887 |
| Central isolated, binomial N=16 | not measured | 1552 | 1727 | 2137 |

Rule's observed construction medians were lower in these selected sequenced
comparisons, but synthesis dominated and whole-call ordering differed. Fixture coefficients
were materialized offline, so their absent construction cost is not zero.
The matched-accuracy lane selects the first frozen qualifying candidate per
method; it does not select the fastest candidate after observing timings.

Across completed rows, whole-child case RSS was 16.81–18.14 MiB for sequenced
execution and 22.71–24.19 MiB for HPX. Signed case-minus-control observations
were 3.52–4.84 MiB and 4.73–6.38 MiB respectively. These include runtime, setup,
serialization and retained output; they are not algorithm heap measurements.
One VM, three unwarmed samples and one RSS pair do not support a general speed,
memory or executor ranking. Instrumented profile costs are separate from these
un-instrumented samples.

### Native coefficient and error decomposition checks

Local Mathematica 15.0.1 evaluated all 80 retained polynomials from their exact
serialized binary64 inputs, coefficients and scales. Forty distinct numerical
inputs covered the two policies, with every request/artifact hash retained.
Independent finite-polynomial coefficients were recovered at 80 and 100 digits
by a Chebyshev-Gauss cosine transform, with N+1 and 2(N+1) nodes. All precision
and required-field checks passed in worksheet revision 3. Earlier incomplete
worksheet reports are retained separately and do not support this decomposition.

The maximum observed `sum(abs(b-s*c))` was `3.286e-15`, for the shifted
degree-16 Lin–Tong polynomial; divided by s it was `7.01e-15`. Every row met
the separate `1e-12` coefficient-consistency diagnostic defined before the full
reference run. This is a numerical screen for this degree-at-most-63 matrix,
not a proved rounding bound, approximation criterion or admission substitute.
The largest normalized stored central-peak residual was `5.31e-15`, for the
narrow-gap degree-32 Lin–Tong filter; the exact raw hard-peak constraint must
not be asserted as an exact stored-coefficient equality.

The independent decomposition used 513 global points, 257 points per
nondegenerate fitting interval, and the exact isolated peak. Rule's longer
series cutoff was recorded per row (72–360 at 100-digit precision), with its
numerically evaluated tail expression. Representative observations explain
the accuracy misses:

- Narrow sign at N=63, k=6 had smoothing error about 0.791 for both methods;
  finite truncation was about `4.18e-15` for Rule and `5.97e-13` for erf.
  Native coefficient differences were much smaller than the fitting error.
- The original endpoint Rule window at N=16, k=3 had sampled infinite-series
  discrepancy 0.143791 and truncation `9.52e-6`. Small truncation alone was
  insufficient. At N=32, k=10, those observations were `1.96e-4` and 0.002778,
  with smoothing error 0.211156.
- The endpoint erf window at N=32, k=10 had smoothing error 0.412558 and
  truncation 0.054119. Its binary64 coefficient difference was `2.43e-16`.

These component maxima can occur at different points. They remain sampled
observations with distinct domains; neither the samples nor the numerical
tail expression establishes a uniform error certificate. Intentional scaling,
scaled-output error, error divided by s, unscaled-target error and independent
response/application error remain separate fields.

### Recommendation and reproducibility

Retain all three constructor families as explicit comparison options. Rule
windows and Lin–Tong hard-peak filters warrant further optional-constructor
integration: they met useful promises here, including an endpoint case and a
lower-degree hard-peak case that their comparators missed. Retain the
integrated-Gaussian construction as an independent reference and a competitive
whole-call option for the tested central and shifted windows. The tested
narrow-gap and narrow-transition settings need different parameters or degrees;
their failures remain part of the finding. This task does not promote these
build-tree prototypes to installed APIs or change the existing approximation
default. A broader matrix is needed for a general selection policy.

Use the [common campaign commands](approximation_comparison.md) with
`analytic-filters-v2.json`, `--profile baseline`, `--executors sequenced,hpx`,
`--hpx-workers 2`, `--rss` and `--stage-profile`, followed by the separate
accuracy process. Preserve the explicit Release build controls above. The
maintainer evidence under `out/release-evidence/recovery-2026-11-26/` contains
the exact recipes, every raw child, profiles/RSS, independent accuracy, source
Git blobs, build metadata and binary hashes. The verified VM archive is
`ewh26-e01f168-results/ewh26-e01-vm-evidence.tar.gz`, SHA-256
`081f971e4c84322b831013aa0b9824af1801cb56496b599a00b2df222761219e`.
The actual native mathematical inputs have SHA-256
`6ee8bdda499d828c9306fc6204c26f4162cf2b67be036bb3ea9b5796985ad137`.
The adjacent `ewh26-native-mathematics` evidence retains runnable Wolfram
sources, every revision and raw result, the diagnostic definition, and the
all-row summary procedure. `summary-v3/all-96-rows.csv` retains timing ranges,
both RSS peaks, accuracy outcomes and the complete mathematical decomposition.
The complete revision-3 report is
`full-native-v3-output/report.json`, SHA-256
`eaf8072b3550829942f970c6f62cff54b52356b9d114a2d1631f6d9c8106af3a`.

The ordinary build receipt associates live source, build graph and compiled
identity. It does not attest historical environment, process-library binding
or a closed dependency inventory. Subsequent documentation and Python
provenance changes are qualified separately; they do not relabel the measured
e01 timings as measurements of a later commit.
