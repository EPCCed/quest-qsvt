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
