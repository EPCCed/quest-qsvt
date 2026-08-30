# Task 6 — bounded HPX NLFT DAG and structured SU(2) convolution

## Status and implementation commit

DONE. Commit `8769aac5d90c2cc8c3a9cbe4506d563462cda8dc` replaces
NLFT's erased OpenMP task layer with an immutable, resource-admitted graph on
the shared stock-HPX substrate. Standalone forward and inverse transforms now
have owning executor-first roots; the synchronous roots execute the same graph
through HPX's sequenced executor and start no runtime. Scheduled roots use only
a caller-owned stock HPX 1.11 runtime, pool, and executor.

Every build in this task used at most four build jobs. No HPX source was
patched, overlaid, or vendored, and no private FFT implementation was added.
Both configured backends continue to use stock `Eigen::FFT`.

## RED and repair evidence

At the Task-5 checkpoint, NLFT was the final production user of
`detail/task_runtime`: its recursion had no executor-first root, immutable
plan, bounded lane/workspace owner, structured 4+2 FFT kernel, or same-context
synthesis entry. The new graph/plan/workspace/root tests therefore could not be
expressed against that implementation. The previously retained concurrent
OpenMP/FFTW planner failure was the concrete backend-lifecycle RED carried
forward from Task 3; no exact crash transcript was retained, so one is not
reconstructed here.

The final review found one non-mathematical inefficiency: every FFTW lane
prewarmed forward and inverse plans through all four equal-layout buffers even
though the Eigen adapter cache key is determined by transform length,
direction, in-place mode, and alignment. A focused compile-time regression now
requires `warmup_buffers_per_plan == 1`; each lane warms one representative
buffer per direction. All correctness, backend, installed-consumer, and
sanitizer matrices were rerun after that repair.

## Immutable plan and mathematical dependency graph

`NlftPlan` is built before graph submission with checked support, length,
ordinal, work, coefficient-residence, lane, and workspace arithmetic. It fixes
node identities and the `nlft-work-v1` cutoff policy independently of worker
count and completion order. The recorded large-case evidence is:

| Coefficients | Forward work | Inverse work | Forward planned bytes | Inverse planned bytes |
|---:|---:|---:|---:|---:|
| 3,884 | 2,108,516 | 6,667,076 | 1,491,456 | 2,237,184 |
| 8,106 | 4,903,138 | 15,483,356 | 3,112,704 | 4,669,056 |

Forward subtrees fork only above the fixed work cutoff. Their children join
before the parent merge obtains a transform lane and scratch. The inverse graph
preserves Ni--Sarkar--Ying--Lin Algorithm 1 exactly:

```text
upper inverse
  -> Eq. 39 midpoint products
  -> lower inverse
  -> Eq. 40 output products
```

Upper and lower inverse work are never siblings. Failed predecessors prevent
dependent work from being submitted, submitted siblings are joined, and graph
failure selection remains the lowest stable node. The inverse allocates gamma
once and recursively writes disjoint complete spans. The synthesis-only root
omits only the root Eq. 40 products; standalone inverse still returns complete
`xi` and `eta` factors, and tests require identical gamma between the two
routes.

## Structured convolution and independent oracles

The private constrained structured kernel implements forward composition,
Eq. 39 midpoint construction, and Eq. 40 output construction through
compile-time descriptors. Each node transforms four base polynomials, derives
conjugate or sharp spectra pointwise, and performs two inverse transforms. The
kernel therefore performs four forward plus two inverse FFTs instead of the
former eight plus four while retaining Laurent offsets, reflected supports,
padding, normalization, requested cropping, and the complete allocated output
support.

Direct O(n^2) `cpp_complex_100` convolution and recurrence oracles cover all
three compositions, non-dyadic and cancellation cases, displaced supports,
padding/cropping, and `float`, `double`, and wide `long double`. Forward/inverse
roundtrips, full-factor output, gamma-only parity, and scheduled 1/2/4-worker
bitwise report parity pass. This is correctness evidence for the changed FFT
rounding order; no tolerance or certified interval was widened.

## Bounded storage, FFT lifecycle, and floating environment

One graph-owned `NlftWorkspace` admits coefficient residence and exclusive
compatible FFT lanes under the same checked resident cap. It records active,
cached-idle, leased, and high-water storage separately, evicts incompatible
idle size classes when needed, and releases every active lease on success and
typed failure. Exact-cap admission succeeds and a one-byte-under request fails
with `ResourceLimit`. A serial subtree leases once and performs its recursion
without nested lane acquisition, so no FFT workspace is retained once per
recursion depth.

PocketFFT requires no process lock. FFTW plan construction and destruction are
serialized by the shared lifecycle service; planning uses the immutable native
floating environment captured for the workspace, and execution is admitted on
an exclusive prewarmed lane. FFTW remains single-threaded and uses no wisdom,
cleanup, or FFTW threads. A leaf acquires its lane before installing the caller
floating environment, never suspends while holding either the lane or fenv
guard, and restores the worker environment before releasing admission. The
same environment rules also cover DCT and Weiss FFT construction.

## Focused compiler/backend verification

The principal configurations were GCC 16.2.1 Debug, Clang 23.1 Debug, and GCC
16.2.1 Release. PocketFFT and FFTW each used stock Eigen adapters and an
unmodified stock HPX closure.

| Check | PocketFFT | FFTW |
|---|---:|---:|
| Immutable plan | 249 assertions / 11 cases | 249 / 11 |
| Workspace and lane lifecycle | 293 / 13 | 304 / 14 |
| Shared graph execution | 16,569 / 16 | 16,569 / 16 |
| Caller-owned scheduled runtime | 25 / 1 | 25 / 1 |
| FFT lifecycle | 162 / 9 | 220 / 10 |
| Structured convolution/oracles | 48,858 / 14 | 48,858 / 14 |
| Executor roots and topology | 347 / 17 | 347 / 17 |
| Ordinary NLFT | 358 / 22 | 358 / 22 |
| Hidden 3,884/8,106 roundtrips | 84 / 1 | 84 / 1 |
| Scheduled parity, 1/2/4 workers | 93 / 99 / 111 | 93 / 99 / 111 |

The complete PocketFFT column passed under GCC Debug, Clang Debug, and GCC
Release. The complete FFTW column passed under GCC Debug and Clang Debug. The
stock-HPX capability probe and the complete installed-public-header matrix also
passed in both Clang Debug backend configurations and in the final GCC
configurations.

Two independently configured installed consumers passed:

- the GCC Release PocketFFT package installed to
  `/tmp/qsp-task6-pocket-install`, whose `qsp_fft_consumer` configured, built,
  linked, exercised all three precisions, and returned zero; and
- the Clang Debug FFTW package installed to `/tmp/qsp-task6-fftw-install`,
  whose independent consumer did the same while validating the exported FFTW
  selector and transitive dependencies.

## Sanitizer evidence

The existing HPX installation was not sanitizer-enabled. The unmodified stock
HPX source at `c9b81b401fbe6ba4a0306feff71d18ef01c71b34` was therefore rebuilt
with Clang 23 compiler-rt and `HPX_WITH_SANITIZERS=ON`, then installed under
`/tmp/quest-qsvt-hpx-clang-asan-ubsan-install-v2`. The project FFTW sanitizer
configuration built the focused targets with four jobs and ran 107 registered
FFT, graph, plan, workspace, structured-kernel, executor-root, and NLFT tests
sequentially. All 107 passed in 14.03 seconds with ASan and UBSan configured to
halt on the first error.

Leak detection was disabled (`ASAN_OPTIONS=detect_leaks=0`) because this
managed environment makes LeakSanitizer's ptrace startup fatal; the project
leak-sanitizer option was not enabled. A GCC sanitizer route was also
unavailable because the system `libasan.so` linker script names a missing
`/usr/lib64/libasan.so.8.0.0`. Accordingly, this gate is ASan/UBSan evidence,
not leak-sanitizer evidence, and neither limitation was worked around by
patching HPX or project sources.

## Solver, catalog, and benchmark preflight

The GCC Release PocketFFT tree passed the ordinary solver suite at 3,256
assertions in 43 cases, the representative hidden catalog case at 18/1, and
the complete 21-family catalog certification/resource case at 168/1. The
benchmark campaign contract suite passed 437 assertions in 43 cases. The
runtime catalog evidence is stronger than the optional generated-source
format check for solver behavior.

`pennylane_inverse_catalog_validate` itself stopped only because the generator's
current clang-format indentation differs from the already committed generated
`pennylane_inverse_catalog.cpp`. That file was untouched and is absent from the
Task-6 diff. This is existing generator-format drift, not a mathematical,
resource, or runtime catalog failure; it remains outside this task.

The repaired Catch2 quick and full benchmarks were also run in GCC Release
with one sample per case as smoke tests:

| Quick degree | Candidate one-sample time |
|---:|---:|
| 5 | 16.045 us |
| 10 | 28.485 us |
| 20 | 55.835 us |
| 50 | 143.736 us |
| 100 | 309.867 us |
| 200 | 652.060 us |
| 500 | 1.64552 ms |
| 1,000 | 3.43923 ms |
| 2,000 | 7.13528 ms |
| 5,000 | 19.4066 ms |
| 10,000 | 40.7970 ms |
| 20,000 | 84.8584 ms |

| Full degree | Candidate one-sample time |
|---:|---:|
| 50,000 | 243.395 ms |
| 100,000 | 510.944 ms |
| 200,000 | 1.07474 s |
| 500,000 | 2.65300 s |
| 1,000,000 | 5.59899 s |

The quick run passed 12 assertions and the full run passed 5. The quick
process took 8 minutes 50.14 seconds and peaked at 651,708 KiB because its
untimed certified fixture preparation dominates whole-process measurements;
the full process took 36.84 seconds and peaked at 657,496 KiB. Those process
figures are not raw-transform RSS measurements.

Every common quick one-sample duration is below the corresponding 100-sample
mean in `plan/result.gcc.xml`, and every full duration is below the earlier
Task-2A one-sample smoke for the same degree. These are encouraging raw
observations only. They do not establish a statistical speedup or a passed
regression gate because builds, sample policies, environments, and historical
timing semantics are not normalized. The historical XML remains descriptive
and non-comparable.

The current `nlft_bench_harness --describe-build` emits valid API/schema-0.4
JSON, but still truthfully identifies the legacy OpenMP/task-runtime route.
Task 7 must migrate that caller and Task 10 must run paired controlled
sequenced/parallel campaigns and fresh-process RSS admission. Therefore this
task makes no HPX parallel-speedup, serial-regression, or RSS-gate claim.

## Final audits

- `clang-format-22 --dry-run --Werror` passed on every Task-6 C++ file.
- `git diff --check` passed.
- No Remez path contains `std::function`, `CertifiedRemezTarget`, or a virtual
  callable boundary; restored static dispatch remains intact. The remaining
  `std::function` uses belong to the explicitly out-of-scope Golden Search.
- Production NLFT contains no `detail/task_runtime`; remaining references are
  confined to the not-yet-migrated candidate benchmark campaign/harness and
  legacy target owned by Tasks 7 and 10.
- An independent final read-only review found no actionable mathematical,
  recurrence-order, resource, lifetime, fenv, backend, executor-ownership, or
  static-dispatch finding after the one-buffer warmup repair.

Task 7 may now compose these roots with the existing norm and Weiss graph into
the unified typed QSP pipeline. Controlled performance and memory admission
remain deliberately open until Task 10.
