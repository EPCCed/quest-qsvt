# Task 19 report: multiplication GQSVT and explicit postselection

## Result

Implemented the typed multiplication route and the explicit QuEST
postselection/conditioning boundary. The deterministic gate registry remains
unitary; projections, probability reads, the odd continuation, and optional
normalization are execution stages owned by a move-only `PreparedTransform`.

The implementation follows the defining Suenderhauf product identity

```text
B^dagger B = Pi_R^dagger U^dagger P_L U Pi_R
```

and therefore uses `P_L` at the product bridge even where the v1 paper's
printed index labels would imply `P_R`. The paper's stated operator identity,
not legacy behavior, is normative.

## Mathematical and structural contract

- Reduced-even controls implement `q(t) = p_even(sqrt(t))` and extract
  `q(B^dagger B)` on `J_R -> J_R`.
- Reduced-odd controls implement
  `q(t) = p_odd(sqrt(t)) / sqrt(t)` as a polynomial identity, then execute the
  staged continuation `B q(B^dagger B)` on `J_R -> J_R -> J_L`.
- A product walk has the exact seven-leaf physical order
  `U; H(f); f=1:R_L; H(f); U^dagger; Z(f); f=0:R_R`. Every leaf is
  open-controlled on the response qubit.
- The source is retained once. Its adjoint is lazy, both projector descriptors
  are shared, and neither the product oracle nor a logical projector is
  materialized as a degree-dependent dense matrix.
- Degree-zero even uses no source query. Degree-zero odd uses only the final
  forward source query. The exact zero-response Ni control is the paper-native
  `K = [[0,-1],[1,0]]`, not `X`.
- Direct controls, missing/reconstructed layouts, parity mismatches, `None`,
  and incompatible explicit/Auto route requests are rejected at factory
  admission with `invalid_route_contract`.

## Prepared execution and storage

`PreparedTransform` prepares one combined immutable program with disjoint main
and continuation instruction ranges. One prepared native cache is therefore
shared across both odd stages. The complete program and register are
preflighted before the first nonunitary effect.

Logical subspaces compile through immutable projector descriptors:

- coordinate projectors use an owned QuEST diagonal matrix with `O(N)` host
  elements;
- shared-isometry and dense fallbacks use owned dense matrices only when the
  layout is genuinely non-coordinate;
- identical descriptors deduplicate by immutable identity;
- every partial create/write/sync failure is cleaned by the same move-only
  native RAII ownership layer used by the circuit executor.

`PreparedTransformStats` separates the shared circuit program, projector
compilations/cache hits, projector host bytes, instruction ranges, and bounded
scratch storage. Copies and wrappers retain one source payload; logical
operation count remains linear in reduced degree.

The public lifetime contract states that a prepared transform owns its native
matrices, borrows a continuously active QuEST environment, must be destroyed
before finalization, and requires external synchronization for preparation,
execution, movement, destruction, validation-setting changes, and environment
finalization.

## Explicit postselection and conditioning

`execute` returns the absolute probabilities after the input projection and
after the complete staged pipeline. It leaves the selected state
subnormalized. `condition` is the only normalization operation. It:

1. rejects nonfinite, negative, zero, or near-zero recorded probabilities;
2. reads the register probability and rejects stale evidence without mutation;
3. scales alias-safely by exactly `1 / sqrt(recorded_output_probability)`.

The mutation-killing tolerance test records `0.2501` for a live register norm
of `0.25`. Although the values agree within the requested tolerance, the test
asserts the exact recorded scale factor and a final norm of `0.25 / 0.2501`,
not one. This proves the implementation does not silently replace recorded
evidence with the observed probability.

## Independent correctness evidence

The typed tests do not infer expected answers from the production graph:

- a direct dense response-plus-product-walk construction checks the complete
  unitary, including the response-one branch and absolute phase;
- a distinct `Pi_L != Pi_R` fixture kills source-order and bridge-projector
  swaps;
- dense and full-SVD references cover square, rectangular, padded,
  rank-deficient, null-space, partial-support, degree-zero, complex, odd, and
  even cases;
- every input basis vector is compared as a full state against
  `J_out * logical_result`, with orthogonal leakage and absolute QuEST
  probability independently checked;
- native transaction injection covers coordinate/isometry preparation,
  create/write/sync cleanup, first/second projection effect boundaries,
  probability-read failure, scale failure, exact successful scaling, and
  zero-result no-attempt behavior.

The first independent review identified two missing pieces of evidence. The
fix round added a source-private injectable multi-layout preparation seam and
now fails the second distinct odd-route projector after the first projector
has been created, proving transactional destruction and zero leaked native
resources. It also added clustered and near-unit four-singular-value fixtures
with nontrivial complex singular vectors; both even and odd routes compare
full unnormalised states and absolute probabilities against independent dense
and SVD references.

Legacy multiplication targets remain green, but legacy output is not used as
the normative oracle when it conflicts with the paper's defining identity.

## Public-header acceptance

The standalone compile/link executable includes
`backend/quest_transforms.hpp`, statically verifies the move-only prepared
surface and `prepare`/`execute`/`condition` signatures, then links and executes
`condition` against a live QuEST register. This proves header self-containment
and public dependency propagation.

## Verification

```text
cmake --build out/build/clion-clang-debug \
  --target unit_tests_qsvt_transforms --parallel 4
Result: exit 0

./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_qsvt_transforms \
  --reporter compact
All tests passed (3081 assertions in 70 test cases)

cmake --build out/build/clion-clang-debug \
  --target unit_tests_qsvt unit_tests_quest_executor \
           quest_executor_public_header_test --parallel 4
Result: exit 0

./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_qsvt --reporter compact
All tests passed (3184 assertions in 36 test cases)

./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_quest_executor \
  --reporter compact
All tests passed (79111 assertions in 172 test cases)

ctest --test-dir out/build/clion-clang-debug --output-on-failure \
  -R '(multiplication|postselection)'
100% tests passed, 30/30

ctest --test-dir out/build/clion-clang-debug --output-on-failure \
  -R '(gqsvt.*multiplication|postselection|legacy-contract.*multiplication)'
100% tests passed, 10/10

ctest --test-dir out/build/clion-clang-debug --output-on-failure \
  -R 'quest_executor.public_header.compile_link'
100% tests passed, 1/1

ctest --test-dir out/build/clion-clang-debug --output-on-failure \
  -R '^cmake\\.circuit_ir_'
100% tests passed, 7/7

git diff --check
Result: exit 0
```

All untracked Task 19 files were additionally checked with
`git diff --no-index --check`; they emitted no whitespace diagnostics.

## Scope

The legacy circuit implementation is intentionally retained for the later
removal task. The reviewed Task 19 implementation is committed at `f87a7f6`;
the SDD checkpoint records the clean task verdict separately.
