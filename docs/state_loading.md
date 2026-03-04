# QSVT State Initialization Guide

This guide defines how `qsvt_bin` initializes the simulated register.

## 1. One-of State Source Rule

You must provide exactly one of:

- `--state-file <file.h5>`
- `--data-state-file <file.h5>`
- `--init-state zero|plus|random`

Using none or multiple sources is rejected.

## 2. Shared HDF5 Contract

Both `--state-file` and `--data-state-file` read:

- dataset: `/state/vector`
- attribute: `length` (64-bit integer)
- attribute: `dtype` in `{complex128, real64}`

Inputs must be normalized (`||state||_2 = 1` within tolerance).

## 3. `--state-file` (Full Register)

`--state-file` is strict full-register loading:

- required length: `2^(total_qubits)`
- any other length is rejected
- amplitudes are loaded as-is (no permutation or embedding)

Use this when you already prepared the entire ancilla+data register explicitly.

## 4. `--data-state-file` (Data Register Only)

`--data-state-file` is a convenience path for loading only the data vector `|b⟩`.

- allowed input length: `data_len <= 2^(total_qubits - 2)`
- `data_len` may be smaller; remaining entries are zero-filled
- embedding index map:
  - input index `i` is placed at full index:
  - `idx = (i << 2) | 0b10`

This places the input on the odd right-isometry ancilla branch used by the QSVT pipeline.

For a 4x4 matrix case (32 total amplitudes after ancilla/block-encoding expansion), a short vector such as length 4 is valid and is embedded automatically.

## 5. Output and Extraction Conventions

If `--state-output` is set, the driver writes `/state/vector` as `complex128`.

For postselected odd extraction workflows, the left data block is read from indices:

- `idx = (i << 2) | 0b00`

with `i` spanning the data register basis states.

## 6. Common Failure Modes

- Non-normalized input state.
- `--state-file` length mismatch with full register size.
- `--data-state-file` longer than the data register capacity.
- Supplying more than one initialization source.

## 7. Example Commands

```bash
# Full-register initialization
./out/build/unix-clang-debug/src/driver/qsvt_bin \
  --matrix datasets/example.h5 \
  --qsp configs/gqsp_angles.json \
  --state-file snapshots/full_state.h5 \
  --state-output snapshots/out_state.h5

# Data-register-only initialization (auto embedding on odd right branch)
./out/build/unix-clang-debug/src/driver/qsvt_bin \
  --matrix datasets/example.h5 \
  --qsp configs/gqsp_angles.json \
  --data-state-file snapshots/b_vector.h5 \
  --postselection odd \
  --state-output snapshots/out_state.h5
```
