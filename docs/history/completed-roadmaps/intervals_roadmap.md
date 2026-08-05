# Interval Library Modernization Roadmap

> **Historical completed roadmap.** This staged implementation record is kept
> for provenance, not as current user guidance. See the
> [active interval guide](../../intervals.md) for the shipped contract.

This document is the staged status tracker for bringing the QuEST-QSVT interval
arithmetic library up to Moore/mbeutel-level quality and coverage while keeping
the implementation idiomatic C++23.

Stages 0-8 are implemented on the `modern-interval-library` branch. Production
QSP/QSVT interval arithmetic now uses `quest_qsvt::intervals` instead of
Boost.Interval.

## References

- Moore-style interval rigor:
  `/home/erich/Projects/quest-qsvt/docs/theory/1611.09567v1.pdf`
- mbeutel reference implementation:
  `/home/erich/Projects/quest-qsvt/docs/theory/intervals-master`
- Current interval feature baseline: `modern-interval-library` worktree,
  especially `src/intervals/include/intervals.hpp`,
  `test/intervals/`, and `docs/intervals.md`

## Current Baseline

The interval feature branch already establishes a useful foundation:

- CMake target: `quest_qsvt::intervals`
- Public include: `<intervals.hpp>`
- Namespace: `quest_qsvt::intervals`
- Endpoint types: `float`, `double`, and `long double`
- Core types: `interval<T>` and `decorated_interval<T>`
- Decorations: `ill`, `trv`, `def`, `dac`, and `com`
- Rounding guard: `scoped_rounding`, with strict upward rounding required for
  interval operations
- Current bare interval operations: construction, empty intervals, lower/upper,
  width, midpoint, containment, zero containment, overlap, hull, intersection,
  bisection, unary `+/-`, `+`, `-`, `*`, `/`, reciprocal, powers, measurements,
  `abs`, `sqrt`, `cbrt`, `exp`, `log`, inverse trigonometric functions,
  trigonometric functions, integer rounding helpers, and `frac`
- Current decorated operations: decorated arithmetic plus decorated
  elementary functions
- Logic and user utilities: finite `set<T>`, set-valued boolean logic, signs,
  constraints, parser support, and `{fmt}` support for bare intervals,
  decorated intervals, signs, finite sets, and parser results

The former production Boost.Interval call-site cluster in QSP critical-point
and Remez utilities has been migrated to this library. Boost.Interval is no
longer a production or test dependency.

## Design Principles

- Prefer small, composable C++23 components over a single monolithic header.
- Preserve value semantics and make invalid states explicit.
- Use `constexpr` where the operation does not depend on runtime rounding mode.
- Use concepts and named endpoint policies instead of ad hoc SFINAE.
- Use STL algorithms/ranges when they make data flow clearer.
- Use `{fmt}` for user-visible formatting and `spdlog` only for diagnostics.
- Use `std::expected` for recoverable parse/configuration failures.
- Use Boost.MP11 and Boost.Hana for real compile-time structure, such as
  endpoint policy tables, type lists, and generated coverage checks.
- Avoid metaprogramming when ordinary functions or algorithms are clearer.
- Prefer table-driven and property-style tests over isolated examples.
- Keep migrated QSP/QSVT call sites covered by containment and numerical
  regression tests before extending interval-dependent solver behavior.

## Target Sub-Library Shape

The interval sub-library is split by responsibility. `intervals.hpp` remains
the stable aggregator include.

| Header area | Responsibility |
| --- | --- |
| `core` | `interval<T>`, empty-state invariants, observers, construction |
| `decorated` | `decorated_interval<T>`, decoration propagation, NaI policy |
| `rounding` | `scoped_rounding`, rounding-mode probes, directed operations |
| `traits` | endpoint concepts, endpoint traits, common-type policy |
| `arithmetic` | unary/binary arithmetic, reciprocal, powers, scalar promotion |
| `set_ops` | hull, intersection, overlap, bisect, magnitude, mignitude |
| `math` | elementary functions and containment policies |
| `logic` | set-valued comparisons, Boolean predicates, `if_else`, constraints |
| `sign` | sign enum/set, sign classification, sign-aware helpers |
| `algorithm` | future finite enumeration, interval indexing helpers, utility algorithms |
| `parse` | string input, exact/inexact parse results, error reporting |
| `format` | `{fmt}` formatters and formatting policy |

Tests should be split to match these responsibilities. Each module should have
focused unit tests and, where useful, shared oracle/property helpers.

## Coverage Matrix

| Feature area | Current state | mbeutel inspiration | Moore-quality target | Stage |
| --- | --- | --- | --- | --- |
| Header organization | Focused public headers under `include/intervals` and `detail` | Focused headers under `include/intervals` and `detail` | Stable aggregator plus small cohesive headers | 1 |
| Endpoint policy | `float`, `double`, `long double` | Generic scalar/integer support | Explicit endpoint concepts and optional future multiprecision backend | 6 |
| Directed rounding | Guarded upward mode, basic downward helpers | Not the main focus | Probed, tested, documented containment guarantees | 2 |
| Empty intervals | Supported and canonicalized | Interval value semantics | Fully covered across all operations | 2-5 |
| Decorations | Basic IEEE-style decoration set | Not central | Consistent decoration propagation for every public operation | 3-5 |
| Basic arithmetic | `+`, `-`, `*`, `/` | Scalar and bound combinations | Complete mixed scalar/interval behavior with containment tests | 3 |
| Set operations | Hull, intersection, overlap, bisect | Interval/set helpers | N-ary helpers and documented empty behavior | 3 |
| Relational logic | Set-valued relations and bool predicates | `set<bool>`, `possibly`, `always`, `never` | Set-valued truth for uncertain comparisons | 4 |
| Finite sets | Implemented for trait-provided small domains | `set<T>` for bool/enums/signs | Finite set API for logic and branch analysis | 4 |
| Sign support | `sign` enum, sign sets, scalar and interval classification | `sign` enum and sign sets | Sign classification for scalar and interval values | 4 |
| Constraints | Implemented relation narrowing helpers | `constrain`, composed relations | Interval narrowing with explicit satisfiable/unsatisfiable outcomes | 4 |
| Elementary functions | Expanded implemented function set with containment tests | `cbrt`, powers, trig, rounding helpers | Proven enclosures and documented libm/argument-reduction policy | 5 |
| Parsing | Implemented interval literal parser | Not central | `std::expected` parser with exact/inexact status | 7 |
| Formatting | `{fmt}` for intervals, decorated intervals, sets, signs, and parse results | Stream examples | `{fmt}` specs for bare, decorated, sets, and parse round trips | 7 |
| Algorithms | Deferred utility area | `enumerate`, `at` | Utility algorithms for finite sets and integer intervals where supported | Future |
| Boost replacement | Complete | N/A | Production and test dependencies removed after coverage migration | 8 |

## Staged TODO

### Stage 0: Roadmap and Acceptance Baseline

- [x] Keep this document as the single source of staged interval-library TODOs.
- [x] Add a short status section to `docs/intervals.md` after source work
      begins, linking back to this roadmap.
- [x] Decide per phase whether the work is source refactor, behavior expansion,
      test expansion, or migration.
- [x] Keep source changes out of this documentation-only phase.

Acceptance:

- `docs/intervals_roadmap.md` exists.
- The roadmap states the current baseline, target quality bar, coverage matrix,
  and staged future work.
- No C++ or CMake source changes are part of this stage.

### Stage 1: Header Reorganization

- [x] Reduce `intervals.hpp` to a stable public aggregator.
- [x] Move interval core, decorated intervals, rounding, traits, arithmetic,
      set operations, math, logic, sign, parsing, and formatting into focused
      headers.
- [x] Keep public symbols in `quest_qsvt::intervals`.
- [x] Keep implementation-only helpers in `quest_qsvt::intervals::detail`.
- [x] Preserve the CMake target name and public include behavior.
- [x] Split the existing interval tests by responsibility.

Acceptance:

- Public users can still include `<intervals.hpp>`.
- Focused headers can be included independently where appropriate.
- No behavior changes are intentional in this stage.
- Existing interval tests pass after the split.

### Stage 2: Correctness Harness

- [x] Add oracle-style test helpers that compare enclosure behavior against
      independent formula, sample, and Boost.Multiprecision test computations.
- [x] Add representative endpoint tables for finite values, infinities, signed
      zero, narrow intervals, wide intervals, empty intervals, and zero-crossing
      intervals.
- [x] Add directed-rounding probes for arithmetic and elementary math functions
      that depend on platform rounding behavior.
- [x] Document operations that are `constexpr` versus operations that require a
      live `scoped_rounding` guard.
- [x] Make containment the primary test assertion, not exact endpoint equality,
      unless exactness is part of the contract.

Acceptance:

- Each arithmetic/math operation has containment tests.
- Rounding preconditions are tested and documented.
- Unsupported platform behavior fails loudly instead of silently weakening
  interval guarantees.

### Stage 3: Arithmetic and Set Operations

- [x] Complete mixed scalar/interval promotion through endpoint concepts and
      common-type policy.
- [x] Add `square`, `cube`, `reciprocal`, integer powers, and general `pow`
      overloads where containment can be guaranteed.
- [x] Add n-ary `hull` and `intersection` helpers using STL algorithms/ranges.
- [x] Add `magnitude`, `mignitude`, radius, and related interval measurements
      when useful for QSP/QSVT numerical checks.
- [x] Ensure empty intervals and decorated intervals have explicit behavior for
      every new operation.

Acceptance:

- Arithmetic supports interval/interval, interval/scalar, and scalar/interval
  forms where mathematically meaningful.
- Zero-crossing division and reciprocal behavior are explicitly tested.
- Decorated operations match the bare operation containment while degrading
  decorations conservatively.

### Stage 4: Logic, Signs, Sets, and Constraints

- [x] Add a finite `set<T>` abstraction for small value sets such as `bool`,
      enums, and interval signs.
- [x] Add `set<bool>` truth helpers: `possibly`, `possibly_not`, `always`,
      `never`, `contingent`, and `vacuous`.
- [x] Make interval relational operations available as set-valued truth instead
      of lossy `bool` answers where uncertainty is possible.
- [x] Add a `sign` enum and sign-set classification for scalar and interval
      values.
- [x] Add `if_else` for set-valued conditions.
- [x] Add `constrain` helpers for scalar and interval relations, including
      satisfiable, unsatisfiable, and unchanged outcomes.
- [x] Use mbeutel's `test-set.cpp`, `test-sign.cpp`, `test-algorithm.cpp`, and
      constraint sections in `test-interval.cpp` as coverage inspiration.

Acceptance:

- Uncertain comparisons are represented explicitly.
- Constraints never silently invent values outside the original intervals.
- Logic and constraint APIs have examples that read declaratively.

### Stage 5: Elementary Function Expansion

- [x] Extend function coverage beyond `abs`, `sqrt`, `exp`, and `log`.
- [x] Add `cbrt`, powers, `floor`, `ceil`, `round`, and `frac`.
- [x] Add trigonometric and inverse trigonometric functions only after the
      argument-reduction and wide-interval containment strategy is documented.
- Hyperbolic functions remain deferred until the same containment standard is
  met; they are not required for the implemented Stage 5 surface.
- [x] For each implemented function, document domain behavior, empty behavior,
      decoration behavior, and rounding dependency.

Acceptance:

- Every elementary function has domain, containment, and decoration tests.
- Wide intervals and periodic functions are tested against known hard cases.
- Any function whose containment depends on platform libm behavior has a probe
  or is guarded as unsupported on that platform.

### Stage 6: Endpoint Policy and Genericity

- [x] Keep `float`, `double`, and `long double` as the initial production
      endpoints.
- [x] Introduce endpoint concepts that separate IEEE floating endpoints,
      integral endpoints, and optional multiprecision endpoints.
- [x] Use Boost.MP11/Hana to define endpoint/type coverage tables and generate
      repetitive test cases.
- [x] Decide whether integral intervals are in scope for production or only for
      finite algorithms inspired by mbeutel.
- [x] Treat MPFR/multiprecision endpoints as optional future backend work unless
      QSP/QSVT call sites require them.

Acceptance:

- Adding a new endpoint type requires specializing a policy, not editing every
  algorithm.
- Tests cover every supported production endpoint.
- Unsupported endpoint types fail with clear concept diagnostics.

### Stage 7: Parsing, Formatting, and User-Facing Utilities

- [x] Add a parser for interval literals only after the core semantics settle.
- [x] Return `std::expected` from parsing APIs with structured parse errors.
- [x] Track exact versus inexact input conversion where that affects interval
      containment.
- [x] Extend `{fmt}` support to new public types such as decorated intervals,
      finite sets, signs, and parser results.
- [x] Add round-trip tests where exact round trips are part of the contract.

Acceptance:

- Invalid input produces a recoverable diagnostic.
- Formatting is stable enough for tests, logs, and documentation examples.
- Parsing never creates a narrower interval than the input justifies.

### Stage 8: Boost.Interval Replacement

- [x] Inventory all current Boost.Interval call sites in QSP/QSVT code.
- [x] Map each call site to required operations in the new interval library.
- [x] Add focused regression tests for critical points, interval derivatives,
      polynomial approximation, and solver paths before migration.
- [x] Replace Boost.Interval one call site cluster at a time.
- [x] Keep adapters temporary and delete them once all call sites migrate.
- [x] Remove Boost.Interval from interval test oracles and project package
      dependencies.

Acceptance:

- Every migrated call site has equivalent or stronger containment tests.
- QSP/QSVT numerical tests pass with the new interval library.
- Boost.Interval is no longer required by production or test code.

## Testing Strategy for Source Work

Future implementation phases should follow test-driven development:

1. Add or update focused tests for the new behavior.
2. Run the targeted interval test binary and confirm the new test fails for the
   expected reason.
3. Implement the smallest behavior that satisfies the test.
4. Run the targeted interval tests.
5. Run the relevant QSP/QSVT regression tests before any migration step.
6. Run `git diff --check` before reporting completion.

Use containment assertions as the default for interval math. Exact endpoint
assertions are appropriate only for construction, empty canonicalization,
integer-exact operations, and operations whose endpoint exactness is a stated
contract.

## Implementation Workflow for Later Phases

When this roadmap enters source implementation, use
`superpowers:subagent-driven-development` for independent tasks where possible:

- One agent can split headers while preserving behavior.
- One agent can design the oracle/property test harness.
- One agent can expand finite sets, signs, and logic.
- One agent can work on elementary functions after the correctness harness is
  available.

Review between stages. Do not batch a broad refactor, new APIs, and Boost
migration into the same change.

## Current Non-Goals

- Do not remove Boost.MP11, Boost.Hana, Boost.Multiprecision, or Boost.Scope;
  they are independent dependencies still used by the project.
- Do not add new runtime dependencies for interval arithmetic.
