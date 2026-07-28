# Task 22 report: validated typed transforms in both drivers

## Result

Migrated `qsvt_bin` and `hadamard_test_bin` from the legacy circuit and raw
control transport to the validated typed transform factories and prepared
QuEST executor. The driver targets now carry the typed IR target property,
link the typed transform/executor components directly, and do not link the
legacy QSVT aggregate. Legacy source remains available for Task 23 removal,
but it is no longer a driver execution dependency.

Classic input remains a strong `WxSymmetricPhases` or `WxLaurentPhases`
value from tagged JSON. No driver reconstructs raw phase vectors or applies a
classic lambda shift. Generalized input remains a paper-native Ni `phi`/`psi`
sequence and crosses the boundary as a validated `GQSPControlSequence` and
route-bearing `GQSVTControls`. The route selected by the typed factory is the
sole execution and postselection authority.

## Typed driver pipeline

The QSVT driver now separates immutable specification, preparation,
execution, postselection evidence, and presentation:

1. Input matrices or serialized encodings become a typed
   `ProjectedUnitaryEncoding` with explicit left/right isometries and logical
   dimensions.
2. Classic and generalized control inputs are admitted by the corresponding
   strong factory. Standard, direct-Hermitian, Hermitianized, and
   multiplication routes are built only through the typed transform
   factories.
3. `prepare()` freezes the complete typed transform and owns its native QuEST
   resources inside the active environment lifetime.
4. Execution consumes the prepared transform without copying a circuit.
   Multiplication consumes its complete bridge/continuation stage contract.
5. Odd/even workflows first record the absolute input and success
   probabilities, then condition in a separate checked operation. `None`
   applies only the admitted unitary and never performs hidden conditioning.

The solve workflow intentionally retains the unnormalised transformed state;
its inverse scale remains presentation metadata. Embedded odd/even workflows
condition only after a nonzero absolute success result. Distinct input and
output layouts use the transform's `PiR` and `PiL` isometries respectively;
an asymmetric rectangular oracle now locks this directionality independently
of the production layout helper.

The Hadamard generalized-inverse route now transports
`GQSPControlSequence<double>` rather than a vector of raw 2x2 matrices. Both
tagged classic conventions are rejected at this generalized boundary. Nested
typed build, prepare, execution, and observation errors retain their
structured cause and are rendered with stable labels.

## Lifetime and storage accounting

Prepared circuits/transforms are destroyed before `finalizeQuESTEnv()`,
including both classic and generalized post-prepare failure paths. The
process-isolated lifecycle probes require exact exit code 1 plus a diagnostic
emitted after preparation; an abort, signal, or premature teardown cannot
pass by being merely nonzero.

Storage reporting now distinguishes and labels:

- persistent circuit host-model bytes;
- total prepared host-model bytes;
- prepared native host element bytes;
- modeled native device element bytes;
- resident and largest structured scratch bytes; and
- logical QuEST state-vector amplitude bytes.

`CircuitStorageStats` accepts several immutable circuit roots and
identity-deduplicates graph, segment, and payload storage across main,
bridge, and continuation stages. Logical operation count remains the sum over
execution stages. Prepared-transform accounting uses checked saturating
arithmetic, includes owner/stage/layout/native allocations, and exposes
completeness and overflow separately. Warm execution telemetry confirms that
repeated execution does not compile another native matrix or allocate another
prepared application resource. The driver explicitly reports external peak
RSS as not measured rather than presenting a modeled category as process RSS.

The state-vector byte label documents that it is
`qureg.numAmps * sizeof(qcomp)` for the single local logical array only; it
does not claim allocator, distributed, density-matrix, or device overhead.

## Stable output contract

Verbose QSVT output retains these exact labels:

- `Postselection input probability (absolute)`
- `Postselection success probability (absolute)`
- `Postselection conditioned`
- `Circuit persistent host model bytes`
- `Prepared host model total bytes`
- `Prepared native host element bytes`
- `Prepared modeled native device element bytes`
- `Prepared structured scratch resident bytes`
- `Prepared largest structured scratch bytes`
- `QuEST state-vector logical amplitude bytes`
- `Measured process peak RSS (external): not measured by driver`

The Hadamard human and JSON schemas preserve their baseline omissions and
field meanings. In particular, generalized `e_success` is absolute. An
independent diagonal oracle checks exactly `e_success = 5/8`, `p_zero = 9/10`,
signal `4/5`, overlap `1`, and normalized overlap `1/2`, while confirming that
`w_norm` remains omitted for that row.

## RED/GREEN evidence

Initial compile-time driver probes were RED because the specification and
prepared variants still named the legacy circuit family and raw controls.
They became GREEN only after both drivers linked the typed targets and their
public/internal contracts carried typed transforms and strong control values.

Additional focused checkpoints were:

- Multi-stage persistent accounting initially had only a single-root API and
  omitted continuation storage. A compile RED for a span of roots led to the
  identity-deduplicated multi-root overload and checked prepared totals.
- Postselection tests were RED until absolute success evidence and explicit
  conditioning were separate operations; `None` was independently locked to
  the admitted unitary only.
- The non-palindromic Laurent row was RED while any gauge/order
  reconstruction remained at the driver boundary. It is GREEN with the strong
  Laurent phase value propagated unchanged.
- The asymmetric rectangular row was added after review and independently
  verifies `PiR` input embedding and `PiL` output extraction with different
  coordinate sets and logical ranks.
- The original CTest lifecycle probe used `WILL_FAIL`, which could accept a
  crash. The replacement wrapper is GREEN only for exact return code 1 and
  the post-prepare state-size diagnostic, for both classic `PreparedCircuit`
  and generalized odd-multiplication `PreparedTransform` teardown.
- Full-build verification exposed a stale legacy compatibility test that
  called an unavailable test helper and attempted to feed ad hoc Wx-derived
  matrices into strict GQSVT admission. The focused compile was RED at that
  call; replacing the ad hoc conversion with a paper-native Ni-order
  `make_gqsp_control_sequence` and strict `GQSVTControls::direct` admission
  made the compile and all three compatibility cases GREEN.

## Independent review

The independent Task 22 review is clean with no remaining Critical or
Important findings. Review rounds identified and verified fixes for:

- omitted continuation storage and incomplete prepared-owner accounting;
- a non-Hermitian odd route test that did not compare the resulting state;
- flattened Hadamard error causes;
- missing independent normalized-overlap and JSON-schema evidence;
- stale prepared-owner and state-vector memory documentation;
- missing warm execution counters;
- generalized lifecycle coverage; and
- missing asymmetric `PiR`/`PiL` evidence.

The reviewer independently reran the asymmetric layout oracle, both exact
lifecycle wrappers, focused IR/driver tests, CLI help surfaces, and diff
checks before reporting `CLEAN`.

## Final verification

```text
cmake --build out/build/clion-clang-debug --parallel 4
Result: exit 0

./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_circuit_core
All tests passed (1983 assertions in 99 test cases)

./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_qsvt_transforms
All tests passed (3834 assertions in 91 test cases)

./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_quest_executor
All tests passed (79111 assertions in 172 test cases)

./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_hadamard
All tests passed (227 assertions in 13 test cases)

./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_compat
All tests passed (18 assertions in 3 test cases)

./out/build/clion-clang-debug/test/driver/qsvt/unit_tests_qsvt_driver
All tests passed (744 assertions in 40 test cases)

./out/build/clion-clang-debug/test/driver/hadamard/unit_tests_hadamard_driver
All tests passed (121 assertions in 10 test cases)

ctest --test-dir out/build/clion-clang-debug --output-on-failure -j 4 \
  -R '^(unittests\.qsvt_driver\.|qsvt_cli\.|\
       unittests\.hadamard_driver\.|hadamard_cli\.)'
100% tests passed, 67/67

ctest --preset=test-clion-clang-debug --output-on-failure
100% tests passed, 791/791; the architecture-specific x86 rounding test was
skipped on Apple Silicon

cmake --build out/build/clion-clang-debug --target qsp_oracle_validate
Result: exit 0

cmake --build out/build/clion-clang-debug --target quest-qsvt-docs
Result: exit 0; repository-wide pre-existing Doxygen warnings remain

qsvt_bin {root,solve,embedded} help plus hadamard_test_bin
{root,standard,matvec,qsvt-inverse} help
Result: all seven invocations exited 0

clang-format --dry-run --Werror <all changed C++ files>
Result: exit 0

rg -n 'create_qsvt_circuit|create_gqsvt_circuit|apply_qsvt|apply_gqsvt|\
        circuit::Circuit|ControlPayload|std::vector<Matrix2cd>' \
  src/driver test/driver
Result: no matches

rg -n 'quest_qsvt_ENABLE_QUEST' . --glob '!out/**' --glob '!.git/**'
Result: plan/design documents only; Task 22 introduces no build option

git diff --check
Result: exit 0
```

The build retains the repository-wide Catch2 `__COUNTER__` C2y-extension
warnings and existing Doxygen parser warnings. The shell also prints the
pre-existing zsh startup `(eval):5` parse diagnostic. None affected a build,
test, oracle, documentation, or CLI-help exit status.
