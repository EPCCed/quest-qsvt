# Hadamard Overlap Tests: Theory, Mathematics, and Library Implementation

This document describes the Hadamard-overlap testing module implemented in:

- `src/qsvt_tools/include/hadamard.hpp`
- `src/qsvt_tools/src/hadamard.cpp`

It covers:

- The mathematical identities used by each mode
- How each circuit pipeline maps to the equations
- API contracts and result semantics
- Internal implementation details (qubit layout, postselection, validation)

## 1. Scope and Modes

`qsvt_tools::hadamard::run_overlap_test(...)` supports three overlap-test pipelines:

- `HadamardMode::Standard`
- `HadamardMode::MatVec`
- `HadamardMode::QsvtInverse`

All modes return an `OverlapResult` with a common interface:

- `p_zero`: Hadamard-control probability of `|0>` (possibly conditional)
- `e_success`: ancilla success probability `E` (equals `1` in standard mode)
- `signal_2p_minus_1`: signed Hadamard signal `(2P - 1)`
- `overlap_estimate`: real overlap estimate in the mode-specific scaling
- `normalized_overlap` (optional): overlap divided by user-provided norm
- `w_norm` (optional): modulus-pass estimate for inverse mode

The function returns `std::expected<OverlapResult, HadamardError>`.

## 2. Notation

Let:

- `|psi>` and `|phi>` be normalized states
- `P := Pr(control = 0)` at the final Hadamard readout
- `E := Pr(all required ancillas = 0)` from non-destructive projection
- `s` be the block-encoding normalization (`encoding.alpha`)
- `C` be the explicit inverse scaling supplied as `OverlapOptions::explicit_scale_c`

The implementation estimates **real-part overlaps** (Hadamard-test observable).

## 3. Standard Hadamard Test

### 3.1 Theory

Prepare:

- control in `|+>`
- data branch `|0...0>` loaded to `|psi>` when control is `|1>`
- data branch loaded to `|phi>` when control is `|0>`

After the final Hadamard on the control qubit:

$$
P = \frac{1}{2}\left(1 + \operatorname{Re}\langle \phi|\psi\rangle\right)
$$

So:

$$
\operatorname{Re}\langle \phi|\psi\rangle = 2P - 1.
$$

### 3.2 Implementation Mapping

In `standard_pipeline(...)`:

1. Validate equal state dimension and normalization.
2. Build loader unitaries `L_psi`, `L_phi` with first column equal to the target state.
3. Build circuit:
   - `H` on control (qubit `0`)
   - state-controlled `L_psi` for control state `|1>`
   - state-controlled `L_phi` for control state `|0>`
   - final `H` on control
4. Extract `p_zero` by projector-based probability query.
5. Set:
   - `e_success = 1`
   - `signal_2p_minus_1 = 2*p_zero - 1`
   - `overlap_estimate = signal_2p_minus_1`

## 4. Matrix-Vector Hadamard Test (Block-Encoding)

This corresponds to the modified matrix-vector overlap test in Section 4.

### 4.1 Theory

Let `U_A` be a block encoding of `A` with normalization `s`:

$$
(\langle 0^m| \otimes I)\,U_A\,(|0^m\rangle \otimes I) = A/s.
$$

After the controlled construction and ancilla postselection:

$$
E = \frac{1}{2}\left(1 + \frac{1}{s^2}\|A|\psi\rangle\|^2\right)
$$

and the conditional Hadamard probability gives:

$$
P = \frac{1}{2} + \frac{1}{2sE}\operatorname{Re}\langle\phi|A|\psi\rangle.
$$

So:

$$
\operatorname{Re}\langle\phi|A|\psi\rangle = (2P-1)\,s\,E.
$$

### 4.2 Implementation Mapping

In `matvec_pipeline(...)`:

1. Build block encoding via `block_encoding::create_block_encoding(matrix)`.
2. Fit/pad `psi` and `phi` to block-encoding data dimension and revalidate normalization.
3. Build loader unitaries.
4. Qubit mapping:
   - control: `0`
   - data: `1..data_qubits`
   - block-encoding ancillas: `data_qubits+1 .. query_qubits`
5. Circuit:
   - `H(control)`
   - controlled `L_psi` on `|1>`
   - controlled `U_A` on `|1>`
   - controlled `L_phi` on `|0>`
6. Project ancilla register to all-zero and compute `E`.
7. Apply final `H(control)`, compute joint probability `p_joint = Pr(control=0 and ancilla-success)`, then
   $$P = p\_joint / E.$$
8. Report overlap:
   $$\texttt{overlap\_estimate} = (2P-1)\,s\,E.$$

## 5. QSVT Inverse Hadamard Test

This corresponds to the modified inversion overlap test (Section 5), using an explicit scaling constant `C`.

### 5.1 Theory

After controlled inverse-QSVT branch, ancilla success, and final Hadamard:

$$
\operatorname{Re}\langle \phi|w\rangle = (2P-1)\,C\,E,
$$

where `|w>` is the inverse-branch signal state represented by the QSVT path.

If the true solution norm is supplied separately, a normalized overlap can be reported as:

$$
\text{normalized overlap} = \frac{\operatorname{Re}\langle \phi|w\rangle}{\|z\|}.
$$

### 5.2 Implementation Mapping

In `qsvt_inverse_pipeline(...)`:

1. Require:
   - square matrix
   - non-empty GQSVT angle list
   - non-zero explicit `C`
2. Build `create_gqsvt_circuit(matrix, angles, lambda)` and make it controlled.
3. Determine total qubits from the controlled circuit and map data qubits to the tail segment.
4. Circuit:
   - `H(control)`
   - controlled `L_psi` on control `|1>`
   - append controlled-GQSVT operations
   - controlled `L_phi` on control `|0>`
5. Ancilla success projection is applied on fixed qubits `{1, 2}` (phase + hermitianization ancillas in this layout), yielding `E`.
6. Optional modulus pass (`compute_modulus_pass = true`) computes:
   $$
   \texttt{w\_norm} = |C|\sqrt{\max\{0,\,2 E\,p\_1\}},
   $$
   where `p_1` is the projector-probability result for control `|1>` on the postselected register state.
7. Apply final `H(control)`, compute conditional `P = p_joint/E`.
8. Report:
   $$
   \texttt{overlap\_estimate} = (2P-1) C E.
   $$

## 6. API Contracts

### 6.1 Inputs

`OverlapInputs`:

- Always required:
  - `psi`, `phi`
- `MatVec`:
  - `matrix`
- `QsvtInverse`:
  - `matrix`
  - `gqsvt_angles`
  - optional `lambda`

`OverlapOptions`:

- `explicit_scale_c` (required non-zero in inverse mode)
- `solution_norm` (optional)
- `compute_modulus_pass`

### 6.2 Validation Rules

- `psi` and `phi` must both be present, equal-sized, and non-empty.
- Standard mode requires state dimension to be power-of-two.
- All modes require normalized states (within tolerance).
- MatVec / QSVT modes require square matrices.
- Inverse mode requires non-empty angles and non-zero `C`.

### 6.3 Error Taxonomy

`HadamardError` values:

- `UnsupportedMode`
- `InvalidStateDimension`
- `InvalidMatrixDimensions`
- `StateNotNormalized`
- `MatrixRequired`
- `AnglesRequired`
- `ScaleFactorRequired`
- `CircuitConstructionFailed`
- `AncillaPostselectionFailed`
- `LoaderConstructionFailed`

Use `to_string(HadamardError)` for human-readable labels.

## 7. Qubit Layout and Endianness Notes

The implementation keeps qubit-indexing explicit and stable:

- Standard / MatVec control qubit is always index `0`.
- MatVec data register starts at qubit `1`.
- MatVec block-encoding ancillas are contiguous higher qubits.
- For block encoding in MatVec mode, operator target order is `[data..., ancilla...]` so ancillas act as the most-significant tensor factor in the block interpretation.
- QSVT inverse mode derives total circuit width from generated controlled circuit operations and maps data to the tail segment.

## 8. Loader Construction Strategy

`build_loader_unitary(...)` constructs a full unitary with first column equal to the target state by a Gram-Schmidt completion over canonical basis vectors. This guarantees compatibility with `add_state_controlled_unitary(...)` and avoids requiring pre-built user loader unitaries.

## 9. Legacy Compatibility Wrappers

Two historical entry points are retained:

- `hadamard_unitary(Qureg&, Eigen::MatrixXcd)`
- `hadamard_circuit(Qureg&, circuit::Circuit)`

Both wrappers route through `HadamardMode::Standard` internally and return `(outcome, probability)` to preserve caller compatibility.

## 10. Current Limits and Planned Extensions

Current implementation scope:

- Real-part overlap extraction via Hadamard measurements
- No amplitude amplification in v1
- Inverse-mode ancilla-success projection assumes fixed ancilla indices `{1,2}` in the current GQSVT layout

Planned/possible extensions:

- Explicit configurable ancilla map for inverse mode
- Optional imaginary-part extraction (`S`-gate variant)
- Amplitude amplification and shot-based statistical estimators
- Additional postselection controls in `qsvt_tools::hadamard` execution path

