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

