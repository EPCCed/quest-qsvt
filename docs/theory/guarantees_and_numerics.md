# Guarantees, diagnostics, and numerical assumptions

The analysis API distinguishes theorem premises, finite validation evidence,
caller-stated assumptions, and empirical observations. That distinction is
deliberate: a circuit can be constructible and executable without carrying
enough evidence for a certified analytical bound.

## Block-encoding guarantee

`BlockEncodingGuarantee` records:

- a positive normalization \(\alpha\);
- an absolute projected-block error \(\varepsilon\);
- an optional full-oracle error \(\delta\);
- provenance text;
- structured `ValidationEvidence`.

The projected error means

\[
 \lVert A-\alpha L^\dagger U R\rVert\leq\varepsilon.
\]

It is not a relative error. The optional full-oracle error is a different fact:
it bounds the implementation error of \(U\) itself and can therefore telescope
with oracle calls. Neither field is inferred from the other.

Validation evidence includes booleans for theorem-relevant checks, optional
observed defects and tolerances, plus lists of assumptions and provenance.
An observed defect is evidence about one finite calculation. It is not silently
upgraded to an analytical theorem premise.

## Propagation through encoding constructions

For product encodings with left and right guarantees
\((\alpha_L,\varepsilon_L)\) and
\((\alpha_R,\varepsilon_R)\), the implementation propagates

\[
 \alpha_{LR}=\alpha_L\alpha_R,
 \qquad
 \varepsilon_{LR}=\alpha_L\varepsilon_R+
                    \alpha_R\varepsilon_L.
\]

If both inputs provide full-oracle errors, the product records
\(\delta_L+\delta_R\); if either is absent, the result leaves that optional
field absent. Boolean evidence is combined conjunctively. Optional observed
values are retained only when both sources contain exactly the same value,
avoiding a fabricated aggregate meaning.

Hermitianization preserves \(\alpha\), projected error, optional full-oracle
error, and source observations. It wraps provenance and clears transform-level
claims that the new construction must establish independently.

## Standard-QSVT certification

A standard analytical report becomes `Certified` only when all eleven
premises below are recorded:

| Premise | Required meaning |
|---|---|
| `NormalizationSemantics` | \(\alpha\) has the normalization meaning used by the report. |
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
degree \(d\) is

\[
 \varepsilon_{\rm QSVT}
 \leq 4d\sqrt{\varepsilon/\alpha}.
\]

The report's budget also carries caller-supplied polynomial-approximation,
phase-synthesis, and execution contributions. If full-oracle error \(\delta\)
is present, standard QSVT records a query telescoping term

\[
 \varepsilon_{\rm oracle}\leq d\delta.
\]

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
| Direct Hermitian, degree \(d\) | \(d\) | \(0\) |
| Hermitianized, degree \(d\) | \(d\) | \(d\) |
| Multiplication even, reduced degree \(d\) | \(d\) | \(d\) |
| Multiplication odd, reduced degree \(d\) | \(d+1\) | \(d\) |

There is one presentational asymmetry in the current analytical report.
`estimate_generalized()` defines its semantic `query_count` as \(d\) for both
direct and Hermitianized routes, while it uses total source calls \(2d\) or
\(2d+1\) for multiplication. Its full-oracle telescoping field follows that
semantic count. Consequently, the Hermitianized report's displayed
`query_count` and \(d\delta\) term do **not** enumerate both the \(d\) forward
and \(d\) adjoint calls recorded in transform metadata. This is a documented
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
right space and include \(p(0)\) on its nullspace.

## Absolute probability and conditioned state

GQSVT execution can apply input, bridge, and output projections. The resulting
state may be subnormalised at every stage. The recorded probabilities are
absolute:

\[
 p_{\rm in}=\lVert\psi_{\rm after\ input}\rVert^2,
 \qquad
 p_{\rm out}=\lVert\psi_{\rm after\ output}\rVert^2.
\]

The API's success probability is \(p_{\rm out}\), not
\(p_{\rm out}/p_{\rm in}\). Conditional probability can be computed by a caller
when \(p_{\rm in}>0\), but it is a different quantity.

The state is not normalized automatically. `condition()` verifies that the
current state still matches the recorded absolute output probability, then
rescales by \(1/\sqrt{p_{\rm out}}\). This makes conditioning explicit and
prevents reuse of stale probability evidence after a state mutation.

## Directed rounding and proof environment

Two numerical environments serve different jobs.

Interval arithmetic and interval Newton require outward enclosure. Their
scoped guard switches the floating-point environment to upward rounding for
interval operations and restores the caller's previous mode afterward. The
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
- The shipped circuit model is deterministic and unitary. It does not expose a
  provisional stochastic ensemble, channel, density-matrix policy, or random
  trajectory API.

## Primary source

The standard robustness setting and its hypotheses are grounded in András
Gilyén, Yuan Su, Guang Hao Low, and Nathan Wiebe,
[*Quantum singular value transformation and beyond: exponential improvements for quantum matrix arithmetics*](https://arxiv.org/abs/1806.01838).
The route distinctions are grounded in Christoph Sünderhauf,
[*Generalized Quantum Singular Value Transformation*](https://arxiv.org/abs/2312.00723).

## Implementation evidence

Guarantee and report contracts were checked against
`src/qsvt_tools/include/guarantees.hpp` and
`src/qsvt_tools/include/error_analysis.hpp`; propagation, premise
classification, route counts, and empirical diagnostics against
`src/qsvt_tools/src/error_analysis.cpp`. Focused assertions were
checked in `test/qsvt_tools/transforms/error_analysis_tests.cpp` and
`test/qsvt_tools/transforms/transform_execution_tests.cpp`. Directed rounding was
checked against `src/intervals/include/intervals/rounding.hpp`, interval Newton
against `src/qsp_tools/utils/include/critical_points/interval_newton.hpp`, and
the circuit proof fingerprint against
`src/qsvt_tools/src/circuit/numeric_environment.cpp` and its focused tests.
