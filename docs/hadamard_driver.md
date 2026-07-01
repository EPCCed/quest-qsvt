# `hadamard_test_bin` Driver Guide

This document describes the dedicated executable for extended Hadamard overlap tests:

- binary: `src/driver/hadamard_test_bin`
- entrypoint: `src/driver/hadamard_test_bin/main.cpp`
- runtime implementation: `src/driver/hadamard_driver/hadamard_driver.cpp`
- core overlap engine: `src/qsvt_tools/src/hadamard.cpp`

It covers CLI usage, input/output contracts, subcommand behavior, and implementation details.

## 1. Purpose

`hadamard_test_bin` is an end-user CLI wrapper around `qsvt_tools::hadamard::run_overlap_test(...)`.

It provides:

- Standard Hadamard overlaps (`standard`)
- Matrix-vector modified Hadamard test (`matvec`)
- QSVT-inverse modified Hadamard test (`qsvt-inverse`)
- Human-readable summary output
- Machine-readable JSON output (stdout and optional file)

## 2. Build and Run

On this machine, use the requested presets:

```bash
cmake --preset=clion-clang-debug
cmake --build out/build/clion-clang-debug --target hadamard_test_bin --parallel 4

./out/build/clion-clang-debug/src/driver/hadamard_test_bin/hadamard_test_bin --help
```

Release:

```bash
cmake --preset=clion-clang-release
cmake --build out/build/clion-clang-release --target hadamard_test_bin --parallel 4
```

## 3. CLI Interface

### 3.1 Root Options

- `--psi-state <path.h5>`
- `--phi-state <path.h5>`
- `--output-json <path.json>`
- `-v, --verbose`
- `-q, --quiet`
- `--version`

### 3.2 Subcommands

`standard`:

- required root options: `--psi-state`, `--phi-state`
- no matrix or QSVT payload options

`matvec`:

- required root options: `--psi-state`, `--phi-state`
- required subcommand option: `--matrix <path.h5>`

`qsvt-inverse`:

- required root options: `--psi-state`, `--phi-state`
- required subcommand options:
  - `--matrix <path.h5>`
  - `--scale-c <double>`
- optional subcommand options:
  - `--qsp <path.json>`
  - `--postselection auto|odd|even|none`
  - `--solution-norm <double>`
  - `--no-modulus-pass`
  - `--inverse-max-error 0.1|0.01|0.001`
- if `--qsp` is omitted, the driver selects a vendored Pennylane inverse family by matrix condition number

## 4. Input Contracts

### 4.1 State Vectors (`--psi-state`, `--phi-state`)

Loaded by `utils::io::state_vector::read_state_vector(...)`.

Expected HDF5 layout:

- dataset: `/state/vector`
- attribute: `length` (64-bit)
- attribute: `dtype` in `{complex128, real64}`

Validation in overlap engine:

- states must be normalized
- `psi` and `phi` must have equal length

### 4.2 Matrix Input (`--matrix`)

Loaded through `utils::reader::read_h5_matrix(...)` and converted to dense complex.

Supported matrix storage follows project-wide matrix reader contracts:

- dense (`/matrix/dense` + metadata)
- sparse CSR/CSC layouts (auto-converted)

Hadamard engine requirements:

- matrix must be square in `matvec` and `qsvt-inverse`

### 4.3 QSP/QSVT Input (`--qsp`)

Accepted JSON payload variants:

- GQSP payload: `{ "phi": [...], "psi": [...] }`
- polynomial payload: `{ "coefficients": [...], "basis": "...", ... }`

Classic QSP phase lists `{ "angles": [...] }` are rejected in `qsvt-inverse`; the overlap driver uses the generalized control-gate path.

For polynomial payloads, the driver attempts NLFT generalized control-gate synthesis.

### Default Catalog Selection

If `qsvt-inverse` is selected and `--qsp` is omitted, the driver selects a vendored Pennylane inverse family by matrix condition number and the requested `--inverse-max-error` bucket (`0.1`, `0.01`, or `0.001`).

The selected family contributes:

- Chebyshev coefficients for NLFT generalized control-gate synthesis
- a family-specific reciprocal scale `1 / (2 kappa)`
- epsilon relaxation only within the same chosen `kappa` bucket if NLFT synthesis fails

Classic QSP phase lists `{ "angles": [...] }` remain invalid for `qsvt-inverse`.

## 5. Output Contracts

The driver always prints:

1. human summary block
2. one-line JSON report

If `--output-json` is provided, it also writes the same JSON report to disk.

### 5.1 Human Summary

Printed fields:

- `P(0)`
- `E(success)`
- `2P-1`
- `overlap estimate`
- `normalized overlap` (if available)
- `|w|` (if modulus pass enabled and available)

### 5.2 JSON Schema

Output JSON keys:

- `mode` (`"standard" | "matvec" | "qsvt-inverse"`)
- `p_zero` (number)
- `e_success` (number)
- `signal_2p_minus_1` (number)
- `overlap_estimate` (number)
- `normalized_overlap` (number or `null`)
- `w_norm` (number or `null`)

Example:

```json
{
  "mode": "qsvt-inverse",
  "p_zero": 0.500123,
  "e_success": 0.50123,
  "signal_2p_minus_1": 0.000246,
  "overlap_estimate": 0.000247,
  "normalized_overlap": null,
  "w_norm": 0.102
}
```

## 6. Runtime Flow (Implementation)

In `qsvt::hadamard_driver::run(...)`:

1. Configure log level from `--quiet/--verbose`.
2. Initialize QuEST environment (RAII guard).
3. Load `psi` and `phi` state vectors.
4. Translate the selected subcommand to `qsvt_tools::hadamard::HadamardMode`.
5. Load matrix when required (`matvec`, `qsvt-inverse`).
6. For `qsvt-inverse`:
   - enforce `--scale-c`
   - parse `--qsp` payload if provided, else select a Pennylane inverse family by condition number
   - convert parsed payload to exact generalized control gates
   - map postselection enum to library enum
7. Invoke `qsvt_tools::hadamard::run_overlap_test(inputs, options)`.
8. Print summary + JSON.
9. Optionally write JSON file.
10. Return `EXIT_SUCCESS` on success, `EXIT_FAILURE` on validation/load/solver/runtime errors.

## 7. Postselection Semantics

Driver flag `--postselection` accepts `auto|odd|even|none`.

Current mapping in the driver implementation:

- `auto` maps to `none`
- `odd`, `even`, `none` map directly

Note: the overlap core currently performs explicit ancilla-success projection internally per mode; `OverlapInputs::postselection` exists for extended compatibility and future controls.

## 8. Error Behavior

Common failure paths:

- missing required subcommand options (`--matrix`, `--scale-c`)
- unreadable HDF5/JSON files
- malformed JSON payloads
- invalid polynomial basis/parameters
- NLFT generalized control-gate synthesis failure
- inverse family selection outside the supported Pennylane kappa range
- overlap engine validation failures (`HadamardError`)

On failure:

- logs a specific error line
- returns non-zero exit code

## 9. Examples

### 9.1 Standard subcommand

```bash
./out/build/clion-clang-debug/src/driver/hadamard_test_bin/hadamard_test_bin \
  standard \
  --psi-state /path/psi.h5 \
  --phi-state /path/phi.h5
```

### 9.2 Matrix-vector subcommand

```bash
./out/build/clion-clang-debug/src/driver/hadamard_test_bin/hadamard_test_bin \
  matvec \
  --psi-state /path/psi.h5 \
  --phi-state /path/phi.h5 \
  --matrix /path/matrix.h5 \
  --output-json /tmp/hadamard_matvec.json
```

### 9.3 QSVT-inverse subcommand with explicit QSP JSON

```bash
./out/build/clion-clang-debug/src/driver/hadamard_test_bin/hadamard_test_bin \
  qsvt-inverse \
  --psi-state /path/psi.h5 \
  --phi-state /path/phi.h5 \
  --matrix /path/matrix.h5 \
  --qsp /path/qsp_or_poly.json \
  --scale-c 4.0 \
  --postselection odd \
  --solution-norm 1.234 \
  --output-json /tmp/hadamard_inverse.json
```

### 9.4 QSVT-inverse subcommand with automatic Pennylane family selection

```bash
./out/build/clion-clang-debug/src/driver/hadamard_test_bin/hadamard_test_bin \
  qsvt-inverse \
  --psi-state /path/psi.h5 \
  --phi-state /path/phi.h5 \
  --matrix /path/matrix.h5 \
  --scale-c 4.0 \
  --inverse-max-error 0.001
```

## 10. Recommended User Workflow

1. Validate matrix/state HDF5 files with `qsvt_bin` or existing IO tests first.
2. Start with `standard` to sanity-check overlap conventions.
3. Move to `matvec` and check expected scaling against known classical overlaps.
4. Use `qsvt-inverse` with explicit `--scale-c` and inspect both `overlap_estimate` and `w_norm`.
5. Enable `--output-json` for reproducible downstream analysis.
