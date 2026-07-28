# Typed Hadamard overlap API

The Hadamard component extracts a complex overlap from a typed unitary, QSVT,
or GQSVT transform while retaining the unnormalised postselection ledger. Its
public header is `src/qsvt_tools/include/hadamard.hpp`; consumers include
`<hadamard.hpp>` and link `quest_qsvt::hadamard`.

The component borrows an already-active QuEST environment. It does not
initialise or finalise that environment.

## Public entry points

`qsvt_tools::hadamard` provides two overload families:

- `prepare_overlap(executor, transform, states, options)` prepares a reusable,
  move-only `PreparedOverlap`.
- `run_overlap(executor, transform, states, options)` prepares and observes
  once, returning `std::expected<OverlapResult, HadamardError>`.

Both families accept exactly these typed transform inputs:

- `circuit::UnitaryCircuit const&`
- `QSVTTransform const&`
- `GQSVTTransform const&`

The transform type selects the workflow. Raw matrices, phase lists, control
lists, and legacy circuit nodes are not public Hadamard inputs.

### Prepared reuse example

The following example is compile- and link-checked by
`hadamard_public_header_test`:

```cpp
#include <hadamard.hpp>

#include <array>
#include <expected>
#include <utility>

namespace hadamard = qsvt_tools::hadamard;
using Executor = qsvt_tools::backend::quest::QuESTExecutor;

auto observe_twice(
    Executor const& executor,
    qsvt_tools::circuit::UnitaryCircuit const& transform,
    hadamard::OverlapStates const& states,
    hadamard::OverlapOptions const& options)
    -> std::expected<std::array<hadamard::OverlapResult, 2>,
                     hadamard::HadamardError> {
    auto prepared =
        hadamard::prepare_overlap(executor, transform, states, options);
    if (!prepared) {
        return std::unexpected(prepared.error());
    }

    auto first = prepared->observe();
    if (!first) {
        return std::unexpected(first.error());
    }
    auto second = prepared->observe();
    if (!second) {
        return std::unexpected(second.error());
    }
    return std::array{std::move(*first), std::move(*second)};
}
```

Use `run_overlap(...)` when only one observation is needed. The call has the
same arguments and returns one `OverlapResult` rather than `PreparedOverlap`.
The same call pattern applies to the standard and generalised transform
overloads.

## Inputs and options

`OverlapStates` contains two normalised logical states:

- `psi` is loaded on the active interferometer branch and transformed.
- `phi` is the reference state loaded on the inactive branch.

Each vector must be finite, nonempty, power-of-two sized, and normalised within
the component tolerance. For a `UnitaryCircuit`, their dimensions must be equal
and their length must be `2^circuit::required_qubits(transform)`. For QSVT and
GQSVT, `psi` must match the admitted input logical layout. `phi` must match the
output logical layout when one is present; GQSVT falls back to its input layout
when no output layout exists. Rectangular transforms can therefore use
different input and output state dimensions.

`OverlapOptions` has three fields:

- `active_state` selects whether the transform branch is the outer control's
  zero or one state. The default is `true`. Readout phases are adjusted so both
  choices return the same overlap convention.
- `scale` is a finite, nonzero real multiplier applied to the extracted overlap
  and transformed-state norm. It never rescales reported probabilities. The
  default is `1`.
- `solution_norm`, when present, must be finite and positive. The result then
  includes `normalized_overlap = overlap / solution_norm`.

## Prepared object and QuEST lifetime

`prepare_overlap(...)` validates the states and options and, for typed
transforms, the logical layout. It then prepares the coherent interferometer,
real and imaginary readout programs, and persistent statevectors. It also
prepares native projectors and staged transform resources when the selected
typed transform requires them.
`PreparedOverlap::observe()` resets its internal state and reuses all of these
resources; it does not rebuild the circuits or recompile native matrices.

`PreparedOverlap` is move-only. A moved-from object reports `valid() == false`
and cannot be observed. `stats()` reports the prepared program counts,
required register width, observation count, optional staged-transform
statistics, and the last coherent and quadrature execution statistics.

The caller must:

1. call `initQuESTEnv()` before preparation;
2. keep the same process-global QuEST environment and numerical configuration
   active while preparing, observing, moving, or destroying the object;
3. destroy every `PreparedOverlap` before `finalizeQuESTEnv()`; and
4. externally serialise QuEST-backed preparation, observation/execution,
   movement, and destruction across all prepared objects, together with
   environment finalisation and changes to QuEST validation, error-handler, or
   numerical configuration.

`QuESTExecutor` is a stateless entry point and does not own this lifetime.

## Absolute and conditional probability ledger

Let `T_H` denote the active-branch map executed by the complete Hadamard
workflow. It includes the typed transform's requested postselection and, when
GQSVT has no explicit output postselection, the fallback logical extraction
through the input layout. Define its unnormalised output

\f[
|v\rangle = T_H|\psi\rangle.
\f]

After coherent execution and active-branch postselection, the two orthogonal
outer-control branches have the form

\f[
|\Omega\rangle = \frac{1}{\sqrt{2}}
\left(|\mathrm{inactive}\rangle|\phi\rangle
      + |\mathrm{active}\rangle|v\rangle\right).
\f]

No conditioning or renormalisation is hidden in the result. Define:

\f[
E = \lVert\Omega\rVert^2
  = \frac{1 + \lVert v\rVert^2}{2},
\qquad
A = \Pr(\mathrm{control}=\mathrm{active})
  = \frac{\lVert v\rVert^2}{2}.
\f]

The real readout applies a Hadamard to the outer control. The imaginary readout
uses the active-state-dependent S or S-adjoint convention followed by a
Hadamard. Their absolute zero-outcome probabilities are

\f[
R_0 = \frac{E + \operatorname{Re}\langle\phi|v\rangle}{2},
\qquad
I_0 = \frac{E + \operatorname{Im}\langle\phi|v\rangle}{2}.
\f]

For `s = options.scale`, `OverlapResult` stores:

| Field | Meaning |
|---|---|
| `total_success_probability` | `E`, the total retained mass |
| `active_probability_absolute` | `A`, the active branch's absolute retained mass |
| `real.zero_probability_absolute` | `R_0` |
| `real.zero_probability_conditional` | `R_0 / E` |
| `imaginary.zero_probability_absolute` | `I_0` |
| `imaginary.zero_probability_conditional` | `I_0 / E` |
| `overlap` | `s * ((2 R_0 - E) + i (2 I_0 - E)) = s * <phi|v>` |
| `overlap_modulus` | `abs(overlap) = abs(s) * abs(<phi|v>)` |
| `transformed_state_norm` | `abs(s) * sqrt(2 A) = abs(s) * norm(v)` |
| `normalized_overlap` | `overlap / solution_norm`, when requested |

The `*_absolute` probabilities are measured on the unnormalised retained
state. The `*_conditional` fields divide only by `E` for callers that want the
zero outcome conditioned on successful logical postselection. Overlap
extraction uses the absolute ledger, so it does not multiply a conditional
signal by a success probability later.

`overlap_modulus` and `transformed_state_norm` answer different questions. The
first is the magnitude of the reference overlap; the second is the norm of the
entire transformed active branch. They coincide only for special states.

For a unitary input there is no logical postselection: `E = 1`, `A = 1/2`, and
`transformed_state_norm = abs(scale)`. QSVT and GQSVT results retain whatever
mass survives their typed logical projectors and staged continuation.

## Typed transform behaviour

### `circuit::UnitaryCircuit`

The data circuit is shifted above the outer-control qubit and executed only on
the active branch. Both logical states have the circuit's full data dimension.

### `QSVTTransform`

The input and reference states are loaded through the transform's admitted
input and output isometries. The immutable typed QSVT circuit runs on the
active branch, and its output logical projector is applied only to that branch.

### `GQSVTTransform`

The complete prepared generalized-transform stage plan runs on the active
branch. This includes route-specific input, bridge, and output postselection
together with any continuation unitary, rather than only the transform's main
circuit. The reference loader uses the output logical layout when present and
otherwise the input layout.

## Structured failures

Every fallible preparation or observation entry point returns `std::expected`.
`HadamardError` contains:

- `code`, one of `invalid_state_dimension`, `state_not_normalized`,
  `invalid_scale`, `invalid_layout`, `circuit_construction_failed`,
  `resource_preparation_failed`, `execution_failed`, or
  `probability_read_failed`;
- `detail`, a contextual diagnostic string; and
- `cause`, a variant containing no nested cause, a QuEST `PrepareError`, a
  QuEST `ExecutionError`, or a `TransformExecutionError`.

Use `to_string(error.code)` for the stable category label and inspect `detail`
and `cause` when backend or transform provenance matters. Admission failures
return without producing a prepared object; prepared execution owns and resets
its internal state on each observation.

## CLI boundary

The `hadamard_test_bin` subcommands `standard`, `matvec`, and `qsvt-inverse`
remain user-facing driver workflows. They are not C++ mode selectors. The
driver parses files and flags, constructs the appropriate typed circuit or
transform, chooses the physical scale, and then calls this API. See
`docs/hadamard_driver.md` for CLI syntax and file contracts. Changes to the CLI
result schema and catalogue workflows remain outside this API document.
