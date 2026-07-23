### Task 2: Lock legacy behavior behind black-box characterization tests

**Files:**
- Create: `test/qsvt_tools/legacy_circuit_contract_tests.cpp`
- Create: `test/qsvt_tools/legacy_transform_contract_tests.cpp`
- Create: `test/qsvt_tools/legacy_memory_contract_tests.cpp`
- Modify if the new theorem-level characterization exposes a defect: `src/qsvt_tools/src/circuit/standard_builders.cpp`
- Modify: `test/qsvt_tools/CMakeLists.txt`
- Modify: `docs/qsvt_correctness_audit.md`

**Characterization boundary:** Tests may call existing public builders and execution functions, but new assertions must not inspect `CircuitNode`, `CircuitNodeHandle`, `root_handle()`, public node variants, or gate base-class state. These tests remain usable after the representation is replaced.

- [ ] Add failing test cases whose names begin `legacy contract` and whose tags are `[legacy-contract][circuit]`, `[legacy-contract][transform]`, and `[legacy-contract][memory]` before adding their sources to the targets.
- [ ] Characterize the semantic order, adjoint, arbitrary-state controls, shifts, required qubits, and full complex QuEST output for every currently supported uncontrolled gate family.
- [ ] Characterize standard, Direct Hermitian, Hermitianized, and Multiplication output blocks against the existing dense/SVD helpers, including route-specific postselection and subnormalised probability.
- [ ] Use a non-Hermitian degree-2 standard fixture to distinguish the Tang--Tian even contract `Pi_R U_Phi Pi_R = p(A)^SV` (`A^dagger A` for `p(x)=x^2`) from the incorrect left-subspace action `A A^dagger`. If this red test exposes the legacy left-left route, correct the standard builder under the same TDD regression before accepting it as the differential baseline; do not freeze known-wrong behavior.
- [ ] Characterize tagged py-qsp symmetric and Laurent fixtures and preserve the exact first-to-last phase order.
- [ ] Assert that copy, adjoint, control, and shift leave unique dense payload bytes unchanged and that dense bytes remain degree-independent for degrees 1, 16, 64, and 128.
- [ ] Record the degree-100, 1024 by 1024 model-level comparison (`12.56 GiB` expanded versus approximately `64 MiB` unique payload) separately from measured RSS. Do not hard-code platform RSS as a unit-test bound.
- [ ] Run the new characterization suite twice to rule out hidden random behavior.

```bash
cmake --build out/build/clion-clang-debug \
  --target unit_tests_gates unit_tests_qsvt --parallel 4
./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_gates \
  '[legacy-contract]'
./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_qsvt \
  '[legacy-contract]'
./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_gates \
  '[legacy-contract]'
./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_qsvt \
  '[legacy-contract]'
git diff --check
```

- [ ] Commit.

```text
test(circuit): characterize deterministic legacy behavior
```

