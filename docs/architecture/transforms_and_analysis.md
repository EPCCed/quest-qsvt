# Transforms, routes, and analysis

Transform construction is an admission pipeline, not a circuit macro. It
starts with a projected-unitary encoding whose oracle and logical subspaces
have been validated, accepts a convention-tagged standard phase sequence or an
admitted generalized control sequence, resolves one route, and publishes an
immutable circuit plus non-unitary interpretation metadata.

![Generalized controls and the requested strategy resolve to one exact route or an admission error.](../figures/architecture_transform_routes.svg)

The mathematical conventions behind these objects are developed in
[QSVT](../theory/qsvt.md), [Generalized QSVT](../theory/gqsvt.md), and
[Guarantees and numerics](../theory/guarantees_and_numerics.md). This page maps
those contracts onto the implementation boundaries.

## Projected-unitary encoding admission

`create_projected_unitary_encoding()` admits either a matrix that will receive
a canonical block encoding or explicit `U`, `PiL`, `PiR`, and normalization
data. Success publishes a `ProjectedUnitaryEncoding`; failure publishes no
partially admitted value.

### Oracle and normalization

The explicit oracle must be square, finite, power-of-two dimensional, at least
two dimensional, and unitary under the strict payload-factory check. A supplied
normalization `alpha` must be finite and positive. A supplied
`BlockEncodingGuarantee` must validate and name the same `alpha` exactly.

The matrix constructor pads the original matrix as required and creates the
canonical unitary block encoding. Its relative block error is zero with
respect to the block actually admitted; that does not certify a user's external
problem model. Source-private replacement of source guarantee metadata is used
by controlled application paths and is not a public way to bypass admission.

### Logical subspaces

Both `PiL` and `PiR` are admitted as isometries. Their row dimensions must
match the oracle and their logical column dimensions determine the left and
right projected spaces. Each side retains:

- the full query-qubit layout;
- an immutable isometry handle;
- an immutable projector handle; and
- the ancilla-control pattern needed to identify its subspace.

When an isometry is exactly a coordinate selector—every column contains one
exact unit-magnitude basis coordinate and all other entries are exactly
zero—the factory stores a sorted coordinate projector. Anything else remains
an isometry-backed projector. This is exact structural recognition, not a
tolerance-based sparsification.

If `PiL` and `PiR` are elementwise exactly equal, both sides share the same
isometry, projector, and logical-layout owners. Approximately equal subspaces
do not snap together. That exact owner identity later forms part of direct
route admission.

![A block encoding exposes distinct source, oracle, and projected-subspace contracts.](../figures/block_encoding_projected_subspaces.svg)

### Evidence and Hermiticity classification

Admission uses the coefficientwise maximum absolute entry
\f$\lVert M\rVert_{\max}=\max_{i,j}|M_{ij}|\f$ and measures the full-oracle
relative Hermiticity defect

\f[
\frac{\lVert U-U^\dagger\rVert_{\max}}
     {\max(1,\lVert U\rVert_{\max},\lVert U^\dagger\rVert_{\max})}.
\f]

This is Eigen's coefficientwise matrix `lpNorm<Infinity>()`, not the induced
infinity norm formed from maximum absolute row sums.

The encoding is classified as `projected_hermitian()` only when the logical
dimensions agree, that defect is no larger than the caller's finite,
non-negative Hermiticity tolerance, and the relative difference between
`PiL` and `PiR` is within the same tolerance. The measured defect and
validation evidence are retained.

This classification is intentionally weaker than direct-route admission.
The caller's tolerance may classify an encoding as projected Hermitian, but
direct generalized QSVT still requires the observed full-oracle defect to be
at most the fixed `1e-12` route threshold and requires exact shared layout and
projector ownership. Changing a classification tolerance never relaxes the
strict unitary factory or direct-route proof boundary.

## Standard QSVT

The public standard factory accepts `WxSymmetricPhases` or `WxLaurentPhases`,
not an untagged `std::vector<double>`. Both boundaries reject empty or
non-finite phase sequences. Convention-specific lowering produces the private
canonical `Wx` imaginary-`U00` representation and then the projector-phase
sequence. The conjugate branch negates those phases.

![Tagged external conventions lower through one canonical representation into the standard sequence.](../figures/qsp_convention_lowering.svg)

For a sequence with degree \f$d=\text{phase-count}-1\f$, construction:

- adds one response ancilla;
- builds the response branches and degree-dependent readout in the immutable
  circuit;
- alternates right-projector phase, `U`, left-projector phase, and `U^dagger`
  in the required reverse schedule; and
- records \f$d\f$ alternating-orientation source calls in each of the two
  response branches, for \f$2d\f$ physical source calls in the immutable
  circuit.

![The standard route alternates source queries and projected phases around one response ancilla.](../figures/standard_qsvt_sequence.svg)

The logical input is the right projected subspace. An even-degree sequence
also exits through the right subspace; an odd-degree sequence exits through
the left, unless exact shared admission already made those layouts identical.
The transform retains degree, layouts, normalization, and guarantee evidence,
including the response, phase-link, parity, and standard-route premises. Its
degree—and `estimate_standard()`'s `query_count`—is the semantic QSVT query
count \f$d\f$, not the physical source-application count \f$2d\f$ created by
the two coherent response branches. Physical execution cost is available from
the circuit or prepared execution statistics.

The canonical matrix source factory is invoked at most once on the unpadded
original input. The implementation independently checks the residual of the
padded normalized block, so a custom factory cannot establish correctness by
metadata alone.

`QSVTTransform` exposes its immutable circuit for the generic
`QuESTExecutor`. There is no public `PreparedTransform` overload for standard
QSVT: standard extraction is entirely encoded in the unitary circuit and its
layout metadata, while the specialized transform executor exists for
generalized postselection staging.

## Generalized control admission

`GQSVTControls` is a strong admitted value with three factories:
`direct()`, `reduced_odd()`, and `reduced_even()`. Admission uses a fixed
`1e-10` numerical tolerance and rejects empty, non-finite, non-unitary, or
incorrectly factorized data. It validates the Ni convention and records the
final-`K` placement expected by route builders. Callers cannot relabel direct
controls as reduced or change their admitted parity.

All route builders and the `GQSVTFactoryAccess` object that publishes their
metadata are source-private. The public factory is the only supported route
dispatcher.

## Exact generalized route resolution

Unknown enum values are rejected. Otherwise resolution is deterministic:

| Controls | Requested strategy | Result |
|---|---|---|
| Reduced odd/even | `Auto` or `Multiplication` | Multiplication, but only when requested postselection exactly matches the admitted parity. |
| Reduced odd/even | `DirectHermitian` or `Hermitianized` | Route-contract error. |
| Direct, parity none | `Multiplication` | Route-contract error. |
| Direct, parity none | `Hermitianized` | Hermitianized route with the requested none/odd/even postselection. |
| Direct, parity none | `Auto`, no postselection | Direct when the strict direct contract passes; otherwise Hermitianized. |
| Direct, parity none | `Auto`, odd/even postselection | Hermitianized. |
| Direct, parity none | `DirectHermitian` | Direct only with no postselection and a passing strict direct contract; otherwise an error. |

### Direct Hermitian route

The route requires a projected-Hermitian source, full-oracle defect at most
`1e-12`, exact shared left/right layout and projector handles, unconditional
source subspaces, consistent dimensions, and no odd/even postselection. It
adds one response qubit and publishes one main circuit stage.

For degree \f$d\f$, the route has \f$d\f$ forward source queries and no adjoint
source queries. Parity is `None`; the input is the shared logical subspace and
there is no separate postselection output layout. Normalization remains the
source `alpha`.

### Hermitianized route

This route accepts direct controls and unconditional source subspaces. It adds
a response qubit and a Hermitianization-sector qubit. The barred source is
structural: an `X` on the sector selects a shifted controlled `U` on one branch
and a shifted controlled `U^dagger` on the other. No dense barred oracle is
materialized.

For degree \f$d\f$, the main circuit contains \f$d\f$ forward and \f$d\f$
adjoint source calls. Odd postselection maps the right input layout to the left
output layout; even maps right to right. With no postselection, construction
uses a full doubled input isometry assembled from the left and right spaces and
publishes no output layout. Normalization remains `alpha`.

### Multiplication route

This route accepts only reduced odd/even controls with matching postselection,
unconditional source subspaces, identical query layouts, and a representable
`alpha^2` intermediate normalization. It adds response and multiplication-flag
qubits. Each core round structurally applies `U`, a flag Hadamard, the left
reflection, another Hadamard, `U^dagger`, a flag `Z`, and the right reflection.

For degree \f$d\f$:

| Parity | Input/output | Stages | Physical source counts |
|---|---|---|---|
| Even | Right to right | Main only | \f$d\f$ forward and \f$d\f$ adjoint. |
| Odd | Right to left | Main, bridge projection, then one shifted-`U` continuation | \f$d+1\f$ forward and \f$d\f$ adjoint. |

The public transform normalization remains the source `alpha`; the `alpha^2`
quantity belongs to the multiplication encoding evidence and polynomial
variable, not a silent change to the caller-facing transform scale.

## Stage and postselection metadata

A `GQSVTTransform` owns the immutable main circuit and may own a continuation
circuit. Its `PostselectionContract` records the request, input layout,
optional output layout, and optional continuation containing a bridge layout.
Projection is not a circuit node. The QuEST transform executor interprets this
metadata in the fixed input/main/bridge/continuation/output order described in
[QuEST execution](quest_execution.md).

Source query counts are physical orientation counts retained by the transform.
They are distinct from the semantic query count currently shown in an analysis
report.

## Guarantees and analysis

`BlockEncodingGuarantee` separates normalization, absolute block error,
optional full-oracle error, validation evidence, assumptions, and provenance.
Guarantee operations validate finite positive normalization and finite
non-negative errors before doing arithmetic.

For a product of two admitted encodings,

\f[
\alpha=\alpha_L\alpha_R,
\qquad
\epsilon=\alpha_L\epsilon_R+\alpha_R\epsilon_L.
\f]

Full-oracle error propagates only when both inputs provide it. Evidence is
combined conjunctively. Optional observations are retained only when their
values agree exactly. Hermitianization preserves the numerical guarantee while
changing its provenance.

### Certified and uncertified reports

`estimate_standard()` certifies the standard robustness bound only when all
eleven enumerated premises are present: normalization and absolute-error
semantics, contractivity, projected subspaces, standard route/extraction,
degree and phase links, parity, QSP completion, and finite certificate data.
When certified it reports

\f[
4d\sqrt{\epsilon/\alpha},
\f]

plus the optional \f$d\delta\f$ oracle-telescoping contribution when a full
oracle error is known. Missing premises remain explicit instead of being
converted into a nominal bound.

`estimate_generalized()` currently returns `Uncertified` for every route. It
does report route, parity, normalization, propagated guarantee, budget,
assumptions, provenance, and query metadata, but it does not claim a generalized
theorem that the implementation has not encoded.

The report's `query_count` is currently semantic degree for direct and
Hermitianized routes. The Hermitianized physical circuit has \f$d\f$ forward
plus \f$d\f$ adjoint source calls, so this field is not a physical gate-cost
counter. Multiplication reports its physical source total. Consumers needing
resource cost should use `GQSVTTransform::source_queries()` and prepared
execution statistics rather than comparing this mixed report field across
routes.

### References and empirical diagnostics

`TransformReference` admits either an exact dense reference operator or an SVD
polynomial reference over the exact normalized source \f$B=A/\alpha\f$. Odd
SVD references require \f$p(0)=0\f$ and build the rectangular
\f$U p(\Sigma)V^dagger\f$ action. Even references act on the right singular
space and use \f$p(0)\f$ on the null space. Dimensions, finiteness, route, and
parity are validated before execution.

QuEST empirical diagnostics are opt-in and live in the conditional
`quest_diagnostics` target. At or below the configured logical-dimension limit
(which cannot exceed 64), the estimator applies the prepared map to every
basis vector, constructs the exact dense implemented map, and computes the
spectral norm of its difference from the reference. Above that limit it uses a
seeded complex-Rademacher randomized power iteration with explicit probe and
iteration counts. Both results are observations: `certified_upper_bound` is
false, so neither is promoted into a theorem certificate.

## Implementation evidence

Projected-encoding claims were checked against
`src/qsvt_tools/include/encoding/projected_unitary_encoding.hpp` and
`src/qsvt_tools/src/transforms/projected_unitary_encoding.cpp`. Standard
construction was checked against `src/qsvt_tools/include/standard_qsvt.hpp` and
`src/qsvt_tools/src/transforms/standard_qsvt.cpp`.

Generalized admission and dispatch were checked against
`src/qsvt_tools/include/{gqsvt_controls,gqsvt}.hpp` and
`src/qsvt_tools/src/transforms/{gqsvt_direct,gqsvt_hermitianized,gqsvt_multiplication,gqsvt_factory_access}.cpp`/`.hpp`.
Guarantees, report classification, references, and diagnostics were checked
against `src/qsvt_tools/include/{guarantees,error_analysis}.hpp`,
`src/qsvt_tools/src/error_analysis.cpp`,
`src/qsvt_tools/src/standard_premise_classifier.hpp`,
and `src/qsvt_tools/src/backend/quest/diagnostics.cpp`.

Focused evidence is in
`test/qsvt_tools/{encoding,transforms,analysis,executor}`. Source-private
transform helpers reach tests only through `qsvt_transform_test_access`; they
are not installed APIs.
