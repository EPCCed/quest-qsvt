# Guarantees, diagnostics, and numerical assumptions

The analysis interface distinguishes the hypotheses of theorems, evidence from
finite validation, assumptions stated by the caller, and empirical
observations. The distinction matters because a circuit may be constructible
and executable without there being enough evidence for a certified bound.

## Block-encoding guarantee

`BlockEncodingGuarantee` records:

- a positive normalization \f$\alpha\f$;
- an absolute projected-block error \f$\varepsilon\f$;
- an optional full-oracle error \f$\delta\f$;
- provenance text;
- structured `ValidationEvidence`.

The projected error means

\f[
 \lVert A-\alpha L^\dagger U R\rVert\leq\varepsilon.
\f]

It is not a relative error. The optional full-oracle error is a different fact:
it bounds the implementation error of \f$U\f$ itself and can therefore telescope
with oracle calls. Neither field is inferred from the other.

Validation evidence includes booleans for theorem-relevant checks, optional
observed defects and tolerances, plus lists of assumptions and provenance.
An observed defect is evidence about one finite calculation. It is not silently
upgraded to an analytical theorem premise.

## Propagation through encoding constructions

For product encodings with left and right guarantees
\f$(\alpha_L,\varepsilon_L)\f$ and
\f$(\alpha_R,\varepsilon_R)\f$, the implementation propagates

\f[
 \alpha_{LR}=\alpha_L\alpha_R,
 \qquad
 \varepsilon_{LR}=\alpha_L\varepsilon_R+
                    \alpha_R\varepsilon_L.
\f]

If both inputs provide full-oracle errors, the product records
\f$\delta_L+\delta_R\f$; if either is absent, the result leaves that optional
field absent. Boolean evidence is combined conjunctively. Optional observed
values are retained only when both sources contain exactly the same value,
avoiding a fabricated aggregate meaning.

The public `analysis::hermitianize()` propagation helper copies the complete
source guarantee, including every validation boolean, observation, assumption,
and evidence-provenance entry. It changes only the top-level provenance by
wrapping it as `hermitianization(...)`; it neither infers nor clears evidence.

The GQSVT Hermitianized transform builder has a separate route-specific
guarantee construction. It starts from the source guarantee, records facts
established by its admitted layout and controls, and resets
`polynomial_has_required_parity`, `qsvt_bounded`, and
`reference_contractive` because no independent target-polynomial certificate
was supplied. That builder behaviour must not be attributed to the generic
propagation helper.

## Standard-QSVT certification

A standard analytical report becomes `Certified` only when all eleven
premises below are recorded:

| Premise | Required meaning |
|---|---|
| `NormalizationSemantics` | \f$\alpha\f$ has the normalization meaning used by the report. |
| `AbsoluteBlockErrorSemantics` | `block_error` is the absolute projected-block error defined above. |
| `ReferenceContractive` | The target/reference transformation meets the contractivity premise. |
| `EncodingContractive` | The admitted encoded block satisfies the required contraction. |
| `ProjectedUnitarySubspaces` | The left/right projected-subspace hypotheses hold. |
| `StandardRouteAndExtraction` | The circuit and layout use the standard theorem route and extraction. |
| `DegreeMatchesPhaseSequence` | Degree equals phase count minus one. |
| `PhaseResponseLinked` | The admitted phase convention is linked to the extracted response. |
| `RequiredParity` | The polynomial parity required by the degree is established. |
| `QSPCompletion` | QSP completion/synthesis evidence is present. |
| `FiniteCertificateData` | Numerical fields used by certification are finite and valid. |

Missing premises are enumerated individually. The report does not issue a
weaker-looking certified number by omitting an unavailable term.

When all premises hold, the implemented standard robustness contribution for
degree \f$d\f$ is

\f[
 \varepsilon_{\rm QSVT}
 \leq 4d\sqrt{\varepsilon/\alpha}.
\f]

The report's budget also carries caller-supplied polynomial-approximation,
phase-synthesis, and execution contributions. If full-oracle error \f$\delta\f$
is present, standard QSVT records a query telescoping term

\f[
 \varepsilon_{\rm oracle}\leq d\delta.
\f]

This term can be present even when missing theorem premises leave the overall
report uncertified; the report status and each contribution must be read
together.

## Generalized reports and route counts

All current generalized analytical reports are `Uncertified`. No generalized
route fabricates standard-QSVT completion or parity evidence, and no
GQSVT-specific certified robustness theorem has yet been encoded in the
analysis layer.

The transform metadata has exact physical source-query counts:

| Route | Forward | Adjoint |
|---|---:|---:|
| Direct Hermitian, degree \f$d\f$ | \f$d\f$ | \f$0\f$ |
| Hermitianized, degree \f$d\f$ | \f$d\f$ | \f$d\f$ |
| Multiplication even, reduced degree \f$d\f$ | \f$d\f$ | \f$d\f$ |
| Multiplication odd, reduced degree \f$d\f$ | \f$d+1\f$ | \f$d\f$ |

There is one presentational asymmetry in the current analytical report.
`estimate_generalized()` defines its semantic `query_count` as \f$d\f$ for both
direct and Hermitianized routes, while it uses total source calls \f$2d\f$ or
\f$2d+1\f$ for multiplication. Its full-oracle telescoping field follows that
semantic count. Consequently, the Hermitianized report's displayed
`query_count` and \f$d\delta\f$ term do **not** enumerate both the \f$d\f$ forward
and \f$d\f$ adjoint calls recorded in transform metadata. This is a documented
current limitation, not a reason to reinterpret `source_queries()`.

## Analytical reports versus empirical diagnostics

The analytical report consumes declared guarantees and theorem evidence. It
does not execute the circuit. Empirical diagnostics instead compare an
executed transform with a supplied dense or SVD-polynomial reference and are
opt-in.

For a logical dimension within the configured dense limit, the diagnostic
materialises the extracted operator and computes a spectral-norm discrepancy.
For a larger admissible dimension, it uses reproducible randomized probes and
power iterations. Defaults are 16 probes, 4 power iterations, and seed
`0x51535654`; the dense dimension limit defaults to 64.

Both routes report an observed estimate with `certified_upper_bound=false`.
Even the dense spectral-norm result is classified as empirical evidence by the
public diagnostic contract. The randomized result is a sampled lower
observation of error scale, not a rigorous upper bound. Repeating it with more
probes can improve detection without converting it into a certificate.

Reference construction also preserves singular-transform semantics. Odd SVD
references are rectangular left-from-right maps. Even references act on the
right space and include \f$p(0)\f$ on its nullspace.

## Absolute probability and conditioned state

GQSVT execution can apply input, bridge, and output projections. The resulting
state may be subnormalised at every stage. The recorded probabilities are
absolute:

\f[
 p_{\rm in}=\lVert\psi_{\rm after\ input}\rVert^2,
 \qquad
 p_{\rm out}=\lVert\psi_{\rm after\ output}\rVert^2.
\f]

The API's success probability is \f$p_{\rm out}\f$, not
\f$p_{\rm out}/p_{\rm in}\f$. Conditional probability can be computed by a caller
when \f$p_{\rm in}>0\f$, but it is a different quantity.

The state is not normalized automatically. `condition()` verifies that the
current state still matches the recorded absolute output probability, then
rescales by \f$1/\sqrt{p_{\rm out}}\f$. This makes conditioning explicit and
prevents reuse of stale probability evidence after a state mutation.

## Directed rounding and proof environment

Two numerical environments serve different jobs.

Interval arithmetic and interval Newton require outward enclosure. Their
scoped guard switches the floating-point environment to upward rounding for
interval operations and restores the caller's previous mode afterwards. The
interval target is compiled with `-frounding-math` on supported GNU/Clang
families; the current strict target rejects MSVC rather than claiming an
unsupported directed-rounding model.

Circuit numerical proofs, by contrast, require a stable ordinary binary64
environment. The proof translation unit rejects fast-math and
finite-math-only compilation. Runtime classification requires:

- IEC 60559 binary64 with radix 2, 53 significand bits, and the expected
  exponent range;
- `FLT_EVAL_METHOD == 0`;
- round-to-nearest (`FE_TONEAREST`);
- observable supported processor control state with flush-to-zero and
  denormals-are-zero disabled;
- gradual underflow.

The fingerprint records a proof-model version, rounding mode, underflow fact,
and relevant control bits. A prepared numerical certificate is valid only for
the environment whose fingerprint passed admission. Directed interval
rounding and round-to-nearest circuit proof checks are therefore complementary,
not contradictory global settings.

## Current limitations

- Generalized analytical reports remain uncertified.
- The Hermitianized generalized report count has the semantic limitation
  described above; consult transform `source_queries()` for physical source
  orientations.
- Empirical diagnostics never claim certified upper bounds.
- Caller-supplied assumptions and provenance remain assertions, not checks.
- Projected-Hermitian classification at a caller-selected tolerance is not the
  strict direct-route theorem check.
- The circuit registry is unitary. Projection and conditioning remain
  transform-execution operations rather than circuit nodes.

## Primary source

The standard robustness setting and its hypotheses are grounded in András
Gilyén, Yuan Su, Guang Hao Low, and Nathan Wiebe,
[*Quantum singular value transformation and beyond: exponential improvements for quantum matrix arithmetics*](https://arxiv.org/abs/1806.01838).
The route distinctions are grounded in Christoph Sünderhauf,
[*Generalized Quantum Singular Value Transformation*](https://arxiv.org/abs/2312.00723).

## Sources in the code

Guarantee and report contracts were checked against
`src/qsvt_tools/include/guarantees.hpp` and
`src/qsvt_tools/include/error_analysis.hpp`; propagation, premise
classification, route counts, and empirical diagnostics against
`src/qsvt_tools/src/error_analysis.cpp`. Focused assertions were
checked in `test/qsvt_tools/transforms/error_analysis_tests.cpp` and
`test/qsvt_tools/transforms/transform_execution_tests.cpp`. Directed rounding was
checked against `src/intervals/include/intervals/rounding.hpp`; extended Newton,
Krawczyk, Hansen--Sengupta, and branch-preserving isolation against
`src/qsp_tools/utils/include/critical_points/contractors.hpp` and
`src/qsp_tools/utils/include/critical_points/root_isolation.hpp`; and the
circuit proof fingerprint against
`src/qsvt_tools/src/circuit/numeric_environment.cpp` and its focused tests.
