# Task 4 Report: Validated Payloads and Authoritative Gate Registry

## Status

Complete on `codex/deterministic-typed-dag`.

- Base: `ac19c5c910249cfcdf2659c9b522b16e59ffd852`
- Commit: `cc70cf5` (`feat(circuit): define immutable gate registry`)
- Scope: exactly the eleven files listed in the refreshed Task 4 brief
- Clarification: the authoritative list contains 22 gate types; the earlier
  mention of 23 was confirmed by the parent agent as a counting error. No extra
  controlled, global-phase, or isometry-reflection leaf was added.

## TDD Evidence

### Initial RED

The two new test sources were created and registered in
`unit_tests_circuit_core` before production headers existed.

Command:

```text
cmake --build out/build/clion-clang-debug \
  --target unit_tests_circuit_core --parallel 4
```

The first sandboxed attempt stopped during CMake regeneration at the shared
vcpkg lock. Rerunning with the required permission reached the intended RED:

```text
fatal error: 'circuit/payloads.hpp' file not found
fatal error: 'gates/registry.hpp' file not found
```

The production payload, gate-record, trait, and registry layers were then added
to satisfy those tests.

### Contract-order RED/GREEN

Self-review found that a malformed coordinate projector was inspected before
the required target-dimension relation. A focused regression combined an
out-of-range coordinate with a mismatched target dimension.

- RED: returned projector reason 3 instead of reason 6.
- GREEN: projector dimension is obtained and compared first; coordinate detail
  validation follows only when dimensions match.

### Finite-overflow RED/GREEN

Independent review found that finite components near `DBL_MAX` could overflow a
derived magnitude or norm to infinity and make `inf <= inf` accept invalid data.
Three focused regressions were added before the fix:

- complex diagonal entry with two maximum-finite components;
- maximum-finite dense Hermitian matrix whose reference norm overflows;
- maximum-finite three-component axis whose norm overflows.

All three failed before the fix. The shared relative comparator now rejects a
nonfinite residual, reference norm, or computed tolerance bound, and axis
validation rejects a nonfinite norm or residual before comparison.

### Final GREEN

```text
[circuit][payload]: 96 assertions in 8 test cases passed
[circuit][registry]: 129 assertions in 10 test cases passed
whole unit_tests_circuit_core: 289 assertions in 25 test cases passed
```

## Files

Created:

- `src/qsvt_tools/include/circuit/capabilities.hpp`
- `src/qsvt_tools/include/circuit/payloads.hpp`
- `src/qsvt_tools/include/gates/gates.hpp`
- `src/qsvt_tools/include/gates/traits.hpp`
- `src/qsvt_tools/include/gates/registry.hpp`
- `src/qsvt_tools/src/circuit/payloads.cpp`
- `src/qsvt_tools/src/circuit/gates.cpp`
- `test/qsvt_tools/circuit_payload_tests.cpp`
- `test/qsvt_tools/gate_registry_tests.cpp`

Modified:

- `src/qsvt_tools/CMakeLists.txt`
- `test/qsvt_tools/CMakeLists.txt`

`.superpowers/` was never staged.

## Payload Validation Matrix

| Value | Accepted contract | Rejected cases and structured mapping |
|---|---|---|
| Unitary | nonempty square power-of-two, finite, relatively unitary | dimensions; first row-major nonfinite entry; `[dimension]` nonunitarity; invalid tolerance; byte overflow field 0 |
| Isometry | nonempty power-of-two rows/columns, rows >= columns, finite, orthonormal columns | dimensions; first row-major nonfinite entry; `[rows, columns]` normalization; byte overflow field 1 |
| Diagonal | nonempty power-of-two, finite, unit modulus | `[size]` dimensions; `[index]` nonfinite; `[first_bad_index]` nonunitarity, including derived-magnitude overflow; byte overflow field 2 |
| Pauli | nonempty uppercase `I/X/Y/Z` | `[index, unsigned_char]` malformed text; byte overflow field 3 |
| Dense projector | nonempty square power-of-two, finite, relatively Hermitian and idempotent | reason 0 nonfinite; reason 1 non-Hermitian/nonfinite derived reference; reason 2 non-idempotent; byte overflow field 4 |
| Coordinate projector | nonzero power-of-two dimension | reason 3 first out-of-range basis position; reason 4 first duplicate position |
| Isometry/dense projector descriptor | validated nested handle | reason 5 null nested handle |

All factories validate before allocating or publishing the immutable handle.
Equal-valued factory calls allocate distinct identities; copied handles preserve
identity. No value interning or content hashing exists.

## Gate Validation Matrix

- Fixed gates use owned `array<Qubit, N>` and fixed-extent const spans.
- Dynamic gates use privately owned vectors and dynamic const spans without
  sorting or target reconstruction.
- Validation order is empty/arity, first duplicate target, first nonfinite
  scalar, null direct handle, payload/target dimension, then axis/Pauli/projector
  details.
- Duplicate context is `[qubit, first_index, duplicate_index]`.
- Scalar context follows the declared scalar ordinal, including axis components.
- All dynamic leaves reject empty targets; duplicate checking preserves order.
- Finite non-unit and derived-nonfinite axes return `invalid_axis`.
- Null leaf handles use payload ordinal 0.
- Pauli mismatches use `[word_length, target_count]`.
- Dense/diagonal mismatches use `[expected_dimension, actual_dimension]`.
- Projector mismatches use `[6, expected_dimension, actual_dimension]` before
  coordinate details.

## Compile-time Proofs

The registry test and public header assertions prove:

- exact equality with the binding 22-type `mp_list`;
- registry uniqueness and size 22;
- exact `mp_rename<gate_registry, std::variant>` equality;
- Hana metadata converts back to the exact MP11 registry, so Hana is derived and
  not a second list;
- every registered record is final and non-polymorphic;
- every leaf is control-independent and exposes no control member;
- `CompleteGateTraits<G>` holds for all registered types and fails for an
  unregistered type;
- the undefined primary does not provide a permissive fallback;
- no controlled-dense or isometry-reflection surrogate is registered;
- every trait has approved arity, real unitary capabilities, explicit adjoint
  rule, nonempty name, unique scalar names, const target span, validation result,
  orientation result, scalar array, and typed payload visitor;
- self-adjoint leaves canonicalize orientation to forward and other leaves
  toggle orientation without synthesizing gates or payloads.

## Dependency and Header Audit

Final command:

```text
cmake --build out/build/clion-clang-debug \
  --target unit_tests_circuit_core public_header_checks --parallel 4
```

Result: success; every new public header compiled independently.

An explicit scan of all seven new production headers/sources found no:

- `<quest.h>` or `Qureg`;
- QuEST linkage/API use;
- spdlog include or logging side effect;
- legacy gate header include;
- `GateOperation`, `ControlledGateOperation`, or `GateType` use.

`qsvt_circuit_core` continues to expose only Eigen, fmt, range-v3, MP11, and
Hana as its public dependency contract. Expected validation control flow uses
`std::expected`, not exceptions.

## Formatting, Diff, and Scope Checks

- `clang-format --dry-run --Werror` passed for all nine C++ files.
- `git diff --check` and `git diff --cached --check` passed.
- The staged name list contained exactly the eleven Task 4 files.
- `.superpowers/` remained untracked and was excluded from the commit.

## Self-review and Concerns

The validation-order and derived-finite issues found during review were both
captured by RED tests and fixed before the final amended commit. No known Task 4
contract issue remains. Runtime allocation of a payload large enough to trigger
the byte-count overflow branch is impractical, but each field uses an explicit
checked multiplication and the prescribed field ordinal before publishing a
handle.
