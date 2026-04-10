# QSVT State Loading

This guide defines how `qsvt_bin` initializes inputs in the current CLI.

## 1. Main Workflow: `solve`

Use the explicit `solve` subcommand for the original-problem workflow.

`solve` is the original-problem workflow:

- input matrix: original-space `A`
- input vector: original-space right-hand side `b`
- output vector: original-space solution `x`

Current scope:

- `solve` accepts full-rank square matrices only
- non-square matrices are rejected
- rank-deficient matrices are rejected

Choose exactly one solve-state source:

- `--rhs-state-file <file.h5>`
- `--init-state zero|plus|random`

`--rhs-state-file` reads `/state/vector` from HDF5 and requires:

- attribute `length`
- attribute `dtype` in `{complex128, real64}`
- non-zero finite norm

Unlike the embedded workflow, `b` does not need to be normalized. The driver normalizes it internally for state preparation, tracks `||b||`, and reconstructs the physical solution vector after simulation.

Outputs:

- `--solution-output <file.h5>` writes the reconstructed original-space solution vector `x`
- `--state-output <file.h5>` writes the normalized solution state `x / ||x||`

`solve` does not expose postselection. Embedding and extraction are internal.

## 2. Expert Workflow: `embedded`

`embedded` is the raw-register workflow for direct simulation on a constructed or serialized block encoding.

Choose exactly one operator source:

- `--matrix <file.h5>`
- `--embedded-operator-file <file.h5>`

Choose exactly one state source:

- `--state-file <file.h5>`
- `--data-state-file <file.h5>`
- `--init-state zero|plus|random`

## 3. Shared HDF5 Contract

All state-loading options read:

- dataset `/state/vector`
- attribute `length` (64-bit integer)
- attribute `dtype` in `{complex128, real64}`

`--state-file` and `--data-state-file` require normalized inputs.

## 4. `embedded --state-file`

`--state-file` is strict full-register loading:

- required length: exactly `2^total_qubits`
- amplitudes are loaded as-is
- no embedding or permutation is applied

Use this when you already prepared the entire simulated register explicitly.

## 5. `embedded --data-state-file`

`--data-state-file` loads only the problem-space vector and embeds it automatically into the simulated register.

Allowed input length:

- `data_len <= padded_problem_dim`

Shorter inputs are zero-filled.

Embedding depends on the selected method:

- generalized: index `i` is placed at full-register index `(i << 2) | 0b10`
- classic: index `i` is placed at full-register index `(i << 1)`

For a square `4x4` system:

- generalized uses 5 qubits total
- classic uses 4 qubits total

That corresponds to:

- generalized full-register length `32`
- classic full-register length `16`

So a length-4 data vector is valid in both methods and is embedded automatically.

## 6. Embedded Output

If `--state-output` is supplied in `embedded`, the driver writes the final raw register amplitudes as `complex128`.

`--postselection` applies only to the embedded generalized path:

- `auto`
- `odd`
- `even`
- `none`

Use `--postselection none` to disable postselection explicitly.

## 7. Common Failure Modes

- zero-norm `--rhs-state-file`
- non-normalized `--state-file` or `--data-state-file`
- full-register length mismatch for `--state-file`
- `--data-state-file` longer than the padded problem dimension
- supplying more than one initialization source
- supplying a non-square or rank-deficient matrix to `solve`

## 8. Example Commands

```bash
# Solve A x = b in original space and write both x and x / ||x||
./out/build/unix-clang-debug/src/driver/qsvt_bin solve \
  --matrix datasets/system.h5 \
  --qsp src/polynomials/default_inverse_2507.15537_kappa2_degree15_monomial_scaled.json \
  --rhs-state-file snapshots/b_vector.h5 \
  --solution-output snapshots/x_vector.h5 \
  --state-output snapshots/x_state.h5

# Raw embedded simulation with automatic generalized embedding
./out/build/unix-clang-debug/src/driver/qsvt_bin embedded \
  --matrix datasets/system.h5 \
  --qsp configs/gqsp_angles.json \
  --data-state-file snapshots/b_vector.h5 \
  --method generalized \
  --postselection none \
  --state-output snapshots/final_register.h5
```
