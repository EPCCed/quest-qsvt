# Deterministic Typed Circuit DAG and QuEST Executor Implementation Plan

> **Historical implementation plan (July 2026).** This completed migration
> record is preserved for provenance and is not the current API contract. See
> the [active manual](../../index.md) for the shipped architecture.

> **Historical implementation plan.** Completed task instructions below record
> the design as implemented at that checkpoint. Statements about handle-only
> payload identity and the former flat test infrastructure were superseded on
> 2026-08-03. The current exact-content, rank-local executor, UUIDv4 temporary
> storage, and test file-set contracts are documented in [Circuit freezing and
> storage](../../architecture/circuit_freezing_and_storage.md) and [Correctness
> and evidence](../../development/correctness_and_evidence.md).

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Replace the pointer-per-node deterministic circuit and gate-inheritance executor with a backend-neutral, capability-typed immutable DAG plus a QuEST 4.3 cold/prepared executor, then migrate every deterministic QSVT/GQSVT consumer without losing the existing dense-payload memory advantage.

**Architecture:** Build an exact typed expression layer over immutable gate values, freeze it in two checked passes into segmented arena storage, and expose only semantic inspection. Keep QuEST behind a separate exhaustive lowering backend with move-only native-resource owners, identity/orientation caching, and allocation-free warm execution. Keep the legacy implementation solely as a black-box differential oracle until standard QSVT, all three GQSVT routes, diagnostics, Hadamard workflows, and drivers have migrated; postselection remains explicit transform metadata rather than a unitary node.

**Tech Stack:** C++23, CMake presets, Catch2, Eigen, Boost.MP11, Boost.Hana, range-v3, `{fmt}`, `std::expected`, QuEST 4.3, spdlog at application boundaries, Doxygen.

## Global Constraints

- Work only in `/Users/erich/Projects/quest-qsvt/.worktrees/deterministic-typed-dag` on `codex/deterministic-typed-dag`.
- Treat `docs/superpowers/specs/2026-07-16-deterministic-typed-dag-design.md` as the approved contract. Do not add channel nodes, stochastic ensembles, density-matrix policies, or RNG APIs in this milestone.
- Preserve `WxSymmetricPhases`, `WxLaurentPhases`, py-qsp phase order, the named Laurent gauge lowering, route parity, normalization, and postselection semantics.
- Preserve NLFT/GQSP strict contractivity checks and Ni et al. provenance; this milestone changes circuit representation and execution, not synthesis premises.
- Keep the frozen deterministic registry strictly unitary. Projection/postselection is transform metadata and a high-level execution operation, never a controllable circuit leaf.
- Core code has no `<quest.h>`, `Qureg`, QuEST linkage, spdlog dependency, logging side effects, or exception-based expected control flow.
- Prefer pure value transformations, `constexpr` metadata, concepts, STL/range-v3 algorithms, and MP11-generated coverage. Use explicit iterative state machines only where graph traversal or RAII teardown requires ordered mutable state; never rebuild circuits through imperative gate-copy loops.
- Use one Boost.MP11 gate registry as the source of truth. Derive the type-erased variant, Hana metadata, compile-time coverage tests, and backend coverage checks from it.
- Runtime polynomial degree must use a homogeneous `DynSeq<Round>`; it must not create degree-dependent template depth.
- Equal matrix values are not content-hashed. Sharing is explicit through identity-bearing immutable payload handles and `share(expr)`.
- Keep persistent circuit storage, prepared/native/scratch storage, QuEST state-vector storage, and measured process RSS as separate quantities.
- Prepared execution performs no graph traversal, gate reconstruction, persistent payload-matrix compilation, native handle creation/destruction, executor-owned backing publication, or capacity change. Phase-dependent structured projector instructions refill and synchronize their preallocated scratch matrix during execution, and report those operations separately.
- Every matrix-bearing payload factory performs strict numerical-environment admission as its first observable validation. It returns `BuildErrorCode::unsupported_numeric_environment` before tolerance, shape, finiteness, or residual errors; it never mutates caller floating-point state. Pauli payloads and coordinate projectors are the deliberate non-matrix exemptions.
- Numerical authorization uses project-owned binary64 interval primitives and software-directed `sqrt_up()`/`sqrt_down()` with exact dyadic comparison. It never relies on platform `sqrt`, `hypot`, Eigen residuals, or an ideal symbolic gate to certify different bits from those applied.
- Preparation validates the complete lowered instruction stream and payload bank exactly once and passes a source-private move-only `ValidatedLoweredProgram` capability to both pure planners. Neither planner accepts a raw `LoweredProgram`, and no planner runs before strict environment admission, lowered validation, or payload-fingerprint matching.
- Every inexact fixed, trigonometric, exponential, axis, or GQSVT coefficient is materialized once in immutable prepared inline metadata. Proof and QuEST application consume those same selected-orientation bits; warm execution performs no transcendental evaluation or proof recomputation.
- Because QuEST native structured matrices are arity-specific, prepare one scratch matrix per distinct structured-projector arity. For the homogeneous QSVT/GQSVT case this is one matrix; for mixed arities the resident sum is less than `4/3` of the largest matrix when all lower arities occur.
- Require the pinned QuEST `devel` API surface explicitly. The user's local development checkout at `/Users/erich/Projects/QuEST` is API-complete for 4.3 at revision `187e93669f4fd25e76d307fbb5980d3f40626df8` while its package metadata still reports 4.2.0. The source build-tree package is incomplete, so use a fresh installation of the pinned checkout or `/Users/erich/Projects/opt/quest` after verifying its headers and linked symbols. Gate compatibility with an exact compile-and-link probe of every required API and the `double` precision contract; do not reject by the stale version string or fetch a guessed release tag.
- Preserve the strong exception guarantee for validation/freezing/preparation and every project-detectable execution preflight. Real QuEST create/sync/apply failures use its process-fatal boundary and are not reported as recoverable `std::expected` errors. Post-mutation application failure and logical-instruction reporting exist only in the injected fake-adapter tests, where execution provides the basic guarantee.
- Whole-stream execution preflight failures leave the target unchanged. A dynamic certificate/readiness/generation defect at logical instruction N stops before that instruction's native call but may follow earlier successful instructions, so only that injected defensive path has the basic guarantee.
- Every task below ends green and is committed separately with only its listed scope. Do not delete the legacy IR before the final differential checkpoint.

---

### Task 1: Quarantine unsupported sampling headers and enforce public-header self-containment

**Files:**
- Create: `cmake/AddPublicHeaderChecks.cmake`
- Create: `test/public_headers/CMakeLists.txt`
- Modify: `CMakeLists.txt`
- Modify: `src/qsvt_tools/CMakeLists.txt`
- Modify: `test/CMakeLists.txt`
- Delete: `src/qsvt_tools/include/sampling/channel.hpp`
- Delete: `src/qsvt_tools/include/sampling/ensemble.hpp`
- Delete: `src/qsvt_tools/include/sampling/stochastic.hpp`
- Modify: `AGENTS.md`
- Modify: `README.md`

**Interface and build contract:**

```cmake
add_public_header_checks(
  TARGET qsvt_tools
  FILE_SET qsvt_headers
  CHECK_TARGET public_header_checks
)
```

The helper reads `HEADER_SET_qsvt_headers`, strips each header's `include/` base prefix, generates one build-tree translation unit containing only that public include path (for example `#include <circuit.hpp>`), links the owning target for its declared include contract, and adds all object targets to `public_header_checks`. The install-tree consumers in Task 23 separately compile `<quest_qsvt/qsvt_tools/circuit.hpp>`. The helper must not use one omnibus translation unit because incidental include order would hide missing dependencies.

- [ ] Add `public_header_checks` while the three sampling headers are still in `qsvt_headers`.
- [ ] Configure and build the check target; record the expected failure from the broken sampling include as the red test.

```bash
cmake --preset=clion-clang-debug
cmake --build out/build/clion-clang-debug --target public_header_checks --parallel 4
```

Expected: compilation fails in a sampling header without relying on any unrelated source regression.

- [ ] Remove the three sampling prototypes from the public file set and delete them. Do not retain forwarding headers or deprecated declarations.
- [ ] Until Task 23 removes QuEST from backend-neutral declarations, make `QuEST::QuEST` a public dependency of the legacy `qsvt_tools` target because its current installed headers expose `Qureg`; the final split moves that dependency to executor targets only.
- [ ] Update the README roadmap to say the channel/stochastic layer follows the deterministic milestone and has no provisional public API.
- [ ] Replace the provisional stochastic class/API snippet in `AGENTS.md` with the approved staged boundary: deterministic typed DAG and QuEST executor first, then a separately designed channel layer and stochastic QSVT.
- [ ] Correct the contributor guide's classic JSON example to include the required `pyqsp-wx-symmetric` or `pyqsp-wx-laurent` convention tag; retain paper-native generalized `phi`/`psi` without `lambda`.
- [ ] Build all supported public headers independently and run the existing focused deterministic tests.

```bash
cmake --build out/build/clion-clang-debug \
  --target public_header_checks unit_tests_gates unit_tests_qsvt unit_tests_hadamard \
  --parallel 4
./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_gates
./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_qsvt
./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_hadamard
git diff --check
```

- [ ] Commit.

```text
build: quarantine unsupported sampling headers
```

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

### Task 3: Add a backend-neutral circuit-core target, strong values, and structured errors

**Files:**
- Create: `src/qsvt_tools/include/circuit/errors.hpp`
- Create: `src/qsvt_tools/include/circuit/values.hpp`
- Create: `src/qsvt_tools/src/circuit/values.cpp`
- Create: `test/qsvt_tools/circuit_values_tests.cpp`
- Modify: `src/qsvt_tools/CMakeLists.txt`
- Modify: `test/qsvt_tools/CMakeLists.txt`

**Public interface:**

```cpp
namespace qsvt_tools::circuit {

enum class BuildErrorCode : std::uint8_t {
  duplicate_control,
  duplicate_target,
  empty_targets,
  nonfinite_parameter,
  invalid_axis,
  invalid_pauli_word,
  invalid_payload,
  invalid_matrix_dimension,
  nonunitary_matrix,
  invalid_isometry,
  invalid_projector,
  arithmetic_overflow
};

struct BuildError {
  BuildErrorCode code;
  std::array<std::int64_t, 4> context{};
  std::uint8_t context_size{};
  auto operator==(BuildError const&) const -> bool = default;
};

enum class FreezeErrorCode : std::uint8_t {
  invalid_gate,
  qubit_out_of_register,
  duplicate_target,
  conflicting_control,
  control_target_overlap,
  negative_shift,
  qubit_overflow,
  node_id_overflow,
  segment_slot_overflow,
  pool_offset_overflow,
  byte_count_overflow
};

struct ExpressionPath {
  std::vector<std::uint32_t> elements;
  auto operator==(ExpressionPath const&) const -> bool = default;
};

struct FreezeError {
  FreezeErrorCode code;
  ExpressionPath path;
  std::string_view gate{};
  std::array<std::int64_t, 4> context{};
  std::uint8_t context_size{};
  auto operator==(FreezeError const&) const -> bool = default;
};

struct Qubit {
  std::uint32_t value;
  auto operator<=>(Qubit const&) const = default;
};

struct QubitOffset {
  std::int32_t value;
  auto operator<=>(QubitOffset const&) const = default;
};

struct Radians {
  double value;
  auto operator<=>(Radians const&) const = default;
};

struct Control {
  Qubit qubit;
  bool on;
  auto operator<=>(Control const&) const = default;
};

class Controls final {
 public:
  [[nodiscard]] static auto make(std::span<Control const>)
      -> std::expected<Controls, BuildError>;
  [[nodiscard]] auto values() const noexcept -> std::span<Control const>;
  [[nodiscard]] auto empty() const noexcept -> bool;
  [[nodiscard]] auto size() const noexcept -> std::size_t;

 private:
  explicit Controls(std::vector<Control>);
  std::vector<Control> values_;
};

struct RegisterShape {
  std::uint32_t qubits;
  auto operator<=>(RegisterShape const&) const = default;
};

[[nodiscard]] constexpr auto contains(RegisterShape, Qubit) noexcept -> bool;
[[nodiscard]] auto format_as(BuildError const&) -> std::string;
[[nodiscard]] auto format_as(FreezeError const&) -> std::string;

}  // namespace qsvt_tools::circuit
```

`Controls::make` accepts empty controls, rejects duplicate qubits, and sorts by ascending qubit while retaining each qubit/state pair. Add `{fmt}` formatter specializations for both error structs.

- [ ] Create `qsvt_circuit_core` and alias `quest_qsvt::circuit_core`; link Eigen, fmt, range-v3, Boost.MP11, and Boost.Hana publicly, with no QuEST or spdlog.
- [ ] Set `EXPORT_NAME circuit_core` on `qsvt_circuit_core` so the installed target is also `quest_qsvt::circuit_core`, not `quest_qsvt::qsvt_circuit_core`.
- [ ] Create `unit_tests_circuit_core` with Catch2 prefix `unittests.circuit_core.` and initially add only `circuit_values_tests.cpp`.
- [ ] Write tests for no implicit integer/double conversion, widths, boundary values, empty/duplicate controls, stable sorting, and structured formatting; run them to see missing-type failures.
- [ ] Implement the values and errors, then build the standalone public headers and tests.

```bash
cmake --build out/build/clion-clang-debug \
  --target unit_tests_circuit_core public_header_checks --parallel 4
./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_circuit_core \
  '[circuit][values]'
```

- [ ] Commit.

```text
feat(circuit): add strong composition values
```

### Task 4: Add validated identity payloads and the authoritative MP11 gate registry

**Files:**
- Create: `src/qsvt_tools/include/circuit/capabilities.hpp`
- Create: `src/qsvt_tools/include/circuit/payloads.hpp`
- Create: `src/qsvt_tools/include/gates/gates.hpp`
- Create: `src/qsvt_tools/include/gates/traits.hpp`
- Create: `src/qsvt_tools/include/gates/registry.hpp`
- Create: `src/qsvt_tools/src/circuit/payloads.cpp`
- Create: `src/qsvt_tools/src/circuit/gates.cpp`
- Create: `test/qsvt_tools/circuit_payload_tests.cpp`
- Create: `test/qsvt_tools/gate_registry_tests.cpp`
- Modify: `src/qsvt_tools/CMakeLists.txt`
- Modify: `test/qsvt_tools/CMakeLists.txt`

**Payload interface:**

```cpp
class UnitaryPayload final;
class IsometryPayload final;
class DiagonalPayload final;
class PauliPayload final;
class DenseProjectorPayload final;

using UnitaryHandle = std::shared_ptr<UnitaryPayload const>;
using IsometryHandle = std::shared_ptr<IsometryPayload const>;
using DiagonalHandle = std::shared_ptr<DiagonalPayload const>;
using PauliHandle = std::shared_ptr<PauliPayload const>;
using DenseProjectorHandle = std::shared_ptr<DenseProjectorPayload const>;

struct ValidationTolerance {
  double relative = 1e-10;
};

[[nodiscard]] auto make_unitary(Eigen::MatrixXcd, ValidationTolerance = {})
    -> std::expected<UnitaryHandle, BuildError>;
[[nodiscard]] auto make_isometry(Eigen::MatrixXcd, ValidationTolerance = {})
    -> std::expected<IsometryHandle, BuildError>;
[[nodiscard]] auto make_diagonal(Eigen::VectorXcd, ValidationTolerance = {})
    -> std::expected<DiagonalHandle, BuildError>;
[[nodiscard]] auto make_pauli_word(std::string)
    -> std::expected<PauliHandle, BuildError>;
[[nodiscard]] auto make_dense_projector(
    Eigen::MatrixXcd, ValidationTolerance = {})
    -> std::expected<DenseProjectorHandle, BuildError>;

struct CoordinateProjector {
  std::size_t dimension;
  std::vector<std::size_t> basis_indices;
};
struct IsometryProjector { IsometryHandle isometry; };
struct DenseProjector { DenseProjectorHandle projector; };
using Projector = std::variant<
    CoordinateProjector, IsometryProjector, DenseProjector>;
using ProjectorHandle = std::shared_ptr<Projector const>;

[[nodiscard]] auto make_projector(CoordinateProjector)
    -> std::expected<ProjectorHandle, BuildError>;
[[nodiscard]] auto make_projector(IsometryProjector)
    -> std::expected<ProjectorHandle, BuildError>;
[[nodiscard]] auto make_projector(DenseProjector)
    -> std::expected<ProjectorHandle, BuildError>;
```

All payload classes have private constructors, read-only `value()`/`bytes()` accessors, and identity by handle address. Factories validate finite values, power-of-two dimensions, relative unitarity/Hermiticity, isometry normalization, projector idempotence, and unit-modulus diagonal entries.

**Registry:**

```cpp
using gate_registry = boost::mp11::mp_list<
    GQSVTRotation,
    PauliX, PauliY, PauliZ, Hadamard, Phase, TGate,
    RotateX, RotateY, RotateZ, AxisRotation,
    Swap, SqrtSwap,
    MultiQubitPhaseFlip, MultiQubitPhaseShift,
    PhaseGadget, PauliString, PauliGadget,
    DiagonalUnitary, DenseUnitary,
    ProjectorPhase, ProjectorReflection>;

using Gate = boost::mp11::mp_rename<gate_registry, std::variant>;

template<class>
struct gate_traits;  // intentionally undefined

template<class T>
concept UnitaryGate = boost::mp11::mp_contains<
    gate_registry, std::remove_cvref_t<T>>::value;

enum class Orientation : std::uint8_t { forward, adjoint };

template<UnitaryGate G>
struct OrientedGateView {
  G const& gate;
  Orientation orientation;
};
```

This `G const&` view is deliberately Task-4-local: it describes a live immutable
gate record before erasure, not the final backend boundary. Frozen storage has
no `G` object. Task 9 removes this `gates::OrientedGateView` and replaces it
with the borrow-only `circuit::OrientedGateView<G>` over frozen scalar and
payload-key metadata. No backend reconstructs a gate merely to satisfy a
reference-based view.

The capability declarations move forward from Task 5 so traits use the real
types rather than temporary flags:

```cpp
namespace qsvt_tools::circuit {
struct adjoint_capability;
struct control_capability;
struct shift_capability;
using unitary_capabilities = boost::mp11::mp_list<
    adjoint_capability, control_capability, shift_capability>;
}
```

Each gate is a directly constructible final immutable record with private
storage and read-only accessors. Invalid gate records remain inert until trait
validation/freeze; only payload and projector factories promise validity at
construction. Fixed arities expose `span<Qubit const, N>` over an owned
`array<Qubit, N>`. Dynamic constructors own a `vector<Qubit>` and expose a
read-only dynamic span without sorting it.

| Gate | Constructor parameters |
|---|---|
| `GQSVTRotation` | `Qubit`, `Radians theta`, `Radians phi`, `Radians lambda = {0}` |
| `PauliX/Y/Z`, `Hadamard`, `Phase`, `TGate` | `Qubit` |
| `RotateX/Y/Z` | `Qubit`, `Radians angle` |
| `AxisRotation` | `Qubit`, `Radians angle`, `Eigen::Vector3d axis` |
| `Swap`, `SqrtSwap` | `Qubit`, `Qubit` |
| `MultiQubitPhaseFlip` | `vector<Qubit>` |
| `MultiQubitPhaseShift`, `PhaseGadget` | `vector<Qubit>`, `Radians angle` |
| `PauliString` | `vector<Qubit>`, `PauliHandle` |
| `PauliGadget` | `vector<Qubit>`, `PauliHandle`, `Radians angle` |
| `DiagonalUnitary` | `vector<Qubit>`, `DiagonalHandle` |
| `DenseUnitary` | `vector<Qubit>`, `UnitaryHandle` |
| `ProjectorPhase` | `vector<Qubit>`, `ProjectorHandle`, `Radians phase` |
| `ProjectorReflection` | `vector<Qubit>`, `ProjectorHandle` |

All dynamic gates require at least one target. The Task 15 controlled-global-
phase sample uses `exp(i phi) I` on one target; do not add a zero-arity special
case or a `GlobalPhase` gate.

Define the exact trait vocabulary in `gates/traits.hpp`:

```cpp
template<std::size_t N>
struct fixed_arity : std::integral_constant<std::size_t, N> {};

template<std::size_t Minimum = 1>
struct dynamic_arity {
  static constexpr std::size_t minimum = Minimum;
};

struct self_adjoint_rule {};
struct oriented_adjoint_rule {};
using validation_result = std::expected<void, circuit::BuildError>;

template<class>
struct gate_traits;  // intentionally undefined

template<>
struct gate_traits<RotateX> {
  using arity = fixed_arity<1>;
  using capabilities = circuit::unitary_capabilities;
  using adjoint_rule = oriented_adjoint_rule;
  inline static constexpr std::string_view name = "rotate_x";
  inline static constexpr std::array scalar_names{
      std::string_view{"angle"}};

  static auto targets(RotateX const&) noexcept
      -> std::span<circuit::Qubit const>;
  static auto validate(RotateX const&) -> validation_result;
  static constexpr auto adjoint_orientation(Orientation) noexcept
      -> Orientation;
  static auto scalar_values(RotateX const&) noexcept
      -> std::array<double, scalar_names.size()>;
  template<class Visitor>
  static constexpr void visit_payloads(RotateX const&, Visitor&&);
};
```

Every other specialization has exactly that vocabulary. Fixed arity is one for
the first eleven single-qubit entries and two for `Swap`/`SqrtSwap`; all later
entries use `dynamic_arity<1>`. Scalar order is `theta, phi, lambda` for
`GQSVTRotation`; `angle` for rotations, multi-qubit phase shift, phase gadget,
and Pauli gadget; `angle, axis_x, axis_y, axis_z` for `AxisRotation`; `phase`
for `ProjectorPhase`; and empty otherwise.

Self-adjoint rules are `PauliX/Y/Z`, `Hadamard`, `Swap`,
`MultiQubitPhaseFlip`, and `PauliString`. Their adjoint orientation canonicalizes
to `forward`. Every other gate toggles orientation. In particular,
`ProjectorReflection` is oriented: ideal `2P-I` is self-adjoint, but the exact
adjoint of a rounded stored/generated projector uses `2P^dagger-I`.
Never synthesize replacement gates or payloads. Payload visitation calls the
visitor with a stable role and typed handle; projector gates visit the
projector handle plus any reachable isometry/dense-projector handle. Explicit
no-op visitation is required for zero-payload traits.

Generate `gate_types` as a Hana tuple from `gate_registry`; Hana is never a
second list. A `CompleteGateTraits<G>` compile-time check requires the exact
arity/capability/adjoint types, nonempty name, unique scalar names, target span,
validation result, orientation result, scalar array, and approved payload
visitor. Legacy state-controlled dense unitaries lower to
`control(gate(DenseUnitary), controls)`, and state-controlled reflections lower
to `control(gate(ProjectorReflection), controls)`; no separate controlled or
isometry-reflection gate type survives.

Validation order is arity/empty targets, first duplicate target, first
nonfinite scalar, null payload, payload/target dimension, then axis/Pauli/
projector checks. Preserve target order. Use these exact `BuildError.context`
mappings:

- duplicate target `[qubit, first_index, duplicate_index]`;
- nonfinite parameter `[scalar_ordinal]`;
- malformed Pauli `[index, unsigned_char]`, or gate mismatch
  `[word_length, target_count]`;
- first nonfinite matrix/vector entry `[row, column]` or `[index]`;
- null gate handle `[payload_ordinal]`;
- matrix/vector dimensions `[rows, columns]` or `[size]`, and gate relation
  `[expected_dimension, actual_dimension]`;
- dense unitarity `[dimension]`, bad diagonal `[first_bad_index]`, isometry
  `[rows, columns]`;
- projector `[reason, ...details]`: `[0, row, column]` nonfinite,
  `[1, dimension]` non-Hermitian, `[2, dimension]` non-idempotent,
  `[3, basis_position]` coordinate out of range, `[4, duplicate_position]`
  duplicate coordinate, `[5]` null nested handle, or
  `[6, expected_dimension, actual_dimension]` target mismatch;
- arithmetic overflow `[field_ordinal]`; empty targets and finite non-unit axes
  need no numeric context.

Scan matrices in row-major logical order. Require finite nonnegative tolerance.
Use `residual.norm() <= relative * max(1, reference.norm())` for relative
unitarity, isometry, Hermiticity, and idempotence checks. Isometries require
nonempty power-of-two row/column dimensions, rows at least columns, and
`V.adjoint() * V = I`. Diagonals are nonempty power-of-two and unit modulus;
Pauli words are nonempty uppercase `I/X/Y/Z`; byte multiplication is checked.
Nonfinite tolerance is `nonfinite_parameter` with `[0]`; negative tolerance is
`invalid_payload` with no context. Dense-projector nonfinite values use reason
`0`; other payloads use `invalid_payload`. Overflow field ordinals are `0`
unitary, `1` isometry, `2` diagonal, `3` Pauli, and `4` dense projector.

- [ ] Write compile-time tests proving registry uniqueness, exact generated variant equality, final non-inheriting gate types, complete traits, and absence of a permissive fallback.
- [ ] Write payload/gate validation tests covering every invalid matrix, isometry, projector, axis, Pauli, target, and nonfinite parameter case.
- [ ] Assert equal-valued separately-created payloads have distinct identities while copied handles share identity.
- [ ] Implement all gate records and traits without including `<quest.h>`.
- [ ] Keep the legacy gate hierarchy in place for differential tests; do not use it from the new registry.

```bash
cmake --build out/build/clion-clang-debug \
  --target unit_tests_circuit_core public_header_checks --parallel 4
./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_circuit_core \
  '[circuit][payload]'
./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_circuit_core \
  '[circuit][registry]'
```

- [ ] Commit.

```text
feat(circuit): define immutable gate registry
```

### Task 5: Add the capability-typed expression DSL

**Files:**
- Modify: `src/qsvt_tools/include/circuit/capabilities.hpp`
- Create: `src/qsvt_tools/include/circuit/expression.hpp`
- Create: `src/qsvt_tools/include/circuit/detail/expression_traits.hpp`
- Create: `test/qsvt_tools/circuit_expression_tests.cpp`
- Modify: `src/qsvt_tools/CMakeLists.txt`
- Modify: `test/qsvt_tools/CMakeLists.txt`

**Public interface:**

Task 4 already defines the three capability tags and `unitary_capabilities` in
`circuit/capabilities.hpp`; consume them here without redeclaration. Add:

```cpp
template<class>
struct expression_traits;  // intentionally undefined

template<class T>
using capabilities_t =
    typename expression_traits<std::remove_cvref_t<T>>::capabilities;

template<class T, class Capability>
inline constexpr bool has_capability_v =
    boost::mp11::mp_contains<capabilities_t<T>, Capability>::value;

template<class Subset, class Superset>
concept CapabilitySubset = boost::mp11::mp_empty<
    boost::mp11::mp_set_difference<Subset, Superset>>::value;

template<class T>
concept Expression = requires {
  typename expression_traits<std::remove_cvref_t<T>>::capabilities;
  typename expression_traits<std::remove_cvref_t<T>>::category;
};

template<class T>
concept Adjointable =
    Expression<T> && has_capability_v<T, adjoint_capability>;
template<class T>
concept Controllable =
    Expression<T> && has_capability_v<T, control_capability>;
template<class T>
concept Relocatable =
    Expression<T> && has_capability_v<T, shift_capability>;

template<UnitaryGate G> class GateExpr;
template<Expression... E> class StaticSequence;
template<Expression Round> class DynSeq;
template<Adjointable E> class AdjointExpr;
template<Controllable E> class ControlExpr;
template<Relocatable E> class ShiftExpr;
template<Expression E> class SharedExpr;
template<class Caps, Expression E> class WeakenedExpr;

template<UnitaryGate G>
[[nodiscard]] constexpr auto gate(G&&)
    -> GateExpr<std::remove_cvref_t<G>>;
template<Expression... E>
[[nodiscard]] constexpr auto sequence(E&&...)
    -> StaticSequence<std::remove_cvref_t<E>...>;
template<std::ranges::input_range R>
  requires Expression<
      std::remove_cvref_t<std::ranges::range_value_t<R>>>
[[nodiscard]] auto sequence(R&&)
    -> DynSeq<std::remove_cvref_t<std::ranges::range_value_t<R>>>;
template<Adjointable E> [[nodiscard]] constexpr auto adjoint(E&&);
template<Controllable E> [[nodiscard]] auto control(E&&, Controls);
template<Relocatable E>
[[nodiscard]] constexpr auto shift(E&&, QubitOffset);
template<Expression E>
[[nodiscard]] auto share(E&&) -> SharedExpr<std::remove_cvref_t<E>>;
template<class Caps, Expression E>
  requires CapabilitySubset<Caps, capabilities_t<E>>
[[nodiscard]] constexpr auto weaken(E&&)
    -> WeakenedExpr<Caps, std::remove_cvref_t<E>>;
```

Bind the trait and traversal vocabulary exactly:

- categories in `qsvt_tools::circuit::detail` are `gate_category`,
  `static_sequence_category`, `dynamic_sequence_category`, `adjoint_category`,
  `control_category`, `shift_category`, `shared_category`, and
  `weakened_category`;
- `GateExpr::value() -> G const&`;
- `StaticSequence::expressions() -> tuple const&`;
- `DynSeq::expressions() -> span<Round const>`;
- `AdjointExpr::expression() -> E const&`;
- `ControlExpr::expression() -> E const&` and
  `controls() -> Controls const&`;
- `ShiftExpr::expression() -> E const&` and
  `offset() -> QubitOffset`;
- `SharedExpr::expression() -> E const&` and `identity() -> E const*`, without
  exposing its `shared_ptr`;
- `WeakenedExpr::expression() -> E const&`.

The `expression_traits` primary remains undefined and every wrapper has an
explicit specialization. `StaticSequence<>` is the full-capability sequence
identity. All reference, span, and pointer accessors are const-lvalue-qualified
and unavailable on temporaries; `offset()` returns by value and may be called
on an rvalue.

`StaticSequence` stores a tuple, sequence capabilities are the MP11
intersection of child capability sets, `DynSeq<Round>` owns a private
contiguous vector, and `SharedExpr` owns `shared_ptr<const E>` so copied
wrappers preserve explicit identity. Generic range materialization follows the
yielded element reference category: a temporary borrowed view over an lvalue
source copies without mutating the source. An explicitly owned rvalue
`vector<Round>` may transfer its contiguous allocation.

- [ ] Write type-level tests for every combinator and capability intersection.
- [ ] Add negative `requires` assertions showing unsupported adjoint/control/shift and capability strengthening fail to instantiate.
- [ ] Add negative assertions showing temporary reference/span/pointer
      inspection is ill-formed, plus borrowed-view and owned-vector transfer
      regressions.
- [ ] Assert degree 1, 128, and 8105 ranges all produce exactly the same `DynSeq` C++ type.
- [ ] Assert expression values expose no execution/backend methods and no mutable child access.
- [ ] Implement the DSL and keep every combinator pure.

```bash
cmake --build out/build/clion-clang-debug \
  --target unit_tests_circuit_core --parallel 4
./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_circuit_core \
  '[circuit][expression]'
```

- [ ] Commit.

```text
feat(circuit): add typed expression composition
```

### Task 6: Freeze expressions into a checked segmented arena

**Files:**
- Create: `src/qsvt_tools/include/circuit/circuit.hpp`
- Create: `src/qsvt_tools/include/circuit/freeze.hpp`
- Create: `src/qsvt_tools/include/circuit/detail/freeze_impl.hpp`
- Create: `src/qsvt_tools/src/circuit/arena.hpp`
- Create: `src/qsvt_tools/src/circuit/circuit_access.hpp`
- Create: `src/qsvt_tools/src/circuit/frozen_graph.hpp`
- Create: `src/qsvt_tools/src/circuit/freeze_inspector.hpp`
- Create: `src/qsvt_tools/src/circuit/freeze.cpp`
- Create: `test/qsvt_tools/circuit_freeze_tests.cpp`
- Modify: `src/qsvt_tools/include/circuit/errors.hpp`
- Modify: `src/qsvt_tools/src/circuit/values.cpp`
- Modify: `test/qsvt_tools/circuit_values_tests.cpp`
- Modify: `src/qsvt_tools/CMakeLists.txt`
- Modify: `test/qsvt_tools/CMakeLists.txt`

**Public interface:**

```cpp
namespace detail {
template<class Caps, class = void>
struct valid_circuit_capabilities : std::false_type {};
template<class Caps>
struct valid_circuit_capabilities<Caps, std::void_t<
    boost::mp11::mp_unique<Caps>,
    boost::mp11::mp_set_difference<Caps, unitary_capabilities>>>
    : std::bool_constant<
          std::is_same_v<Caps, boost::mp11::mp_unique<Caps>> &&
          boost::mp11::mp_empty<boost::mp11::mp_set_difference<
              Caps, unitary_capabilities>>::value> {};
}  // namespace detail

template<class Caps>
concept CircuitCapabilities =
    detail::valid_circuit_capabilities<Caps>::value;

template<CircuitCapabilities Caps = unitary_capabilities>
class Circuit final {
 public:
  Circuit(Circuit const&) noexcept = default;
  Circuit(Circuit&&) noexcept = default;
  auto operator=(Circuit const&) noexcept -> Circuit& = default;
  auto operator=(Circuit&&) noexcept -> Circuit& = default;

  [[nodiscard]] auto shape() const noexcept -> RegisterShape;
  [[nodiscard]] auto empty() const noexcept -> bool;

 private:
  explicit Circuit(std::shared_ptr<detail::FrozenGraph const>);
  std::shared_ptr<detail::FrozenGraph const> graph_;
  friend struct detail::CircuitAccess;
  template<Expression E>
  friend auto freeze(E&&, RegisterShape)
      -> std::expected<Circuit<capabilities_t<E>>, FreezeError>;
};

using UnitaryCircuit = Circuit<unitary_capabilities>;

template<class Caps>
struct expression_traits<Circuit<Caps>> {
  using capabilities = Caps;
  using category = detail::frozen_expression_category;
};

template<Expression E>
[[nodiscard]] auto freeze(E&&, RegisterShape)
    -> std::expected<Circuit<capabilities_t<E>>, FreezeError>;
```

**Private arena:**

```cpp
struct NodeId { std::uint32_t value; };
struct SegmentSlot { std::uint32_t value; };
struct NodeRef { SegmentSlot segment; NodeId node; };

enum class NodeKind : std::uint8_t {
  empty, gate, sequence, adjoint, control, shift
};

struct Slice32 { std::uint32_t offset; std::uint32_t count; };
```

Declare `detail::frozen_expression_category` with `Circuit`, not in the closed
Task 5 wrapper-category set. Keep `Circuit` opaque: `detail::CircuitAccess` is a
source-private friend and no public graph/expression accessor is added.
`freeze(Circuit, same_shape)` returns a handle copy; a compatible different
shape creates a new graph view over the same root segment/`NodeId`, without a
new arena segment. The source shape does not prevent checked rebasing beneath
an outer shift.

Each `ArenaSegment` stores compact node, edge, qubit, control, scalar,
payload-index, and typed-payload banks plus a deduplicated import table. Gate
records store a `uint16_t` registry ordinal and target/scalar/payload-index
slices; sequence records store an edge slice; unary/control/shift records store
the corresponding `NodeRef`, control slice, or signed offset. Node records own
no vectors, child pointers, gate variants, or Eigen values. The typed payload
table is exactly the variant of `UnitaryHandle`, `IsometryHandle`,
`DiagonalHandle`, `PauliHandle`, `DenseProjectorHandle`, and `ProjectorHandle`.
Import slot zero is local and slot `n > 0` maps to `imports[n - 1]`. Introduce
a private `SegmentHandle` abstraction now so Task 7 can replace its shared
ownership with iterative intrusive teardown without changing records.
Require a compile-time `gate_registry` capacity assertion of at most 65,536
entries and a statically checked conversion from generated registry index to
`uint16_t`.

Identity rules are exact: `SharedExpr` pointer identity is memoized only within
one freeze and only after successful validation; copied shares deduplicate,
independent shares do not. The import table deduplicates by root-segment
identity, not graph address; imported-root memoization separately keys
`(segment identity, NodeId)`, so distinct roots in one segment reuse one slot.
`share(Circuit)` emits no extra node.
Payloads deduplicate by typed handle identity, never by content. Memoization
reuses only the intrinsic node plan and raw summary; every logical occurrence
still validates its surrounding shift, controls, and register shape.

Cache a private semantic summary with sorted used qubits, sorted target qubits,
and whole-root guard controls propagated through transparent adjoint/shift
wrappers. Use it for shifted imports, shape aliases, outer control-target
overlap, and genuinely nested whole-expression control conflicts. Do not reject
a sequence merely because separate internal gates use opposite control states.
For a nonempty sequence, whole-root guards are the exact control/state pairs in
the intersection of every nonempty child's whole-root guards; an empty sequence
has none. Singleton and uniformly guarded sequences therefore preserve their
guards, while differing internal branches do not manufacture a conflict.

Task 6 performs all intrinsic and composition validation, normalizes empty
expressions, treats `weaken` as transparent, memoizes shares, and imports
circuits. It retains singleton/nested sequences, double adjoints, zero/nested
shifts, and empty/nested controls; Task 7 owns those canonical rewrites.

Pass one validates in deterministic pre-order/left-to-right path order without
publishing and owns the complete checked build plan. Pass two reserves every
pool/import table exactly once, emits children post-order into a private
segment, and publishes only after completion. Local `NodeId` equals the node
vector index and every local child ID is smaller than its parent. Sequence
edges retain semantic order; imported references target already-published
segments.

The installed `detail/freeze_impl.hpp` performs only category dispatch into a
non-template, type-erased planner interface; arena mutation remains
source-private. A source-private inspector returns value snapshots only and
accepts artificial checked-count limits so overflow behavior can be tested
without huge allocations. It exposes planned/emitted sizes, actual capacities,
reserve counts, node kinds/local refs, and opaque identity tokens—never vectors,
handles, or mutable references. Tests require one reservation per pool,
`capacity() >= planned_size`, and accounting from actual capacity; they must not
assume exact capacity.

Extend `FreezeError` with an optional owned `BuildError cause`, populated only
for `invalid_gate`; keep `gate` backed by static trait storage. Bind paths as
root `{}`, zero-based sequence child, unary child `0`, transparent `weaken`, and
the first invalid shared occurrence. Bind contexts as node
`[planned_nodes]`, import `[planned_imports]`, pool
`[pool_ordinal, planned_elements]`, bytes
`[pool_ordinal, count, sizeof_element]`, qubit under/overflow
`[original, offset]`, and register bounds `[resolved, shape]`. Pool ordinals are
edges 0, qubits 1, controls 2, scalars 3, payload indices 4, payload table 5.
A negative offset is valid until a resolved qubit underflows.

- [ ] Write red tests for empty/single/static/dynamic circuits, imported frozen circuits, explicit sharing, one-shot pool reservation with sufficient capacity, topological order, and every fixed-width overflow code.
- [ ] Add compile-time rejection tests for duplicate/strengthened/non-list
      `Circuit<Caps>` types, accept an alternate MP11-compatible type-list, and
      prove freeze preserves the exact capability container and set.
- [ ] Test same-shape handle copies, compatible shape aliases, shifted imports,
      root-control conflicts, and valid internal opposite-state controls.
- [ ] Test deterministic expression paths and nested `BuildError` preservation.
- [ ] Implement pass one without publishing any graph state.
- [ ] Implement pass two and publish only after all pools and imports are complete.
- [ ] Assert a failed freeze leaves imported circuits and payloads unchanged.
- [ ] Assert repeating a `SharedExpr` emits one local physical node but retains repeated logical occurrences.
- [ ] Assert independently frozen circuits are imported once per segment, regardless of logical reuse count.

```bash
cmake --build out/build/clion-clang-debug \
  --target unit_tests_circuit_core --parallel 4
./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_circuit_core \
  '[circuit][freeze]'
```

- [ ] Commit.

```text
feat(circuit): freeze expressions into segmented DAG storage
```

### Task 7: Canonicalize wrappers and make deep graph lifetime iterative

**Files:**
- Modify: `src/qsvt_tools/include/circuit/circuit.hpp`
- Modify: `src/qsvt_tools/include/circuit/detail/freeze_impl.hpp`
- Modify: `src/qsvt_tools/src/circuit/arena.hpp`
- Modify: `src/qsvt_tools/src/circuit/freeze.cpp`
- Modify: `src/qsvt_tools/src/circuit/freeze_inspector.hpp`
- Modify: `src/qsvt_tools/src/circuit/frozen_graph.hpp`
- Modify: `test/qsvt_tools/circuit_freeze_tests.cpp`

- [ ] Add one focused failing test for each canonical rule: empty and singleton sequences, unshared nested local sequences, double adjoints, zero/nested shifts, empty/nested compatible controls, conflicting controls, resolved control/target overlap, and out-of-register qubits. Assert retained `AdjointNode(SequenceNode)` structure here; Task 9 proves reversed semantic order and orientation.
- [ ] Rewrite persistently rather than mutating planned nodes. Canonicalize inside an explicit share, then mark its memoized root as a barrier. Never inspect or inline an imported root. Preserve two uses of `share(sequence(A, B))` as two edges to one shared local sequence root while flattening an equivalent unshared nested sequence.
- [ ] Iteratively compact reachable local nodes in original topological order and remap local IDs before exact storage planning. Eliminated wrappers and orphaned superseded nodes must consume neither arena storage nor artificial node/pool limits.
- [ ] Store planned and frozen shift offsets as `int64_t`. Keep public `QubitOffset` at `int32_t`; combine nested offsets with checked 64-bit arithmetic and validate only final resolved targets and controls. Cover a legal net shift outside `int32_t` and cancellation whose intermediate offsets would be out of range.
- [ ] Preserve zero- and one-state controls and sort by resolved qubit without changing state associations. `Controls::make` continues to reject duplicate qubits within one explicit value; freeze merges only a direct unshared local `ControlNode` into a fresh node, deduplicates the same qubit/state across compatible nested whole-root guards, rejects opposite states, and reports conflict/overlap context as `[resolved_control_qubit]`.
- [ ] Make `Circuit` rvalue construction and assignment noexcept copy-like operations so the source remains observable and re-freezable; add total-value and type-trait tests.
- [ ] Add a Task 7 deep test that repeatedly freezes one imported wrapper around the previous circuit, retains only the newest handle, reaches 100,000 segments, and destroys without recursion. Verify source-private live-segment accounting returns to baseline and add a shared fan-in/diamond lifetime case. Tasks 8, 9, and 10 add iterative count/walk, recording, and preparation coverage.
- [ ] Replace segment-to-segment shared ownership with a one-pointer intrusive `SegmentHandle`. Each `ArenaSegment` starts with atomic reference count one plus a `release_next` link used only after zero. Copies retain with relaxed ordering; final decrement uses acquire-release; copy assignment retains the new pointer before releasing the old. Own a new segment through this handle before reserve/emission. The zero-count owner uses an allocation-free pending list, detaches and nulls every imported handle before deleting the segment, decrements imports, and pushes newly-zero imports. Only this path may delete a segment. `Circuit` continues to own `shared_ptr<const FrozenGraph>`; do not build a transitive ownership closure per wrapper.
- [ ] Extend only the source-private inspector with canonical control/state values, 64-bit offsets, and live-segment accounting; expose no ownership handle or mutable arena state.

```bash
cmake --build out/build/clion-clang-debug \
  --target unit_tests_circuit_core --parallel 4
./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_circuit_core \
  '[circuit][canonical]'
./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_circuit_core \
  '[circuit][deep]'
```

- [ ] Commit.

```text
feat(circuit): canonicalize structural wrappers
```

### Task 8: Add semantic inspection and exact persistent-storage accounting

**Files:**
- Create: `src/qsvt_tools/include/circuit/inspection.hpp`
- Create: `src/qsvt_tools/include/circuit/stats.hpp`
- Create: `src/qsvt_tools/src/circuit/semantic_view_v1.hpp`
- Create: `src/qsvt_tools/src/circuit/inspection.cpp`
- Create: `src/qsvt_tools/src/circuit/stats.cpp`
- Create: `src/qsvt_tools/src/circuit/stats_test_fixture.hpp`
- Create: `test/qsvt_tools/circuit_inspection_tests.cpp`
- Create: `test/qsvt_tools/circuit_stats_tests.cpp`
- Modify: `src/qsvt_tools/include/circuit/circuit.hpp`
- Modify: `src/qsvt_tools/CMakeLists.txt`
- Modify: `test/qsvt_tools/CMakeLists.txt`

**Public interface:**

```cpp
struct NodeKey {
  std::uint64_t value{};
  auto operator<=>(NodeKey const&) const = default;
};

struct PayloadKey {
  std::uint64_t value{};
  auto operator<=>(PayloadKey const&) const = default;
};

enum class NodeCategory : std::uint8_t {
  empty, gate, sequence, adjoint, control, shift
};

struct NodeView {
  NodeKey id{};
  NodeCategory category{NodeCategory::empty};
  std::size_t child_count{};
  std::string_view gate_name{};
  std::span<Qubit const> targets{};
  std::span<Control const> controls{};
  std::span<double const> scalars{};
  std::span<PayloadKey const> payload_keys{};
  std::int64_t shift_offset{};
};

template<class Visitor>
concept NodeVisitor = std::invocable<Visitor&, NodeView const&>;

template<CircuitCapabilities Caps, NodeVisitor Visitor>
auto walk(Circuit<Caps> const&, Visitor&&) -> void;

template<CircuitCapabilities Caps>
[[nodiscard]] auto required_qubits(Circuit<Caps> const&) noexcept
    -> std::uint32_t;
template<CircuitCapabilities Caps>
[[nodiscard]] auto logical_gate_count(Circuit<Caps> const&)
    -> std::size_t;
template<CircuitCapabilities Caps>
[[nodiscard]] auto format_as(Circuit<Caps> const&) -> std::string;

struct CircuitStorageStats {
  std::size_t unique_segment_count{};
  std::size_t unique_physical_node_count{};
  std::size_t physical_node_bytes{};
  std::size_t logical_gate_count{};
  std::size_t edge_count{};
  std::size_t edge_bytes{};
  std::size_t qubit_operand_count{};
  std::size_t qubit_operand_bytes{};
  std::size_t control_count{};
  std::size_t control_bytes{};
  std::size_t scalar_count{};
  std::size_t scalar_bytes{};
  std::size_t payload_index_count{};
  std::size_t payload_index_bytes{};
  std::size_t payload_table_entry_count{};
  std::size_t payload_table_bytes{};
  std::size_t import_handle_count{};
  std::size_t import_handle_bytes{};
  std::size_t graph_capacity_bytes{};
  std::size_t unique_unitary_payload_count{};
  std::size_t unique_unitary_payload_bytes{};
  std::size_t unique_isometry_payload_count{};
  std::size_t unique_isometry_payload_bytes{};
  std::size_t unique_diagonal_payload_count{};
  std::size_t unique_diagonal_payload_bytes{};
  std::size_t unique_pauli_payload_count{};
  std::size_t unique_pauli_payload_bytes{};
  std::size_t unique_dense_projector_payload_count{};
  std::size_t unique_dense_projector_payload_bytes{};
  std::size_t unique_projector_payload_count{};
  std::size_t unique_projector_payload_bytes{};
  std::size_t total_unique_payload_bytes{};
  std::size_t total_unique_persistent_host_bytes{};
  bool overflow{};
  bool complete{true};
};

template<CircuitCapabilities Caps>
[[nodiscard]] auto storage_stats(Circuit<Caps> const&)
    -> CircuitStorageStats;
```

- [ ] Modify `Circuit` only to friend thin installed template entry points. Erase the visitor into a non-owning callback and call non-template source implementations; keep `FrozenGraph`, arena types, and ownership handles out of every public signature.
- [ ] Write traversal tests proving iterative logical structural pre-order over occurrences: wrapper before child, sequence left-to-right, transparent imports, repeated shared occurrences with stable zero-based traversal-scoped first-discovery NodeKey/PayloadKey ordinals, and reconstructible `child_count`. Public walk never reverses an adjoint sequence and is not an execution-order lowering interface. Spans are const and callback-lifetime only; operands are structural local values, not accumulated execution state.
- [ ] Assert `required_qubits` is zero for empty and otherwise `max(final used qubits)+1`, including controls and excluding register-shape slack. Bind the exact iterative format grammar `(empty)`, `(gate NAME targets=[...] scalars=[...] payloads=[CATEGORY,...])`, `(sequence CHILD...)`, `(adjoint CHILD)`, `(control controls=[Q=0|1,...] CHILD)`, and `(shift offset=N CHILD)`. Operand lists are comma-separated without spaces, scalars use `{:.17g}`, and payloads show categories only, never keys, identity, or content. The format also excludes addresses, slots, capacities, and ownership details.
- [ ] Implement `semantic_view_v1.hpp` as a source-private bounds-checked cursor API with `root()`, `node(cursor)`, `child(cursor, index)`, structural spans, runtime gate ordinal, payload-at-index, and structured internal failures. Validate selected roots, node IDs, import slots, every slice, registry ordinals, and payload indices. Reuse this cursor in Task 9; do not attempt to derive execution order from public walk.
- [ ] Write exact identity-deduplicated stats tests for every node/pool/import category and all six payload categories. Recursively discover structured-projector isometry/dense handles and deduplicate them against direct handles; coordinate projectors contribute index data but zero dense-projector bytes.
- [ ] Define coordinate-projector own backing as exactly `basis_indices.size() * sizeof(std::size_t)`; exclude its dimension and object shell while counting nested isometry/dense handles in their own deduplicated categories.
- [ ] Assert copy changes no storage, wrappers add no payload bytes, coordinate projectors add no dense bytes, and imported segments/payloads count once.
- [ ] Assert matrix payload bytes are constant and scalar/logical counts are linear at degrees 1, 16, 64, and 128.
- [ ] Define `graph_capacity_bytes` as one inclusive physical model aggregate over the retained root segment and its complete import closure, including storage retained outside the selected-node path. Used-bank bytes are subdivisions and are not added twice. Total persistent bytes add only the six unique logical payload-backing categories; document excluded allocator/control-block/native/state/RSS storage.
- [ ] Count logical gates from the selected root by iterative memoized post-order over private physical keys, preserving edge multiplicity without occurrence expansion. Checked overflow saturates affected fields and sets both flags; structural invariant failure sets only `complete=false`. `logical_gate_count` returns the same saturated value.
- [ ] Through source-private `stats_test_fixture.hpp`, inject synthetic checked limits and a malformed local non-owning self/back-edge. The fixture remains private stats/backend test support and is reused by Task 9; public walk/format never accepts injected graphs. Never form an intrusive import cycle or mutate a published production segment.
- [ ] Add standalone/header constraint tests for `inspection.hpp` and `stats.hpp`, `NodeVisitor`, const spans, and the absence of `root_handle`, public node variants, arena/graph accessors, raw ownership handles, and pointer-valued identity tokens. Build them with QuEST and spdlog unavailable.

```bash
cmake --build out/build/clion-clang-debug \
  --target unit_tests_circuit_core --parallel 4
./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_circuit_core \
  '[circuit][inspection]'
./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_circuit_core \
  '[circuit][stats]'
```

- [ ] Commit.

```text
feat(circuit): add semantic inspection and storage stats
```

### Task 9: Add a compile-time-exhaustive recording backend

**Files:**
- Create: `src/qsvt_tools/include/circuit/backend.hpp`
- Create: `src/qsvt_tools/include/circuit/recording.hpp`
- Create: `src/qsvt_tools/src/circuit/execution_walk_v1.hpp`
- Create: `src/qsvt_tools/src/circuit/recording.cpp`
- Create: `test/qsvt_tools/recording_backend_tests.cpp`
- Modify: `src/qsvt_tools/include/gates/registry.hpp`
- Modify: `src/qsvt_tools/include/circuit/circuit.hpp`
- Modify: `src/qsvt_tools/src/circuit/semantic_view_v1.hpp`
- Modify: `src/qsvt_tools/src/circuit/stats_test_fixture.hpp`
- Modify: `src/qsvt_tools/CMakeLists.txt`
- Modify: `test/qsvt_tools/CMakeLists.txt`

**Public interface:**

```cpp
namespace qsvt_tools::circuit {

template<gates::UnitaryGate G>
struct OrientedGateView final {
  gates::Orientation orientation{};
  std::span<double const> scalars{};
  std::span<PayloadKey const> payload_keys{};
};

template<class Backend, class G>
concept LowersGate = gates::UnitaryGate<G> &&
    requires(Backend& backend,
             OrientedGateView<G> gate,
             std::span<Qubit const> targets,
             std::span<Control const> controls) {
      { backend.lower(gate, targets, controls) }
          -> std::same_as<
              std::expected<void, typename Backend::error_type>>;
    };

namespace detail {

template<class>
struct normalize_type_list;  // intentionally undefined

template<template<class...> class L, class... T>
struct normalize_type_list<L<T...>> {
  using type = boost::mp11::mp_list<T...>;
};

template<class Backend, class... G>
consteval auto coverage_value(boost::mp11::mp_list<G...>) -> bool {
  using Supported = typename normalize_type_list<
      typename Backend::supported_gates>::type;
  return std::same_as<boost::mp11::mp_unique<Supported>, Supported> &&
         boost::mp11::mp_empty<boost::mp11::mp_set_difference<
             gates::gate_registry, Supported>>::value &&
         boost::mp11::mp_empty<boost::mp11::mp_set_difference<
             Supported, gates::gate_registry>>::value &&
         (LowersGate<Backend, G> && ...);
}

template<class Backend, class = void>
struct backend_coverage : std::false_type {};

template<class Backend>
struct backend_coverage<
    Backend,
    std::void_t<typename Backend::error_type,
                typename Backend::supported_gates,
                typename normalize_type_list<
                    typename Backend::supported_gates>::type>>
    : std::bool_constant<coverage_value<Backend>(gates::gate_registry{})> {};

}  // namespace detail

template<class Backend>
inline constexpr bool backend_covers_registry_v =
    detail::backend_coverage<Backend>::value;

enum class RecordingErrorCode : std::uint8_t {
  invalid_node_ref,
  invalid_slice,
  invalid_gate_ordinal,
  invalid_payload_index,
  cycle,
  shift_overflow,
  qubit_out_of_range,
  control_conflict,
  control_target_overlap,
  instruction_overflow
};

struct RecordingError {
  RecordingErrorCode code{};
  std::optional<std::size_t> logical_instruction{};
  std::string_view gate{};
  std::array<std::int64_t, 4> context{};
  std::uint8_t context_size{};
};

struct RecordedInstruction {
  std::string_view gate;
  gates::Orientation orientation;
  std::vector<Qubit> targets;
  std::vector<Control> controls;
  std::vector<double> scalars;
  std::vector<PayloadKey> payload_keys;
};

class Recording final {
 public:
  [[nodiscard]] auto instructions() const noexcept
      -> std::span<RecordedInstruction const>;
  [[nodiscard]] auto format() const -> std::string;
};

class RecordingBackend final {
 public:
  using error_type = RecordingError;
  using supported_gates = gates::gate_registry;

  template<gates::UnitaryGate G>
  [[nodiscard]] auto lower(
      OrientedGateView<G>,
      std::span<Qubit const>,
      std::span<Control const>)
      -> std::expected<void, RecordingError>;

  [[nodiscard]] auto finish() && -> Recording;

 private:
  std::vector<RecordedInstruction> instructions_;
};

static_assert(backend_covers_registry_v<RecordingBackend>);

template<CircuitCapabilities Caps>
[[nodiscard]] auto record(Circuit<Caps> const&)
    -> std::expected<Recording, RecordingError>;

}  // namespace qsvt_tools::circuit
```

- [ ] Remove the Task 4 `gates::OrientedGateView<G>{G const&, ...}`. The final `circuit::OrientedGateView<G>` is a phantom-typed non-owning callback view over orientation, scalar span, and payload-key span; resolved targets and controls remain separate spans. Every span expires when `lower` returns. Dispatch the validated runtime ordinal through a constexpr registry-generated table and never reconstruct `G`. Actual payload-handle borrows remain source-private for Task 10 `lowering_traits<G>`.
- [ ] Make `backend_covers_registry_v` SFINAE-safe. Missing `error_type`, missing or non-type-list `supported_gates`, a wrong expected/error return, duplicates, missing gates, and extras must all evaluate false rather than hard-error. Write MP11 negative tests for every case. The recording backend may use one gate-uniform `lower<G>` because it only copies metadata; Task 10 still requires explicit per-gate lowering traits.
- [ ] Give `RecordingBackend` sole ownership of its instruction vector and transfer it only through `finish() &&`. `record` copies and pins the source graph handle for the full traversal, builds privately, and publishes only on success. The returned recording owns all operand/key copies but no circuit or payload handles and remains valid without pinning matrix storage after the circuit is destroyed. Standard `std::bad_alloc` may propagate.
- [ ] Assign zero-based `PayloadKey` values in semantic emission order from typed handle identity, preserve trait payload order, and reuse keys across repeated shared/imported occurrences. `Recording::format` renders keys as `payload#N`. Keys are traversal-scoped alias labels, not payload equality or replay handles; do not provide default `RecordedInstruction` equality.
- [ ] Format recordings as exactly `(recording)` when empty and otherwise `(recording (instruction index=N gate=NAME orientation=forward|adjoint targets=[Q,...] controls=[Q=0|1,...] scalars=[S,...] payloads=[payload#K,...]) ...)`. `Q` denotes a decimal qubit value and is rendered without a literal prefix. Lists are comma-separated without spaces, scalars use `{:.17g}`, instructions are separated by one space, and the result contains no addresses, cursor keys, segment slots, capacities, or ownership details.
- [ ] Implement execution order in source-private `execution_walk_v1.hpp` over the Task 8 semantic cursor. Use an explicit enter/leave stack and active-path cycle detection, checked 64-bit accumulated shifts, adjoint sequence reversal, and `gate_traits<G>::adjoint_orientation` so self-adjoint gates remain forward. Resolve controls at wrapper entry with the current shift and scope/restore them on leave. At emission, sort by ascending resolved qubit, collapse compatible same-state duplicates, and report conflicting states using the earlier active occurrence as `first_state`. Defensively reject control-target overlap, qubit/register overflow, instruction overflow, and malformed cursor failures. Revisit shared/imported nodes for each logical occurrence and do not recurse. Keep the walker backend-neutral: its source-private emission carries the validated cursor/node plus resolved operands, orientation, and instruction index. Traversal failures use source-private `ExecutionFailureV1`; `execution_walk_v1` never names or returns `RecordingError` or `PrepareError`. Recording maps it to `RecordingError`, Task 10 preserves it unchanged as the traversal alternative of `LoweringError`, and Task 14 later maps/formats that typed value into public `PrepareError`. Namespace-scope policies dispatch the validated ordinal through a registry-generated constexpr table; the recording policy converts source-private payload identities to keys, while Task 10's policy consumes the same cursor's immutable payload-handle borrows. Public `OrientedGateView<G>` remains key-only.
- [ ] Bind failure precedence as cursor validation, wrapper shift/control validation, gate-target resolution, normalized control/target overlap, instruction limit, then backend lowering. Cursor and wrapper failures have no `logical_instruction` or gate name. Once phantom `G` is selected, gate-local failures carry the zero-based would-be instruction and `gate_traits<G>::name`. Context is exact: invalid node reference `[value]`; invalid slice `[field, value]` with fields targets 0, scalars 1, payload indices 2, edges 3, controls 4; invalid ordinal `[ordinal]`; invalid payload index `[index]`; cycle `[]`; shift overflow `[accumulated, local]`; qubit range `[original, shift, register_qubits]`; control conflict `[resolved_qubit, first_state, second_state]`; control-target overlap `[resolved_qubit]`; instruction overflow `[]`.
- [ ] Generate explicit samples for all 22 registered gates without a catch-all sample factory. Verify scalar and payload-key order, forward order, adjoint sequence reversal and both self-adjoint/oriented results, both shift/control nesting directions, nested control states, compatible duplicates, conflicts and resolved overlap, and the controlled one-target `exp(i phi) I` global phase.
- [ ] Verify a repeated shared/imported payload identity gets one key while distinct equal-valued handles get distinct keys; cover projector nested payload order, repeated logical instructions, recording survival after circuit destruction, deterministic no-address formatting, and structured mapping of the source-private malformed fixture.
- [ ] Verify recording a 100,000-wrapper imported graph is iterative and emits the expected instruction without stack overflow. Task 10 must reuse `execution_walk_v1.hpp` rather than duplicate adjoint/shift/control traversal.

```bash
cmake --build out/build/clion-clang-debug \
  --target unit_tests_circuit_core --parallel 4
./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_circuit_core \
  '[circuit][recording]'
ctest --test-dir out/build/clion-clang-debug --output-on-failure \
  -R '^unittests\.circuit_core\.'
git diff --check
```

- [ ] Commit.

```text
feat(circuit): add exhaustive recording backend
```

### Task 10: Establish the QuEST 4.3 backend boundary and lower to contiguous instructions

**Files:**
- Modify locally, do not commit: `CMakeUserPresets.json`
- Create: `cmake/CheckQuEST43Api.cmake`
- Modify: `ProjectOptions.cmake`
- Modify: `src/qsvt_tools/CMakeLists.txt`
- Modify: `test/qsvt_tools/CMakeLists.txt`
- Create: `src/qsvt_tools/src/backend/quest/detail/instruction.hpp`
- Create: `src/qsvt_tools/src/backend/quest/detail/lowering.hpp`
- Create: `src/qsvt_tools/src/backend/quest/lowering.cpp`
- Create: `test/qsvt_tools/quest_executor_lowering_tests.cpp`

**Dependency boundary:**

```cmake
find_package(QuEST CONFIG REQUIRED)
include(cmake/CheckQuEST43Api.cmake)
quest_qsvt_check_quest43_api(QuEST::QuEST)
```

Remove the QuEST 4.2 CPM fallback. QuEST remains required at configure time through Task 22 because the still-present legacy aggregate, drivers, and tests depend on it. Task 10 must not introduce `quest_qsvt_ENABLE_QUEST` or claim a complete OFF configuration. Create an internal `qsvt_quest_executor` target which links `quest_qsvt::circuit_core` and `QuEST::QuEST`; Tasks 10-13 expose it only to their private tests. Task 14 publishes the installed header, `EXPORT_NAME executor`, and `quest_qsvt::quest_executor` alias after every method has a complete implementation. Continue source/header and target-link dependency scans proving the new circuit core itself contains no QuEST API or linkage; Task 23 introduces the build option and verifies the complete core-only configure/install path after legacy removal.

Before the green configure, record `git -C /Users/erich/Projects/QuEST rev-parse HEAD` and require the audited revision `187e93669f4fd25e76d307fbb5980d3f40626df8`. The source build tree is not a usable package because its `QuESTConfig.cmake` references an absent `QuESTTargets.cmake`. Point the copied preset at either a fresh install of the pinned checkout or `/Users/erich/Projects/opt/quest` after verifying that its public headers match the checkout and an executable links the required symbols. The installed metadata and dylib filename still report 4.2.0; the exact compile-and-link probe, not that version string, is the compatibility authority.

- [ ] Locate and read the selected installed package's `QuESTConfigVersion.cmake`, record the pinned source revision and install provenance, and verify `QuEST::QuEST` resolves from the selected install prefix. Prefer a fresh install when strict source-to-binary provenance is required; never describe the source-build and installed dylibs as byte-identical without verifying them. Keep upstream metadata unchanged.
- [ ] Make `quest_qsvt_check_quest43_api()` compile and link an executable which ODR-uses explicitly cast exact function pointers, so both header and library mismatch fail configuration with a precise diagnostic. Probe `qreal == double`, `qcomp == std::complex<double>`, environment/register lifecycle, `getQuESTValidationEpsilon`, distinct dense/diagonal create/destroy/sync functions, fixed and dynamic pointer/count matrix applications, named arbitrary-state-controlled gates, `getPauliStr`, and seed APIs. Probe optional `getQuESTGpuCacheSize` diagnostics separately so their absence does not reject an otherwise usable executor surface.
- [ ] Cover the compatibility probe with success and deliberate missing-signature configure tests. Do not use `find_package(QuEST 4.3 ...)`, infer compatibility from a version string, or accept a compile-only/header-only check.

**Source-private staging interface:**

```cpp
namespace qsvt_tools::backend::quest::detail {

using TraversalLoweringError = circuit::detail::ExecutionFailureV1;

enum class OperandBank : std::uint8_t {
  targets,
  controls,
  scalars,
  payloads
};

struct OperandBankOverflow {
  static constexpr std::string_view name = "operand_bank_overflow";
  OperandBank bank;
  std::size_t current_size;
  std::size_t append_count;
  std::optional<std::size_t> logical_instruction;
  std::string_view gate;
};

using LoweringError = std::variant<
    TraversalLoweringError,
    OperandBankOverflow>;

struct LoweredProgram;

template<class Caps>
[[nodiscard]] auto lower_program(circuit::Circuit<Caps> const&)
    -> std::expected<LoweredProgram, LoweringError>;

}  // namespace qsvt_tools::backend::quest::detail
```

Tasks 10-13 install no executor header and expose no undefined public method or
`not_implemented` error. Their source-private seams exist only for focused
tests and compose into the complete public API in Task 14.

**Private lowered representation:**

```cpp
struct Slice32 {
  std::uint32_t offset;
  std::uint32_t count;
};

using PreparedPayloadHandle = std::variant<
    circuit::UnitaryHandle,
    circuit::IsometryHandle,
    circuit::DiagonalHandle,
    circuit::PauliHandle,
    circuit::DenseProjectorHandle,
    circuit::ProjectorHandle>;

struct LoweredInstruction {
  std::uint16_t gate_ordinal;
  Slice32 targets;
  Slice32 controls;
  Slice32 scalars;
  Slice32 payloads;
  gates::Orientation orientation;
};

struct LoweredProgram {
  std::vector<LoweredInstruction> instructions;
  std::vector<circuit::Qubit> targets;
  std::vector<circuit::Control> controls;
  std::vector<double> scalars;
  std::vector<PreparedPayloadHandle> payloads;
  std::uint32_t required_qubits;
};

template<class Gate>
struct lowering_traits;  // intentionally undefined
```

- [ ] Add source-private type tests for checked slices, contiguous `LoweredProgram`, and the exact typed `LoweringError` variant. `TraversalLoweringError` retains the Task 9 categories `semantic`, `cycle`, `shift_overflow`, `qubit_out_of_range`, `control_conflict`, `control_target_overlap`, and `instruction_overflow`, including `SemanticFailure`, optional logical instruction, static-lifetime gate `string_view`, `array<int64_t, 4>` context, and `uint8_t` context size without flattening or string formatting. Native handles and indices do not exist in this task; do not declare the final public executor classes.
- [ ] Before mutating any operand bank for an instruction, checked-add its current size and append count against both `size_t` overflow and `uint32_t` slice limits. On failure return `OperandBankOverflow` with the strong `OperandBank` value, exact untruncated `current_size` and `append_count`, would-be logical instruction, and gate name. Test targets, controls, scalars, and payloads independently, including nonzero current size and append count, and prove no bank was partially appended.
- [ ] Add lowering tests comparing instruction order, orientation, resolved shifts, and controls with the recording backend.
- [ ] Preserve target order exactly: QuEST interprets `targets[0]` as the least-significant matrix bit. Add an asymmetric two-target lowering sample which fails under target reversal.
- [ ] Assert target/control banks use checked 32-bit slices and the 100,000-wrapper case lowers iteratively.
- [ ] Generate exact QuEST lowering coverage assertions from `gate_registry`; missing, duplicate, or extra traits must fail compile-time coverage.
- [ ] Reuse Task 9's source-private `execution_walk_v1.hpp` and semantic cursor. Explicit `lowering_traits<G>` consume source-private immutable payload-handle borrows and emit backend instructions without reconstructing `G`; do not duplicate execution-order traversal.
- [ ] Implement lowering during preparation only. Warm execution must never reconstruct a gate or traverse the graph.

```bash
cmake --preset=clion-clang-debug
cmake --build out/build/clion-clang-debug \
  --target unit_tests_quest_executor public_header_checks --parallel 4
ctest --test-dir out/build/clion-clang-debug --output-on-failure \
  -R '^unittests\.quest_executor\.lowering'
```

- [ ] Commit.

```text
build(executor): require QuEST 4.3 and add lowering boundary
```

### Task 11: Own QuEST native resources with move-only RAII and injected failure tests

**Files:**
- Create: `src/qsvt_tools/src/backend/quest/detail/native_api.hpp`
- Create: `src/qsvt_tools/src/backend/quest/detail/native_resource.hpp`
- Create: `src/qsvt_tools/src/backend/quest/native_api.cpp`
- Create: `test/qsvt_tools/quest_executor_resource_tests.cpp`
- Create: `test/qsvt_tools/support/failing_native_api.hpp`
- Modify: `src/qsvt_tools/CMakeLists.txt`
- Modify: `test/qsvt_tools/CMakeLists.txt`

**Internal contract:**

```cpp
enum class NativeErrorCode : std::uint8_t {
  environment_inactive,
  operation_failed,
};

enum class NativeOperation : std::uint8_t {
  create,
  write,
  sync,
  apply,
};

enum class NativeResourceKind : std::uint8_t {
  none,
  dense,
  diagonal,
};

struct NativeError {
  NativeErrorCode code{};
  NativeOperation operation{};
  NativeResourceKind resource{};
  std::optional<std::size_t> attempt_ordinal{};
  auto operator==(NativeError const&) const -> bool = default;
};

template<class Api>
concept NativeCompMatrApi =
    std::is_nothrow_move_constructible_v<typename Api::CompMatrix> &&
    std::is_nothrow_move_assignable_v<typename Api::CompMatrix> &&
    std::is_nothrow_destructible_v<typename Api::CompMatrix> &&
    requires(
        Api& api,
        Api const& const_api,
        typename Api::CompMatrix& matrix,
        std::uint32_t qubits,
        std::size_t row,
        std::size_t column,
        qcomp value) {
      { const_api.environment_active() } noexcept -> std::same_as<bool>;
      { api.create_comp_matrix(qubits) }
          -> std::same_as<
              std::expected<typename Api::CompMatrix, NativeError>>;
      { api.write_comp(matrix, row, column, value) }
          -> std::same_as<std::expected<void, NativeError>>;
      { api.sync_comp(matrix) }
          -> std::same_as<std::expected<void, NativeError>>;
      { api.destroy_comp(matrix) } noexcept -> std::same_as<void>;
    };

template<class Api>
concept NativeDiagMatrApi =
    std::is_nothrow_move_constructible_v<typename Api::DiagMatrix> &&
    std::is_nothrow_move_assignable_v<typename Api::DiagMatrix> &&
    std::is_nothrow_destructible_v<typename Api::DiagMatrix> &&
    requires(
        Api& api,
        Api const& const_api,
        typename Api::DiagMatrix& matrix,
        std::uint32_t qubits,
        std::size_t index,
        qcomp value) {
      { const_api.environment_active() } noexcept -> std::same_as<bool>;
      { api.create_diag_matrix(qubits) }
          -> std::same_as<
              std::expected<typename Api::DiagMatrix, NativeError>>;
      { api.write_diag(matrix, index, value) }
          -> std::same_as<std::expected<void, NativeError>>;
      { api.sync_diag(matrix) }
          -> std::same_as<std::expected<void, NativeError>>;
      { api.destroy_diag(matrix) } noexcept -> std::same_as<void>;
    };

template<NativeCompMatrApi Api>
class UniqueNativeCompMatr final {
 public:
  [[nodiscard]] static auto create(Api&, std::uint32_t)
      -> std::expected<UniqueNativeCompMatr, NativeError>;
  ~UniqueNativeCompMatr() noexcept;
  UniqueNativeCompMatr(UniqueNativeCompMatr&&) noexcept;
  auto operator=(UniqueNativeCompMatr&&) noexcept
      -> UniqueNativeCompMatr&;
  UniqueNativeCompMatr(UniqueNativeCompMatr const&) = delete;
  auto operator=(UniqueNativeCompMatr const&)
      -> UniqueNativeCompMatr& = delete;
  [[nodiscard]] auto get() noexcept -> typename Api::CompMatrix&;
};

template<NativeDiagMatrApi Api>
class UniqueNativeDiagMatr final {
 public:
  [[nodiscard]] static auto create(Api&, std::uint32_t)
      -> std::expected<UniqueNativeDiagMatr, NativeError>;
  ~UniqueNativeDiagMatr() noexcept;
  UniqueNativeDiagMatr(UniqueNativeDiagMatr&&) noexcept;
  auto operator=(UniqueNativeDiagMatr&&) noexcept
      -> UniqueNativeDiagMatr&;
  UniqueNativeDiagMatr(UniqueNativeDiagMatr const&) = delete;
  auto operator=(UniqueNativeDiagMatr const&)
      -> UniqueNativeDiagMatr& = delete;
  [[nodiscard]] auto get() noexcept -> typename Api::DiagMatrix&;
};
```

`QuestNativeApi` wraps only the pinned QuEST `devel` calls, never initializes or
finalizes the environment, and never changes the process-global error handler
or validation configuration. Its create/write/sync wrappers return success
after the corresponding QuEST call returns normally; they never emit
`operation_failed` and do not catch or translate QuEST termination or a foreign
error-handler exception. `UniqueNativeCompMatr::create()` and
`UniqueNativeDiagMatr::create()` first check `environment_active()` and return
`NativeError{environment_inactive, create, <kind>, std::nullopt}` before any
native call. `operation_failed` is fake-only, remains source-private through
Task 14, and is never mapped to a public recoverable native-failure code.

Each owner stores an `Api*` plus an optional raw handle. The API object has a
stable address and outlives all owners bound to it. A successful owner and the
active QuEST environment remain valid continuously until destruction; callers
externally synchronize creation, write, sync, movement, destruction,
finalization, validation changes, and error-handler changes. Destruction never
silently skips an engaged handle. Violating these preconditions follows QuEST's
fatal path, and a foreign exception escaping `destroy*()` terminates at the
owner's `noexcept` boundary.

Owner move construction transfers the handle and API pointer and disengages the
source. Move assignment guards self-move, destroys the destination handle
through its old API first, then adopts the source handle and API pointer. This
must also work when source and destination use different fake API instances.
Each owner provides exact-once destruction; aggregate reverse teardown is bound
and tested by the owner-bearing cache/scratch/prepared types in Tasks 12-14, not
inferred from an individual owner.

Before any conversion to QuEST's `int`, the caller proves
`qubits <= static_cast<std::uint32_t>(INT_MAX)`. Larger arities remain a
project-detectable size error and never reach `QuestNativeApi`.

- [ ] Write a fake native API with distinct dense and diagonal handle structs,
      a deterministic global fallible-operation attempt ordinal, typed
      operation/kind/id traces, and per-kind successful create/destroy/live
      counts. Fail create, write, and sync through the exact `std::expected`
      signatures above. The `noexcept` destroy path uses fixed-capacity storage
      and performs no allocation.
- [ ] Before production ownership exists, write a source-private test-only
      transaction which creates one owner, writes every element, synchronizes,
      and returns the completed owner. Inject failure at every create/write/sync
      ordinal for dense and diagonal resources; require no returned owner,
      exact cleanup of any successful create, and zero live handles. This proves
      the owner cleanup primitive only; Task 12 repeats the matrix-compilation
      fault matrix against production cache code and checks source payload
      immutability.
- [ ] Verify move construction, same-API and cross-API move assignment,
      self-move, empty moved-from destruction, destination-before-adoption
      teardown, exact-once destruction, and compile-time non-interchangeability
      of dense and diagonal raw handles and owners.
- [ ] Link `unit_tests_quest_executor` to the existing `quest_test_runner`, not
      `Catch2WithMain`, so every discovered test process owns one active QuEST
      environment and finalizes it only after test-local owners are destroyed.
      Register the existing `[lowering]` and new `[resources]` test specs with
      distinct `unittests.quest_executor.lowering.` and
      `unittests.quest_executor.resources.` CTest prefixes.
- [ ] Add a real-adapter smoke test, tagged `[quest_executor][resources]`, which
      creates, writes, synchronizes, and destroys one dense and one diagonal
      matrix while the test runner's environment is active.
- [ ] Implement the RAII wrappers and QuEST adapter only after all failure tests are red.

```bash
cmake --build out/build/clion-clang-debug \
  --target unit_tests_quest_executor --parallel 4
ctest --test-dir out/build/clion-clang-debug --output-on-failure \
  -R '^unittests\.quest_executor\.resources'
```

- [ ] Commit.

```text
feat(executor): own QuEST native resources with RAII
```

### Task 12: Cache native matrices by payload identity, representation, and orientation

**Files:**
- Create: `src/qsvt_tools/src/backend/quest/detail/native_cache.hpp`
- Create: `src/qsvt_tools/src/backend/quest/native_cache.cpp`
- Create: `test/qsvt_tools/quest_executor_cache_tests.cpp`
- Modify: `src/qsvt_tools/CMakeLists.txt`
- Modify: `test/qsvt_tools/CMakeLists.txt`
- Modify: `test/qsvt_tools/support/failing_native_api.hpp` when the shared fake
  needs additional read-only cache-test accessors

**Internal interface:**

```cpp
enum class NativeRepresentation : std::uint8_t { dense, diagonal };

enum class NativeCacheBank : std::uint8_t {
  dense,
  diagonal,
  lookup,
};

enum class NativeCacheIssueCode : std::uint8_t {
  size_overflow,
  plan_exhausted,
};

struct NativeCacheIssue final {
  NativeCacheIssueCode code{};
  NativeCacheBank bank{};
  std::size_t current_size{};
  std::size_t append_count{};
  std::size_t capacity{};
  auto operator==(NativeCacheIssue const&) const -> bool = default;
};

using NativeCacheError = std::variant<NativeError, NativeCacheIssue>;

struct NativeCachePlan final {
  std::size_t dense_entries{};
  std::size_t diagonal_entries{};
  auto operator==(NativeCachePlan const&) const -> bool = default;
};

[[nodiscard]] auto plan_native_cache(LoweredProgram const&) noexcept
    -> std::expected<NativeCachePlan, NativeCacheIssue>;

// Transitional Task 12 surface. Task 14 replaces this raw-program overload
// and NativeCacheError alias with its ValidatedLoweredProgram/PayloadIssue
// declarations before the executor becomes public.

struct SaturatingSize final {
  std::size_t value{};
  bool overflow{};
  auto operator==(SaturatingSize const&) const -> bool = default;
};

[[nodiscard]] constexpr auto saturating_add(
    std::size_t left, std::size_t right) noexcept -> SaturatingSize;

struct NativeMatrixCacheStats final {
  std::size_t native_matrix_compilations{};
  std::size_t native_matrix_cache_hits{};
  std::size_t dense_native_matrices{};
  std::size_t diagonal_native_matrices{};
  std::size_t native_host_element_bytes{};
  std::size_t peak_native_host_element_bytes{};
  std::size_t dense_owner_capacity_bytes{};
  std::size_t diagonal_owner_capacity_bytes{};
  std::size_t lookup_capacity_bytes{};
  std::size_t live_native_handles{};
  bool overflow{};
  auto operator==(NativeMatrixCacheStats const&) const -> bool = default;
};

`native_host_element_bytes` and its peak count only logical `qcomp` elements
owned by persistent dense/diagonal cache entries. They explicitly exclude
structured scratch elements.

template<class Api>
  requires NativeCompMatrApi<Api> && NativeDiagMatrApi<Api>
class NativeMatrixCache;

class DenseNativeIndex final {
 public:
  [[nodiscard]] constexpr auto value() const noexcept -> std::uint32_t {
    return value_;
  }
  auto operator<=>(DenseNativeIndex const&) const = default;

 private:
  explicit constexpr DenseNativeIndex(std::uint32_t value) noexcept
      : value_{value} {}
  std::uint32_t value_{};

  template<class Api>
    requires NativeCompMatrApi<Api> && NativeDiagMatrApi<Api>
  friend class NativeMatrixCache;
};

class DiagonalNativeIndex final {
 public:
  [[nodiscard]] constexpr auto value() const noexcept -> std::uint32_t {
    return value_;
  }
  auto operator<=>(DiagonalNativeIndex const&) const = default;

 private:
  explicit constexpr DiagonalNativeIndex(std::uint32_t value) noexcept
      : value_{value} {}
  std::uint32_t value_{};

  template<class Api>
    requires NativeCompMatrApi<Api> && NativeDiagMatrApi<Api>
  friend class NativeMatrixCache;
};

using NativeResourceRef = std::variant<
    std::monostate,
    DenseNativeIndex,
    DiagonalNativeIndex>;

struct PayloadIdentity {
  std::uintptr_t value;
  auto operator<=>(PayloadIdentity const&) const = default;
};

struct NativeMatrixKey {
  PayloadIdentity payload;
  NativeRepresentation representation;
  gates::Orientation orientation;
  auto operator<=>(NativeMatrixKey const&) const = default;
};

template<class Api>
  requires NativeCompMatrApi<Api> && NativeDiagMatrApi<Api>
class NativeMatrixCache final {
 public:
  [[nodiscard]] static auto create(Api&, NativeCachePlan)
      -> std::expected<NativeMatrixCache, NativeCacheError>;

  ~NativeMatrixCache() noexcept;
  NativeMatrixCache(NativeMatrixCache const&) = delete;
  auto operator=(NativeMatrixCache const&) -> NativeMatrixCache& = delete;
  NativeMatrixCache(NativeMatrixCache&&) noexcept;
  auto operator=(NativeMatrixCache&&) -> NativeMatrixCache& = delete;

  [[nodiscard]] auto get_or_compile(
      circuit::UnitaryHandle const&,
      gates::Orientation)
      -> std::expected<DenseNativeIndex, NativeCacheError>;
  [[nodiscard]] auto get_or_compile(
      circuit::DiagonalHandle const&,
      gates::Orientation)
      -> std::expected<DiagonalNativeIndex, NativeCacheError>;
  [[nodiscard]] auto dense_at(DenseNativeIndex) noexcept
      -> typename Api::CompMatrix&;
  [[nodiscard]] auto diagonal_at(DiagonalNativeIndex) noexcept
      -> typename Api::DiagMatrix&;
  [[nodiscard]] auto stats() const noexcept -> NativeMatrixCacheStats;
};
```

Implement the pure, allocation-free `plan_native_cache()` scan once and reuse it
from Task 14. Count only `UnitaryHandle` payload-bank alternatives as dense and
only `DiagonalHandle` alternatives as diagonal. Ignore every other payload
alternative and do not identity-deduplicate. Return the checked upper-bound
request counts.

Planning and cache creation use this exact deterministic validation precedence:

1. dense plan entry limit;
2. diagonal plan entry limit;
3. checked lookup sum and conservative `UINT32_MAX` total-entry limit;
4. dense owner vector `max_size()`;
5. diagonal owner vector `max_size()`;
6. lookup vector `max_size()`;
7. dense, diagonal, and lookup reserves, in that order.

Allow at most `UINT32_MAX` entries and therefore issue only indices
`0..UINT32_MAX-1`. An entry-limit error is exactly
`{size_overflow, bank, 0, requested, UINT32_MAX}`. A lookup checked-sum or total
limit error is exactly
`{size_overflow, lookup, dense_entries, diagonal_entries, UINT32_MAX}`; use
`SIZE_MAX` for the capacity field when a true `size_t` addition overflow occurs
on a platform whose limit is lower. A vector-limit error is exactly
`{size_overflow, bank, 0, requested, vector.max_size()}`. Complete all checks
before the first reserve. Ordinary allocation failure remains the existing
unwrapped `std::bad_alloc` behavior.

After reserve, populate the three capacity-byte stat fields from actual
`vector::capacity()` times the private dense-owner, diagonal-owner, and lookup-
entry element sizes. Do not use requested plan counts. Compute them with the
same checked/saturating arithmetic, commit them before compilation, and prove
they and all three data pointers remain stable because publication never exceeds
reserved capacity. Task 14 consumes these fields for prepared-host accounting.

Provide a source-private injected limit/probe seam which invokes the same
production validation helpers with synthetic entry, dense-`max_size`,
diagonal-`max_size`, lookup-`max_size`, next-index, and native-arity limits.
Production supplies `UINT32_MAX`, each actual vector's `max_size()`, and
`INT_MAX`; tests must not duplicate validation precedence or evidence logic and
must not allocate production-scale boundary fixtures.

Store the logical plan capacities separately from allocator-reported vector
capacities. A lookup hit is accepted before miss-capacity checks and increments
only the saturating hit counter. On a miss, check the selected logical owner
table first and the logical lookup capacity second. Return
`{plan_exhausted, bank, current, 1, logical_capacity}` at the first failure,
before a native call. Next, defensively reject an unrepresentable index as
`{size_overflow, selected_bank, current, 1, UINT32_MAX}`. After deriving native
arity but before owner creation, reject `arity > INT_MAX` as
`{size_overflow, selected_bank, arity, 0, INT_MAX}`. Plan exhaustion therefore
has precedence over the defensive index and arity checks. Then:

1. create one local RAII owner;
2. stream every immutable payload element into it;
3. synchronize it;
4. construct the private index from the checked current table size;
5. move the owner into its already-reserved table;
6. append the already-reserved key/index lookup entry;
7. commit compilation, resource-count, byte, peak, live-handle, and overflow
   statistics through the one constexpr saturating-add helper;
8. return the index.

No expected failure occurs after publication begins. A create/write/sync error
therefore changes neither cache tables nor committed statistics, publishes no
index, and lets the local owner destroy the partial resource. Stream a dense
adjoint directly as `conj(payload(column, row))` and a diagonal adjoint as
`conj(payload(index))`; never create an Eigen adjoint matrix or host copy.

Statically require nothrow movement of both owner types and nothrow
construction/movement of the key, both indices, `NativeResourceRef`, and the
lookup entry. Immediately before the two publication pushes, assert that the
selected owner table and lookup table each have spare reserved capacity. The
publication region must contain neither allocation nor a user-defined throwing
operation.

Every additive statistic update calls the source-private constexpr
`saturating_add()` helper. It saturates to `SIZE_MAX` and reports overflow;
cache stats OR that result into `overflow`. Other fields remain exact. Peak is
the maximum of its previous value and the newly committed saturated resident
bytes. Persistent successful cache resources are monotonic, so peak equals the
final resident cache bytes after successful preparation. Failed local resources
publish no stats, and a failed preparation publishes no `PreparedCircuit`.

The cache stores a pointer to the same stable-address `Api` used by every owner.
It is non-copyable, nothrow move-constructible, and not move-assignable. Its
destructor empties each owner table explicitly with `pop_back()` so teardown is
reverse storage order within each representation. Globally interleaved order
across the independent tables is neither stored nor required.

The flat key retains only a pointer-derived identity; it does not retain a
payload handle and never hashes matrix content. Task 14 declares the
`LoweredProgram` before the cache so its strong payload handles outlive all
cache keys. `dense_at()` and `diagonal_at()` require an index issued by the same
live cache and defensively assert the corresponding bounds. Their private
factory-issued indices prevent ordinary construction and cross-representation
use but intentionally do not carry a per-cache provenance token.

Task 14 maps `NativeCacheIssueCode::size_overflow` to public
`PrepareErrorCode::size_overflow`. A production `plan_exhausted` is an internal
planner invariant, not a user size error; defensively map it to
`PrepareErrorCode::lowering_failed` with fixed internal-cache-plan detail built
from its typed fields. Continue mapping real `environment_inactive` normally;
fake-only `operation_failed` remains private.

- [ ] Add compile-time contract tests for the exact plan/error/stats values,
      private non-default indices, strong dense/diagonal separation,
      non-copyability, nothrow move construction, and deleted move assignment.
- [ ] Test `plan_native_cache()` directly with mixed lowered payload alternatives:
      count only unitary/diagonal handles, preserve occurrence multiplicity,
      perform no identity deduplication, and reuse its result as the cache plan.
      Exercise the shared count-finalization seam at every boundary without
      allocating billions of payload entries.
- [ ] Assert the exact planning/factory issue precedence and all five evidence
      fields: dense entry limit, diagonal entry limit, lookup checked sum/total,
      dense `max_size`, diagonal `max_size`, then lookup `max_size`. Prove no
      reserve or fake-native attempt precedes a typed validation failure.
- [ ] Reject an underplanned selected table before an underplanned lookup, both
      before native creation, and prove an existing hit still succeeds when
      miss capacity is full. Cover the defensive next-index and `INT_MAX` arity
      issue evidence through a source-private boundary seam.
- [ ] Boundary-test `saturating_add()` directly at zero, exact `SIZE_MAX`, and
      one-past-limit cases. Prove every additive cache-stat update uses it and
      unaffected fields remain exact after saturation.
- [ ] Use the same asymmetric complex dense payload forward twice and adjoint
      twice; require two compilations and two hits. Repeat for one shared complex
      diagonal payload. Capture fake-native values and compare forward dense,
      dense transpose-conjugation, and diagonal conjugation element by element.
- [ ] Compile independently created equal-valued dense and diagonal payloads
      separately, proving identity lookup never content-hashes.
- [ ] Repeat across two imported frozen segments sharing the same payload
      handle and prove the lowered strong handles preserve one cache identity.
- [ ] Assert a hit changes only the hit count: logical native element bytes,
      resource counts, peak bytes, and live handles remain unchanged. Assert
      indices cannot address the other representation and `*_at()` carries the
      same-cache documented precondition plus defensive bound assertion.
- [ ] Repeat Task 11's fault-injection sweep against production
      `get_or_compile()` for every dense and diagonal create, write, and sync
      ordinal. Require the exact nested `NativeError`, no owner/lookup/stat
      publication, exact cleanup, zero final live handles, and byte-for-byte
      unchanged source payloads.
- [ ] Compile multiple resources of both representations, inject a later
      failure, and verify descending destroy IDs separately within dense and
      diagonal tables. Do not assert one global interleaved order.
- [ ] With the QuEST-aware test runner's environment active, compile forward and
      adjoint dense and diagonal payloads through `NativeMatrixCache<QuestNativeApi>`;
      inspect native CPU elements exactly and destroy the cache before test exit.
- [ ] Statically assert all publication element/owner moves are nothrow and
      exercise the reserved-capacity assertions on successful dense and
      diagonal publication.
- [ ] Keep generic template definitions visible to the private fake; use
      `native_cache.cpp` for real-adapter instantiation or non-template helpers.
      Keep every production cache file private to `qsvt_quest_executor`.
- [ ] Add exactly one filtered Catch discovery for `[cache]` with prefix
      `unittests.quest_executor.cache.` alongside the existing lowering and
      resources groups; retain no unfiltered duplicate discovery.

```bash
cmake --build out/build/clion-clang-debug \
  --target unit_tests_quest_executor --parallel 4
ctest --test-dir out/build/clion-clang-debug --output-on-failure \
  -R '^unittests\.quest_executor\.cache'
```

- [ ] Commit.

```text
feat(executor): cache native matrices by payload orientation
```

### Task 13: Prepare arity-indexed structured scratch and coordinate-projector lowering

**Files:**
- Create: `src/qsvt_tools/src/backend/quest/detail/structured_scratch.hpp`
- Create: `src/qsvt_tools/src/backend/quest/structured_scratch.cpp`
- Create: `test/qsvt_tools/quest_executor_scratch_tests.cpp`
- Modify: `src/qsvt_tools/include/gates/traits.hpp`
- Modify: `test/qsvt_tools/gate_registry_tests.cpp`
- Modify: `test/qsvt_tools/recording_backend_tests.cpp`
- Modify: `src/qsvt_tools/src/backend/quest/detail/native_api.hpp`
- Modify: `src/qsvt_tools/src/backend/quest/native_api.cpp`
- Modify: `src/qsvt_tools/CMakeLists.txt`
- Modify: `test/qsvt_tools/CMakeLists.txt`

Everything in this task remains source-private to `qsvt_quest_executor`. Do not
install a header, expose Task 14's public executor, or add a public error code.

**Internal planning and failure interface:**

```cpp
enum class ScratchIssueCode : std::uint8_t {
  size_overflow,
  plan_inconsistent,
};

enum class ScratchField : std::uint8_t {
  instruction,
  arity,
  projector_payload,
  matrix_dimension,
  matrix_elements,
  element_bytes,
  resident_bytes,
  entries,
  generation,
  qubit_value,
  coordinate_basis,
  coordinate_controls,
  coordinate_states,
  coordinate_workspace,
};

struct ScratchIssue final {
  ScratchIssueCode code{};
  ScratchField field{};
  std::uint32_t arity{};
  std::size_t current_size{};
  std::size_t append_count{};
  std::size_t capacity{};
  auto operator==(ScratchIssue const&) const -> bool = default;
};

using ScratchError = std::variant<NativeError, ScratchIssue>;

struct ScratchPlan final {
  std::vector<std::uint32_t> arities;
  std::size_t max_coordinate_controls{};
  auto operator==(ScratchPlan const&) const -> bool = default;
};

[[nodiscard]] auto plan_structured_scratch(LoweredProgram const&)
    -> std::expected<ScratchPlan, ScratchIssue>;
// Transitional Task 13 surface. Task 14 replaces this raw-program overload
// with the capability-taking declaration before public preparation exists.
[[nodiscard]] auto validate_scratch_plan(ScratchPlan const&)
    -> std::expected<void, ScratchIssue>;

namespace testing {

struct ScratchLimits final {
  std::size_t max_native_arity{};
  std::size_t max_dimension_exponent{};
  std::size_t max_element_exponent{};
  std::size_t max_element_bytes{};
  std::size_t max_resident_bytes{};
  std::size_t max_entries{};
  std::size_t max_coordinate_controls{};
  std::size_t max_control_buffer{};
  std::size_t max_state_buffer{};
  std::size_t max_requested_control_bytes{};
  std::size_t max_requested_state_bytes{};
  std::size_t max_requested_workspace_bytes{};
  std::size_t max_entry_capacity_bytes{};
  std::size_t max_actual_control_bytes{};
  std::size_t max_actual_state_bytes{};
  std::size_t max_actual_workspace_bytes{};
};

[[nodiscard]] auto plan_structured_scratch(
    LoweredProgram const&, ScratchLimits const&)
    -> std::expected<ScratchPlan, ScratchIssue>;
[[nodiscard]] auto validate_scratch_plan(
    ScratchPlan const&, ScratchLimits const&)
    -> std::expected<void, ScratchIssue>;

}  // namespace testing

enum class ProjectorTransform : std::uint8_t {
  phase,
  reflection,
};

enum class ProjectorView : std::uint8_t {
  direct,
  adjoint,
};

struct ProjectorCoefficients final {
  qcomp identity{};
  qcomp projector{};
  auto operator==(ProjectorCoefficients const&) const -> bool = default;
};

struct CoordinateProjectorValues final {
  qcomp baseline{};
  qcomp relative{};
  auto operator==(CoordinateProjectorValues const&) const -> bool = default;
};

[[nodiscard]] auto projector_coefficients(
    ProjectorTransform, double phase,
    gates::Orientation) noexcept -> ProjectorCoefficients;
[[nodiscard]] auto coordinate_projector_values(
    ProjectorTransform, double phase,
    gates::Orientation) noexcept -> CoordinateProjectorValues;

using ProjectorMatrixView = std::variant<
    std::reference_wrapper<circuit::IsometryPayload const>,
    std::reference_wrapper<circuit::DenseProjectorPayload const>>;

struct DecodedStructuredProjector final {
  std::uint32_t arity{};
  std::size_t dimension{};
  std::size_t matrix_bytes{};
  ProjectorMatrixView matrix;
  ProjectorTransform transform{};
  ProjectorView projector_view{};
  ProjectorCoefficients coefficients{};
};

struct DecodedCoordinateProjector final {
  std::uint32_t arity{};
  std::size_t dimension{};
  std::reference_wrapper<circuit::CoordinateProjector const> projector;
  std::span<circuit::Qubit const> targets;
  std::span<circuit::Control const> controls;
  ProjectorTransform transform{};
  CoordinateProjectorValues values{};
};

using DecodedProjector = std::variant<
    DecodedStructuredProjector, DecodedCoordinateProjector>;

[[nodiscard]] auto decode_projector(
    LoweredProgram const&, std::size_t instruction) noexcept
    -> std::expected<DecodedProjector, ScratchIssue>;

namespace testing {

[[nodiscard]] auto decode_projector(
    LoweredProgram const&, std::size_t instruction,
    ScratchLimits const&) noexcept
    -> std::expected<DecodedProjector, ScratchIssue>;

}  // namespace testing
```

All planner/decoder/validator overloads call one implementation. Production
supplies `INT_MAX`, platform exponent/byte limits, actual vector `max_size()`
values, and `SIZE_MAX` for the distinct requested-workspace, entry-capacity,
and actual-workspace byte limits. Injected limits only reduce those values.

Implement `decode_projector()` as the one allocation-free classification and
validation path. The planner, Task 14 preparation, `refill_and_sync()`, and
coordinate emission all consume its decoded values. It checks, in order:

1. logical instruction, registered projector ordinal, and every slice before
   subspan;
2. scalar count one for phase or zero for reflection;
3. nonzero arity, native arity, and `2^arity` representability;
4. non-null first `ProjectorHandle`, its alternative, and exact payload count;
5. for a structured alternative, `4^arity` and element-byte representability;
6. correct non-null nested payload variant and pointer identity equal to the
   nested handle in the outer projector;
7. isometry/dense rows exactly `2^arity` before returning a structured view;
8. or, for coordinate, dimension `2^arity`, basis uniqueness/range, Qubit/count
   narrowing, and checked `outer_controls + arity - 1`.

This makes arity/exponent failures precede nested identity and row mismatch once
the outer alternative is known. Never shift, form `4^arity`, dereference a
nested handle, or inspect rows before its prerequisite passes. Dense squareness
remains the immutable payload invariant.

The pure planner scans projector instructions in logical order only through
that decoder. Collect structured arities; retain only coordinate maximum
control capacity; range-sort/deduplicate arities; then check resident bytes,
entry count, requested vector sizes, and requested workspace bytes. A directly
supplied plan is not canonicalized: reject zero, duplicate, or descending
arities first, then apply the same ascending arity/exponent/byte checks and
final capacity checks. Ordinary `std::bad_alloc` remains untranslated.

Use this compact exact evidence contract, where tuples are
`{code, field, arity, current, append, capacity}` and every `L_*` is the active
production or injected limit:

| Failure | Exact evidence |
|---|---|
| instruction/slice/scalar | `{plan_inconsistent, instruction, q, instruction, 0, instruction_count}` |
| zero/native arity | `{plan_inconsistent, arity, 0, 0, 0, 1}` or `{size_overflow, arity, q, 0, q, L_native}` |
| `2^q`/`4^q` exponent | `{size_overflow, matrix_dimension, q, 0, q, L_dimension}` or `{size_overflow, matrix_elements, q, q, q, L_elements}` |
| first/nested wrong kind | `{plan_inconsistent, projector_payload, q, slot, actual_variant, expected_variant}` |
| first/nested null or unequal identity | `{plan_inconsistent, projector_payload, q, slot, 0, 1}` |
| payload count | `{plan_inconsistent, projector_payload, q, actual_count, 0, expected_count}` |
| structured rows/coordinate dimension | `{plan_inconsistent, matrix_dimension, q, actual, 0, 2^q}` |
| matrix bytes/resident | `{size_overflow, element_bytes, q, 4^q, sizeof(qcomp), L_element_bytes}` or `{size_overflow, resident_bytes, q, resident, matrix_bytes, L_resident}` |
| noncanonical plan/entries | `{plan_inconsistent, entries, q, previous_q, q, arity_count}` or `{size_overflow, entries, 0, 0, requested, L_entries}` |
| exhausted refill generation | `{size_overflow, generation, q, UINT64_MAX, 1, UINT64_MAX}` |
| coordinate count/Qubit | `{size_overflow, coordinate_controls, q, outer, q-1, L_coordinate}` or `{size_overflow, qubit_value, q, position, qubit, INT_MAX}` |
| coordinate basis | `{plan_inconsistent, coordinate_basis, q, position, index, dimension}`; duplicate uses `{first_position, second_position, dimension}` |
| requested control/state vector | `{size_overflow, coordinate_controls|coordinate_states, 0, 0, requested, L_control|L_state}` |
| requested control/state bytes | `{size_overflow, coordinate_controls|coordinate_states, 0, requested, sizeof(int), L_requested_control|L_requested_state}` |
| requested workspace sum | `{size_overflow, coordinate_workspace, 0, control_bytes, state_bytes, L_requested_workspace}` |
| actual entry capacity | `{size_overflow, entries, 0, actual_capacity, sizeof(ScratchEntry), L_entry_capacity}` |
| actual control/state bytes | `{size_overflow, coordinate_controls|coordinate_states, 0, actual_capacity, sizeof(int), L_actual_control|L_actual_state}` |
| actual workspace sum | `{size_overflow, coordinate_workspace, 0, control_bytes, state_bytes, L_actual_workspace}` |

Payload kinds use `PreparedPayloadHandle::index()`. Null and unequal identity
use the relevant slot with failed match `0` against required `1`; pointer values
are never serialized. The injected decoder exercises arity at and beyond native,
`2^q`, and `4^q` limits—including `size_t` digit boundaries—without allocating
a large matrix. Task 14 may revisit an instruction only through this decoder;
it must not duplicate classification or recompute the scratch plan.

**Scratch generation, ownership, and accounting interface:**

```cpp
[[nodiscard]] auto structured_element(
    DecodedStructuredProjector const&, std::size_t row,
    std::size_t column) noexcept -> qcomp;

struct StructuredScratchStats final {
  std::size_t allocations{};
  std::size_t resident_qcomp_bytes{};
  std::size_t largest_qcomp_bytes{};
  std::size_t entry_capacity_bytes{};
  auto operator==(StructuredScratchStats const&) const -> bool = default;
};

struct ScratchUseStats final {
  std::size_t refills{};
  std::size_t syncs{};
  auto operator==(ScratchUseStats const&) const -> bool = default;
};

template<class Matrix>
struct SynchronizedScratchRef final {
  std::reference_wrapper<Matrix> matrix;
  std::uint64_t const* content_generation_identity{};
  std::uint64_t const* ready_generation_identity{};
  bool const* ready_identity{};
  std::uint64_t generation{};
};

template<NativeCompMatrApi Api>
class StructuredScratchPool final {
 public:
  [[nodiscard]] static auto prepare(Api&, ScratchPlan const&)
      -> std::expected<StructuredScratchPool, ScratchError>;
  [[nodiscard]] auto refill_and_sync(
      LoweredProgram const&, std::size_t instruction,
      ScratchUseStats&)
      -> std::expected<
          SynchronizedScratchRef<typename Api::CompMatrix>, ScratchError>;
  [[nodiscard]] auto stats() const noexcept
      -> StructuredScratchStats;

  ~StructuredScratchPool() noexcept;
  StructuredScratchPool(StructuredScratchPool&&) noexcept;
  StructuredScratchPool(StructuredScratchPool const&) = delete;
  auto operator=(StructuredScratchPool&&) -> StructuredScratchPool& = delete;
  auto operator=(StructuredScratchPool const&)
      -> StructuredScratchPool& = delete;
};

namespace testing {

template<NativeCompMatrApi Api>
[[nodiscard]] auto prepare_scratch_pool(
    Api&, ScratchPlan const&, ScratchLimits const&)
    -> std::expected<StructuredScratchPool<Api>, ScratchError>;

}  // namespace testing
```

The pool stores a pointer to one stable-address `Api`, is non-copyable, nothrow
move-constructible, and not move-assignable. Production `prepare()` and
`testing::prepare_scratch_pool()` call one private atomic factory in this exact
order: validate plan/requested limits; reserve the final entry table; inspect
and check actual `entries.capacity()` bytes against
`max_entry_capacity_bytes`; create and append one
`UniqueNativeCompMatr<Api>` per ascending arity. Do not expose a reserve-only
API and do not reserve after the first create. Actual-capacity failure performs
zero native creates. Explicitly `pop_back()` until empty so destruction is
reverse storage order; moved-from destruction is empty.

Count logical `qcomp` element bytes only. For arity `q`, the scratch contributes
`4^q * sizeof(qcomp)` bytes. `allocations` is the distinct-arity count;
resident is the checked sum; largest is the checked maximum. Exclude QuEST row
pointers, heap flags, allocator overhead, device storage, and failed local
attempts. A failed factory destroys every earlier successfully created owner
and returns no pool; a failed create produces no local owner to destroy.
`entry_capacity_bytes` records the actual post-reserve
`entries.capacity() * sizeof(ScratchEntry)`, not the requested arity count.
The temporary plan's vector is destroyed before Task 14 publishes a prepared
object and is not persistent prepared storage.

The decoder calls `projector_coefficients()` once per structured request. For a
phase it computes one forward stored-double pair, and obtains the adjoint pair
only by exact componentwise `std::conj`; never re-evaluate a signed
exponential. Reflection returns `{-1,2}`. Separately retain a named
`ProjectorView` for both
transforms. The decoded value retains those exact coefficients and access
direction for refill and Task 14 certification, so no matrix-element loop
repeats `exp()` and no caller infers access from raw phase.
The decoder likewise calls `coordinate_projector_values()` once. It stores
forward phase baseline/relative `qcomp` values or exact reflection `{-1,-1}`;
adjoint values are only `std::conj` of the forward phase values. Coordinate
decoded state retains values, not raw phase/orientation, so emission performs no
transcendental work.

`structured_element()` is allocation-free and is the only mathematical
generator used by both preparation validation and refill. Its exact
preconditions are a `DecodedStructuredProjector` returned by
`decode_projector()` whose `LoweredProgram` is still alive, and
`row,column < dimension`. Decoder success already proves nonnull nested
identity, `2^arity`, `4^arity`, element bytes, and payload rows. For
`P = V V^dagger` or the dense projector, define stored
`projector_element(row,column)` from the dense coefficient or as
`sum_k V(row,k)*conj(V(column,k))`. Forward access uses that value; adjoint
access uses `conj(projector_element(column,row))`. Return
`coefficients.identity * I + coefficients.projector * accessed_P`, giving the
phase/reflection formula or the exact conjugate transpose of its rounded stored
forward matrix. Form no Eigen matrix product or adjoint temporary.

Each scratch entry owns `content_generation`, `ready_generation`, and `ready`.
`refill_and_sync()` first decodes and finds the entry; reject exhausted
generation before mutation. Immediately before its first write it sets
`ready=false`, calls the sole pinned `invalidate_comp_unitary()` shim to write
unknown `-1`, and advances `content_generation`, thereby invalidating every
prior synchronized reference. It then overwrites every
entry and synchronizes. A write or sync failure leaves `ready=false`. Only after
successful sync does it set `ready_generation=content_generation`, set
`ready=true`, and return `SynchronizedScratchRef` carrying stable identities and
that generation. Generation never wraps; Task 14's synchronous consumer checks
ready plus both identity/value pairs before marking/applying.

Refill performs no create, destroy, reserve, resize, or allocation. Missing
arity or a coordinate result is typed `plan_inconsistent`. Task 14 supplies a
zeroed `ScratchUseStats` per execution. Increment `refills` only after every
write succeeds and `syncs` only after sync succeeds. A later attempt overwrites
every entry, including after a partial failed fill. Never count refill/sync as
persistent native compilation.

**Coordinate workspace and emitter interface:**

```cpp
struct CoordinateWorkspaceStats final {
  std::size_t control_capacity{};
  std::size_t state_capacity{};
  std::size_t capacity_bytes{};
  auto operator==(CoordinateWorkspaceStats const&) const -> bool = default;
};

class CoordinateWorkspace final {
 public:
  [[nodiscard]] static auto prepare(ScratchPlan const&)
      -> std::expected<CoordinateWorkspace, ScratchIssue>;
  [[nodiscard]] auto stats() const noexcept -> CoordinateWorkspaceStats;

  CoordinateWorkspace(CoordinateWorkspace&&) noexcept;
  CoordinateWorkspace(CoordinateWorkspace const&) = delete;
  auto operator=(CoordinateWorkspace&&) -> CoordinateWorkspace& = delete;
  auto operator=(CoordinateWorkspace const&)
      -> CoordinateWorkspace& = delete;
};

namespace testing {

[[nodiscard]] auto prepare_coordinate_workspace(
    ScratchPlan const&, ScratchLimits const&)
    -> std::expected<CoordinateWorkspace, ScratchIssue>;

}  // namespace testing

[[nodiscard]] auto make_diag1(qcomp zero, qcomp one) noexcept -> DiagMatr1;

struct CoordinateStep final {
  DiagMatr1 matrix{};
  int pivot{};
  std::span<int> controls;
  std::span<int> states;
};

template<class Sink>
concept CoordinateSink = requires(Sink& sink, CoordinateStep const& step) {
  { sink(step) } -> std::same_as<std::expected<void, NativeError>>;
};

template<CoordinateSink Sink>
[[nodiscard]] auto emit_coordinate(
    DecodedCoordinateProjector const&, CoordinateWorkspace&, Sink&&)
    -> std::expected<void, ScratchError>;
```

Prepare two `int` buffers once, for controls and states, with logical size
exactly the plan's maximum `outer_controls + arity - 1`. Check both
`max_size()` values and each requested byte count against its distinct limit,
then check their sum. Production `prepare()` and
`testing::prepare_coordinate_workspace()` then use the same private path to
resize both, record their actual capacities, and check them against
their distinct per-vector actual byte limits followed by
`max_actual_workspace_bytes` before Task 14 permits the first native create. Do
not assume allocator-selected capacities are equal. `capacity_bytes` is the checked
`(controls.capacity() + states.capacity()) * sizeof(int)` value. Warm emission
bounds against logical `size()`, never spare capacity, fills by index, and
never grows a vector. The workspace is non-copyable, nothrow move-constructible,
and not move-assignable.

The shared decoder validates all slices, nonzero arity, `2^q` coordinate
dimension, unique/in-range basis indices, and every `Qubit`/count to `int`.
Before the first sink, the emitter additionally checks the decoded combined
count against workspace logical size. Set pivot to `targets[0]`, corresponding to
basis bit zero. Put original outer controls/states first and unchanged; append
`targets[1:]` in original order with basis bits `1..q-1`. A callback carries
the inline `DiagMatr1`, pivot, and aligned spans synchronously. The spans are
mutable only to match pinned QuEST 4.3's `int*` parameters; sinks must not
modify or retain them, and the real adapter passes them without a cast.

Construct every inline diagonal through `make_diag1()`. It sets
`numQubits=1`, `numElems=2`, and the two requested `elems`; neither QuEST
metadata field may remain zero-initialized or be inferred by the Task 14 sink.
Preparation validation uses this same helper. `DiagMatr1` is an inline value,
not an owned native matrix, and requires no create, sync, or destroy. The step's
matrix, pivot, and spans are callback-lifetime metadata and add no persistent
vector capacity.

Emit baseline `diag(values.baseline,values.baseline)` under original controls.
Then, in stored basis-index order, emit relative
`diag(values.relative,1)` for bit zero `0`, or
`diag(1,values.relative)` for bit zero `1`, under outer plus coordinate
controls. Direct phase values are the decoder's stored forward exponentials;
adjoint values are their exact conjugates. Reflection uses exact baseline and
relative value `-1`. Arity one has no coordinate-derived controls. Empty and complete
coordinate sets are valid. When the callback receives empty controls, Task 14
uses `applyDiagMatr1`; otherwise it uses the pointer/count
`applyMultiStateControlledDiagMatr1`.

The sink returns `std::expected<void, NativeError>`. Short-circuit on its first
error and never emit a later step. The Task 14 worker likewise stops before any
later step or instruction; no rollback is promised on the fake-only failure
path.

During Task 14 preparation, validate each isometry/dense generated operator
against the captured QuEST predicate through `structured_element()` itself,
without filling scratch or materializing Eigen storage. Validate coordinate
baseline/relative values through the same pure diagonal-value helpers used by
the emitter. No validation increments `ScratchUseStats`.

- [ ] Add RED static contract tests for the exact enums, fields, variants,
      decoded projector records, stats, pool/workspace non-copyability, nothrow
      move construction, deleted move assignment, callback result, and
      QuEST/fake API instantiations.
- [ ] Add RED planner tests with repeated/mixed coordinate, isometry, and dense
      projectors. Assert structured-only sorted/deduplicated arities and exact
      maximum coordinate-control capacity.
- [ ] Corrupt each lowered slice and scalar shape; the first and nested payload
      variants; the outer and nested handle nullness; nested pointer identity;
      isometry and dense-projector row counts; zero arity; coordinate
      dimension; basis index; and duplicate basis entry. Assert the exact first
      typed tuple, that `structured_element()` is never invoked after decoder
      failure, and that no fake-native attempt occurs.
- [ ] Through `testing::ScratchLimits`, test exact and one-past `INT_MAX`,
      `2^q`, `4^q`, element-byte, resident-byte, entry-vector,
      coordinate-count, control-vector, and state-vector boundaries. Include
      `numeric_limits<size_t>::digits` and injected native/dimension/element
      exponent boundaries; assert no premature shift, dereference, or row read
      and the stated precedence/evidence without production-scale allocations.
- [ ] Supply empty, canonical, duplicate, descending, zero-arity, and
      capacity-invalid `ScratchPlan` values directly to both factories. Through
      the production and injected factory overloads, require requested-limit
      rejection before reserve/resize, actual entry-capacity rejection after
      reserve but before native create, and actual workspace-capacity rejection
      after resize. Prove no factory silently canonicalizes input and both
      overloads expose the same successful capacity statistics and create
      order.
- [ ] Prepare repeated same-arity phase/reflection requests and require one
      scratch. Prepare mixed arities and verify exact logical qcomp resident and
      largest bytes plus actual entry-vector capacity bytes; with every lower
      arity present, resident remains below `4/3` of largest.
- [ ] Inject create failure at every scratch allocation and require exact
      cleanup. Verify successful pool destruction pops owner IDs in descending
      storage order and moved-from destruction is empty.
- [ ] Compare `structured_element()` and real/fake scratch contents for complex
      asymmetric isometries and dense projectors against direct phase and
      reflection references in forward and adjoint orientation. Exercise it
      only with a decoded view from the same live program and every valid
      `row,column < dimension`; its interface must offer no raw unchecked
      projector request. Because the decoded structured type retains no raw
      phase or orientation, assert the generator consumes its stored affine
      coefficients; prove preparation validation reads the same
      coefficients/access orientation/generator and allocates no Eigen result.
      Use a deliberately non-Hermitian rounded dense projector and prove the
      adjoint phase and reflection scratch matrices equal the exact conjugate
      transpose of the stored forward generated matrices, entry by entry.
- [ ] Sweep every write and sync failure. Assert staged cumulative counters,
      readiness and content generation invalidated before the first attempted
      write, no returned reference/ready generation before sync success, no
      native create/destroy on refill, and a later successful refill overwrites
      every poisoned entry and publishes one new ready generation.
- [ ] Record coordinate steps for asymmetric target order and mixed state-zero/
      state-one outer controls. Assert pivot `targets[0]`, outer controls first,
      target bits `1..`, exact baseline/relative diagonals, `DiagMatr1`
      `numQubits=1`/`numElems=2` metadata, and forward/adjoint phase sign.
- [ ] Force allocator capacity observations through the real production and
      injected workspace factory paths. Assert separate actual control/state
      capacities, independently reachable per-vector requested/actual-byte
      failures even when the allocator chooses equal capacities, their checked actual
      capacity-byte sum, and warm admission bounded by logical sizes rather
      than spare capacity.
- [ ] Cover no outer controls, arity one, empty coordinate set, complete
      coordinate set, reflection, and a failing sink at every emitted ordinal.
      Require uncontrolled dispatch eligibility for empty spans and no sink
      call after the first error.
- [ ] With the QuEST-aware runner active, refill one real `CompMatr`, inspect
      every CPU element, and exercise coordinate steps against a live register.
      Destroy all native owners before test exit.
- [ ] Implement only after focused tests are red. Add exactly one filtered
      Catch discovery with `TEST_SPEC "[scratch]"` and prefix
      `unittests.quest_executor.scratch.`; retain lowering, resources, and cache
      filters and add no unfiltered duplicate discovery.

```bash
cmake --build out/build/clion-clang-debug \
  --target unit_tests_quest_executor --parallel 4
./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_quest_executor \
  "[scratch]"
ctest --test-dir out/build/clion-clang-debug --output-on-failure \
  -R '^unittests\.quest_executor\.scratch\.'
ctest --test-dir out/build/clion-clang-debug --output-on-failure \
  -R '^unittests\.quest_executor\.(lowering|resources|cache)\.'
ctest --test-dir out/build/clion-clang-debug -N \
  -R '^unittests\.quest_executor\.(lowering|resources|cache|scratch)\.'
git diff --check
```

Require every focused case to appear exactly once in the CTest listing. Run
the changed-file formatter/checker and confirm neither Task 13 production file
entered an installed/public header set.

- [ ] Commit.

```text
feat(executor): prepare bounded structured scratch pools
```

### Task 14: Implement cold and prepared execution with explicit failure guarantees

**Files:**
- Create: `src/qsvt_tools/include/backend/quest_executor.hpp`
- Create: `src/qsvt_tools/src/backend/quest/executor.cpp`
- Create: `src/qsvt_tools/src/backend/quest/detail/apply_instruction.hpp`
- Create: `src/qsvt_tools/src/backend/quest/detail/application_traits.hpp`
- Create: `src/qsvt_tools/src/backend/quest/detail/instruction_validation.hpp`
- Create: `src/qsvt_tools/src/backend/quest/detail/numerical_proof.hpp`
- Create: `src/qsvt_tools/src/backend/quest/detail/unitary_certificate.hpp`
- Create: `src/qsvt_tools/src/backend/quest/numerical_proof.cpp`
- Create: `src/qsvt_tools/src/backend/quest/unitary_certificate.cpp`
- Create: `src/qsvt_tools/src/circuit/numeric_environment.hpp`
- Create: `src/qsvt_tools/src/circuit/numeric_environment.cpp`
- Create: `src/qsvt_tools/src/circuit/numeric_bounds.hpp`
- Create: `src/qsvt_tools/src/circuit/numeric_bounds.cpp`
- Create: `test/qsvt_tools/circuit_numeric_environment_tests.cpp`
- Create: `test/qsvt_tools/quest_executor_api_tests.cpp`
- Create: `test/qsvt_tools/quest_executor_execution_tests.cpp`
- Create: `test/qsvt_tools/quest_executor_numerical_tests.cpp`
- Create: `test/qsvt_tools/quest_executor_stats_tests.cpp`
- Create: `test/qsvt_tools/quest_executor_validation_tests.cpp`
- Create: `test/qsvt_tools/quest_executor_public_header_test.cpp`
- Modify: `cmake/CheckQuEST43Api.cmake`
- Create: `cmake/CheckQuESTUnitaryFlagWrites.cmake`
- Modify: `src/qsvt_tools/include/circuit/circuit.hpp`
- Modify: `src/qsvt_tools/include/circuit/errors.hpp`
- Modify: `src/qsvt_tools/include/circuit/payloads.hpp`
- Modify: `src/qsvt_tools/src/circuit/circuit_access.hpp`
- Modify: `src/qsvt_tools/src/circuit/factories.cpp`
- Modify: `src/qsvt_tools/src/circuit/payloads.cpp`
- Modify: `src/qsvt_tools/src/backend/quest/detail/lowering.hpp`
- Modify: `src/qsvt_tools/src/backend/quest/detail/native_api.hpp`
- Modify: `src/qsvt_tools/src/backend/quest/detail/native_cache.hpp`
- Modify: `src/qsvt_tools/src/backend/quest/detail/structured_scratch.hpp`
- Modify: `src/qsvt_tools/src/backend/quest/lowering.cpp`
- Modify: `src/qsvt_tools/src/backend/quest/native_api.cpp`
- Modify: `src/qsvt_tools/src/backend/quest/native_cache.cpp`
- Modify: `src/qsvt_tools/src/backend/quest/structured_scratch.cpp`
- Modify: `test/qsvt_tools/circuit_payload_tests.cpp`
- Modify: `test/qsvt_tools/quest_executor_cache_tests.cpp`
- Modify: `test/qsvt_tools/quest_executor_lowering_tests.cpp`
- Modify: `test/qsvt_tools/quest_executor_scratch_tests.cpp`
- Modify: `src/qsvt_tools/CMakeLists.txt`
- Modify: `test/qsvt_tools/CMakeLists.txt`

Task 14 is the first slice which installs the executor header, publishes
`qsvt_quest_executor` with `EXPORT_NAME executor` and the
`quest_qsvt::quest_executor` alias, and exposes `prepare()`/`execute()`. Every
declared public method is fully defined in this task; there is no staged
`not_implemented` result. The executor header includes `<quest.h>` because it
names `Qureg`, so `qsvt_quest_executor` links `QuEST::QuEST` as a `PUBLIC`
dependency. Publish the executor header in an installable `FILE_SET HEADERS`
now; Task 23 adds the final repository-wide install/export command. Add a
genuinely public-only compile/link executable which sees only the alias target,
not the source-private include directory.

Add the installed backend-neutral `circuit::SemanticCircuitViewV1` to
`circuit/circuit.hpp`. It owns `shared_ptr<void const>`, has no default/public
raw-pointer constructor or unwrapping member, is nothrow copy/move safe, and is
created only by inline `semantic_view_v1(Circuit<Caps> const&)`. Its explicit
move operations copy the shared handle so source and destination both remain
valid, including self-move. A
source-private backend-neutral `SemanticCircuitViewAccessV1` friend recovers
`FrozenGraph const&`; no QuEST type/friend enters `Circuit`. The executor's
inline public templates create this opaque owning view and forward it to
non-template erased workers. Change Task 10 lowering to consume the semantic
view through that accessor rather than `CircuitAccess` or a raw borrow. Remove
the redundant Task 10 macro gate roster: generic `lowering_traits<Gate>` derives
the ordinal from `gates::gate_registry`, which remains the only gate list.

`PreparedCircuit::Impl` owns Task 10's immutable `LoweredProgram`, a finalized
`std::vector<NativeResourceRef>` binding table, Task 12's native cache, Task
13's coordinate workspace and structured scratch pool, captured validation
epsilon and numerical fingerprint, and pre-sized source-private execution
buffers. Its non-owning activity value is:

```cpp
struct PreparationActivity final {
  std::size_t storage_blocks{};
  std::size_t native_matrix_compilations{};
};
```

It never stores the validation capability described below.

Add these exact source-private validation values beside lowering:

```cpp
enum class InstructionField : std::uint8_t {
  ordinal, targets, controls, scalars, payloads, qubit, control_state,
  overlap, matrix_dimension, pauli_mask, coefficient,
};

enum class InstructionIssueCode : std::uint8_t { invalid, size_overflow };

struct InstructionIssue final {
  InstructionIssueCode code{};
  InstructionField field{};
  std::size_t instruction_index{};
  std::array<std::uint64_t, 4> context{};
  std::uint8_t context_size{};
};

enum class PayloadIssueCode : std::uint8_t {
  null_handle,
  numeric_environment_mismatch,
};

struct PayloadIssue final {
  PayloadIssueCode code{};
  std::size_t payload_index{};
  std::size_t alternative{};
  auto operator==(PayloadIssue const&) const -> bool = default;
};

using ProgramIssue = std::variant<InstructionIssue, PayloadIssue>;

struct InstructionView final {
  std::size_t instruction_index{};
  std::reference_wrapper<LoweredInstruction const> instruction;
  std::span<circuit::Qubit const> targets;
  std::span<circuit::Control const> controls;
  std::span<double const> scalars;
  std::span<PreparedPayloadHandle const> payloads;
};

struct NativeRequest final {
  NativeRepresentation representation{};
  PayloadIdentity identity{};
};

using NativeCachePlanError = std::variant<NativeCacheIssue, PayloadIssue>;
using NativeCacheError =
    std::variant<NativeError, NativeCacheIssue, PayloadIssue>;

struct NumericEnvironmentFingerprint;

class ValidatedLoweredProgram final {
 public:
  ValidatedLoweredProgram(ValidatedLoweredProgram const&) = delete;
  ValidatedLoweredProgram(ValidatedLoweredProgram&&) noexcept = default;
  auto operator=(ValidatedLoweredProgram const&)
      -> ValidatedLoweredProgram& = delete;
  auto operator=(ValidatedLoweredProgram&&)
      -> ValidatedLoweredProgram& = delete;
  [[nodiscard]] auto program() const noexcept -> LoweredProgram const&;

 private:
  explicit ValidatedLoweredProgram(LoweredProgram const&) noexcept;
  LoweredProgram const* program_{};
  friend auto validate_lowered_program(
      LoweredProgram const&, NumericEnvironmentFingerprint const&)
      -> std::expected<ValidatedLoweredProgram, ProgramIssue>;
};

[[nodiscard]] auto checked_instruction(
    LoweredProgram const&, std::size_t instruction_index) noexcept
    -> std::expected<InstructionView, InstructionIssue>;
[[nodiscard]] auto classify_native_request(
    PreparedPayloadHandle const&, std::size_t payload_index) noexcept
    -> std::expected<std::optional<NativeRequest>, PayloadIssue>;
[[nodiscard]] auto validate_lowered_program(
    LoweredProgram const&, NumericEnvironmentFingerprint const&)
    -> std::expected<ValidatedLoweredProgram, ProgramIssue>;
[[nodiscard]] auto plan_native_cache(ValidatedLoweredProgram const&) noexcept
    -> std::expected<NativeCachePlan, NativeCachePlanError>;
[[nodiscard]] auto plan_structured_scratch(
    ValidatedLoweredProgram const&)
    -> std::expected<ScratchPlan, ScratchIssue>;
[[nodiscard]] auto prepare_instruction(
    ValidatedLoweredProgram const&, std::size_t instruction_index,
    PreparationContext&)
    -> std::expected<PreparedInstruction, InstructionIssue>;
```

`checked_instruction()` is the sole source-private checked slice accessor. It
validates instruction index, ordinal, and target/control/scalar/payload slices
in that order before subspan, including checked `offset+count` and
`count<=INT_MAX`. A registry-generated trait then validates exact
target/scalar/payload shapes, finite scalars, qubit/count narrowing, target
uniqueness, duplicate/conflicting controls, target/control overlap, payload
alternative/identity and numerical fingerprint, dimensions, and Pauli mask.
The exact per-instruction precedence is: checked slices; trait operand shape;
finite scalars; qubit/count narrowing and register range; target uniqueness;
control uniqueness/conflict; target/control disjointness; payload
nonnull/type/shape; Pauli mask range; and payload-fingerprint compatibility.
Projector work delegates to `decode_projector()`: `plan_inconsistent` becomes
an `InstructionIssueCode::invalid` issue, while `size_overflow` becomes an
`InstructionIssueCode::size_overflow` issue, preserving the logical
instruction plus typed field/context evidence.

`validate_lowered_program()` is the only pass which calls the checked slice and
trait validators and receives the captured fingerprint explicitly. After
instructions in logical order, it scans the complete payload bank in ascending
index order so an unreferenced null handle or numerical-fingerprint mismatch
fails before planning. A referenced null or mismatch retains the earlier
instruction issue and logical index; the mismatch uses
`InstructionField::coefficient`. Only then does it return the move-only, nonforgeable,
non-owning `ValidatedLoweredProgram`. Create the token only after its
`LoweredProgram` has its final address, pass it synchronously by const
reference, never store it, and destroy it before the program; moving or
destroying the program while a token exists is a source-private precondition
guarded by assertions. Both pure planners accept only that capability and run
exactly once. Later metadata construction consumes validated views and does not
repeat general slicing or classification.

The allocation-free `classify_native_request()` is shared by validation, Task
12 planning, cache compilation/binding, and instruction preparation. Only
nonnull unitary and diagonal alternatives return a request; orientation is
added from the checked instruction. Remove Task 12's independent classifier.
Preparation and warm execution may revisit projector instructions only through
Task 13's shared `decode_projector()`; no Task 14 path duplicates projector
classification, payload identity, dimension, or evidence rules.

Add this typed storage evidence:

```cpp
enum class PreparedStorageBank : std::uint8_t {
  bindings, metadata, targets, controls, states,
  structural_controls, structural_states,
};

enum class PreparedStorageLimit : std::uint8_t { elements, bytes };

struct PreparedStorageIssue final {
  PreparedStorageBank bank{};
  PreparedStorageLimit limit{};
  std::size_t requested{};
  std::size_t element_size{};
  std::size_t capacity{};
};
```

Before any Task 14 vector resize, validate the seven banks in exactly that order; for each,
check requested elements against the actual vector's `max_size()`, then checked
`requested*sizeof(value_type)` against its production byte limit. An injected
`PreparedStorageLimits` varies those same limits. Only after every check passes
resize all seven vectors in that order and observe final capacities. Map failure
to public `size_overflow`; never use `length_error` as core control flow.
Ordinary `std::bad_alloc` follows the existing untranslated project policy.

Build a final `PreparedInstruction` table indexed by logical instruction and a
final `NativeResourceRef` table indexed by payload.
Warm execution consumes these results directly: no slice rescan, native-kind
inference, or duplicate count/classification logic. Re-decoding projectors is
allowed only through Task 13's shared decoder because refill/emission needs its
stored coefficients and coordinate basis.

Use an incomplete primary `application_traits<Gate>`. Each specialization
provides exact operand shape, preparation, and application. Generate both
checked-preparation and warm-application function tables directly from
`gates::gate_registry`; `static_assert` complete/unique coverage. There is no
manual application gate roster. Pin the compile-time contract exactly:

```cpp
template<class Gate>
struct application_traits;  // deliberately incomplete

template<class Gate>
concept CompleteApplicationTraits = gates::UnitaryGate<Gate> && requires(
    InstructionView const& view,
    PreparationContext& preparation,
    ApplicationContext& application,
    PreparedInstruction const& prepared) {
  { application_traits<Gate>::shape } -> std::convertible_to<OperandShape>;
  { application_traits<Gate>::prepare(view, preparation, prepared) }
      -> std::same_as<std::expected<void, InstructionIssue>>;
  { application_traits<Gate>::apply(application, prepared) }
      -> std::same_as<std::expected<void, ApplicationFailure>>;
};

inline constexpr auto application_dispatch =
    make_application_dispatch(gates::gate_registry{});
static_assert(complete_application_traits(gates::gate_registry{}));
```

Introduce the source-private
`NativeExecutionApi`: real and fake adapters accept allocation-free
`NativeCall` variants containing only primitive/scalars, initialized inline
matrix, prebuilt `PauliStr`, native references/immutable proof, and synchronous
mutable spans, and return `expected<void,NativeError>`. Wrap a fake failure as
`ApplicationFailure{native, instruction_index}` and stop immediately. All
operand spans are mutable only for QuEST's `int*` ABI; neither adapter may
modify or retain them. Trait application accepts `PreparedInstruction const&`.
The real
adapter returns success after QuEST's `void` call or QuEST terminates; an
`operation_failed` result is never mapped to a public recoverable code.
Task 10's typed `LoweringError` variant is mapped explicitly to the final public
preparation taxonomy at this boundary. An invalid `InstructionIssue` maps to
`lowering_failed` with its instruction index, except that the
`InstructionField::coefficient` issue emitted solely for a referenced
numerical-fingerprint mismatch maps to `quest_validation_incompatible` with
that index. Its size-overflow alternative maps to `size_overflow` with the same
index. An unreferenced-null `PayloadIssue` maps to `lowering_failed` without an
instruction index and with fixed typed payload-index/alternative detail; an
unreferenced `numeric_environment_mismatch` maps to
`quest_validation_incompatible` without an instruction index and with the same
payload evidence. Referenced payload failures were already wrapped as
instruction issues. Task 12 cache `size_overflow` maps to
public `size_overflow`; the production-unreachable `plan_exhausted` maps
defensively to `lowering_failed` with fixed internal-cache-plan detail rendered
from its typed bank/current/append/capacity fields. It is never presented as an
input-size failure. A defensive cache `PayloadIssue` retains the same typed
mapping. Task 13 scratch `size_overflow` likewise maps to public
`size_overflow`; `plan_inconsistent` maps to `lowering_failed` with fixed
internal-scratch-plan detail rendered from its typed
field/arity/current/append/capacity values. Nested
`NativeErrorCode::environment_inactive` maps to the existing public environment
error. `operation_failed` remains only on the source-private injected-adapter
worker result; `QuestNativeApi` never returns it, it has no public error-code
counterpart, and the public real-QuEST taxonomy never advertises it as
recoverable. Use `std::visit`/enum switches over traversal, operand-bank,
cache-issue, and scratch-issue fields and format public detail from those
values; never parse a private error string.
Semantic/cycle/shift/range/conflict/overlap traversal failures map to
`lowering_failed`; traversal `instruction_overflow` and `OperandBankOverflow`
map to `size_overflow`. Preserve the optional logical instruction and format the
static gate/context or strong bank/current-size/append-count fields directly.

Document here that the executor borrows the already-active QuEST environment,
never initializes/finalizes it, never changes the process-global error handler
or validation configuration, and owns no hidden thread-local state. The caller
externally synchronizes preparation, execution, owner movement, destruction,
finalization, validation changes, and error-handler changes; every prepared
object is destroyed before finalization and the source `Circuit` remains
immutable and concurrently readable.

The source-private warm buffers are fixed records, not ad hoc local vectors:

```cpp
struct ExecutionBuffers final {
  std::vector<int> targets;
  std::vector<int> controls;
  std::vector<int> states;
  std::vector<int> structural_controls;
  std::vector<int> structural_states;
};
```

The structural pair is a max-sized reusable workspace for controlled
`MultiQubitPhaseFlip/Shift`; it is separate from Task 13's coordinate workspace.

`PreparedCircuit::Impl` is allocated at its final address. In declaration order
it places stable `QuestNativeApi`/`QuestExecutionApi` first, its
`LoweredProgram` with strong payload handles next, then the binding table,
`vector<PreparedInstruction>`, `ExecutionBuffers`, and declaration-ordered
`optional<NativeMatrixCache<QuestNativeApi>>`,
`optional<CoordinateWorkspace>`, and
`optional<StructuredScratchPool<QuestNativeApi>>`. Engage the nondefault/
nonassignable optionals by exactly one nothrow publication move from each
atomic factory result. Owners bind the already-final API, not a temporary
aggregate or entry address. Snapshot final vector pointers/capacities only
after emplacement, and never assign or move an aggregate thereafter. Captured
scalar configuration and statistics contain no native owner
and do not alter this lifetime relation.
It builds all resources against that exact stable-address API object. Reverse
member destruction releases scratch owners, workspace storage, cache owners,
execution buffers, and bindings before the lowered payload handles, and
releases those handles before the API object, so pointer-derived cache keys
cannot dangle. Preparation never
constructs owners against a temporary/local API and then moves that API into
the implementation. Moving `PreparedCircuit` moves only its
`std::unique_ptr<Impl>`, so the API address, payload lifetimes, cache keys, and
owner bindings remain unchanged.

Moving `PreparedCircuit` moves only `unique_ptr<Impl>`. Specify moved-from
behavior: `valid()==false`, `stats()` returns a value-initialized value,
`required_qubits()` returns `nullopt`, and `execute()` returns
`invalid_prepared_circuit` without reading or mutating the register. Return
stats by value; never return a reference through a nullable implementation.

Use this preparation transaction order:

1. require the QuEST environment active, capture a supported
   `NumericEnvironmentFingerprint`, read the validation epsilon, and reject an
   unsupported fingerprint or negative/nonfinite epsilon;
2. lower the owning semantic view into a `LoweredProgram` at its final address;
3. validate `required_qubits<=INT_MAX`, every logical instruction, the complete
   payload bank, and every payload-evidence fingerprint exactly once, then
   obtain `ValidatedLoweredProgram`;
4. run `plan_native_cache(validated)` and
   `plan_structured_scratch(validated)` exactly once each;
5. validate all seven Task 14 backing requests, resize/publish the final
   binding, metadata, and execution buffers, and construct the reserve-only
   cache plus coordinate workspace without creating a native handle;
6. materialize the selected-orientation inline matrices, projector
   coefficients, `PauliStr` values, immutable application profiles, bindings,
   and prepared metadata into their final slots;
7. prove the exact materialized coefficient bits and immutable payload evidence
   against the captured QuEST validation epsilon without filling or syncing
   scratch; and
8. compile/fill/synchronize/publish cache owners and invoke Task 13's one atomic
   scratch-pool factory, whose entry vector is final before its first create.

The validation capability exists only across steps 3-7 and is destroyed before
the final `LoweredProgram`. Any failure destroys private transaction state and
publishes no `PreparedCircuit`, native handle, storage-block counter, or target
mutation. The seven Task 14 vector banks are checked in enum order before any
resize; the binding table has exactly `lowered.payloads.size()` entries and the
metadata table exactly the instruction count before the first native create.
All later assignment is by index without `push_back()` or resize.

The cache, binding and prepared-instruction tables, all five execution buffers,
and coordinate workspace
have final capacity before the first scratch native create. The scratch factory
finalizes and snapshots its own entry vector before that create; there is no
split reserve/create API. Cache publication stays within its already-reserved
owner and lookup tables. Tests capture `.data()`, `.size()`, and `.capacity()` for each
binding/execution/cache/workspace/scratch vector at that finalization point and
require them to remain unchanged after preparation and repeated warm execution;
`nullptr` is accepted for a zero-capacity vector. The binding table already has
exactly `lowered.payloads.size()` entries and the metadata table exactly the
instruction count before any native create. A failure
destroys any already-created owners in documented reverse order and publishes
no `PreparedCircuit`.

Bind all gate applications explicitly according to this exhaustive trait
table. Let `c=cos(theta)` and `s=sin(theta)` for `GQSVTRotation`:

```text
U = [[exp(i*(phi+lambda))*c, exp(i*phi)*s],
     [exp(i*lambda)*s,       -c]]
U^dagger = conjugate_transpose(U).
```

| Gate family | Prepared representation and pinned QuEST call |
|---|---|
| Pauli X/Y/Z, Phase S, Swap | matching exact/bespoke uncontrolled or arbitrary-state-controlled primitive; self-adjoint gates reuse their semantics |
| Hadamard | one project-owned `CompMatr1` from exact hexadecimal `0x1.6a09e667f3bcdp-1`; adjoint reuses those bits |
| T | one selected-orientation project-owned `DiagMatr1{1,(1+i)/sqrt(2)}` using that same hexadecimal constant; adjoint is stored conjugation |
| RotateX/RotateY/RotateZ/AxisRotation | one selected-orientation project-owned `CompMatr1` or `DiagMatr1` materialized from the requested rounded values |
| SqrtSwap | one selected-orientation project-owned exact-half `CompMatr2` |
| GQSVTRotation | one selected-orientation project-owned `CompMatr1` exactly as above |
| PhaseGadget | matching multi-state primitive with signed angle |
| PauliString/PauliGadget | matching multi-state primitive with prebuilt `PauliStr`; gadget angle is signed |
| DenseUnitary/DiagonalUnitary | persistent cache binding selected by payload identity, representation, and orientation |
| MultiQubitPhaseFlip/Shift | one selected-orientation structural `DiagMatr1` prepared below |
| coordinate projector | Task 13 inline-diagonal emitter |
| structured projector | Task 13 refill/sync followed immediately by certified dense apply |

All inline `CompMatr1`, `CompMatr2`, and `DiagMatr1` values live in
`PreparedInstruction`. One pure preparation constructor computes the selected
orientation once; proof and application borrow that same object. Do not store
both forward and adjoint values, call trigonometric/exponential functions on
the warm path, or certify an ideal symbolic gate in place of its applied bits.
Named primitives remain only where exact coefficients or bespoke semantics
need no hidden inexact-matrix certificate. These fixed one-/two-qubit values
are O(d) inline metadata, not Eigen payloads or native-cache entries, so unique
dense-oracle storage remains degree-independent.

Every structural control, including a single or zero-state control, uses the
multi-state form; empty controls use the uncontrolled form. The distributed
preflight profile is also a trait field, not inferred later: dense mixing is
GQSVTRotation, X, Y, H, RotateX, RotateY, AxisRotation, both SqrtSwap
orientations, DenseUnitary, and structured-projector `CompMatr`; Z, S/T,
RotateZ, multi-qubit phase, cached diagonal, and coordinate projectors are
diagonal. Swap, PhaseGadget, PauliString, PauliGadget, and other named bespoke
paths do not receive the generic dense node-local bound.

Prebuild every `PauliStr` exactly once after proving its explicit target count
and every target index fit QuEST's two-mask representation, whose limit is
`sizeof(PAULI_MASK_TYPE)*CHAR_BIT` (64 in the pinned build). Always call
`getPauliStr(word.c_str(), shifted_targets.data(), count)`; never use the
string-only overload, which reverses the word onto low qubits. The classifier
also checks the derived `outer_controls + targets - 1` count and every resulting
`int` slice before filling the structural phase workspace.

Pinned QuEST has no controlled multi-qubit phase-flip/shift API. For both,
choose `pivot=targets[0]`; fill the structural workspace with original controls
and their states followed by `targets[1:]` with state one. Apply initialized
`DiagMatr1{1,-1}` for flip or the selected-orientation
`DiagMatr1{1,exp(i*theta)}` prepared once for shift. Preparation chooses
`theta=angle` forward or `-angle` adjoint and retains only that value; warm
execution performs no exponential or conjugation. Empty combined controls call
`applyDiagMatr1`; otherwise call `applyMultiStateControlledDiagMatr1`. Do not
call the uncontrolled multi-qubit primitive when an outer control exists. Use
Task 14's mutable structural-control/state spans directly—no `const_cast`—and
never let the real or fake adapter retain or mutate them. Coordinate projectors
instead use Task 13's mutable coordinate-control/state spans with the same
empty versus multi-state inline-diagonal dispatch. Structured projectors
refill/sync, prove that exact decoded instruction, and enter the synchronous
certificate-and-dense-apply scope; no certificate escapes into prepared
metadata.

Define public function templates inline as thin forwarding adapters to
non-template erased workers so downstream capability instantiations have
complete linkage without exposing implementation storage.

**Public interface and accounting:**

```cpp
namespace qsvt_tools::backend::quest {

enum class PrepareErrorCode : std::uint8_t {
  environment_inactive,
  lowering_failed,
  size_overflow,
  quest_validation_incompatible,
};

struct PrepareError final {
  PrepareErrorCode code{};
  std::optional<std::size_t> instruction_index{};
  std::string detail;
};

enum class ExecutionErrorCode : std::uint8_t {
  invalid_prepared_circuit,
  environment_inactive,
  invalid_qureg,
  insufficient_qubits,
  distributed_matrix_too_large,
  numeric_environment_changed,
  validation_epsilon_changed,
  preparation_failed,
};

enum class QuregScalarInvariant : std::uint8_t {
  nonpositive_num_qubits,
  invalid_density_flag,
  amplitude_exponent_overflow,
  amplitude_count_mismatch,
};

struct ExecutionError final {
  ExecutionErrorCode code{};
  std::optional<std::size_t> instruction_index{};
  std::optional<QuregScalarInvariant> qureg_invariant{};
  std::optional<PrepareError> preparation_cause{};
  std::string detail;
};

struct ExecutionStats final {
  std::size_t instructions_applied{};
  std::size_t preparation_storage_blocks{};
  std::size_t application_storage_blocks{};
  std::size_t native_matrix_compilations{};
  std::size_t scratch_refills{};
  std::size_t scratch_syncs{};
};

struct PreparedHostCapacityBytes final {
  std::size_t implementation_object_bytes{};
  std::size_t lowered_program_capacity_bytes{};
  std::size_t native_binding_capacity_bytes{};
  std::size_t application_metadata_capacity_bytes{};
  std::size_t execution_workspace_capacity_bytes{};
  std::size_t native_cache_owner_capacity_bytes{};
  std::size_t native_cache_lookup_capacity_bytes{};
  std::size_t scratch_entry_capacity_bytes{};
  std::size_t coordinate_workspace_capacity_bytes{};
};

struct PreparedCircuitStats final {
  std::size_t instruction_count{};
  PreparedHostCapacityBytes host_capacity_bytes{};
  std::size_t native_matrix_compilations{};
  std::size_t native_matrix_cache_hits{};
  std::size_t native_host_element_bytes{};
  std::optional<std::size_t> modeled_native_device_element_bytes{};
  std::size_t peak_native_host_element_bytes{};
  std::optional<std::size_t> peak_modeled_native_device_element_bytes{};
  std::size_t structured_scratch_matrices{};
  std::size_t resident_scratch_element_bytes{};
  std::size_t largest_scratch_element_bytes{};
  std::size_t live_native_handles{};
  std::size_t total_modeled_prepared_host_bytes{};
  bool host_model_arithmetic_complete{true};
  bool device_model_available{false};
  bool overflow{false};
};

class PreparedCircuit final {
 public:
  ~PreparedCircuit();
  PreparedCircuit(PreparedCircuit&&) noexcept;
  auto operator=(PreparedCircuit&&) noexcept -> PreparedCircuit&;
  PreparedCircuit(PreparedCircuit const&) = delete;
  auto operator=(PreparedCircuit const&) -> PreparedCircuit& = delete;

  [[nodiscard]] auto execute(Qureg&)
      -> std::expected<ExecutionStats, ExecutionError>;
  [[nodiscard]] auto valid() const noexcept -> bool;
  [[nodiscard]] auto stats() const noexcept -> PreparedCircuitStats;
  [[nodiscard]] auto required_qubits() const noexcept
      -> std::optional<std::uint32_t>;

 private:
  struct Impl;
  explicit PreparedCircuit(std::unique_ptr<Impl>);
  std::unique_ptr<Impl> impl_;
  friend class QuESTExecutor;
};

class QuESTExecutor final {
 public:
  template<circuit::CircuitCapabilities Caps>
  [[nodiscard]] auto execute(circuit::Circuit<Caps> const& circuit,
                             Qureg& target) const
      -> std::expected<ExecutionStats, ExecutionError> {
    return execute_erased(circuit::semantic_view_v1(circuit), target);
  }

  template<circuit::CircuitCapabilities Caps>
  [[nodiscard]] auto prepare(circuit::Circuit<Caps> const& circuit) const
      -> std::expected<PreparedCircuit, PrepareError> {
    return prepare_erased(circuit::semantic_view_v1(circuit));
  }

 private:
  [[nodiscard]] auto execute_erased(
      circuit::SemanticCircuitViewV1, Qureg&) const
      -> std::expected<ExecutionStats, ExecutionError>;
  [[nodiscard]] auto prepare_erased(
      circuit::SemanticCircuitViewV1) const
      -> std::expected<PreparedCircuit, PrepareError>;
};

}  // namespace qsvt_tools::backend::quest
```

`native_matrix_compilations` counts persistent cached payload compilation only.
A structured instruction's phase-dependent refill and `syncCompMatr()` are
reported by the separate execution counters. Every
`PreparedHostCapacityBytes` has one object-size field and eight
actual-capacity-based fields; all are disjoint:

- `implementation_object_bytes = sizeof(PreparedCircuit::Impl)`, including all member object
  shells but excluding the outer public `PreparedCircuit` handle;
- `lowered_program_capacity_bytes` is the checked sum of
  `capacity() * sizeof(value_type)` for `LoweredProgram::{instructions,
  targets, controls, scalars, payloads}`;
- `native_binding_capacity_bytes` is
  `bindings.capacity() * sizeof(NativeResourceRef)`;
- `application_metadata_capacity_bytes` is
  `prepared_instructions.capacity() * sizeof(PreparedInstruction)` and includes
  its inline optional Pauli/proof/profile records exactly once;
- `execution_workspace_capacity_bytes` is the checked sum of actual target,
  control, state, structural-control, and structural-state capacities times
  `sizeof(int)`;
- `native_cache_owner_capacity_bytes` is the checked sum of Task 12's actual
  dense-owner and diagonal-owner capacity-byte fields;
- `native_cache_lookup_capacity_bytes` is Task 12's separate actual lookup
  capacity-byte field;
- `scratch_entry_capacity_bytes` is Task 13's actual post-reserve entry-capacity bytes; and
- `coordinate_workspace_capacity_bytes` is Task 13's checked sum of the two actual post-resize
  `int` vector capacity-byte fields.

The host record has one implementation-object category and eight
actual-capacity categories; do not describe all nine as allocator capacities.
`total_modeled_prepared_host_bytes` is the checked sum of those nine host
categories, `native_host_element_bytes`, and
`resident_scratch_element_bytes`. Native and scratch element fields count
disjoint logical `qcomp` storage: the native field is persistent cache elements
only, while the scratch field is structured scratch only. Neither overlaps the
owner-entry capacity categories. Plans are temporary and destroyed before publication. The model
also excludes payload backing/control blocks, the outer `PreparedCircuit`
handle, QuEST row-pointer tables and heap flags, allocator headers/rounding,
state-vector storage, and measured RSS.

Arithmetic overflow saturates each affected field and the affected total, sets `overflow=true`, and
sets `host_model_arithmetic_complete=false` when a host category or the host
total is affected. Saturation of a non-host counter may set `overflow` without
changing host completeness. Unavailable device accounting likewise leaves host
completeness unchanged and is represented by `std::nullopt` plus
`device_model_available=false`.

Extend Task 12's `NativeMatrixCacheStats` implementation (not merely this
aggregate) with exact post-reserve
`dense_owner_capacity_bytes`, `diagonal_owner_capacity_bytes`, and
`lookup_capacity_bytes`. Compute from actual vector capacities with saturating
arithmetic; keep the three fields stable for the cache lifetime. Tests inject
each capacity arithmetic overflow and prove owner and lookup categories do not
overlap native logical element bytes.

`resident_scratch_element_bytes` and `largest_scratch_element_bytes` map
directly from Task 13's exact logical-qcomp fields. The temporary
`ScratchPlan` and `NativeCachePlan` vectors are gone before publication and are
not included. `structured_scratch_matrices` is the number of live arity-indexed
scratch matrices, not the number of allocator or native-create invocations.
`scratch_refills` and `scratch_syncs` map from one zero-initialized
`ScratchUseStats` per execution and therefore count only successful write and
sync stages. A write failure increments neither; a sync failure increments only
the refill. The instruction is counted as applied only after its final native
application succeeds.

`ExecutionStats::preparation_storage_blocks` counts one published block for the
final `PreparedCircuit::Impl` and one for each nonempty final executor-owned
vector backing: the five lowered-program banks; bindings; application metadata;
the five execution workspaces; dense-owner, diagonal-owner, and cache lookup
tables; scratch entries; and coordinate control/state workspaces. A zero
capacity contributes zero and nonzero capacity contributes one, regardless of
allocator history. Temporary plans, payload control blocks, QuEST-owned matrix
storage/row tables/flags/device storage, and process-global allocations are
excluded. `application_storage_blocks` counts an equivalent backing first
published during one apply; the design permits none, so it is zero for cold and
prepared application.

Prepared execution reports zero preparation blocks and persistent
compilations. The erased cold worker retains ephemeral preparation blocks and
native compilations, invokes prepared execution, merges those counters into a
successful result, and destroys the ephemeral prepared object before every
return, including application failure. Tests snapshot `data()`, `size()`, and
`capacity()` for every owned vector plus native-handle counts and require
bit-identical snapshots across repeated warm execution. This is a storage
publication contract, not a claim about calls to `operator new`, allocator
internals, or QuEST-internal allocation.

Any `getQuESTGpuCacheSize()` observation is a separate optional process-global diagnostic. It is not live matrix VRAM, is never attributed to this prepared circuit or included in its totals, and the executor never calls `clearQuESTGpuCache()` to measure it.

Put the backend-neutral numerical admission helper in
`src/qsvt_tools/src/circuit/numeric_environment.*`:

```cpp
struct NumericEnvironmentFingerprint final {
  std::uint32_t proof_model_version{};
  int rounding_mode{};
  bool gradual_underflow{};
  std::uint64_t relevant_fp_control_bits{};
  auto operator==(NumericEnvironmentFingerprint const&) const -> bool = default;
};

enum class NumericEnvironmentIssue : std::uint8_t {
  unsupported_binary64,
  unsupported_evaluation_method,
  unsupported_rounding,
  unsupported_subnormals,
  unsupported_control_state,
};

[[nodiscard]] auto capture_numeric_environment() noexcept
    -> std::expected<NumericEnvironmentFingerprint,
                     NumericEnvironmentIssue>;
```

The proof translation units require IEEE binary64, `FLT_EVAL_METHOD==0`, no
fast-math, and disabled contraction. Runtime capture observes but never changes
`FE_TONEAREST`, gradual underflow, and architecture-relevant FP control bits
with FTZ/DAZ disabled, with a volatile behavior probe confirming their meaning.
No platform `sqrt`/`hypot` correctness premise is admitted. The QuEST API probe
separately requires `qreal == double` and `qcomp == complex<double>`.

`make_unitary()`, `make_isometry()`, `make_diagonal()`, and
`make_dense_projector()` call `capture_numeric_environment()` as their first
observable check. Unsupported state maps to
`BuildErrorCode::unsupported_numeric_environment` before tolerance, shape,
finiteness, or residual errors. On success each stores the exact fingerprint
with constant-size immutable outward evidence; `make_pauli_word()` and
`make_projector(CoordinateProjector)` are exempt, while isometry/dense projector
wrappers reuse their already-admitted payload evidence. Preparation first proves the environment active,
captures the current supported fingerprint and exact validation-epsilon bits,
then rejects a negative/nonfinite epsilon. Unsupported current state is
`quest_validation_incompatible` before lowering. A payload-evidence fingerprint
mismatch is the same public error during the one structural validation pass,
before either planner, prepared storage publication, or native creation.
Epsilon zero does not waive factory admission or fingerprint matching.
Execution recaptures the fingerprint before mutation and reports
`numeric_environment_changed` on unsupported state or mismatch.

Extend immutable payloads with these private records, each paired with its
admitted fingerprint:
`UnitaryNumerics{dimension,left_gram_error_bound,right_gram_error_bound,
max_row_norm_bound,max_column_norm_bound}`,
`IsometryNumerics{rows,columns,gram_operator_norm_bound,max_row_norm_bound}`,
`DiagonalNumerics{dimension,max_modulus_error_bound}`, and
`ProjectorNumerics{dimension,antihermitian_error_bound,
left_idempotence_error_bound,right_idempotence_error_bound,max_entry_bound,
max_row_norm_bound,max_column_norm_bound}`. Fields are finite nonnegative
upward bounds computed by deterministic coefficient loops, never copied Eigen
residuals. For `E=V^dagger V-I`, accumulate outward absolute row and column
sums and store
`sqrt_up(mul_up(||E||_1_up,||E||_infinity_up))`, an operator-norm bound.
Direct projector view selects left defect/row bounds; adjoint selects right
defect/column bounds. Include every source complex-dot envelope in the final
identity/projector subtraction envelope.

Use `u=numeric_limits<double>::epsilon()/2`,
`gamma(k)=k*u/(1-k*u)`,
`A(k)=up(k*denorm_min/(1-k*u))`, and
`omega(k,x)=up(gamma(k)*x+A(k))`. `add_up/down`, `sub_up/down`,
`mul_up/down`, and `square_up/down` perform signed outward adjustment after
each primitive. Integer dimensions enter only through checked
`size_to_up/down`; reject `k*u>=1`, proof-model range overflow, or nonfinite
endpoints. Cancellation-sensitive coefficient expressions are expanded
primitive by primitive, not rounded once at the end.

Implement software-directed square root in the backend-neutral circuit-private
`numeric_bounds.*`. Normalize
either signed zero to positive zero. For every other finite nonnegative
binary64 input, `sqrt_down()` binary-searches monotone nonnegative IEEE bit
patterns and compares `y*y` to `x` as exact dyadics using
`boost::multiprecision::cpp_int`, never floating multiplication.
`sqrt_up()` returns the exact root when equality holds and otherwise the
immediate successor. Reject negative/nonfinite inputs. Complex magnitudes and
axis norms use outward squares/sums followed only by these helpers; ordinary
`std::bad_alloc` from cold/factory `cpp_int` work remains untranslated.

For isometry-backed `P=V V^dagger`, with `n=rows`, `k=columns`, `delta` its
operator-norm Gram bound and `R` its maximum-row bound, compute through those
outward primitives:

```text
tau = omega(8*k,R^2)
h   = 2*tau
e_left = e_right = R^2*delta + 2*n*R^2*tau + n*tau^2 + tau
p   = R^2 + tau
r_row = r_column =
    add_up(mul_up(R,sqrt_up(add_up(1,delta))),
           mul_up(sqrt_up(size_to_up(n)),tau)).
```

Dense projectors select the named left/right defect and row/column bound. For the actual
Task 13 coefficients and `U=a I+b P`, certify the general expression, not an
idealized phase simplification:

```text
B0 = abs(|a|^2-1)
   + abs(a*conj(b))*h
   + abs(2*Re(b*conj(a))+|b|^2)*p
   + |b|^2*e
mu = omega(6,|b|*p) + omega(2,|a|+|b|*p)
R_U = |a|+|b|*r
R_hat = add_up(R_U,mul_up(sqrt_up(size_to_up(n)),mu))
M_fill = add_up(
    mul_up(mul_up(mul_up(2,R_U),sqrt_up(size_to_up(n))),mu),
    mul_up(size_to_up(n),square_up(mu)))
M_dot  = omega(8*n,R_hat^2)
M_sub  = omega(1,R_hat^2+M_dot+1)
B = B0+M_fill+M_dot+M_sub
N = up((1+gamma(3))*B*B+A(3)).
```

Require `N<=captured_epsilon`; never compare against a rounded square root. The `M_sub` term is mandatory
because QuEST freshly subtracts one from each diagonal Gram entry. The ideal
phase and reflection identities `B0=s*h+s^2*e` and `B0=2*h+4*e` are test
oracles only. Cached dense payloads use `D=omega(8*n,R^2)`,
`S=omega(1,R^2+D+1)`, `B=up(g+D+S)`, and the same direct `N` comparison.
Inline 2x2/4x4 prepared matrices independently compute `g,R` and use that
formula from the exact stored bits. Diagonal/coordinate values form outward
square/sum endpoints, use software `sqrt_up()`, subtract one outward, and
compare the maximum absolute endpoint linearly. Axis validation uses
`sqrt_down()` for an outward lower norm bound and requires it greater than
epsilon. Validation reads Task 13's pure coefficient/generator helpers and
never fills or synchronizes scratch. No warm path recomputes a coefficient,
transcendental, magnitude, residual, or proof.

After a scratch generation is checked for exhaustion and marked unready, the
project's sole `invalidate_comp_unitary()` shim assigns
`*matrix.isApproxUnitary = -1` before refill; QuEST's `syncCompMatr()` also
resets the flag to unknown. A later dense apply would otherwise trigger QuEST's
cubic check. Store only immutable `UnitaryProof` in prepared metadata. A
source-private `UnitaryCertificate` has no public/default
constructor, is neither copyable nor movable, and is constructed only within
`with_unitary_certificate(CertifiedCompMatrRef&&, UnitaryProof, apply)`. Every
cached dense owner and scratch entry has an adjacent project-owned content
generation. Cache generation is published after its one successful sync;
scratch rejects exhaustion, clears readiness, invalidates the native flag, and
advances content generation before its first write; only successful sync
publishes matching ready generation. `CertifiedCompMatrRef` is privately
constructible, move-only, consumed as `&&`, and carries stable flag,
ready/content generation, numeric-fingerprint, epsilon, and instruction
identity/value evidence.

The synchronous helper checks every identity/value, writes exactly
`*matrix.isApproxUnitary = 1` through the one pinned `mark_comp_unitary()` shim,
and immediately performs the dense QuEST apply before the lexical certificate
dies. It exposes no intervening callback and never returns or stores a token.
A stale/unready scratch generation, mismatched fingerprint/epsilon/instruction, wrong flag, or
uncertified proof returns through the injected private failure seam before any
native call for that instruction and maps to `invalid_prepared_circuit` with
the logical index. Earlier instructions may already have applied, so this
dynamic defensive defect has only the basic guarantee. Re-mark before every dense application because even a same-value
`setQuESTValidationEpsilon()` resets the flags. Add a source scan proving that
private mutable flag aliases cannot escape the certificate translation unit and
an AST-aware or equivalent source check finds exactly two project assignment
expressions: one `= -1` in `invalidate_comp_unitary()` and one `= 1` in
`mark_comp_unitary()`, with no other flag write. Add
a compile/link probe proving `CompMatr::isApproxUnitary` is exactly `int*` plus
the required sync/apply signatures. Never disable validation, mutate epsilon,
skip sync, or use `leftapplyCompMatr`; normal QuEST application preserves both
state-vector `U|psi>` and density-matrix `U rho U^dagger` semantics.

Execution requires a live QuEST-created `Qureg`; scalar inspection cannot prove
pointer ownership or detect a destroyed register. Before the first mutation,
use this exact precedence: reject moved-from prepared state; require the
environment active; reject `numQubits<=0`; reject `isDensityMatrix` outside
`{0,1}`; compute `exponent=(isDensityMatrix?2:1)*numQubits` with checked
unsigned arithmetic and reject an unrepresentable `2^exponent`; reject
`numAmps!=2^exponent`; reject insufficient qubits; recapture the numeric
environment and return `numeric_environment_changed` if it differs; read the
current validation epsilon, reject it if nonfinite/negative or not bit-identical to the captured
value; defensively recheck every prepared target/control range and disjointness;
then, only when `qureg.isDistributed!=0` and for trait-marked dense-mixing
instructions, require
`2^dense_mix_targets<=qureg.numAmpsPerNode`. Report scalar failures as
`invalid_qureg` plus the exact `QuregScalarInvariant`. Do not claim validation
of pointer liveness, ownership, `numAmpsPerNode`, rank, distribution metadata,
or any broader QuEST field set. Diagonal and bespoke non-dense Swap,
PhaseGadget, PauliString, and PauliGadget paths do not receive the generic dense
node-local bound.

Apply the immutable stream through pointer/count overloads and preserve
`targets[0]` as the least-significant matrix bit. Cold execution is precisely
prepare, execute, and deterministic destruction of the ephemeral prepared
object before return. Any project-detectable preflight failure leaves the live
register bit-identical.

For Task 13 coordinate steps, an empty control span dispatches
`applyDiagMatr1`; a nonempty span dispatches the pointer/count
`applyMultiStateControlledDiagMatr1` with the aligned states. The sink returns
success after a real QuEST `void` call returns. An injected sink error stops the
emitter and the instruction worker immediately, and the main worker never
applies a later instruction. No real or fake error path continues after a
failed step.

```cpp
auto QuESTExecutor::execute_erased(
    circuit::SemanticCircuitViewV1 circuit, Qureg& target) const
    -> std::expected<ExecutionStats, ExecutionError> {
  auto prepared = prepare_erased(std::move(circuit));
  if (!prepared) {
    return std::unexpected(ExecutionError{
        .code = ExecutionErrorCode::preparation_failed,
        .preparation_cause = prepared.error(),
        .detail = "cold execution preparation failed",
    });
  }
  auto const preparation = prepared->impl_->preparation_activity;
  auto application = prepared->execute(target);
  if (!application) {
    return std::unexpected(std::move(application.error()));
  }
  application->preparation_storage_blocks = preparation.storage_blocks;
  application->native_matrix_compilations = checked_counter_add(
      preparation.native_matrix_compilations,
      application->native_matrix_compilations);
  return application;
}
```

The local `PreparedCircuit` is destroyed on every exit after preparation.
`PreparationActivity` is a source-private two-counter value captured only after
successful publication; it is not an additional owning buffer. The public
inline `execute()` shown above always enters this erased merge-and-destroy path.

#### Test-first delivery slices

Keep the executor header and alias private/unpublished until Slice 14D provides
every declared method. Each earlier slice is a green private/core commit; the
untracked public executor fixtures may remain present but are not staged until
their include/target/API failure has been observed and the complete surface is
implemented. After recording that initial missing-alias/header RED, remove only
their premature source/target registrations from the working CMake file; keep
the fixture files intact and re-register them in Slice 14D. This lets the
existing private executor target remain green for Slices 14A-14C without
publishing a partial public surface.

- [ ] **Slice 14A RED — repair and extend numerical-admission fixtures.** In
      `circuit_numeric_environment_tests.cpp` first assert the exact
      `BuildErrorCode::unsupported_numeric_environment` precedence under
      non-nearest rounding and supported injected FTZ/DAZ/subnormal seams,
      unchanged caller FP state, retained fingerprint identity, and Pauli plus
      coordinate-projector exemptions. Add exact-dyadic `sqrt_up/down` cases for
      signed zero, subnormal/normal values, exact squares, and adjacent squares,
      plus an isometry fixture whose maximum entry differs from
      `sqrt(||E||_1 ||E||_infinity)`. Build before implementation and require a
      compile/test failure because the enum, evidence, and helpers are absent.

```bash
cmake --preset=clion-clang-debug
cmake --build out/build/clion-clang-debug \
  --target unit_tests_circuit_core --parallel 4
./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_circuit_core \
  '[circuit_numeric_environment]'
```

- [ ] **Slice 14A GREEN — implement strict factory admission and immutable
      evidence.** Add the backend-neutral capture helper, directed interval and
      dyadic-root primitives, private evidence/fingerprint storage, and first-
      check factory mapping. Run the focused test above plus existing payload
      and circuit-core suites, then commit only the core/evidence slice.

```text
feat(circuit): admit matrix payload numerics strictly
```

- [ ] **Slice 14B RED/GREEN — validate the lowered program once.** Add
      `quest_executor_validation_tests.cpp` cases for checked-slice precedence,
      referenced and unreferenced null payloads, projector issue wrapping,
      capability nonforgeability/lifetime, planner-call count/order, and
      fingerprint mismatch before planner/storage/native probes. First build
      and record failure from the absent `ProgramIssue`/
      `ValidatedLoweredProgram` API; register this source and its unique
      `[quest_executor_validation]` discovery before that build so an absent
      test cannot appear green. Then implement the shared classifier,
      validation capability, capability-taking planners, public error mapping,
      and remove Task 12's duplicate classifier. Run all lowering/cache/scratch
      regressions and commit the green private transaction boundary.

```bash
cmake --preset=clion-clang-debug
cmake --build out/build/clion-clang-debug \
  --target unit_tests_quest_executor --parallel 4
ctest --test-dir out/build/clion-clang-debug --output-on-failure \
  -R '^unittests\.quest_executor\.(validation|lowering|cache|scratch)\.'
```

```text
refactor(executor): validate lowered programs once
```

- [ ] **Slice 14C RED/GREEN — materialize and certify exact application
      values.** Add `quest_executor_numerical_tests.cpp` with bit-pattern checks
      for H/T's `0x1.6a09e667f3bcdp-1`, selected-orientation Rotate*/Axis,
      SqrtSwap, GQSVT, structural shift, and projector coefficients. Add
      higher-precision/equality/one-ULP proof boundaries, mandatory `M_sub`,
      `k*u>=1`, nonfinite/overflow, certificate identity/generation/readiness/
      epsilon/fingerprint/instruction failures, and the exact two-write flag
      audit. Record RED from absent prepared-value/proof/certificate workers;
      register the source and unique `[quest_executor_numerical]` discovery
      before that build;
      implement them, prove the native call observes the same bits, run the
      numerical/certificate and existing native-resource tests, and commit.

```bash
cmake --preset=clion-clang-debug
cmake --build out/build/clion-clang-debug \
  --target unit_tests_quest_executor --parallel 4
ctest --test-dir out/build/clion-clang-debug --output-on-failure \
  -R '^unittests\.quest_executor\.(numerical|resources)\.'
cmake -DPROJECT_SOURCE_DIR="$PWD" \
  -P cmake/CheckQuESTUnitaryFlagWrites.cmake
```

```text
feat(executor): certify exact prepared operators
```

- [ ] **Slice 14D RED — normalize the existing public fixtures before
      production.** Replace stale allocation-counter names with
      `preparation_storage_blocks`/`application_storage_blocks`; replace any
      `scratch_allocations` expectation with `structured_scratch_matrices`;
      assert moved-from stats field-by-field instead of requiring an unspecified
      aggregate `operator==`; keep no live `Qureg` across environment
      finalization; use RAII registers on assertion paths; make the lifetime
      test release a dense payload and source circuit; and add direct includes
      for `<utility>`, `<initializer_list>`, and Eigen where used. Re-register
      the four executor fixture sources and standalone public-consumer target
      before the first RED. Record three intentional failures in order without
      committing an incomplete surface: configure fails because the public
      alias is absent; after adding the minimal alias/export wiring, compilation
      fails because `<backend/quest_executor.hpp>` is absent; after adding the
      exact complete header declarations and `FILE_SET`, linking fails because
      the erased/prepared definitions are absent. Only then implement the
      complete workers. The final Slice 14D commit is the first state that
      publishes the alias/header.

```bash
cmake --preset=clion-clang-debug
```

Expected RED 1: generation reports that `quest_qsvt::quest_executor` does not
exist. Add only the target alias/export properties, then run:

```bash
cmake --preset=clion-clang-debug
cmake --build out/build/clion-clang-debug \
  --target quest_executor_public_header_test --parallel 4
```

Expected RED 2: compilation cannot find `<backend/quest_executor.hpp>`. Add the
exact public header and `FILE_SET`, then run:

```bash
cmake --build out/build/clion-clang-debug \
  --target unit_tests_quest_executor quest_executor_public_header_test \
  --parallel 4
```

Expected RED 3: compilation reaches the exact API and linking reports the
missing erased/prepared definitions. Implement the complete executor before the
next green run; do not commit any intermediate partial public state.

- [ ] **Slice 14D GREEN — publish and complete cold/prepared execution.** Add
      the public target alias/export/header, stable-address transaction, all
      registry-generated preparation/application traits, QuEST preflight,
      state/density semantics, cold counter merge/resource destruction, exact
      storage accounting, failure cleanup, and public-only consumer. Run every
      acceptance item below and commit the complete public slice.

```text
feat(executor): add cold and prepared QuEST execution
```

- [ ] Add bit-identical sentinel-state tests for each scalar register invariant: `numQubits <= 0`, density flag below/above `{0,1}`, an exponent at the first unrepresentable `qindex` power, and a one-off `numAmps` mismatch for both state-vector and density-matrix flags. Assert the typed `QuregScalarInvariant` and deterministic precedence when several fields are invalid. These tests exercise only the audited scalar subset and retain the live QuEST-created-register precondition.
- [ ] Continue precedence tests with insufficient qubits, changed numeric
      fingerprint, changed validation epsilon, defensive target/control bounds
      or overlap, distributed dense node-local overflow, and preparation
      failure. Every whole-stream preflight failure occurs before mutation.
- [ ] Add public API tests for move-only/noexcept-movable `PreparedCircuit`, both `std::expected` signatures, complete method definitions/linkage, structured error formatting, and absence of `not_implemented` or real-native-failure error codes.
- [ ] Prove `SemanticCircuitViewV1` is an opaque copy-safe owner: moved-from and
      self-moved views remain valid; a view and a prepared circuit survive
      destruction of the originating public `Circuit`,
      no public raw-pointer construction/unwrapping is possible, and arbitrary
      capability instantiations link through the erased worker.
- [ ] Exercise every Task 13 mapping: scratch `size_overflow` becomes public
      `size_overflow`; `plan_inconsistent` becomes `lowering_failed` with the
      exact typed field/arity/current/append/capacity detail; nested environment
      failure retains the environment code. Never parse private detail text.
- [ ] Exercise every `ProgramIssue` mapping and precedence: invalid instruction
      to `lowering_failed` with index, size-overflow instruction to
      `size_overflow` with index, referenced null wrapped at its logical
      instruction, and ascending-bank unreferenced null to indexless
      `lowering_failed` with payload index/alternative. Cover referenced and
      unreferenced numerical-fingerprint mismatches as indexed and indexless
      `quest_validation_incompatible`, respectively. Prove no planner sees a
      malformed program and neither planner accepts a raw `LoweredProgram`.
- [ ] Instrument the eight-step preparation order and prove environment/
      epsilon admission precedes lowering, full validation and payload
      fingerprint matching precede both planners, and both planners run once;
      bindings
      and all five execution buffers reach final size/capacity before native
      creation; cache/workspace factories finish first; and the one atomic
      scratch factory reserves/checks its entry table immediately before its
      first create. No pure generated-operator validation fills or syncs a
      scratch matrix.
- [ ] Snapshot `.data()`, `.size()`, and `.capacity()` for bindings, every execution
      buffer, all cache vectors, both coordinate vectors, and the scratch-entry
      vector at their real factory finalization points. Require exact stability
      after preparation and repeated warm execution, accepting `nullptr` for
      zero capacity, and require the binding table to have final payload-count
      size before the first native create.
- [ ] Through the one production validator and injected limits, fail element
      and checked-byte admission independently for bindings, metadata, targets,
      controls, states, structural controls, and structural states. Assert the
      exact bank/limit/requested/element-size/capacity tuple, the stated
      precedence, zero resize/native attempts before all checks pass, and no
      `length_error` translation; retain the documented `bad_alloc` policy.
- [ ] In the injected fake adapter only, add a failure after instruction `k`, require its internal application error with index `k`, and do not claim rollback. The public real-QuEST error taxonomy must not advertise this as recoverable.
- [ ] Inject a coordinate sink failure after the baseline and at each relative
      step. Require no later sink call and no later instruction application;
      retain the fake-only basic guarantee for mutations already performed.
- [ ] Test the independent numerical-metadata loops and upward rounding against
      higher-precision/reference calculations. Cover positive epsilon equality
      acceptance and a one-ULP-beyond rejection for dense, diagonal, axis,
      isometry-backed, and dense-projector evidence. Make a boundary fixture
      whose outcome changes if the mandatory `M_sub` term is omitted. Verify
      the isometry record uses the independent
      `sqrt(||E||_1 ||E||_infinity)` operator-norm bound rather than a maximum
      entry.
- [ ] Cover strict factory admission at the epsilon/subnormal boundary and
      under unsupported/changed rounding and FTZ/DAZ modes. Require
      `unsupported_numeric_environment` before every other matrix-factory
      error, exact fingerprint retention, unchanged caller FP state, and the
      Pauli/coordinate exemptions. Test software `sqrt_up/down` over both signed
      zeros, subnormal/normal values, exact squares, and adjacent squares using
      an exact-dyadic oracle.
- [ ] Prove bit identity between preparation, numerical proof, and native call
      for H/T's hexadecimal constant, RotateX/Y/Z, AxisRotation, both SqrtSwap
      orientations, GQSVTRotation, structural shift, and projector
      coefficients. Require only the selected oriented value in metadata and no
      warm trigonometric/exponential evaluation.
- [ ] Compare the general `U=aI+bP` certificate bound with explicitly generated
      dense phase/reflection matrices, including nonideal stored coefficients;
      exercise `k*u>=1`, nonfinite, and every checked-overflow rejection without
      filling or syncing scratch.
- [ ] Through the pinned real adapter, prove `syncCompMatr()` resets the flag to
      `-1`, the scoped helper marks only the certified flag immediately before
      every apply, and a same-value epsilon setter reset is re-marked on the next
      apply. Through the private fake seam, reject wrong flag identity, wrong
      instruction/epsilon, uncertified proof, and a stale scratch generation
      after refill without making a native call for that instruction. Put an
      earlier successful instruction before the stale certificate and assert
      the documented basic guarantee. Source-scan for exactly two assignments:
      `= -1` only in `invalidate_comp_unitary()` and `= 1` only in
      `mark_comp_unitary()`.
- [ ] Assert cold and prepared paths produce identical full complex states for
      both state vectors and density registers; compare density output against
      an explicit `U rho U^dagger` reference rather than a left-only action.
- [ ] Add an asymmetric two-target dense operator and prove full-state agreement only when QuEST's least-significant-first target order is preserved.
- [ ] Exercise empty, one-state, zero-state, and mixed zero/one structural
      controls for each primitive family and the multi-qubit phase fallback.
      Cover the exact derived-control-count overflow. Prebuild Pauli words at
      the pinned mask boundary, accept index 63 and reject 64, and prove the
      explicit shifted-target overload preserves word order.
- [ ] Inject node-local sizes at either side of every trait profile boundary.
      Require the dense bound for exactly GQSVTRotation, X, Y, H, RotateX,
      RotateY, AxisRotation, both SqrtSwap orientations, DenseUnitary, and
      structured projector; prove diagonal and bespoke paths are not rejected.
- [ ] Execute one prepared circuit twice and require zero application storage
      blocks, zero native handle creates/destroys, zero persistent native
      compilations, and bit-identical owned-vector snapshots for both warm
      calls; structured instructions must report the exact expected scratch
      refill/sync counts.
- [ ] Verify staged structured counters on success, write failure, and sync
      failure, and require `instructions_applied` to advance only after final
      native application success.
- [ ] Assert prepared destruction returns live native handles to zero and cold return leaves none alive.
- [ ] Count `preparation_storage_blocks` from the exact nonempty backing list,
      require `application_storage_blocks==0`, and verify the cold erased worker
      merges preparation blocks/compilations on success while releasing all
      ephemeral resources before both success and application-failure returns.
- [ ] Verify the implementation-object category and all eight actual-capacity
      host categories use the exact formulas above, are disjoint, and sum with
      native and resident-scratch logical
      element bytes exactly into `total_modeled_prepared_host_bytes`. Prove the
      `Impl` shell is included exactly once, the outer handle and documented
      overheads are excluded, and `host_model_arithmetic_complete` remains true
      when only device accounting is unavailable.
- [ ] Include Task 13's resident/largest logical-qcomp bytes, actual
      scratch-entry capacity bytes, and coordinate workspace capacity bytes
      exactly once; require `structured_scratch_matrices` to equal the live
      distinct-arity count rather than a create/allocation count; keep workspace storage disjoint from lowered controls and
      Task 14 execution buffers. Inject each host arithmetic overflow and assert
      saturation, `overflow=true`, and
      `host_model_arithmetic_complete=false` only for affected host arithmetic.
- [ ] Report logical device element bytes only when derivable from public data; otherwise use `std::nullopt`/`device_model_available=false`. Keep process-global GPU-cache observations separate and never fold them into circuit memory totals.
- [ ] Implement all registered QuEST 4.3 applications through compile-time-exhaustive dispatch.
- [ ] Extend `CheckQuEST43Api.cmake` to compile/link the exact pinned
      `qreal`/`qcomp`, `CompMatr::isApproxUnitary`, sync, arbitrary-state-control,
      Pauli, and dense-apply surfaces used here. Build the public-header
      executable with only `quest_qsvt::quest_executor` and its PUBLIC
      transitive dependencies; do not add source-private include paths.
- [ ] Register API, validation, numerical, execution, stats, and public-header cases under unique
      `unittests.quest_executor.{api,validation,numerical,execution,stats,public_header}.` names.
      Require every focused case to appear exactly once in `ctest -N` output.

```bash
cmake --build out/build/clion-clang-debug \
  --target unit_tests_quest_executor --parallel 4
ctest --test-dir out/build/clion-clang-debug --output-on-failure \
  -R '^unittests\.quest_executor\.(api|validation|numerical|execution|stats|public_header)\.'
ctest --test-dir out/build/clion-clang-debug -N \
  -R '^unittests\.quest_executor\.(api|validation|numerical|execution|stats|public_header)\.'
```

- [ ] Confirm the four Slice 14 commits above are present, every acceptance
      case is green, and no additional catch-all Task 14 commit is necessary.

```text
feat(circuit): admit matrix payload numerics strictly
refactor(executor): validate lowered programs once
feat(executor): certify exact prepared operators
feat(executor): add cold and prepared QuEST execution
```

### Task 15: Differentially verify every registered gate and checkpoint the new core/executor

**Files:**
- Create: `test/qsvt_tools/support/dense_circuit_reference.hpp`
- Create: `test/qsvt_tools/support/gate_samples.hpp`
- Create: `test/qsvt_tools/quest_executor_differential_tests.cpp`
- Modify: `test/qsvt_tools/CMakeLists.txt`

`gate_samples<Gate>` has no primary fallback. Generate sections from the authoritative registry:

```cpp
boost::mp11::mp_for_each<qsvt_tools::gates::gate_registry>([](auto type) {
  using Gate = typename decltype(type)::type;
  // Freeze each explicit sample, record it, execute it, and compare it
  // against a direct dense reference and the legacy QuEST result.
});
```

- [ ] Cover every gate in forward and adjoint orientation, with structural zero-/one-state control and a nonzero shift.
- [ ] Cover nested control ordering, target ordering, imported circuits, and shared payload identity.
- [ ] Add the dedicated controlled-global-phase case `U = exp(0.37 i) I` on a superposition spanning controlled and uncontrolled branches; compare complex amplitudes, not probabilities.
- [ ] Compare the recording backend, new QuEST executor, direct dense reference, and legacy executor for each sample.
- [ ] Run ASan/UBSan configuration if its repository preset exists; otherwise run the configured Clang debug sanitizer options without creating a new platform matrix.
- [ ] Require native compilation at most once per payload/representation/orientation and no executor-owned allocation on repeated warm calls.
- [ ] Keep the legacy implementation untouched after this checkpoint so remaining migrations can compare old/new results.

```bash
cmake --build out/build/clion-clang-debug \
  --target unit_tests_circuit_core unit_tests_quest_executor --parallel 4
ctest --test-dir out/build/clion-clang-debug --output-on-failure \
  -R '^unittests\.(circuit_core|quest_executor)\.'
git diff --check
```

- [ ] Commit.

```text
test(executor): verify every gate against dense references
```

### Task 16: Migrate projected encodings and standard QSVT to typed transforms

**Files:**
- Create: `src/qsvt_tools/include/guarantees.hpp`
- Create: `src/qsvt_tools/include/transform.hpp`
- Create: `src/qsvt_tools/src/transforms/layout.cpp`
- Create: `src/qsvt_tools/src/transforms/standard.cpp`
- Modify: `src/qsvt_tools/include/encoding/projected_unitary_encoding.hpp`
- Modify: `src/qsvt_tools/src/projected_unitary_encoding.cpp`
- Modify: `src/qsvt_tools/include/standard_qsvt.hpp`
- Modify: `src/qsvt_tools/src/standard_qsvt.cpp`
- Modify: `test/qsvt_tools/unit_tests_encoding.cpp`
- Modify: `test/qsvt_tools/qsvt_standard_tests.cpp`
- Modify: `test/qsvt_tools/legacy_transform_contract_tests.cpp`
- Modify: `src/qsvt_tools/CMakeLists.txt`

**Transform interface:**

```cpp
enum class TransformBuildErrorCode : std::uint8_t {
  invalid_encoding,
  invalid_phase_sequence,
  invalid_layout,
  unsupported_route,
  invalid_route_contract,
  circuit_build_failed,
  circuit_freeze_failed
};

struct TransformBuildError {
  TransformBuildErrorCode code;
  std::variant<std::monostate, circuit::BuildError, circuit::FreezeError> cause;
  std::string detail;
};

class LogicalSubspaceLayout final {
 public:
  [[nodiscard]] auto ancillas() const noexcept
      -> circuit::Controls const&;
  [[nodiscard]] auto query() const noexcept
      -> std::span<circuit::Qubit const>;
  [[nodiscard]] auto isometry() const noexcept
      -> circuit::IsometryHandle const&;

 private:
  circuit::Controls ancillas_;
  std::vector<circuit::Qubit> query_;
  circuit::IsometryHandle isometry_;
  friend class TransformFactoryAccess;
};

class ProjectedLayout final {
 public:
  [[nodiscard]] auto left() const noexcept
      -> std::shared_ptr<LogicalSubspaceLayout const> const&;
  [[nodiscard]] auto right() const noexcept
      -> std::shared_ptr<LogicalSubspaceLayout const> const&;

 private:
  std::shared_ptr<LogicalSubspaceLayout const> left_;
  std::shared_ptr<LogicalSubspaceLayout const> right_;
  friend class TransformFactoryAccess;
};

class QSVTTransform final {
 public:
  [[nodiscard]] auto circuit() const noexcept
      -> circuit::UnitaryCircuit const&;
  [[nodiscard]] auto layout() const noexcept
      -> std::shared_ptr<ProjectedLayout const> const&;
  [[nodiscard]] auto guarantee() const noexcept
      -> analysis::BlockEncodingGuarantee const&;

 private:
  circuit::UnitaryCircuit circuit_;
  std::shared_ptr<ProjectedLayout const> layout_;
  analysis::BlockEncodingGuarantee guarantee_;
  friend class TransformFactoryAccess;
};

using BlockEncodingFactory = std::function<
    std::optional<block_encoding::BlockEncoding<Eigen::MatrixXcd>>(
        Eigen::MatrixXcd const&)>;
```

`ProjectedUnitaryEncodingCircuit` becomes a factory-only immutable class with read-only `unitary()`, `left()`, `right()`, `alpha()`, `num_qubits()`, and `projected_hermitian()` accessors. It stores one `UnitaryCircuit`, not separate materialized `unitary` and `adjoint` circuits. Its adjoint is `circuit::adjoint(encoding.unitary())`. Both projector descriptors and layout isometries are shared immutable payload handles.

```cpp
template<PublicPyQSPWxPhases Phases>
[[nodiscard]] auto create_qsvt_transform(
    encoding::ProjectedUnitaryEncodingCircuit const&,
    Phases const&)
    -> std::expected<QSVTTransform, TransformBuildError>;

template<PublicPyQSPWxPhases Phases>
[[nodiscard]] auto create_qsvt_transform(
    Eigen::MatrixXcd const&,
    Phases const&,
    double hermiticity_tolerance = 1e-12,
    BlockEncodingFactory block_encoding_factory = {})
    -> std::expected<QSVTTransform, TransformBuildError>;
```

Move the value-only `ValidationEvidence` and `BlockEncodingGuarantee` declarations into backend-neutral `guarantees.hpp` in namespace `qsvt_tools::analysis`; propagation algorithms remain in `error_analysis.hpp/.cpp`. This lets transforms own guarantee values without a target cycle. Both public phase overloads accept only `WxSymmetricPhases` or `WxLaurentPhases`. They call the existing named pure `lower_to_canonical` exactly once and preserve list order. `CanonicalWxImagU00Phases` remains internal to standard transform construction and is never accepted from JSON. Rewrite `standard_qsvt.hpp` as a backend-neutral builder header; QuEST application belongs in `backend/quest_transforms.hpp` and no longer appears as `Circuit::apply` or an inline `Qureg` wrapper.

- [ ] Create `qsvt_transforms` with `EXPORT_NAME transforms` and alias `quest_qsvt::transforms`; link it publicly to circuit core, QSP phase conventions/solvers, and other backend-neutral math dependencies. Keep legacy `qsvt_tools` linked to it during migration.
- [ ] Convert projected encoding tests first and observe compile failures from the old mutable circuit/gate API.
- [ ] Build a projected encoding once, explicitly `share` its unitary/projectors, generate a range-based `DynSeq`, and freeze once.
- [ ] Preserve the alternating left/right projected-unitary query sequence and the odd/even output-block extraction rules used by the standard route.
- [ ] Compare new and legacy circuits against committed py-qsp 0.2.0 fixtures for degree 0, odd/even monomials, and multi-term Chebyshev cases.
- [ ] Compare square and rectangular extracted operators against SVD-defined references, including padding, scaling, zero/rank-deficient inputs, clustered singular values, and values near one.
- [ ] Assert degrees 1, 16, 64, 128, and 8105 use the same dynamic expression type; run degree 8105 through freeze/record only, not a dense simulation.
- [ ] Assert one unique oracle payload, shared projector/isometry identity, constant unique dense bytes, and linear scalar/logical storage.
- [ ] Execute through `QuESTExecutor`, not a `Circuit::apply` member, and compare full states with the legacy path.

```bash
cmake --build out/build/clion-clang-debug \
  --target unit_tests_encoding unit_tests_qsvt --parallel 4
ctest --test-dir out/build/clion-clang-debug --output-on-failure \
  -R '(encoding|qsvt.*standard|legacy-contract.*standard)'
git diff --check
```

- [ ] Commit.

```text
feat(qsvt): build standard transforms on typed circuits
```

### Task 17: Migrate the Direct Hermitian GQSVT route

**Files:**
- Create: `src/qsvt_tools/src/transforms/gqsvt_direct.cpp`
- Modify: `src/qsvt_tools/include/transform.hpp`
- Modify: `src/qsvt_tools/include/qsvt.hpp`
- Modify: `src/qsvt_tools/src/circuit/gqsvt_builders.cpp`
- Modify: `test/qsvt_tools/qsvt_gqsvt_tests.cpp`
- Modify: `test/qsvt_tools/qsvt_route_tests.cpp`
- Modify: `test/qsvt_tools/legacy_transform_contract_tests.cpp`
- Modify: `src/qsvt_tools/CMakeLists.txt`

**Route-bearing value:**

```cpp
class GQSVTLayout final {
 public:
  [[nodiscard]] auto query() const noexcept
      -> std::span<circuit::Qubit const>;
  [[nodiscard]] auto input() const noexcept
      -> std::shared_ptr<LogicalSubspaceLayout const> const&;
  [[nodiscard]] auto output() const noexcept
      -> std::optional<std::shared_ptr<LogicalSubspaceLayout const>> const&;

 private:
  std::vector<circuit::Qubit> query_;
  std::shared_ptr<LogicalSubspaceLayout const> input_;
  std::optional<std::shared_ptr<LogicalSubspaceLayout const>> output_;
  friend class TransformFactoryAccess;
};

class PostselectionContract final {
 public:
  [[nodiscard]] auto requested() const noexcept -> GQSVTPostselection;
  [[nodiscard]] auto input() const noexcept
      -> std::shared_ptr<LogicalSubspaceLayout const> const&;
  [[nodiscard]] auto output() const noexcept
      -> std::optional<std::shared_ptr<LogicalSubspaceLayout const>> const&;

 private:
  GQSVTPostselection requested_;
  std::shared_ptr<LogicalSubspaceLayout const> input_;
  std::optional<std::shared_ptr<LogicalSubspaceLayout const>> output_;
  friend class TransformFactoryAccess;
};

class GQSVTTransform final {
 public:
  [[nodiscard]] auto circuit() const noexcept
      -> circuit::UnitaryCircuit const&;
  [[nodiscard]] auto layout() const noexcept
      -> std::shared_ptr<GQSVTLayout const> const&;
  [[nodiscard]] auto route() const noexcept -> GQSVTStrategy;
  [[nodiscard]] auto parity() const noexcept -> GQSVTParity;
  [[nodiscard]] auto normalization() const noexcept -> double;
  [[nodiscard]] auto postselection() const noexcept
      -> PostselectionContract const&;
  [[nodiscard]] auto guarantee() const noexcept
      -> analysis::BlockEncodingGuarantee const&;

 private:
  circuit::UnitaryCircuit circuit_;
  std::shared_ptr<GQSVTLayout const> layout_;
  GQSVTStrategy route_;
  GQSVTParity parity_;
  double normalization_;
  PostselectionContract postselection_;
  analysis::BlockEncodingGuarantee guarantee_;
  friend class TransformFactoryAccess;
};

[[nodiscard]] auto create_gqsvt_transform(
    encoding::ProjectedUnitaryEncodingCircuit const&,
    GQSVTControls const&,
    GQSVTPostselection = GQSVTPostselection::None,
    GQSVTStrategy = GQSVTStrategy::Auto)
    -> std::expected<GQSVTTransform, TransformBuildError>;
```

For this task only `DirectHermitian` and `Auto` resolving to direct Hermitian are implemented on the new path. Other route requests continue through the legacy differential path until their own commits.

- [ ] Write tests that reject non-Hermitian encodings, reduced controls, incompatible parity, invalid 2 by 2 controls, and route/postselection mismatches.
- [ ] Build the sequence with immutable `GQSVTRotation` values and typed structural control/shift; freeze once.
- [ ] Preserve the paper-native `phi`/`psi` control order and remove no gauge or phase from generalized inputs.
- [ ] Compare full QuEST states and extracted operators with legacy and dense references for Hermitian, zero, rank-deficient, clustered, and near-unit spectra.
- [ ] Assert transform metadata is shared separately from circuit storage and circuit wrappers cannot stale or copy it.

```bash
cmake --build out/build/clion-clang-debug \
  --target unit_tests_qsvt --parallel 4
ctest --test-dir out/build/clion-clang-debug --output-on-failure \
  -R '(gqsvt.*direct|route.*direct|legacy-contract.*direct)'
```

- [ ] Commit.

```text
feat(gqsvt): migrate the direct Hermitian route
```

### Task 18: Migrate the Hermitianized GQSVT route

**Files:**
- Create: `src/qsvt_tools/src/transforms/gqsvt_hermitianized.cpp`
- Modify: `src/qsvt_tools/include/encoding/hermitianization.hpp`
- Modify: `src/qsvt_tools/include/qsvt.hpp`
- Modify: `src/qsvt_tools/src/circuit/gqsvt_builders.cpp`
- Modify: `test/qsvt_tools/qsvt_gqsvt_tests.cpp`
- Modify: `test/qsvt_tools/qsvt_route_tests.cpp`
- Modify: `test/qsvt_tools/legacy_transform_contract_tests.cpp`
- Modify: `src/qsvt_tools/CMakeLists.txt`

- [ ] Add red tests for square and rectangular non-Hermitian matrices, explicit `Hermitianized`, and `Auto` route selection.
- [ ] Represent the dilation layout and left/right logical subspaces with shared isometry handles and checked qubit metadata.
- [ ] Freeze the Hermitianized oracle once and refer to its adjoint lazily; do not materialize another dense oracle or host adjoint.
- [ ] Verify Hermitianization preserves the recorded block error and normalization provenance rather than substituting observed unitarity defects.
- [ ] Compare new/legacy/dense extracted operators for padding, scaling, zero, rank-deficient, clustered, and near-unit singular values.
- [ ] Assert wrapper operations leave layout identity and payload counts unchanged.

```bash
cmake --build out/build/clion-clang-debug \
  --target unit_tests_encoding unit_tests_qsvt --parallel 4
ctest --test-dir out/build/clion-clang-debug --output-on-failure \
  -R '(hermitianiz|gqsvt.*hermitian|legacy-contract.*hermitian)'
```

- [ ] Commit.

```text
feat(gqsvt): migrate the Hermitianized route
```

### Task 19: Migrate Multiplication and make postselection/conditioning explicit

**Files:**
- Create: `src/qsvt_tools/src/transforms/gqsvt_multiplication.cpp`
- Create: `src/qsvt_tools/src/backend/quest/transform_execution.cpp`
- Create: `src/qsvt_tools/include/backend/quest_transforms.hpp`
- Modify: `src/qsvt_tools/include/transform.hpp`
- Modify: `src/qsvt_tools/include/qsvt.hpp`
- Modify: `src/qsvt_tools/src/circuit/gqsvt_builders.cpp`
- Modify: `test/qsvt_tools/qsvt_gqsvt_tests.cpp`
- Modify: `test/qsvt_tools/qsvt_route_tests.cpp`
- Modify: `test/qsvt_tools/legacy_transform_contract_tests.cpp`
- Modify: `src/qsvt_tools/CMakeLists.txt`

**Explicit nonunitary boundary:**

```cpp
struct PostselectionResult final {
  double input_probability{};
  double output_probability{};
  [[nodiscard]] auto success_probability() const noexcept -> double {
    return output_probability;
  }
};

enum class TransformExecutionErrorCode : std::uint8_t {
  invalid_layout,
  input_postselection_failed,
  circuit_execution_failed,
  output_postselection_failed,
  zero_success_probability
};

// Declared only in backend/quest_transforms.hpp.
[[nodiscard]] auto execute(
    QuESTExecutor const&, GQSVTTransform const&, Qureg&)
    -> std::expected<PostselectionResult, TransformExecutionError>;

// Declared only in backend/quest_transforms.hpp.
[[nodiscard]] auto condition(
    Qureg&, PostselectionResult const&, double tolerance = 1e-15)
    -> std::expected<void, TransformExecutionError>;
```

`PostselectionContract`, `PostselectionResult`, and the structured error remain backend-neutral values in `transform.hpp`; the `Qureg` functions are declared only in `backend/quest_transforms.hpp`. `input_probability` is the norm after the input projection; `output_probability` is the absolute norm after the full input-transform-output pipeline, not a conditional probability to multiply again. `execute` leaves that final selected state subnormalised. `condition` performs the only explicit renormalization and rejects zero/near-zero success. No `BasisProjector`, `LogicalSubspaceProjector`, or other nonunitary gate enters `gate_registry`.

- [ ] Add tests for reduced odd/even controls and the exact transformations `q(x)=p_even(sqrt(x))` and `q(x)=p_odd(sqrt(x))/sqrt(x)`.
- [ ] Reject direct controls, parity mismatches, missing postselection layouts, invalid isometries, and incompatible route requests.
- [ ] Build `A^dagger A` from one imported encoding plus a lazy adjoint; assert one shared source oracle payload and no dense logical projector leaf.
- [ ] Compare unnormalised output states/probabilities before conditioning, then compare conditioned states separately.
- [ ] Implement conditioning as multiplication by `1 / sqrt(output_probability)` after checking finiteness, the tolerance, and agreement with the register's current total probability; reject a stale/mismatched result without changing the register.
- [ ] Test zero-success and stale-result rejection without changing the subnormalised register.
- [ ] Own every QuEST projector/native matrix used by the explicit postselection executor through the same move-only RAII resource layer as prepared execution.
- [ ] Compare multiplication results with legacy and dense references across even/odd parity, square/rectangular/rank-deficient inputs, and route-specific layouts.

```bash
cmake --build out/build/clion-clang-debug \
  --target unit_tests_qsvt --parallel 4
ctest --test-dir out/build/clion-clang-debug --output-on-failure \
  -R '(gqsvt.*multiplication|postselection|legacy-contract.*multiplication)'
git diff --check
```

- [ ] Commit.

```text
feat(gqsvt): make multiplication postselection explicit
```

### Task 20: Migrate deterministic guarantees and empirical diagnostics

**Files:**
- Modify: `src/qsvt_tools/include/error_analysis.hpp`
- Modify: `src/qsvt_tools/src/error_analysis.cpp`
- Create: `src/qsvt_tools/include/backend/quest_diagnostics.hpp`
- Create: `src/qsvt_tools/src/backend/quest/diagnostics.cpp`
- Modify: `test/qsvt_tools/error_analysis_tests.cpp`
- Modify: `src/qsvt_tools/CMakeLists.txt`

**Typed diagnostic boundary:** `error_analysis.hpp` remains backend-neutral. The overloads below are declared only in `backend/quest_diagnostics.hpp` and built only when QuEST is enabled.

```cpp
[[nodiscard]] auto estimate_empirical_transform(
    QSVTTransform const&,
    backend::quest::QuESTExecutor const&,
    TransformReference const&,
    ErrorEstimationOptions const&)
    -> std::expected<EmpiricalTransformEvidence, GuaranteeError>;

[[nodiscard]] auto estimate_empirical_transform(
    GQSVTTransform const&,
    backend::quest::QuESTExecutor const&,
    TransformReference const&,
    ErrorEstimationOptions const&)
    -> std::expected<EmpiricalTransformEvidence, GuaranteeError>;
```

Remove overloads accepting an arbitrary legacy `Circuit` plus loose layouts. Diagnostics consume validated transform metadata and use prepared forward/adjoint circuits for repeated probes.

- [ ] Create backend-neutral `qsvt_analysis` with `EXPORT_NAME analysis` and alias `quest_qsvt::analysis`; it consumes the value declarations exported by transforms and owns guarantee-propagation/report algorithms, avoiding a reverse transforms-to-analysis link.
- [ ] Keep `qsvt_analysis` backend-neutral. Create the conditional `qsvt_quest_diagnostics` target with `EXPORT_NAME quest_diagnostics`; link it to transforms, analysis, executor, and QuEST, and place every `Qureg` diagnostic declaration in `backend/quest_diagnostics.hpp`.
- [ ] Port existing guarantee tests before implementation and require product error `alpha_A * epsilon_B + alpha_B * epsilon_A` exactly.
- [ ] Verify Hermitianization preserves block error; keep normalization, block error, optional full-oracle error, observed unitarity/isometry defects, assumptions, and provenance in separate fields.
- [ ] Apply query-count telescoping only to recorded full-oracle error.
- [ ] Emit the theorem-backed standard QSVT square-root robustness bound only when every recorded hypothesis holds; enumerate missing premises in an uncertified report otherwise.
- [ ] Keep generalized routes uncertified while retaining known budget entries, route, parity, assumptions, and provenance.
- [ ] Require either a dense reference or SVD-polynomial reference. At encoded dimension at most 64, extract the unnormalised effective block and compute spectral norm; above 64, default to 16 seeded complex probes and four power iterations using prepared forward/reference-adjoint operations.
- [ ] Assert randomized observations record method, seed, probes, iterations, and route and always set `certified_upper_bound=false`.
- [ ] Distinguish polynomial approximation, phase synthesis, encoding, and execution budget entries through every transform overload.

```bash
cmake --build out/build/clion-clang-debug \
  --target unit_tests_qsvt --parallel 4
./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_qsvt \
  '[error-analysis]'
ctest --test-dir out/build/clion-clang-debug --output-on-failure \
  -R '(error.analysis|empirical)'
```

- [ ] Commit.

```text
refactor(analysis): consume validated typed transforms
```

### Task 21: Migrate Hadamard workflows without raw DAG traversal

**Files:**
- Modify: `src/qsvt_tools/include/hadamard.hpp`
- Modify: `src/qsvt_tools/src/hadamard.cpp`
- Modify: `test/qsvt_tools/unit_tests_hadamard.cpp`
- Modify: `test/driver/hadamard/unit_tests_hadamard_driver.cpp`
- Modify: `src/qsvt_tools/CMakeLists.txt`

- [ ] Create conditional `qsvt_hadamard` with `EXPORT_NAME hadamard` and alias `quest_qsvt::hadamard`; link it to transforms and the QuEST executor.
- [ ] Convert the low-level overlap helper to accept `UnitaryCircuit const&`, standard and inverse workflows to accept `QSVTTransform const&`, and generalized matvec workflows to accept `GQSVTTransform const&`; observe failures from `root_handle()` and legacy gate constructors.
- [ ] Replace the private raw-node qubit walker with `required_qubits(circuit)`.
- [ ] Compose state preparation, structural control, transform, and measurement preparation through typed expressions and freeze once.
- [ ] Use one prepared circuit for repeated real/imaginary and modulus passes; no gate reconstruction or native compilation may occur between passes.
- [ ] Remove private `hadamard_unitary` and `hadamard_circuit` compatibility wrappers rather than adapting raw nodes.
- [ ] Verify standard, matvec, inverse, modulus, arbitrary control states, and controlled global phase against the existing overlap references.

```bash
cmake --build out/build/clion-clang-debug \
  --target unit_tests_hadamard unit_tests_hadamard_driver --parallel 4
ctest --test-dir out/build/clion-clang-debug --output-on-failure \
  -R '(unittests\.hadamard\.|hadamard_driver)'
git diff --check
```

- [ ] Commit.

```text
refactor(hadamard): use typed transforms and prepared execution
```

### Task 22: Migrate deterministic drivers and keep phase conventions explicit

**Files:**
- Modify: `src/driver/qsvt/src/build_specs.cpp`
- Modify: `src/driver/qsvt/src/setup.cpp`
- Modify: `src/driver/qsvt/src/run.cpp`
- Modify: `src/driver/qsvt/src/detail.hpp`
- Modify: `src/driver/hadamard/src/hadamard_driver.cpp`
- Modify: `test/driver/qsvt/qsvt_driver_embedded_tests.cpp`
- Modify: `test/driver/qsvt/qsvt_driver_parsing_tests.cpp`
- Modify: `test/driver/qsvt/qsvt_driver_routing_tests.cpp`
- Modify: `test/driver/qsvt/qsvt_driver_solve_tests.cpp`
- Modify: `test/driver/hadamard/unit_tests_hadamard_driver.cpp`
- Modify: `README.md`
- Modify: `docs/hadamard_driver.md`

- [ ] Update driver tests first to expect typed transform construction, `QuESTExecutor`, explicit subnormalised postselection results, and separate `condition` when requested.
- [ ] Keep tagged JSON mandatory: only `pyqsp-wx-symmetric` and `pyqsp-wx-laurent` classic payloads are accepted; untagged arrays and classic `lambda` remain rejected.
- [ ] Propagate `WxSymmetricPhases`/`WxLaurentPhases` without extracting a raw vector. Generalized `phi`/`psi` remains paper-native and route-aware.
- [ ] Map structured `TransformBuildError`, `PrepareError`, `ExecutionError`, and `TransformExecutionError` to concise `{fmt}`/spdlog messages only at the driver boundary.
- [ ] In verbose mode, report persistent circuit stats and prepared/native/scratch stats as separate labelled totals so the inverse benchmark can distinguish them from process RSS and the QuEST state vector.
- [ ] Ensure every prepared object is destroyed before `finalizeQuESTEnv()` on success and every early-return path.
- [ ] Preserve `solve` and `embedded` CLI outputs, state snapshot behavior, exit status, route selection, and reported postselection probability.

```bash
cmake --build out/build/clion-clang-debug \
  --target unit_tests_qsvt_driver unit_tests_hadamard_driver qsvt_bin hadamard_test_bin \
  --parallel 4
ctest --test-dir out/build/clion-clang-debug --output-on-failure \
  -R '(qsvt_driver|hadamard_driver)'
./out/build/clion-clang-debug/src/driver/qsvt/qsvt_bin --help
./out/build/clion-clang-debug/src/driver/hadamard/hadamard_test_bin --help
```

- [ ] Commit.

```text
refactor(driver): execute validated typed transforms
```

### Task 23: Remove the legacy IR, finalize exported targets, and verify the milestone

**Files:**
- Rewrite: `src/qsvt_tools/include/circuit.hpp`
- Rewrite: `src/qsvt_tools/include/gates.hpp`
- Delete: `src/qsvt_tools/include/matrix_payload.hpp`
- Delete: `src/qsvt_tools/include/gates/base.hpp`
- Delete: `src/qsvt_tools/include/gates/controlled.hpp`
- Delete: `src/qsvt_tools/include/gates/variant.hpp`
- Delete or replace legacy definitions in: `src/qsvt_tools/include/gates/single_qubit.hpp`
- Delete or replace legacy definitions in: `src/qsvt_tools/include/gates/multi_qubit.hpp`
- Delete or replace legacy definitions in: `src/qsvt_tools/include/gates/projector.hpp`
- Delete: `src/qsvt_tools/src/gates.cpp`
- Delete: `src/qsvt_tools/src/circuit/detail.hpp`
- Delete: `src/qsvt_tools/src/circuit/factories.cpp`
- Delete: `src/qsvt_tools/src/circuit/gate_transforms.cpp`
- Delete migrated definitions from: `src/qsvt_tools/src/circuit/layouts.cpp`
- Delete migrated definitions from: `src/qsvt_tools/src/circuit/standard_builders.cpp`
- Delete migrated definitions from: `src/qsvt_tools/src/circuit/gqsvt_builders.cpp`
- Modify: `src/qsvt_tools/CMakeLists.txt`
- Modify: `src/CMakeLists.txt`
- Modify: `test/CMakeLists.txt`
- Modify: `test/qsvt_tools/CMakeLists.txt`
- Modify: `cmake/PackageProject.cmake`
- Modify: `README.md`
- Modify: `AGENTS.md`
- Modify: `docs/qsvt_correctness_audit.md`
- Modify: `docs/superpowers/specs/2026-07-16-deterministic-typed-dag-design.md`
- Create: `test/install/circuit_core_consumer/CMakeLists.txt`
- Create: `test/install/circuit_core_consumer/main.cpp`
- Create: `test/install/quest_executor_consumer/CMakeLists.txt`
- Create: `test/install/quest_executor_consumer/main.cpp`
- Create: `test/qsvt_tools/circuit_benchmarks.cpp`

**Final target graph:**

Task 23 first introduces the configuration switch:

```cmake
option(quest_qsvt_ENABLE_QUEST
       "Build the QuEST executor and deterministic transforms" ON)
```

Before this task, QuEST remains a required configure dependency for the legacy
aggregate even though the new core's source, public headers, and concrete target
are dependency-clean.

```text
qsvt_circuit_core       -> quest_qsvt::circuit_core
qsvt_quest_executor     -> quest_qsvt::quest_executor
qsvt_transforms         -> quest_qsvt::transforms
qsvt_analysis           -> quest_qsvt::analysis
qsvt_quest_diagnostics  -> quest_qsvt::quest_diagnostics
qsvt_hadamard           -> quest_qsvt::hadamard
qsvt_tools              -> quest_qsvt::qsvt_tools (INTERFACE aggregate)
```

`qsvt_transforms` depends on the core plus QSP conventions/solvers and remains backend-neutral. `qsvt_analysis` contains backend-neutral guarantees; `qsvt_quest_diagnostics` contains QuEST-enabled empirical evaluation. `qsvt_hadamard`, drivers, QuEST diagnostics, and QuEST execution are present only when `quest_qsvt_ENABLE_QUEST=ON`. `qsvt_tools` remains the supported aggregate target so downstream target naming and install layout stay stable.

- [ ] Delete legacy-only tests after their assertions are represented by the new core/executor/route differential suites. Keep no production compatibility adapter.
- [ ] Introduce `quest_qsvt_ENABLE_QUEST` here, after removing or guarding every legacy aggregate, driver, and test dependency which prevents a truthful OFF configure. Keep its default `ON`.
- [ ] Rewrite `circuit.hpp` and `gates.hpp` as supported umbrella headers over the new public files; neither may include `<quest.h>`.
- [ ] Set `EXPORT_NAME` to `transforms`, `analysis`, `quest_diagnostics`, and `hadamard` on the corresponding concrete targets so build-tree and install-tree names match the aliases shown above.
- [ ] Update file sets and exports so every installed header has the dependencies its declaration exposes. Export Boost.MP11/Hana, Eigen, fmt, and range-v3 through the core target; export QuEST only through executor-bearing targets.
- [ ] Generate package dependencies conditionally: a core-only install must not call `find_dependency(QuEST)`, while a QuEST-enabled install must call `find_dependency(QuEST CONFIG)` and run the installed QuEST 4.3 API compatibility probe before importing executor-bearing targets.
- [ ] Guard driver subdirectories, QuEST test runners, QuEST-linked tests, and installation of `qsvt_bin`/`hadamard_test_bin` with `quest_qsvt_ENABLE_QUEST`; the OFF configuration must never reference missing executable targets.
- [ ] Configure with `quest_qsvt_ENABLE_QUEST=OFF`, build `qsvt_circuit_core`, `unit_tests_circuit_core`, and `public_header_checks`, install, and compile the core-only consumer.

```bash
cmake --preset=clion-clang-debug \
  -B out/build/clion-clang-debug-core \
  -Dquest_qsvt_ENABLE_QUEST=OFF \
  -DBUILD_TESTING=ON
cmake --build out/build/clion-clang-debug-core \
  --target qsvt_circuit_core unit_tests_circuit_core public_header_checks \
  --parallel 4
ctest --test-dir out/build/clion-clang-debug-core --output-on-failure \
  -R '^unittests\.circuit_core\.'
cmake --install out/build/clion-clang-debug-core \
  --prefix out/build/clion-clang-debug-core/install
cmake -S test/install/circuit_core_consumer \
  -B out/build/core-only-consumer \
  -DCMAKE_PREFIX_PATH="$PWD/out/build/clion-clang-debug-core/install"
cmake --build out/build/core-only-consumer --parallel 4
```

- [ ] Configure the normal QuEST 4.3 preset, install it, and compile both exported-target consumers.
- [ ] Add opt-in Catch2 benchmarks for construction, freeze, cold execution, preparation, and warm execution at degrees 1, 16, 64, and 128.
- [ ] Assert storage instrumentation proves copy/wrappers add no payload, matrix bytes are degree-independent, native compilation is once per key, homogeneous structured scratch uses one matrix, and logical/scalar growth is linear.
- [ ] Rerun the cavity inverse benchmark with `test/data/matrices/orig/cavity-pc-16x16-i100.h5`, kappa 1500, epsilon 0.001, and the PennyLane polynomial on the same platform/toolchain. Record persistent graph/payload bytes, prepared/native/scratch bytes, state-vector bytes, and measured peak RSS separately; require the verbose selection log to name the 1500/0.001 catalog family and require no unexplained RSS regression above 10%.

```bash
/usr/bin/time -l \
  ./out/build/clion-clang-debug/src/driver/qsvt/qsvt_bin \
  --verbose solve \
  --matrix test/data/matrices/orig/cavity-pc-16x16-i100.h5 \
  --init-state plus \
  --method generalized \
  --inverse-max-error 0.001
```
- [ ] Update the README to retain the model-level `12.56 GiB` expanded versus approximately `64 MiB` unique persistent payload comparison and explain the new prepared-memory categories.
- [ ] Update `AGENTS.md` architecture, execution examples, target names, and test commands to the final typed DAG/QuEST executor API without adding any unimplemented channel API.
- [ ] Correct the duplicate cold-execution sentence in the approved design document, update its scratch wording to the arity-indexed prepared pool, and record the private intrusive `SegmentHandle` refinement required for allocation-free iterative teardown of deep import chains.
- [ ] Require the production source scan to return no matches for removed representation APIs:

```bash
rg -n \
  'CircuitNode|CircuitNodeHandle|root_handle|GateOperation|ControlledGateOperation|GateType|QuantumGate|BasisProjectorOperation|LogicalSubspaceProjectorOperation|\.apply\(.*Qureg|gqsvt_layout_' \
  src/qsvt_tools src/driver
```

Expected: no production matches. Test fixtures may mention removed names only in compile-time absence assertions.

- [ ] Run the complete verification matrix from a clean incremental build.

```bash
cmake --preset=clion-clang-debug
cmake --build out/build/clion-clang-debug --parallel 4
cmake --build out/build/clion-clang-debug \
  --target unit_tests_circuit_core unit_tests_quest_executor \
           unit_tests_qsvt unit_tests_encoding unit_tests_compat \
           unit_tests_hadamard unit_tests_qsp_solvers unit_tests_nlft \
           unit_tests_qsvt_driver unit_tests_hadamard_driver \
  --parallel 4
ctest --preset=test-clion-clang-debug --output-on-failure
cmake --build out/build/clion-clang-debug \
  --target qsp_oracle_validate pennylane_inverse_catalog_validate \
  --parallel 4
cmake --build out/build/clion-clang-debug \
  --target quest-qsvt-docs --parallel 4
cmake --build out/build/clion-clang-debug \
  --target public_header_checks --parallel 4
git diff --check
git status --short
```

- [ ] Inspect every failure and fix only deterministic-DAG milestone regressions; do not widen into the deferred channel layer.
- [ ] Commit the final deletion/export/docs/benchmark checkpoint.

```text
refactor(circuit): retire the legacy deterministic IR
```

## Completion Checklist

- [ ] Every task commit is green and independently reviewable.
- [ ] All registered gates have explicit validation, orientation, formatting, payload visitation, recording, and QuEST lowering coverage.
- [ ] A degree-8105 runtime sequence has bounded template depth and freezes/records iteratively.
- [ ] A 100,000-wrapper circuit freezes, inspects, prepares, and destroys without recursion failure.
- [ ] Standard QSVT and Direct Hermitian, Hermitianized, and Multiplication GQSVT match dense/SVD references and committed py-qsp fixtures.
- [ ] Postselection stays subnormalised until explicit `condition`, and randomized empirical evidence is never labelled certified.
- [ ] Core-only installed consumption works without QuEST; QuEST-bearing installed consumption uses 4.3.
- [ ] Persistent unique matrix bytes remain approximately 64 MiB for the documented degree-100 1024 by 1024 case rather than 12.56 GiB of expanded copies.
- [ ] The full preset tests, oracle validation, docs, public-header checks, install consumers, benchmarks, source scan, and `git diff --check` all pass.
