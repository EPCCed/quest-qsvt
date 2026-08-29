# Task 5 — certified disc norm and Weiss in the shared graph

## Status and implementation commit

IMPLEMENTED AND VERIFIED. Commit `8b9727b` migrates
the certified disc-norm root and Weiss completion from the legacy OpenMP task
runtime to the stock-HPX graph substrate. Executor-first roots decay-own their
inputs and return futures; the source-compatible synchronous roots use HPX's
sequenced executor and start no runtime. Scheduled execution remains bound to a
caller-owned stock HPX runtime and pool.

The installed public-header matrix and QSP-solver consumer rebuilds succeeded.
The focused numerical, resource, lifetime, floating-environment, PocketFFT,
and FFTW checks reported below are complete.

## RED evidence

At the Task-4 checkpoint, disc norm exposed only synchronous compiled roots.
The new executor-first root, same-context submission, owning-future lifetime,
and scheduled exact-parity tests therefore could not be expressed against the
old API. The later review repair also required synchronous submission failures
to be converted into typed ready failures before the new finalization helper
existed. No exact compiler diagnostic was retained for either disc-norm RED, so
none is reconstructed here.

For Weiss, the final repair-cycle test translation unit already contained the
new async-exception, exact-cap/one-under, managed one-worker scheduled-runtime,
floating-environment, parity/liveness, and three-endpoint nonconstant tests. Its
first build stopped at the missing async containment seam:

```text
test/qsp_tools/weiss_task_test_access.hpp:69:25: error: ‘protect_async_root’ is not a member of ‘qsp_tools::weiss::details’; did you mean ‘project_graph_root’? [-Wtemplate-body]
test/qsp_tools/weiss_task_test_access.hpp:69:52: error: expected primary-expression before ‘>’ token [-Wtemplate-body]
ninja: build stopped: subcommand failed.
```

Because compilation stopped there, no separate failing runtime output exists
for the other cases in that translation unit. The three-lock FFTW correction
was review- and lifetime-proof-driven; the new conditional four-root FFTW
regression was first run after the implementation. This report does not invent
a final-cycle concurrent-FFTW crash.

Before the repair expansion, the default-backend Weiss task suite passed 62
assertions in 6 cases and the ordinary suite passed 319 assertions in 18 cases.
The expanded GREEN counts below show the new coverage.

## Disc-norm graph boundary and deliberate deviation

The exported executor-first root is equivalent to:

```cpp
certify_sup_norm_on_disc(executor, owned_input, config)
  -> hpx::future<std::expected<SupNormEnclosure<Real>, SupNormFailure>>;
```

`polynomial::detail::submit_certify_sup_norm` inserts the same owning operation
into an existing `GraphContext`, which lets Weiss depend on certified norm
without creating a context, runtime, or nested public solver root. Synchronous
roots retain their signatures and dispatch through the same compiled endpoint
on a sequenced context.

There is one intentional correctness-first deviation from the Task-5 brief:
the approximately 9,000-line compiled interval implementation is one serial,
non-suspending graph leaf. Its former OpenMP-indexed coarse loops are canonical
ascending `std::ranges` traversals. The adaptive recurrence, general-cover
heap and commit order, interval evaluation, lowest-index failure selection,
outward rounding, support semantics, and work/evidence formulas therefore stay
unchanged. Extracting an internal HPX DAG safely would require a later compiled
phase-state-machine redesign; moving the implementation into installed headers
or reintroducing type erasure was not justified here. **No inner disc-norm
parallel speedup is claimed by this task.**

The norm leaf has graph transient weight zero by design. Norm storage remains
self-budgeted by `SupNormConfig` and is reported by `SupNormMemoryEvidence`.
Consequently, graph transient high-water telemetry excludes disc-norm storage
and is not an aggregate norm or pipeline resident-memory measurement. A later
unified pipeline must compose the certified norm memory evidence separately.

The owning public root and same-context root cover `float`, `double`, and wide
`long double`; analytic, adaptive, general-disc, and exact resource-boundary
routes have exact report/evidence parity with the synchronous implementation.
Submission or finalization construction failures are classified into the
existing typed norm errors. If finalizer allocation fails after leaf submission,
the already-owned leaf is joined before its input or caller runtime may be
released.

## Weiss continuation graph

The executor-first public roots are equivalent to:

```cpp
interpolate_laurent(executor, owned_points, rho, theta0)
  -> hpx::future<std::expected<Laurent<Scalar>, weiss::Error>>;

weiss::complete(executor, owned_poly_b, tolerance, options)
  -> hpx::future<CompletionResult<Scalar>>;
```

The internal submissions reuse the caller's graph context. One completion
attempt preserves the certified mathematical order:

1. validate the input and independent policies;
2. certify the exact-zero disc norm in the same graph and prove the gap;
3. handle the exact-constant route;
4. preflight grid, workspace, and logical work;
5. evaluate/log, interpolate, apply Schwarz/evaluate, exponentiate, and
   interpolate again;
6. truncate and validate the factor;
7. compute every coefficient of the full quadratic residual; and
8. reduce interval magnitudes globally in ascending coefficient order before
   certification or deterministic grid doubling.

Pointwise leaves write disjoint graph-owned slots. Residual tasks own contiguous
coefficient ranges and never split one coefficient accumulation. Their exact
weight remains

```cpp
lag = abs(i - r);
weight = (lag < a_size ? a_size - lag : 0)
       + (lag < b_size ? b_size - lag : 0);
```

The total is exactly `a_size*a_size + b_size*b_size`. Fewer than 65,536 pairs
use one leaf; larger work uses deterministic cumulative-weight blocks capped at
256. Joined failures are scanned by stable index and successful interval
magnitudes are reduced in global ascending order. The certificate is still the
full coefficient-l1 interval residual; no FFT or sampled surrogate replaces
it.

Resource preflight occurs before pointwise allocation or submission. The
existing `max_grid_size`, `max_workspace_bytes`, and logical `max_work`
contracts remain independent, including the `2^33` default, exact-constant work
16, unchanged accounting formulas, exact-cap success, and one-unit-under typed
`WorkLimit` or `WorkspaceLimit`. Pointwise/status scratch is retired before
residual scratch, preserving the certified peak-workspace lifetime model.

All graph node and residual-boundary arithmetic is checked. Executor roots map
synchronous submission, projection, allocation, length, floating-environment,
and unexpected construction failures onto existing typed errors and seal their
contexts exactly once. Each non-suspending leaf installs the captured caller
floating environment and restores the worker environment before completion.

## FFT backends and trusted scientific scope

PocketFFT uses stock `Eigen::FFT` without locking. Under `EIGEN_FFTW_DEFAULT`,
one process-wide mutex currently spans construction, execution, and destruction
for each of the three Weiss FFT lifetimes: interpolation and both roots-of-unity
evaluations. This is the explicit interim policy until Task 6 provides exclusive
executor lanes. The conditional regression launches four concurrent
nonconstant completion roots and requires exact report parity.

Disc norm and Weiss no longer include or call `detail/task_runtime`, and their
focused targets no longer link OpenMP. The final legacy runtime remains for the
not-yet-migrated NLFT work owned by later tasks.

Consistent with the trusted scientific-library scope, the obsolete
`weiss_policy_completion_authority_probe.cpp` and
`weiss_report_authority_probe.cpp` compile probes and their CMake registrations
were deleted. Ordinary finite/support/size/overflow/resource/fenv checks and
evidence consistency remain; no opaque capability, anti-spoof, or malicious-
caller boundary was introduced.

## GREEN verification

The default-backend tree is
`out/build/task5-vcpkg2-gcc-debug`; the FFTW tree is
`out/build/task3-fftw-test`. Each uses a consistent unmodified stock-HPX/vcpkg
closure.

| Focused check | Result |
|---|---:|
| Disc-norm geometry and graph roots | 6,668 assertions / 38 cases |
| Disc-norm adaptive routes | 661 / 27 |
| Disc-norm general-disc routes | 3,168 / 52 |
| Weiss graph tasks, PocketFFT | 167 / 11 |
| Ordinary Weiss suite, PocketFFT | 324 / 18 |
| Weiss graph tasks, FFTW | 228 / 12 |
| Polynomial suite, PocketFFT | 4,532 / 108 |
| QSP solver suite, PocketFFT | 3,256 / 43 |

The PocketFFT Weiss task result includes the same-context norm dependency,
exact report parity, async ownership/failure mapping, residual partition
invariants, exact-cap/one-under preflight, all three endpoint types, and a real
caller-owned one-worker scheduled pool with concurrent roots, independent
executor progress, and caller/worker fenv restoration. The FFTW count includes
the four concurrent nonconstant completion roots.

Additional completed gates:

- both focused Weiss targets built under the default backend;
- the Weiss task target built under FFTW;
- `unit_tests_qsp_solvers` and the complete `public_header_checks` target built
  in `out/build/task5-vcpkg2-gcc-debug`;
- independent disc-norm and Weiss reviews found no remaining mathematical,
  resource, lifetime, or API blocker;
- formatting dry-run passed for all touched C++ except the full historical
  `disc_norm_impl.hpp`, whose changed ranges were locally formatted while its
  extensive pre-existing drift was left untouched; and
- `git diff --check` passed.
