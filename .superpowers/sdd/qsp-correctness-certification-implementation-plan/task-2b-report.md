# Task 2B implementation report

## Status

Implemented the installed evidence-bearing branch-and-contract root isolator,
critical-point report, and one-sided classification API. Removed the legacy
Newton result/configuration/solver/factory and heuristic merge surface. Remez
now retains incomplete-search diagnostics but cannot claim convergence from
partial, failed, or stationary-zero-region evidence; the QSP solver consumer
also rejects such engaged diagnostics.

## Implementation and files

- `src/qsp_tools/utils/include/critical_points/root_isolation.hpp` adds the
  validated immutable configuration, deterministic narrowest-first scheduler,
  root/zero/unresolved values, per-axis evidence domains, statistics, normalized
  report, and pure `isolate_roots` entry point.
- `src/qsp_tools/utils/include/critical_points/finder.hpp` adds immutable
  critical-point and report values. Classification records full closed
  one-sided first/second-derivative enclosures and deterministic interior point
  witnesses. Local extrema use interval-wide monotonicity; stationary
  inflections additionally require strict representative derivative and
  concavity signs.
- `src/qsp_tools/utils/include/critical_points/types.hpp`,
  `formatters.hpp`, and `src/critical_points.cpp` retain only the new public
  errors/types and distinguish callback-contract, directed-rounding, interval
  arithmetic, and invariant failures.
- `src/qsp_tools/utils/include/critical_points/contractors.hpp` maps malformed
  callback images and failed rounding-guard construction to those distinct
  public errors without changing Task 2A contractor mathematics.
- `src/qsp_tools/utils/include/remez.hpp` consumes `CriticalPointReport`, uses
  certified stationary candidates only from complete searches, records partial
  fallback diagnostics, treats zero regions as incomplete, and makes every
  convergence exit evidence-gated.
- `src/qsp_tools/solvers/include/qsp_solver.hpp` fixes the existing Remez wrapper
  argument order and admits a polynomial only when both `converged` and
  `critical_point_search_complete` are true.
- `src/qsp_tools/utils/CMakeLists.txt` installs `root_isolation.hpp` through the
  authoritative FILE_SET and removes `interval_newton.hpp`.
- `test/qsp_tools/critical_root_isolation_tests.cpp`,
  `critical_finder_tests.cpp`, `critical_contractor_tests.cpp`,
  `unit_tests_remez.cpp`, and `unit_tests_qsp_solvers.cpp` independently cover
  reports, resource drains, evidence axes/locality, close roots, error routing,
  deterministic ordering, classification, transitional Remez behavior, and
  consumer admission.
- `test/qsp_tools/CMakeLists.txt` registers the new isolation tests and removes
  the obsolete Newton source/helper.
- Deleted the authorized obsolete files
  `src/qsp_tools/utils/include/critical_points/interval_newton.hpp`,
  `test/qsp_tools/critical_interval_newton_tests.cpp`, and
  `test/qsp_tools/critical_test_helpers.hpp`; no wrapper or alias remains.

## TDD RED evidence

Tests were added before their production surfaces or behavior.

1. Initial report/scheduler RED:

   `cmake --build out/build/unix-clang-debug-core --target unit_tests_critical --parallel 4`

   returned exit 1 with
   `fatal error: 'critical_points/root_isolation.hpp' file not found`. The tests
   already named the immutable report/configuration, all four zero-budget
   drains, split no-loss behavior, evidence axes, close-root separation,
   zero-region representation, failures, stalls, and deterministic ordering.

2. Initial critical-report/classification RED used the same build command and
   failed because the rewritten tests required the not-yet-defined
   `CriticalPointReport`, report termination/unresolved/zero-region accessors,
   and `OneSidedClassificationEvidence` API. After the review refinement, the
   same command returned exit 1 first for missing
   `classification_proof_complete`, then for missing representative-point
   evidence accessors. These REDs preceded the closed-side/representative proof
   implementation.

3. Review error/statistics RED:

   `cmake --build out/build/unix-clang-debug-core --target unit_tests_critical --parallel 4`

   returned exit 1 with diagnostics including
   `no member named 'CallbackFailure' in 'CriticalPointError'`,
   `no member named 'DirectedRoundingFailure' in 'CriticalPointError'`, and no
   `queue_budget_exhaustions` statistics accessor.

4. Remez fail-closed RED:

   `./out/build/unix-clang-debug-core/test/qsp_tools/unit_tests_remez '[polynomial]'`

   returned exit 1 at `REQUIRE_FALSE(result.converged)` with expansion
   `!true`, proving that the negligible-error exit bypassed stationary-search
   evidence.

5. Optional-consumer RED:

   `cmake --build out/build/unix-clang-debug-core --target unit_tests_qsp_solvers --parallel 4`

   returned exit 1 with `error: no matching function for call to
   'remez_approximation'`; the diagnostic showed the consumer passed
   `(fun, a, b, degree, rem_config)` to the public
   `(fun, degree, a, b, params)` wrapper. This compile RED was exposed only
   when the new consumer-level evidence regression instantiated `approximate`.

6. A post-fix interval regression was separately observed and corrected. The
   Remez interval test failed one endpoint assertion after the negligible-error
   diagnostic stored raw `|E| ~= 3.27e-17`. Restoring the prior conservative
   `abs_tolerance` error estimate fixed the endpoint contract without changing
   the new incomplete/converged flags.

## Focused GREEN evidence

- `unit_tests_critical '[classification]'`: all 67 assertions in 11 test cases
  passed, including repeated `x^4`, stationary-inflection `x^3`, coarse partial,
  zero region, and the loose-enclosure counterexample.
- `unit_tests_critical '[root_isolation][evidence]'`: all 8 assertions in 2
  test cases passed, including atomic evidence/domain replacement.
- Queue-cap preflight/no-loss focus: all 10 assertions passed; the two separated
  root images were written directly to unresolved output and recorded maximum
  queue occupancy never exceeded the configured cap.
- Callback/directed-rounding error focus: all 13 assertions passed.
- Target-width duplicate-normalization mutation: all 3 assertions passed.
- `unit_tests_remez '[polynomial]'`: all 17 assertions passed. Exact quadratic
  and constant diagnostics remain engaged but have incomplete critical evidence
  and `converged == false` where stationary zero/partial evidence remains.
- `unit_tests_remez '[interval]'`: all 22 assertions passed, including fallback
  scan and abort policy.
- `unit_tests_qsp_solvers '[qsp_solver][remez][evidence]'`: the consumer-level
  null-admission assertion passed.

## Final verification

- `cmake --build out/build/unix-clang-debug-core --target unit_tests_critical unit_tests_remez unit_tests_qsp_solvers public_header_checks --parallel 1`
  returned exit 0. A separate
  `cmake --build out/build/unix-clang-debug-core --target public_header_checks --parallel 1`
  also returned exit 0 and compiled the generated
  `critical_points_root_isolation_hpp` public-header translation unit.
- `./out/build/unix-clang-debug-core/test/qsp_tools/unit_tests_critical`:
  all 380 assertions in 34 test cases passed.
- `./out/build/unix-clang-debug-core/test/qsp_tools/unit_tests_remez`:
  all 48 assertions in 3 test cases passed.
- `./out/build/unix-clang-debug-core/test/qsp_tools/unit_tests_qsp_solvers`:
  all 2,990 assertions in 19 test cases passed.
- `git diff --check` returned exit 0.
- The recurring shell-startup `(eval):5: parse error near 'end'`, Catch2
  `__COUNTER__ is a C2y extension` warnings, and Ninja dependency-log
  `premature end of file; recovering` warning are environment/build-tree noise;
  all reported commands returned their stated statuses.

## No-loss and evidence self-review

- Each live item retains interval, existence/uniqueness evidence with its own
  proof domain, contractor provenance, lineage, depth, and iteration count.
  Range exclusion is the only proof that drops a branch. Resource limits move
  the current and every pending/root-preserving image to unresolved output.
- Prospective queue occupancy and child lineage/depth arithmetic are checked
  before child-vector allocation or work-queue mutation. Queue exhaustion
  drains pending work and materializes child reports directly; it never first
  overfills the live queue.
- Extended Newton, Krawczyk, and scalar Hansen--Sengupta run in the binding
  order. Separate extended components receive deterministic child lineages;
  scheduling selects the narrowest live interval with endpoint/lineage ties.
- Existence, uniqueness, target width, unresolved state, and report termination
  remain independent. Repeated roots retain exact singleton existence but no
  fabricated simple-root uniqueness. Root-free domains are complete successes.
- Duplicate normalization is limited to enclosures sharing the same exact
  singleton witness. Evidence and its domain are selected atomically by
  deterministic strength/locality order; ExactPoint outranks ExactEndpoint,
  which outranks strict inclusion and endpoint sign change. The exact interval
  intersection and conservative target-width evidence are retained.
- Full closed-side first-derivative enclosures prove local extrema without
  excluding multiplicity. A stationary inflection additionally needs same-sign
  full-side first derivatives, opposite full-side concavity, and strictly
  signed first/second derivative evaluations at deterministic interior
  singleton representatives. A loose enclosure whose bounds merely straddle a
  desired sign therefore remains `Undetermined`; any stationary zero region
  blocks classification-proof completeness.
- Callback-supplied `unexpected` values propagate unchanged. Empty/non-finite
  callback images are `CallbackFailure`; failed rounding guards are
  `DirectedRoundingFailure`; internal invalid interval operations remain
  `IntervalArithmeticFailure` or `ArithmeticInvariantFailure`.
- `rg` over `src/qsp_tools` and `test/qsp_tools` found no legacy Newton/result,
  finder factory, heuristic root merge, or deleted-header reference. The
  critical implementation contains no unchecked `.value()` or exception-based
  control flow.

## Transitional Remez behavior and concerns

- Under `UseEndpointCandidates`, Remez deliberately returns an engaged
  diagnostic result after a partial/zero-region stationary search, but both
  `critical_point_search_complete` and `converged` are false. Under `Abort`, the
  same incomplete evidence returns `nullopt`. `QSPSolverInterface::approximate`
  independently checks both flags, so optional engagement cannot admit a
  polynomial. A complete Remez report/exchange certificate remains Task 3.
- No correctness concern is known within the Task 2B scope. The active manual's
  implementation-evidence paragraph still names the deleted legacy header;
  documentation migration was explicitly excluded from this task and should be
  updated with the later certification documentation work.

## Protected inputs

Protected files remain byte-identical. SHA-256:

- `plan/qsvt_correctness_audit.md` =
  `d3830a8ec225f507b74026dc1f597edd85dd995a42493030891c4477201ea725`.
- `CMakeUserPresets.json` =
  `cb710629b89912146a02944e73c39968174b01597af745741853596086b69b97`.

The protected audit remains untracked and is not staged.
