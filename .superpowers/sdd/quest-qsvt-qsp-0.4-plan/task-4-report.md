# Task 4 report: deterministic Weiss tasking

## Status and scope

Implemented deterministic Weiss tasking without changing the public solver API,
NLFT, or `qsp_solver`:

- literal production cutoffs are 16,384 pointwise samples and 65,536 residual
  pair operations, with compile-time assertions and private boundary probes;
- validation, demodulation, logarithm, and exponential kernels use disjoint
  indexed slots, `noexcept` task callbacks, fixed block routing, and ascending
  post-join failure selection;
- the residual uses one indexed slot and upward-rounding guard per lag, preserves
  `a` then `b` and ascending-left accumulation order, and performs the final
  outward l1 reduction serially in coefficient order;
- FFTs, refinement, report construction, logging, allocation, and logical
  accounting remain serial;
- logical workspace now charges the actual indexed status and residual-result
  slot types at their simultaneous peak; lexical scopes end each stage vector
  before the next stage or nested interpolation, and all size arithmetic is
  checked;
- direct interpolation and completion enter/reuse `task_runtime::run_session`;
  certified disc-norm admission remains the first intact nested subgraph;
- instrumentation is confined to the non-installed
  `qsp_weiss_task_test_access` target. Production policy is compile-time empty;
  installed definitions contain no hook or runtime atomic. Report-producing
  completion is not policy-parameterized and exposes no policy seam.

## TDD evidence

Genuine RED 1:

```text
cmake --build out/build/clion-clang-debug --target unit_tests_weiss_tasks --parallel 1
weiss_task_tests.cpp:5:10: fatal error: 'weiss_task_test_access.hpp' file not found
```

Genuine RED 2 after adding the private fixture contract:

```text
cmake --build out/build/clion-clang-debug --target unit_tests_weiss_tasks --parallel 1
weiss_task_test_access.hpp:134:57: error: no member named 'complete_with_policy'
in 'qsp_tools::weiss::details::WeissCompletionReportFactory'
```

Fix-round RED accounting:

```text
Weiss workspace model charges its actual indexed slot types
CHECK(*modeled == expected)
with expansion: 16528 == 16552
239 assertions passed, 1 failed
```

Fix-round RED installed authority:

```text
cmake.compile_failure.qsp_authority.weiss_policy_completion
negative compile target qsp_authority_weiss_policy_completion_probe
compiled without the required rejection
```

Fix-round GREEN (all Ninja builds serialized with `--parallel 1`):

```text
unit_tests_weiss_tasks (OpenMP, final): 242 assertions in 9 test cases passed
cmake.compile_failure.qsp_authority.weiss_policy_completion: 1/1 passed
unit_tests_weiss_tasks (OpenMP disabled, final production): 242 assertions in 9 test cases passed
unit_tests_weiss: 319 assertions in 18 test cases passed
unit_tests_qsp_task_runtime: 779 assertions in 11 test cases passed
```

Fix-round 2 acceptance RED:

```text
Weiss public completion crosses both production task cutoffs
CHECK(result->final_grid_size() == pointwise_task_cutoff)
with expansion: 64 == 16384

weiss_task_tests.cpp: error: no member named 'pointwise_stage'
in namespace 'qsp_tools::weiss::task_fixture'
```

Fix-round 2 acceptance GREEN:

```text
unit_tests_weiss_tasks (OpenMP): 341 assertions in 11 test cases passed
full focused runtime: 0.32 s
unit_tests_weiss_tasks (OpenMP disabled): 341 assertions in 11 test cases passed
unit_tests_weiss: 319 assertions in 18 test cases passed
```

Fix-round 3 multi-block RED:

```text
Weiss log and exponential task stages join lexical failures
CHECK(count >= 4 * block_grain)
with expansion: 32 >= 16384
CHECK(lower_failure_index / block_grain != upper_failure_index / block_grain)
with expansion: 0 != 0
```

Fix-round 3 multi-block GREEN:

```text
unit_tests_weiss_tasks (OpenMP): 353 assertions in 11 test cases passed
full focused runtime: 0.39 s
unit_tests_weiss_tasks (OpenMP disabled): 353 assertions in 11 test cases passed
```

## Determinism, resources, and fenv

Private forced-policy fixtures compare intermediate interpolation and residual
kernels forced serial versus tasked at 1/2/4 threads. Public completion compares
1/2/4-thread results and requires exact coefficients, full certified disc-norm
reports and resource evidence, gap/residual/termination, iteration, grid,
workspace, and work accounting. Exact-capacity admission succeeds and reports
the modeled final/peak bytes; one byte less returns typed `WorkspaceLimit`
before pointwise/residual work. Tests also cover nested and concurrent direct
completion, safe resource-limited admission, dual typed/resource failures with
ascending selection, cleanup, and caller `FE_DOWNWARD` restoration. Residual
observations require `FE_UPWARD` inside every coefficient operation and exact
equality of serial and tasked outward bounds.

The public cutoff fixture is the degree-256 monomial
`B(z) = (31/32) z^256`. Its certified gap forces one iteration on a 16,384
grid, so validation, demodulation, logarithm, and exponential take the literal
production pointwise route. After exact trimming, `B` has one stored
coefficient; the actual production residual estimate is therefore
`257^2 + 1^2 = 66,050` pair operations, above the 65,536 residual cutoff. The
test compares the complete report, termination, norm evidence, and all resource
fields exactly at 1/2/4 threads while retaining caller `FE_DOWNWARD`.

The non-installed fixture also instantiates the production pointwise runner for
the logarithm and exponential stage tags. Its injected operation is passed
through production `task_execution_policy::capture`, proving full joins,
ascending selection of an index-3 typed failure over an index-8,193 allocation
failure, exact stage visits, cleanup, and fenv restoration without a completion
policy seam or report-minting path.

The final fault fixture runs 16,384 operations with the production 4,096-item
grain, yielding four blocks. Failures at indices 3 and 8,193 occupy blocks 0
and 2. For logarithm and exponential at 1/2/4 threads, aggregate completion is
16,384 and every indexed visit is exactly one; the index-3 typed error wins only
after all blocks join. OpenMP-off retains the same exact indexed completion,
error, cleanup, and caller-fenv evidence through its deterministic fallback.

The existing solver-session filters confirm one outer solver session and exact
concurrent public synthesis results while Weiss reuses the active session.

## Surface and hygiene checks

```text
clang-format: applied to all Task 4 C++ files
git diff --check: clean
nm -g libqsp_utils.a | rg 'weiss_task|task_fixture|active_hook': no matches
installed production scan for Weiss hooks/atomics/macros: no matches
installed production scan for complete_with_policy: no matches
negative installed-consumer completion-policy probe: rejected as required
```

## Files and ownership

Task 4 owns only:

- `src/qsp_tools/utils/include/weiss.hpp`
- `test/qsp_tools/CMakeLists.txt` (Weiss target block only)
- `test/qsp_tools/weiss_task_test_access.hpp`
- `test/qsp_tools/weiss_task_tests.cpp`
- `test/qsp_tools/weiss_policy_completion_authority_probe.cpp`
- this report

Contemporaneous edits in `nlft_task_test_access.hpp` and `nlft_task_tests.cpp`
belong to Task 3 and were not staged or committed here.

Base: `f9bee63` (with reviewed Task 3 follow-up `1a3591f` incorporated before
the scoped feature commit `043304f`). Fix-round commit is the commit containing
this report and is identified in the handoff.

## Concerns

- Catch2 emits the existing Clang `__COUNTER__` C2y-extension warnings.
- The final OpenMP-off configure rebuilt its vcpkg dependency set after detected
  toolchain ABI drift; the subsequent focused project build and test passed.
- The dedicated OpenMP-off build directory is local verification output and is
  not tracked.
