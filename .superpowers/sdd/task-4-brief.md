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
`MultiQubitPhaseFlip`, `PauliString`, and `ProjectorReflection`. Their adjoint
orientation canonicalizes to `forward`. Every other gate toggles orientation.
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

