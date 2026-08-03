# Content Identity and Test Infrastructure

This document records the value-identity and test-infrastructure contracts used
by the deterministic circuit DAG. These contracts are implementation details;
public payload factories, handles, circuit expressions, and prepared-execution
APIs remain the supported boundaries.

## Payload descriptors and numerical content

A matrix-bearing payload has two immutable parts:

- numerical content, which is eligible for sharing; and
- a descriptor containing the validation bounds, numerical-environment
  fingerprint, and other evidence produced when that payload was admitted.

Descriptors remain distinct when independently admitted values carry different
evidence. Their numerical storage may nevertheless be shared. Exact content
equality is kind-safe and compares the payload kind, dimensions, and every
finite value bit-for-bit after normalizing `-0.0` to `+0.0`. Matrix-bearing
factories reject non-finite values before constructing a payload.

Each numerical content allocation retains a private two-lane 64-bit
`ContentDigest` over its canonical words. The digest only selects candidates:
every digest match is confirmed by the full exact comparison. A digest
collision can therefore add comparison work but cannot merge unequal values.
Typed content pointers provide a transient fast path when two handles already
refer to the same allocation; pointer values are never semantic identifiers.
There is no global interner or mutable process registry.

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
each exact value, and native caches use that ID together with the representation
and orientation. IDs are preparation-local, rank-local, nonserialized, and not
stable across traversals. Every MPI rank builds and consumes its own catalog;
no identity collective or cross-rank ID comparison is required for equivalent
execution.

`CircuitStorageStats` keeps two views separate:

- `unique_*_payload_*` and `total_unique_payload_bytes` describe exact-content
  categories; and
- `physically_retained_*` plus `payload_descriptor_evidence_*` describe the
  allocations actually retained by the inspected circuit closure.

`total_unique_persistent_host_bytes` combines graph capacity, physically
retained content, and descriptor/evidence storage without counting an
exact-content category a second time. Native QuEST storage, simulator state,
allocator overhead, and process RSS remain separate measurements.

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
Move operations transfer cleanup ownership, and the `noexcept` destructor makes
a best-effort cleanup attempt.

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
