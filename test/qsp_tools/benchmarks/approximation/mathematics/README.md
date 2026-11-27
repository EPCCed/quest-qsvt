# Approximation mathematics checks

`prepare_mathematics.py` produces exact rational representations of the current
manifest's binary64 coefficients beside these runnable Wolfram sources. The `.wlt.in` template receives the prepared directory’s exact include path,
which also supports tools that evaluate tests through a wrapper asset. Run
`TestReport` on the prepared `.wlt` file. The `.wl` writes `wolfram-results.json`
into that evidence directory. The source tree is unchanged by execution.

The checks independently recover Chebyshev coefficients through Laurent
substitution, check nearest-even rounding and structural zeros, and exercise
mapping, inverse residuals, sign/window identities, phase/control extraction,
and Hamiltonian scaling. They also retain the primary-paper counterexamples
and small checks needed to interpret later constructor experiments. Finite
symbolic examples and sampled Bessel observations have distinct result fields.
The five catalog imports, native scaling/preparation, native synthesized
responses, workspace and performance are outside these checks.

The original research run on 2026-11-19 recorded 31 exact groups, 68 noncatalog
components and four fresh-kernel tests. That receipt applies to the original
source snapshot. A run of the prepared portable files is required to establish
their own result; the preparation receipt itself makes no execution claim.

Primary mathematical references are Sünderhauf, *Generalized quantum singular
value transformation*, Appendix C, [arXiv:2312.00723](https://arxiv.org/abs/2312.00723);
Sünderhauf et al., Theorem 1
and normalization discussion, [arXiv:2507.15537](https://arxiv.org/abs/2507.15537);
Lin and Tong, Lemma 2, [Quantum 4, 361](https://doi.org/10.22331/q-2020-11-11-361);
and Pocrnic and Motlagh, Eqs. 3–4 and Lemma 3,
[arXiv:2608.02734](https://arxiv.org/html/2608.02734v1).
The exact baseline coefficient identities are implemented in
`../materialize_baseline.py` and independently checked here; no minimax claim
is made for those geometric, binomial or Taylor fixtures.

`barycentric-native-checks.wlt` runs directly through `TestReport` and locates its
sibling source with `$TestFileName`. It checks 69 algebraic and representation
groups covering leveling, conversion, reference updates and failure witnesses,
the degree-one cosine minimax
polynomial, a 70-digit sine equioscillation reference, weight underflow
despite distinct representable nodes, Chebyshev differentiation, and eight
independent 90-digit reference polynomials. On 2026-11-26,
Mathematica 15.0.1 passed all seven tests in a fresh kernel with 120-second and
1 GiB per-file limits. These finite checks establish neither floating-point
convergence nor uniform error bounds for native results.

The barycentric formulas follow Pachón and Trefethen, *Barycentric-Remez
algorithms for best polynomial approximation in the chebfun system*, Theorems
2.1–2.2 and Section 3,
[DOI:10.1007/s10543-009-0240-1](https://doi.org/10.1007/s10543-009-0240-1).
The residual convention here is `f-p`: the leveled ordinates subtract the
alternating amplitude. Perturbed weights can represent a rational function,
so neither the ideal degree cancellation nor interpolation-node agreement
certifies the converted stored polynomial. Parity, weighted objectives and
disconnected fitting sets require their own approximation-space argument.

`barycentric-output-oracles.wl` solves independent equioscillation and derivative
equations for the sine/cosine degree-1/4/6/8 comparison. It uses the natural
symmetry of the unique unrestricted minimax solution, without barycentric
weights, reference exchange, or a DCT. Its committed JSON contains numerical
Chebyshev coefficients and off-reference values for auditing actual exported
native coefficients. These 90-digit numerical references do not provide a
uniform certificate or an isolated conversion-error bound. Native optimizer
and conversion error can both contribute to a discrepancy from the reference.

`barycentric-actual-output-audit.wl` accepts the campaign auditor's exact native
inputs and those numerical references. It decodes the exported hexadecimal
coefficients as exact rationals and compares coefficient sums and independent
Chebyshev evaluations. The seventh test accepts a known polynomial and rejects
a perturbed coefficient. Auditing actual campaign outputs remains a separate
required execution; the synthetic test makes no native-result claim.

The reciprocal prototype has separate `reciprocal-reference.wl` exact checks
and `native-reciprocal-reference.wl` numerical references. Run
`reciprocal-exact-checks.wls OUTPUT.json` for the former and
`reciprocal-native-analysis.wls INPUT.json FRESH_OUTPUT_DIRECTORY` for the
frozen auditor's actual native rows. The sibling
`verify_reciprocal_mathematics.py` requires complete report artifacts and
matching source/input hashes outside the kernel. Its coefficient discrepancy
threshold is a numerical diagnostic; the sampled observations and reference
agreement do not establish uniform error bounds. See the
[reciprocal comparison manual](../../../../../docs/development/reciprocal_comparison.md).
