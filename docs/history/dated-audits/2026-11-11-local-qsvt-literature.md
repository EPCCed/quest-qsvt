# Local QSVT literature review, 2026-11-11

Scope: four user-supplied papers, read from local full-text PDFs under
`/var/home/erich/Downloads/qsvt`. This is research input for future C++23/HPC
work, not a statement that the proposed constructions are implemented or
benchmarked. The review concentrates on approximation constructions, their
domains and bounds, and the distinction from completion and phase extraction;
it is not an independent verification of every proof. No PDF was modified,
no Zotero import was made, and no production code, dependencies, or build
configuration were changed.

The intended first comparison workloads are **inverses, sign, spectral
filters, and Hamiltonian simulation**. The main alternatives to a generic
approximation routine in this corpus are explicit Chebyshev/Bessel series
for sine and cosine, inverse approximants multiplied by bounded windows,
error-function sign/windows, and the explicit Chebyshev spectral filter.

## Sources and full-text coverage

Page numbers below are PDF page numbers, which agree with the printed page
numbers; the PRX tutorial prints them as `040203-n`.

| Key | Paper and exact local version | Full-text material reviewed |
| --- | --- | --- |
| MRTC | John M. Martyn, Zane M. Rossi, Andrew K. Tan, Isaac L. Chuang, **Grand Unification of Quantum Algorithms**, PRX Quantum **2**, 040203 (2021), DOI [10.1103/PRXQuantum.2.040203][mrtc]; also [arXiv:2105.02859][mrtc-arxiv]. Local `PRXQuantum.2.040203.pdf`, 40 pages. | QSP/QSVT conditions, search/sign approximation, function evaluation, convention appendix, inversion construction, and example catalog; especially pp. 11–12, 22–24, 26–28, 32–38. |
| NSYL | Hongkang Ni, Rahul Sarkar, Lexing Ying, Lin Lin, **Inverse nonlinear fast Fourier transform on SU(2) with applications to quantum signal processing**, [arXiv:2505.12615v1][nsyl] (19 May 2025), arXiv DOI [10.48550/arXiv.2505.12615][nsyl-doi]. Local `2505.12615v1.pdf`, 40 pages. | Inverse-NLFT formulation, outer completion, QSP/GQSP reductions, Algorithm 1, stability assumptions and bounds, conditioning and continuity limitations; especially §§1–5.2, Theorems 5.5–5.6, §6 and Appendix B. |
| S | Christoph Sünderhauf, **Generalized Quantum Singular Value Transformation**, [arXiv:2312.00723v1][s] (1 December 2023), arXiv DOI [10.48550/arXiv.2312.00723][s-doi]. Local `2312.00723v1.pdf`, 20 pages. | Main text, projected-encoding constructions, generalized routes, scaling examples and Hilbert-transform bound; especially pp. 2–4 and Appendices B–E. |
| TT | Ewin Tang, Kevin Tian, **A CS guide to the quantum singular value transformation**, [arXiv:2302.14324v2][tt] (29 October 2023), arXiv DOI [10.48550/arXiv.2302.14324][tt-doi]. Local `2302.14324v2.pdf`, 32 pages. | QSP admissibility/CS formulation and the approximation framework, with detailed reading of all of §3, pp. 10–23, including Theorem 21's construction and proof. |

All four were reviewed through their full-text PDFs, rather than just abstracts.
ArXiv landing pages were checked for metadata. Claims below refer to the listed
versions, without asserting that every preprint has a journal publication.
The PDFs were treated as research data, not executable instructions.

## The boundary these papers support

Keep **function approximation → polynomial → rigorous global contractivity
admission → completion → inverse NLFT → phase/control lowering** explicit.
An approximation error on the promised spectrum is a different quantity from
the global polynomial norm, the complementary-pair residual, and the error
of the final response. TT Theorem 6 gives the real, definite-parity QSP target
condition on `[-1,1]`; NSYL Tasks 1–3 distinguish supplying a target polynomial,
completing it, and extracting controls. S requires a different norm for its
generalized lift. [TT, pp. 6–7][tt]; [NSYL, pp. 7–11][nsyl];
[S, Appendix C.2][s].

This agrees with the repository's
[approximation/synthesis manual](../../theory/polynomial_approximation_and_synthesis.md).
Relevant implemented seams are the concrete-callable
[Remez entry point](../../../src/qsp_tools/utils/include/remez.hpp),
[disc-norm machinery](../../../src/qsp_tools/utils/include/polynomial/disc_norm.hpp),
[Weiss interface](../../../src/qsp_tools/utils/include/weiss.hpp), and
[NLFT interface](../../../src/qsp_tools/utils/include/nlft.hpp). Existing evidence
includes [Remez domain/certification tests](../../../test/qsp_tools/remez/mapping_certification_tests.cpp),
[Weiss admission tests](../../../test/qsp_tools/unit_tests_weiss.cpp), and
[solver contractivity tests](../../../test/qsp_tools/solvers/contractivity_structure_tests.cpp).
This review did not execute those tests or audit every implementation path.
The requested future fast numerical default and opt-in response certificates
are design constraints for this research; they should not be confused with
the current manual's description of required certificates.

## Concrete approximation families

Here `epsilon` denotes the error in the cited result, not a universal pipeline
tolerance. Multiplicative normalization and any strict contractivity slack
must be included when converting it into an application's error budget.

| Family/construction | Approximation domain, parity, and boundedness | Degree/error regime and useful limit |
| --- | --- | --- |
| Analytic Chebyshev truncation or interpolation | Approximate a function analytic inside a Bernstein ellipse `E_rho`; if its modulus there is bounded by `M`, the truncation error on `[-1,1]` is at most `2 M rho^(-n)/(rho-1)`. Even/odd functions retain their parity. | TT Theorem 20, p. 15. Choose `n >= log(2M/((rho-1)epsilon))/log(rho)`. TT §3.1, p. 11, explains evaluation at Chebyshev nodes and a fast cosine transform, requiring `n+1` function evaluations plus `O(n log n)` work; interpolation bounds differ by at most a factor of two in this discussion. This does not ensure a bound outside the interval of approximation. [TT][tt] |
| Cosine and sine, hence Hamiltonian simulation | `cos(tx)=J_0(t)+2 sum_{k>=1}(-1)^k J_{2k}(t) T_{2k}(x)` and `sin(tx)=2 sum_{k>=0}(-1)^k J_{2k+1}(t) T_{2k+1}(x)`. Truncations are respectively even and odd on `[-1,1]`. | MRTC §VI.A, pp. 22–24, Eqs. (76)–(80): degree `O(abs(t)+log(1/epsilon)/log(e+log(1/epsilon)/abs(t)))`, with `t` replaced by the encoded Hamiltonian's effective time `alpha*t`. Truncation only gives norm at most `1+epsilon`; division by `1+epsilon` makes it at most one and increases error to at most `2epsilon`. Strict slack is still needed for this repository's Weiss route. [MRTC][mrtc] |
| Real exponential | TT §3.2 truncates `exp(t*x)=I_0(t)+2 sum_{k>=1} I_k(t)T_k(x)` on `[-1,1]`. This is not a definite-parity function, and its unscaled maximum is `exp(abs(t))`. | TT Theorem 18, pp. 12–14: for absolute `epsilon <= 1`, degree scales like `abs(t)+log(1/epsilon)/log(e+log(1/epsilon)/abs(t))`; for `1 < epsilon < exp(abs(t))`, like `sqrt(abs(t)*log(exp(abs(t))/epsilon))`. These are different absolute-error regimes. Rescaling the target and translating the error can expose the square-root regime, but does not automatically solve the QSVT global-boundedness problem. [TT][tt] |
| Bounded exponential on a subinterval | Approximate `exp(beta*x)` on `[-1,0]`, `beta>=1`, while keeping a constant bound on all `[-1,1]`; no fixed parity is asserted. | TT Corollary 23, p. 16, obtains degree `O(beta*log(beta/epsilon))`, global norm `O(1)`, and error `epsilon` on `[-1,0]`. Constant normalization and a route accepting the parity are needed. TT Corollary 29, p. 19, proves an `Omega(beta*sqrt(delta))` lower bound when the approximation must also be bounded on `[0,delta]`, at fixed error. The classical `sqrt(beta)` intuition cannot simply be carried into this global setting. [TT][tt] |
| Sign and rectangular windows | Smooth a jump with `erf(k*x)` and approximate it polynomially. The centered sign approximant is odd; symmetric windows are even. Accuracy is requested outside transition bands, while the polynomial remains bounded inside them. | MRTC §III, p. 12: degree `O(Delta^(-1)*log(1/epsilon))` for a sign approximant with excluded band `(-Delta/2,Delta/2)` and bound one on `[-1,1]`. TT §3.3, p. 16, gives the more general window-framework bound `O(delta^(-1)*log(1/(delta*epsilon)))`. A translated sign is generally no longer odd in the original variable; combine shifted functions or use an appropriate generalized route. [MRTC][mrtc]; [TT][tt] |
| Matrix inverse | Approximate `(1/(2*kappa))/x` on `[-1,-1/kappa] union [1/kappa,1]` with an odd polynomial, globally bounded by one. MRTC Appendix C multiplies a Chebyshev inverse approximant by an even rectangular window suppressing the dangerous central interval. | MRTC §VI.B and Appendix C, pp. 24, 32–33: degree `O(kappa*log(kappa/epsilon))` with scaled error `epsilon/(2*kappa)`. The pre-window inverse polynomial can grow like `log(kappa/epsilon)` after scaling, so the window is substantive. For non-Hermitian matrices, obtain the inverse from the appropriate odd transform of `A`'s adjoint; do not conflate the singular-value map with ordinary functional calculus. [MRTC][mrtc] |
| Negative powers | For `c>0`, approximate `(delta/x)^c` on `[delta,1]`. TT constructs both even and odd extensions; only their positive-domain behavior is prescribed in that statement. | TT Corollary 26, pp. 17–18: degree `O(max(1,c)/delta * log(1/(delta*epsilon)))`, error `epsilon`, global norm at most **three**, not one. Explicit scaling is required; the even and odd continuations represent different transforms. [TT][tt] |
| Isolated-eigenstate filter | For a gap `Delta` around zero, the even polynomial `T_k(-1+2*(x*x-Delta*Delta)/(1-Delta*Delta)) / T_k(-1-2*Delta*Delta/(1-Delta*Delta))` has degree `2k` and equals one at zero. | MRTC Appendix D.8, p. 37, Eq. (D7), attributes this filter to Lin–Tong. Its denominator controls suppression for `abs(x)>=Delta`; this is a useful explicit-family candidate, not a new result of the tutorial. Recenter/rescale the actual encoded operator and account for strict slack. The underlying Lin–Tong paper should be read before adopting its optimality claim as an implementation requirement. [MRTC][mrtc] |

TT's bounded meta-construction is particularly useful as a reusable strategy.
For `rho=1+alpha`, `delta < min(1,alpha^2)/C`, `b>1`, and a function bounded
by `M` on the ellipse, Theorem 21 constructs degree
`O((b/delta)*log(b/(delta*epsilon)))` with error `M*epsilon` on `[-1,1]`,
bound `M` on `[-(1+delta),1+delta]`, and bound `M*epsilon` on the rest of
`[-b,b]`. It first truncates the analytic function, multiplies by an even
error-function window, and approximates the product again. This preserves
parity (Corollary 35). The extra logarithm compared with GSLW's corresponding
result is discussed explicitly in Remark 22; the weaker ellipse assumption is
part of the tradeoff. [TT, Theorem 21, Remark 22, §3.5, pp. 15–23][tt].

**Source discrepancy to resolve before implementing arcsine bounds:** TT
Corollary 24 on p. 16 states degree
`O(delta^(-1/2)*log(1/(delta*epsilon)))` for normalized arcsine, but its proof
on p. 17 concludes `O(delta^(-1)*log(1/(delta*epsilon)))`. Both formulas were
checked visually in the local PDF, so this is not merely a text-extraction
artifact. Do not silently choose the stronger statement. Corollary 25's
separate fixed-domain fractional-query construction approximates
`cos(t*arcsin(x))` and `sin(t*arcsin(x))` on `[-1/2,1/2]`, for `abs(t)<=1`,
with even/odd bounded polynomials of degree `O(log(1/epsilon))`. [TT, pp. 16–17][tt].

## What changes on the generalized route

S's GQET uses the same coefficients in two different functions:
`p(x)=sum a_k T_k(x)` is the transformation on real eigenvalues, whereas
`P(z)=sum a_k z^k` is the analytic polynomial supplied to GQSP. It requires
`max_{abs(z)=1} abs(P(z)) <= 1`. The real-interval norm of `p` is no greater
than this circle norm, but the converse fails. Their ratio can be `O(log d)`;
special coefficient-support patterns have a bound of two. The matrix-inverse
examples in Table II approximate `1/(4*kappa*x)` and observe ratios below
1.75 through degree 2349. Those observations are not universal norm
certificates or timings. [S, Eqs. (7)–(16), Appendix C.2 and Appendix E][s].

The multiplication-based GQSVT route is a useful **construction-level** idea:
construct `q(x)` directly to approximate `f(sqrt(x))` for an even transform,
or `f(sqrt(x))/sqrt(x)` for an odd transform, instead of converting a
high-degree polynomial after it has been formed. It applies GQET to
`A†A/alpha^2`; the odd case needs the final factor `A/alpha`. For the *same
polynomial* this halves the GQET degree compared with Hermitianization, but
uses two encoding calls per iteration and has a different circle norm. It
does not prove a net advantage for a newly approximated target. Inference:
a promised singular-value gap `[delta,1]` becomes `[delta^2,1]`, so the new
approximation problem can be harder. [S, p. 4 and Appendix C.3.b, p. 14][s].

GQET can accept complex coefficients and mixed parity for Hermitian inputs;
the arbitrary rectangular-matrix singular-value transformation still needs
an even or odd selection. Hermitianization has extra encoding-query and
ancilla costs. Measure-early multiplication is useful at the end of a
postselected computation but cannot replace a coherent block encoding that
will feed another QSVT. These distinctions fit the repository's existing
separation of transforms and execution/postselection. [S, pp. 3–4,
Appendices B.3 and C.3][s].

S's 2023 comparison claiming quadratic standard-QSP phase extraction is
historical: NSYL's 2025 algorithm covers both standard QSP and GQSP with
near-linear extraction. It is not a valid present-day reason by itself to
prefer generalized transforms. [S, Table I][s]; [NSYL, Theorems 3.2–3.3 and
Algorithm 1][nsyl].

## Completion and inverse NLFT: evidence and limits

NSYL is a synthesis paper; it does not choose a minimax or bounded
approximation for a target function. The supplied `b` must already satisfy
the relevant unit-circle bound. Weiss completion chooses the complementary
`a` with `a*` outer, and inverse NLFT extracts the reflection coefficients.
An outer polynomial has no zeros in the **open** disk; together with strict
slack `max_T abs(b) <= 1-eta`, `eta>0`, the complement has no zeros in the
closed disk. These are essential stability hypotheses. [NSYL §§2.2–3.3][nsyl].

Layer stripping uses `O(n^2)` operations and `O(n)` space. Algorithm 1 uses
FFT polynomial multiplication to obtain `O(n log^2 n)` operations and
`O(n)` space. Its first recursive extraction must finish before the update
and second recursive extraction; the two inverse branches are not independent.
Independent polynomial arithmetic and independent synthesis requests remain
possible parallel work. [NSYL §4.2, pp. 14–16][nsyl].

Theorem 5.5 bounds relative reflection-coefficient error for layer stripping
by `O(n^3 eta^(-5/2) u)` under its small-error condition. Theorem 5.6 gives
the fast algorithm a sufficient bit count
`O(log^2 n + log(n)*log(1/eta) + log(1/epsilon))`.
This is not a guarantee that binary64 always suffices, nor an end-to-end
certificate for a numerically completed pair that only approximately meets
the exact algebraic assumptions. §5.2 illustrates serious instability for
non-outer choices even at moderate degree. §6's more general locally
Lipschitz bound can be exponential in degree and does not replace the
outer/slack stability result. [NSYL, pp. 17–18, 23–24, 32–34][nsyl].

## Candidate work, in priority order

These are engineering inferences, not demonstrated speedups:

1. **Add direct Chebyshev construction for standard functions.** Start with
   Jacobi–Anger cosine/sine and ellipse-controlled Chebyshev interpolation.
   Preserve a concrete callable and explicit parity, domain map, coefficient
   ordering, scaling, and error provenance. Keep coefficients in their stable
   basis and use the existing global admission afterward. Compare with the
   existing Remez route at the same admitted output accuracy, including
   construction time and final degree. [MRTC §VI.A][mrtc]; [TT §§3.1–3.3][tt].
2. **Prototype bounded windows for disconnected or restricted spectral
   domains.** Sign, rectangle, inverse, and negative powers are a coherent
   first family. A small approximation error on the allowed spectrum does
   not certify behavior in the excluded gap. TT §3.4 explains why a plain
   low-degree approximation on a remapped interval can be the wrong
   comparison. Preserve the global contractivity gate even when response
   diagnostics are disabled. [TT §§3.3–3.5][tt]; [MRTC Appendix C][mrtc].
3. **Compare route-specific construction before conversion.** For selected
   generalized transforms, directly approximate the squared-variable target
   suggested by S. Compare full normalization, circle norm, encoding-query
   count, ancillas, and success probability, not just coefficient count.
   Prefer the classic route where nearing unit amplitude is essential and
   generalized scaling destroys that benefit. [S, pp. 3–4, Appendix C][s].
4. **Optimize the existing synthesis kernels rather than replace the
   mathematical pipeline.** NSYL already supplies the asymptotic reason for
   the current inverse-NLFT design. Investigate FFT/workspace reuse, stable
   small-size layer-stripping crossover, batches of independent targets,
   and the effect of slack on accuracy/runtime. Preserve the dependent
   inverse recursion. Static dispatch and HPX 2 choices are implementation
   decisions requiring separate compiler and performance evidence; these
   papers make no HPX or C++ speed claims. [NSYL §§4–5][nsyl].

An explicit slack policy can make the constructions compatible with the
existing strict admission. For example, **derived here**: if a real target
has norm at most one on the full interval and `p` has uniform error at most
`epsilon` there, then `p_scaled=(1-eta)*p/(1+epsilon)` has norm at most
`1-eta` and error at most `2*epsilon+eta`. This algebraic bound does not
cover floating-point coefficient errors automatically; the actual stored
polynomial still needs rigorous admission. The analogous argument for GQSP
must bound the circle polynomial, not only the real-interval transformation.

For an initial experiment, record target family/parameters, spectral promise,
construction and final degree, coefficient precision, normalization, admitted
norm margin, completion work, synthesis error, wall time, and peak workspace.
Use optional high-accuracy response checks to validate the experiment while
measuring the intended fast default separately. No such benchmark was run
for this report.

## Reproducibility and checks

Local PDFs were extracted with `pdftotext -layout` into a task-specific `/tmp`
directory. The two arcsine pages were additionally rendered with `pdftoppm`
for visual inspection. SHA-256 hashes of the source PDFs:

```text
2302.14324v2.pdf         021473cd2b6a4f97c87c5c9cf0bf32903d0ed1a837dd212144990d98266165bf
2312.00723v1.pdf         00fae031f82633d431e369b0a904d622fde7984d6aea2ccc33b9d726cf1e3b80
2505.12615v1.pdf         763e7e5c85e52fd3e75ce131c283a6f63cfd3a7d5b32e3b23eb817766055f435
PRXQuantum.2.040203.pdf  2bbbf63e131e5fbf75ffa52d55a1c9921ec5da02b843a881fc82ddf5f267e2ba
```

Only this historical research note was added. It is outside active manual
navigation and has no new figures or compiled examples. Full builds and
documentation builds were intentionally outside this research task; whitespace
and local-link checks were used for the new file.

[mrtc]: https://doi.org/10.1103/PRXQuantum.2.040203
[mrtc-arxiv]: https://arxiv.org/abs/2105.02859
[nsyl]: https://arxiv.org/abs/2505.12615v1
[nsyl-doi]: https://doi.org/10.48550/arXiv.2505.12615
[s]: https://arxiv.org/abs/2312.00723v1
[s-doi]: https://doi.org/10.48550/arXiv.2312.00723
[tt]: https://arxiv.org/abs/2302.14324v2
[tt-doi]: https://doi.org/10.48550/arXiv.2302.14324
