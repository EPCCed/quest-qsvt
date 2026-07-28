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
