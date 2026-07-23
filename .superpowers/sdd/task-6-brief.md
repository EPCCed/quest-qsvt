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

