# Task 20 report: typed error analysis and QuEST diagnostics

## Result

Implemented backend-neutral guarantee propagation and typed transform reports
in `qsvt_analysis`, plus opt-in empirical QuEST diagnostics in the separate
`qsvt_quest_diagnostics` target. The public analysis surface consumes only
validated `QSVTTransform` and `GQSVTTransform` objects; no arbitrary circuit,
caller-supplied route, or loose-layout overload was retained.

The standard-QSVT factory now preserves caller-supplied source error,
full-oracle error, observations, assumptions, and provenance. It adds only
evidence established by the standard factory and never invents the
independent `reference_contractive` premise.

## Guarantee and report contract

- `BlockEncodingGuarantee` validation rejects invalid normalization, error,
  optional error, observation, and tolerance fields without exceptions.
- Product propagation uses exactly
  `alpha_A epsilon_B + alpha_B epsilon_A`; optional full-oracle error is
  composed only when both operands provide it. Numeric arithmetic and final
  budget totals are checked for finite overflow.
- Hermitianization preserves every source field and wraps only derivation
  provenance.
- The standard square-root robustness term is exactly
  `4 d sqrt(epsilon / alpha)`. It is present only when all eleven stable,
  typed theorem premises hold. Every missing premise is retained in stable
  order in an uncertified report.
- Standard query count is `d`. Direct and Hermitianized generalized reports
  also use semantic count `d`; multiplication uses `2m` for even and `2m+1`
  for odd. Generalized reports remain explicitly uncertified.
- Full-oracle telescoping uses the route-specific semantic query count and is
  added to the caller's encoding budget exactly once.

## Reference semantics

`SVDPolynomialReference::normalized_source` is the exact normalized source
`B=A/alpha`. Odd references use `U p(Sigma) V^dagger` with a zero
continuation; even references use the complete right singular-vector space
and retain `p(0)` on the full right nullspace. Dense references remain the
complete expected unnormalised logical amplitude map.

Pure reference construction rejects empty/nonfinite sources, missing
callables, unsupported parity, nonfinite polynomial values, and SVD failure.
Randomized diagnostics retain SVD factors and diagonal values and apply them
forward/adjoint without materializing a full reference operator merely
because the randomized path was selected.

## Typed QuEST diagnostics

Diagnostics are disabled by default. The exact path is limited to a selected
logical dimension at most 64, assembles the full effective typed map, and
reports its largest singular-value error. The randomized path uses the exact
configured seed, complex Rademacher probes drawn directly from
`mt19937_64` bits, and power iteration on `E^dagger E`. Both methods always
publish `certified_upper_bound=false` and never alter theorem status.

One immutable combined program is prepared per call and reused across all
basis columns, probes, and iterations:

```text
ordinary:                 C | C^dagger
odd multiplication:      C | Uc | Uc^dagger | C^dagger
```

The odd route consumes `PostselectionContinuation` directly. Forward and
adjoint actions share Task 19's source-private prepared logical-projector seam
at the bridge, so the adjoint reverses the complete effective stage pipeline
rather than only the main circuit.

## RED/GREEN evidence

The typed test migration first failed compilation because
`error_analysis.hpp` did not exist. After introducing the target/header
boundary it linked-failed on the unimplemented pure propagation functions.
The standard report/reference slice then linked-failed on
`estimate_standard` and `reference_operator`, and the diagnostic slice
linked-failed on the typed `estimate_empirical_transform` overload. Each
failure was observed before the corresponding implementation.

Focused final results:

```text
unit_tests_qsvt_transforms '[error-analysis]'
All tests passed (184 assertions in 13 test cases)

unit_tests_qsvt_transforms '[error-analysis][diagnostics]'
All tests passed (35 assertions in 3 test cases)
```

## Final verification

```text
cmake --build out/build/clion-clang-debug \
  --target unit_tests_qsvt_transforms public_header_checks unit_tests_qsvt \
  --parallel 4
Result: exit 0

./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_qsvt_transforms
All tests passed (3265 assertions in 83 test cases)

./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_qsvt
All tests passed (3144 assertions in 31 test cases)

git diff --check
Result: exit 0
```

Runtime test output was pristine. Build output separately contained the
existing Catch2 `__COUNTER__` C2y-extension warnings. Ninja also repeatedly
reported and recovered a premature end of its generated `.ninja_deps` file;
the final build nevertheless exited zero, and this generated-build-state
warning did not appear in either test run.

The backend-neutral header/source contain no QuEST, `Qureg`, legacy circuit,
or logging dependency. Standalone public-header checks passed for both new
file sets.

## Fix Round 1/5: certificate and diagnostic evidence hardening

Starting checkpoint:

```text
8e637ebf2877d8024862a67c135b871d6b51c7fd
refactor(analysis): consume validated typed transforms
```

### Certificate corrections

- Matrix admission now publishes `reference_contractive` only when the
  independently computed source spectral norm satisfies the strict theorem
  condition `norm <= alpha`. A custom source with norm `alpha + 5e-11` still
  passes the independent residual tolerance but remains uncertified. The
  structural projected-unitary admission remains first, so malformed custom
  sources retain the existing circuit-build error taxonomy.
- Product evidence no longer attributes a left or right scalar observation to
  the composite guarantee. Unitarity, isometry, oracle-hermiticity, and
  hermiticity-tolerance observations survive only when both operands publish
  the identical value; distinct or one-sided evidence is unset. Assumptions
  and provenance still retain both operand records, and self-products preserve
  their common observation.
- The estimator and source-private `standard_premise_classifier.hpp` share one
  classifier. Tests independently toggle every one of the eleven premise
  fields and assert both one-at-a-time classification and the complete literal
  stable order. Public-transform coverage remains for the three source-level
  premises; construction-derived premises use the non-installed classifier
  seam because the typed factory correctly establishes them.
- Literal semantic-count fixtures now cover standard, direct, and
  Hermitianized degree 0 and 3, plus even/odd multiplication degree 0 and 3.
  They assert Hermitianized source counts `{d,d}`, multiplication totals
  `2m`/`2m+1`, and exact telescoping against `eta=1/128`.

### Diagnostic validation and independent canaries

Reference dimensions and randomized probe/iteration counts are validated
from typed logical layouts before `prepare_map` or `createQureg`. The new
`diagnostics_prevalidation_no_env` executable deliberately omits
`quest_test_runner` and creates no QuEST environment; it returns
`DimensionMismatch` and `InvalidOptions` successfully, proving invalid
requests cannot reach native preparation.

Independent fixtures now cover:

- a zero logical 2x2 transform with error `diag(3/5,4/5)`, distinguishing the
  required spectral norm `4/5` from Frobenius norm `1`;
- the literal first eight complex-Rademacher sign pairs for seed `0x51535654`,
  plus exact one-probe seed discriminators `3/(4 sqrt(10))` and
  `3/(4 sqrt(2))`;
- the exact 66x65 rank-one error `E=(3/4) f_0 e_1^dagger`, whose second power
  iteration reaches `3/4`. The matrix-free estimator is a source-private
  production seam used by the public path; this avoids preparing an unrelated
  dense 256x256 test oracle while preserving the exact rectangular fixture;
- the Task 19 distinct-projector odd multiplication fixture, with direct
  private prepared-map checks of `(1+i)/4` forward and `(1-i)/4` adjoint, and
  a forced public randomized observation `1/(2 sqrt(2))`.

Source-private telemetry verifies one combined program preparation, one
bridge-projector preparation, and one Qureg reused across three probes and two
iterations. The observed six forward and six adjoint applications each pass
through the expected main, bridge, and continuation ranges. Ten injected
failures cover program preparation, bridge preparation, both orientations of
main/bridge/continuation execution, and reference forward/adjoint evaluation;
every path balances prepared-map and Qureg lifetime counters.

### Link closure and final evidence

The typed transform test linked `qsvt_transforms`, `qsvt_analysis`, and
`qsvt_quest_executor` both directly and transitively through
`qsvt_quest_diagnostics`. Removing the redundant direct edges preserved the
typed IR compile definition and produced a link line with each static library
exactly once; the previous `ld: ignoring duplicate libraries` warning is gone.

RED observations in this round included the near-boundary false certificate,
four left-biased composite observation fields, all eight construction-derived
premises being inaccessible through source mutation, dimension mismatch
reaching native preparation in the no-environment executable, and the
pathologically expensive dense-oracle preparation in the first 66x65 public
fixture. Each was resolved without weakening the mathematical fixture or
public typed-transform boundary.

Final focused verification:

```text
cmake --build out/build/clion-clang-debug \
  --target unit_tests_qsvt_transforms diagnostics_prevalidation_no_env \
  --parallel 4
Result: exit 0

./out/build/clion-clang-debug/test/qsvt_tools/diagnostics_prevalidation_no_env
Result: exit 0 with no active QuEST environment

./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_qsvt_transforms
All tests passed (3459 assertions in 89 test cases)

git diff --check
Result: exit 0
```

Build output retains the repository-wide Catch2 `__COUNTER__` C2y-extension
warnings and Ninja's recovered generated `.ninja_deps` warning. Production
diagnostics compile without warnings, and the duplicate-library warning has
been eliminated.

## Controller checkpoint

The scoped fix-round re-review marked all six original findings addressed and
found no new Critical or Important breakage. Fresh controller-owned
verification rebuilt the affected targets and passed:

```text
diagnostics_prevalidation_no_env: exit 0 without an active QuEST environment
unit_tests_qsvt_transforms: 3459 assertions in 89 test cases
unit_tests_qsvt: 3144 assertions in 31 test cases
cmake.circuit_ir*: 7/7 tests
clang-format --dry-run --Werror: exit 0 for every changed C++ file
git diff --check 8e637eb..0c2de1e: exit 0
```

Task 20 is complete at `0c2de1e`.
