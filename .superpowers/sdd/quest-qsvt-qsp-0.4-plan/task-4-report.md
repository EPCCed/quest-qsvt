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
- direct interpolation and completion enter/reuse `task_runtime::run_session`;
  certified disc-norm admission remains the first intact nested subgraph;
- instrumentation is confined to the non-installed
  `qsp_weiss_task_test_access` target. Production policy is compile-time empty;
  installed definitions contain no hook or runtime atomic.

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

GREEN (all Ninja builds serialized with `--parallel 1`):

```text
unit_tests_weiss_tasks (OpenMP, final): 272 assertions in 8 test cases passed
unit_tests_weiss_tasks (OpenMP disabled): 248 assertions in 8 test cases passed
unit_tests_weiss: 319 assertions in 18 test cases passed
unit_tests_qsp_task_runtime: 779 assertions in 11 test cases passed
unit_tests_nlft_tasks "[solver][session]": 19 assertions in 2 test cases passed
```

The OpenMP-disabled run preceded the final test-only addition of explicit serial
error-reference comparisons; production code was unchanged after that run.

## Determinism, resources, and fenv

Private forced-policy fixtures compare the same algorithm forced serial versus
tasked at 1/2/4 threads. They require exact coefficients, full certified
disc-norm reports and resource evidence, gap/residual/termination, iteration,
grid, workspace, and work accounting. They also cover nested and concurrent
direct completion, safe resource-limited admission, bad-allocation and
length-error translation, dual typed/resource failures with ascending selection,
cleanup, and caller `FE_DOWNWARD` restoration. Residual observations require
`FE_UPWARD` inside every coefficient operation and exact equality of serial and
tasked outward bounds.

The existing solver-session filters confirm one outer solver session and exact
concurrent public synthesis results while Weiss reuses the active session.

## Surface and hygiene checks

```text
clang-format: applied to all Task 4 C++ files
git diff --check: clean
nm -g libqsp_utils.a | rg 'weiss_task|task_fixture|active_hook': no matches
installed production scan for Weiss hooks/atomics/macros: no matches
```

## Files and ownership

Task 4 owns only:

- `src/qsp_tools/utils/include/weiss.hpp`
- `test/qsp_tools/CMakeLists.txt` (Weiss target block only)
- `test/qsp_tools/weiss_task_test_access.hpp`
- `test/qsp_tools/weiss_task_tests.cpp`
- this report

Contemporaneous edits in `nlft_task_test_access.hpp` and `nlft_task_tests.cpp`
belong to Task 3 and were not staged or committed here.

Base: `f9bee63`. Final Task 4 commit: recorded after commit below.

## Concerns

- Catch2 emits the existing Clang `__COUNTER__` C2y-extension warnings.
- The dedicated OpenMP-off build directory is local verification output and is
  not tracked.
