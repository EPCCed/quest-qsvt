# Transforms, routes, and analysis

Constructing a transform is a sequence of validation steps rather than a
simple expansion into gates. It starts from a projected unitary encoding whose
oracle and logical subspaces have been validated, accepts either a standard
phase sequence tagged with its convention or a validated sequence of
generalized controls, resolves a single route, and produces an immutable
circuit together with the metadata needed to interpret its non-unitary
output.

![Generalized controls and the requested strategy resolve to one exact route or an admission error.](../figures/architecture_transform_routes.svg)

The mathematical conventions behind these objects are developed in
[QSVT](../theory/qsvt.md), [Generalized QSVT](../theory/gqsvt.md), and
[Guarantees and numerics](../theory/guarantees_and_numerics.md); this page
describes how the implementation realizes them.

## Admission of projected unitary encodings

`create_projected_unitary_encoding()` accepts either a matrix, for which a
canonical block encoding is constructed, or explicit `U`, `PiL`, `PiR` and
normalization data. It returns a `ProjectedUnitaryEncoding` on success and no
partial value on failure.

### Oracle and normalization

The explicit oracle must be square, finite, power-of-two dimensional, at least
two dimensional, and unitary under the strict payload-factory check. A supplied
normalization `alpha` must be finite and positive. A supplied
`BlockEncodingGuarantee` must validate and name the same `alpha` exactly.

The matrix constructor pads the matrix as required and creates the canonical
unitary block encoding. Its block error is zero relative to the block actually
admitted, which says nothing about how well that matrix models the user's
problem. Internally, some code paths replace the source guarantee under
controlled conditions; this is not a public means of bypassing admission.

### Logical subspaces

Both `PiL` and `PiR` are admitted as isometries. Their row dimensions must
match the oracle and their logical column dimensions determine the left and
right projected spaces. Each side retains:

- the full query-qubit layout;
- an immutable isometry handle;
- an immutable projector handle; and
- the ancilla-control pattern needed to identify its subspace.

When an isometry selects coordinates exactly, that is, when every column has a
single entry of unit modulus and all other entries are exactly zero, the
factory stores a sorted coordinate projector; any other isometry is stored as
such. The recognition is exact and involves no tolerance.

If `PiL` and `PiR` are exactly equal element by element, both sides share the
same isometry, projector and logical layout. Subspaces that are only
approximately equal are kept separate. This shared identity is one of the
conditions for the direct route.

![A block encoding exposes distinct source, oracle, and projected-subspace contracts.](../figures/block_encoding_projected_subspaces.svg)

### Hermiticity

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

This classification is weaker than the requirement for the direct route. The
caller's tolerance may classify an encoding as projected Hermitian, but direct
generalized QSVT still requires the defect of the whole oracle to be at most
the fixed threshold `1e-12`, and requires the layouts and projectors to be
shared exactly. Changing the classification tolerance never relaxes the strict
unitarity check or the conditions of the direct route.

## Standard QSVT

The standard factory accepts `WxSymmetricPhases` or `WxLaurentPhases`, not an
untagged `std::vector<double>`, and both reject empty or non-finite sequences.
Lowering, which depends on the convention, produces the internal canonical
`Wx` representation of the imaginary part of `U00` and then the sequence of
projector phases; the conjugate branch negates these phases.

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

The logical input is the right projected subspace. A sequence of even degree
also leaves through the right subspace, and one of odd degree through the
left, unless the two layouts were found identical at admission. The transform
keeps its degree, layouts, normalization and guarantee, including the response,
phase-link, parity and standard-route hypotheses. Its degree, like the
`query_count` of `estimate_standard()`, is the QSVT query count \f$d\f$, not the
\f$2d\f$ physical applications of the source in the two coherent response
branches; the physical cost is available from the circuit or the statistics of
prepared execution.

The canonical matrix factory is called at most once, on the original unpadded
input, and the residual of the padded normalized block is checked
independently, so that a custom factory cannot establish correctness through
its metadata alone.

`QSVTTransform` exposes its immutable circuit to the general `QuESTExecutor`.
There is no `PreparedTransform` for standard QSVT, because its extraction is
expressed entirely by the unitary circuit and its layouts; the specialized
transform executor exists for the staged postselection of the generalized
routes.

## Generalized control admission

`GQSVTControls` is a validated value with three factories: `direct()`,
`reduced_odd()` and `reduced_even()`. Validation uses a fixed tolerance of
`1e-10` and rejects empty, non-finite, non-unitary or incorrectly factorized
data. It checks the convention of Ni et al. and records the position of the
final `K` factor that the route builders expect. Callers cannot relabel direct
controls as reduced or change their parity.

The route builders, and the `GQSVTFactoryAccess` object that supplies their
metadata, are internal; the public factory is the only supported way of
selecting a route.

## Resolution of generalized routes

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
source subspaces, consistent dimensions and no odd or even postselection. It
adds one response qubit and has a single main circuit stage.

For degree \f$d\f$, the route has \f$d\f$ forward source queries and no adjoint
source queries. Parity is `None`; the input is the shared logical subspace and
there is no separate postselection output layout. Normalization remains the
source `alpha`.

### Hermitianized route

This route accepts direct controls and unconditional source subspaces. It adds
a response qubit and a qubit selecting the sector of the Hermitianization. The
Hermitian dilation is built structurally: an `X` on the sector qubit selects a
shifted controlled `U` on one branch and a shifted controlled `U^dagger` on the
other, and the dense dilated oracle is never formed.

For degree \f$d\f$, the main circuit contains \f$d\f$ forward and \f$d\f$
adjoint source calls. Odd postselection maps the right input layout to the left
output layout; even maps right to right. With no postselection, construction
uses a doubled input isometry assembled from the left and right spaces and has
no output layout. The normalization remains `alpha`.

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

The normalization of the transform remains the source `alpha`; `alpha^2`
belongs to the guarantee of the multiplication encoding and to its polynomial
variable, and does not change the scale seen by the caller.

## Stage and postselection metadata

A `GQSVTTransform` holds the immutable main circuit and possibly a
continuation circuit. Its `PostselectionContract` records the request, the
input layout, an optional output layout and an optional continuation with a
bridge layout. Projection is not a node of the circuit: the QuEST transform
executor interprets this metadata in the fixed order input, main, bridge,
continuation, output, described in [QuEST execution](quest_execution.md).

The transform's source query counts are physical counts for each orientation;
they differ from the query count currently shown in an analysis report.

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

The error of the whole oracle propagates only when both inputs provide it,
validation evidence is combined conjunctively, and optional observations are
kept only when their values agree exactly. Hermitianization preserves the
numerical guarantee and records the change in its provenance.

### Certified and uncertified reports

`estimate_standard()` certifies the standard robustness bound only when all
eleven enumerated premises are present: normalization and absolute-error
semantics, contractivity, projected subspaces, standard route/extraction,
degree and phase links, parity, QSP completion, and finite certificate data.
When certified it reports

\f[
4d\sqrt{\epsilon/\alpha},
\f]

plus the contribution \f$d\delta\f$ from telescoping the oracle error when the
error of the whole oracle is known. Missing hypotheses are listed rather than
replaced by a nominal bound.

`estimate_generalized()` currently returns `Uncertified` for every route. It
reports the route, parity, normalization, propagated guarantee, budget,
assumptions, provenance and query counts, but claims no theorem for the
generalized routes, since none has been implemented.

For the direct and Hermitianized routes the report's `query_count` is
currently the degree, although the Hermitianized circuit makes \f$d\f$ forward
and \f$d\f$ adjoint calls of the source, so the field does not measure physical
cost; the multiplication route reports its physical total. For resource costs,
use `GQSVTTransform::source_queries()` and the statistics of prepared
execution rather than comparing this field across routes.

### References and empirical diagnostics

`TransformReference` accepts either an exact dense reference operator or a
polynomial applied, through the SVD, to the exact normalized source
\f$B=A/\alpha\f$. Odd
SVD references require \f$p(0)=0\f$ and build the rectangular
\f$U p(\Sigma)V^dagger\f$ action. Even references act on the right singular
space and use \f$p(0)\f$ on the null space. Dimensions, finiteness, route, and
parity are validated before execution.

The empirical diagnostics on QuEST are optional and are provided by the
`quest_diagnostics` target, which exists only in QuEST-enabled builds. At or below the configured logical-dimension limit
(which cannot exceed 64), the estimator applies the prepared map to every
basis vector, constructs the exact dense implemented map, and computes the
spectral norm of its difference from the reference. Above that limit it uses a
seeded complex-Rademacher randomized power iteration with explicit probe and
iteration counts. Both results are observations: `certified_upper_bound` is
false, and neither is treated as a certified bound.

## Sources in the code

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

The tests are in `test/qsvt_tools/{encoding,transforms,executor}`; the internal
helpers they use are not part of the installed interface.
