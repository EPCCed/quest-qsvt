# Content Identity and Test Infrastructure

This document records the value-identity and test-infrastructure contracts used
by the deterministic circuit DAG. These contracts are implementation details;
public payload factories, handles, circuit expressions, and prepared-execution
APIs remain the supported boundaries.

## Payload descriptors and content

Factory-admitted payloads separate shareable content from their immutable
descriptors. Matrix-bearing descriptors retain validation bounds,
numeric-environment fingerprints, and other admission evidence. Independently
admitted descriptors remain distinct when their evidence differs, even when
their equal numerical content shares storage.

Exact content has a kind-specific canonical form:

- matrix and vector payloads include their content kind, dimensions, and every
  finite complex value bit-for-bit after normalizing `-0.0` to `+0.0`;
- Pauli payloads include their content kind and exact admitted Pauli string;
  and
- coordinate projectors include the coordinate-projector kind, power-of-two
  dimension, and exact ascending basis-index sequence. Their factory rejects
  out-of-range or duplicate indices before sorting the accepted sequence.

Isometry- and dense-projector wrappers derive content equality from their
nested isometry or dense-projector content while retaining their own wrapper
descriptor. Matrix-bearing factories reject non-finite values before
constructing a payload.

Each shareable matrix/vector, Pauli, or coordinate canonical form has a private
two-lane 64-bit `ContentDigest`. The digest only selects candidates: every
digest match receives a full kind-specific exact comparison.
Coordinate-projector matches therefore confirm both dimension and the complete
canonical index sequence. A collision can add comparison work but cannot merge
unequal values. Typed content pointers provide a transient fast path when two
handles already refer to the same allocation; pointer values are never
semantic identifiers. There is no global interner or mutable process registry.

UUIDs are intentionally not used here. A random UUID identifies one creation
event, so equal values would normally receive different UUIDs. A UUID derived
from content would be another finite digest and would still require exact
collision confirmation. Neither form improves value deduplication.

## Canonicalization domains

Freezing uses a local `ContentPool`. Equal payloads encountered while building
one frozen domain share numerical storage, while their descriptors and evidence
remain independently retained. Copy, adjoint, control, shift, and imported
frozen segments preserve O(1) graph composition. Independently frozen imports
may consequently retain separate host allocations even when their values are
equal.

QuEST preparation canonicalizes again across the complete circuit traversal,
including imported segments. First encounter assigns an opaque `ContentId` to
each exact numerical or structural value. IDs are preparation-local,
rank-local, nonserialized, and not stable across traversals. Every MPI rank
builds and consumes its own catalog; no identity collective or cross-rank ID
comparison is required for equivalent execution. Coordinate-cover compilation
uses the coordinate projector's `ContentId`, so independently admitted equal
coordinate projectors compile one cover within the preparation.

Native compilation and application/proof identity are separate layers:

- `NativeMatrixKey` is `{ContentId, NativeRepresentation, Orientation}`.
- The tagged `ApplicationKey` alternatives keep their semantic fields
  disjoint: dense and diagonal applications use `ContentId` plus orientation;
  structured projectors use `ContentId`, normalized phase, orientation,
  projector view, and transform; coordinate projectors use `ContentId`,
  normalized phase, orientation, and transform; Pauli applications use
  `ContentId`, normalized phase, orientation, and string/gadget mode; inline
  gates use gate ordinal, orientation, and the normalized parameter count and
  words.

The alternative tag distinguishes dense from diagonal applications even where
their fields have the same shape. Phase and inline parameter words normalize
signed zero. These keys identify the exact proof/application semantics; their
phase, view, transform, mode, and parameter fields are not optional cache
optimizations.

`CircuitStorageStats` keeps two modeled views separate:

- `unique_*_payload_*` and `total_unique_payload_bytes` describe exact-content
  categories; and
- `physically_retained_*` reports modeled backing counts and bytes, keyed once
  per physically retained content token, while
  `payload_descriptor_evidence_*` reports descriptor counts and shell bytes
  using `sizeof`.

Coordinate-projector logical exact-content/category bytes use
`basis_indices.size() * sizeof(std::size_t)`. Its physically retained content
instead uses `basis_indices.capacity() * sizeof(std::size_t)`, so basis-index
vector spare capacity appears only in the physical view and the persistent
total, never in the logical exact-content category.
`total_unique_persistent_host_bytes` combines graph capacity, modeled
physically retained content, and descriptor/evidence shell bytes without
counting an exact-content category a second time. This is a bounded
persistent-host model, not allocator-accurate allocation accounting or a
process RSS measurement. It includes the explicitly modeled graph and
coordinate-vector capacities, but excludes shared-pointer control blocks,
content-object shells, allocator metadata, the root `Circuit` handle,
unmodeled container capacity, native/prepared backend resources, and simulator
state.

## Temporary test storage

Tests create isolated sandboxes through the move-only `TempDirectory` in
`test/support/test_helpers.hpp`:

```cpp
auto sandbox = test::support::TempDirectory::create("json-reader");
REQUIRE(sandbox);
auto input = sandbox->child("input.json");
REQUIRE(input);
```

`create()` validates that the prefix is one non-empty path component, queries
`std::filesystem::temp_directory_path(error_code)`, and creates
`quest-qsvt-<prefix>-<uuid>` with Boost.UUID's cryptographically strong
[`random_generator`](https://www.boost.org/doc/libs/latest/libs/uuid/doc/html/uuid.html).
The UUID is version 4 with the RFC random variant. A local generator per call
means threads and MPI ranks share no mutable generator state.

The factory claims the directory atomically with `create_directory` and retries
at most 16 UUID candidates when a name already exists. Entropy, temporary-root,
creation, and retry failures are returned as `TempError`; they are not core
exception control flow. `child()` accepts only one safe path component.
`cleanup()` is explicit, idempotent, and retains ownership if removal fails.
Move construction transfers ownership and empties the source. Transactional
move assignment first cleans the destination and transfers only after that
cleanup succeeds; if cleanup fails or throws, both objects retain their
original roots. The `noexcept` destructor makes a best-effort cleanup attempt.

## QSVT test layout and private-header access

`test/qsvt_tools/CMakeLists.txt` is a dispatcher. Responsibility-local targets
live in these directories:

```text
test/qsvt_tools/
|- circuit/
|- executor/
|- encoding/
|- transforms/
|- pauli/
|- hadamard/
|- benchmarks/
|- support/
`- cmake/
```

Tests use CMake header file sets instead of test-side
`target_include_directories()`. The four non-installed access targets are
`qsvt_circuit_test_access`, `qsvt_executor_test_access`,
`qsvt_transform_test_access`, and `qsvt_hadamard_test_access`. Each target
stages only its declared production-private headers into an isolated build-tree
root and propagates that root through a private header file set. Configure-time
contracts check the exact manifests, private transitive dependencies, and
direct consumer includes, and reject any test CMake file that reintroduces an
include-directory command. Public production targets must not expose private
headers merely to make a test compile.
