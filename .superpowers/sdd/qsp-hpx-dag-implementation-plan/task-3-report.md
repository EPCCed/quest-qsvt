# Task 3 — deterministic Eigen FFT backends

## Status and implementation commit

DONE. Commit `eedc6d5c3e1087f8b0170575cfa8c32ce350f8e7` adds a
strict `POCKETFFT|FFTW` Eigen backend contract while preserving `Eigen::FFT` as
the transform interface. PocketFFT remains the default; FFTW is opt-in through
both the CMake selector and the vcpkg manifest feature.

This task establishes deterministic serial backend behavior only. It does not
claim that Eigen's stock FFTW adapter is safe under the legacy OpenMP task
runtime. The exclusive HPX FFT-lane service, stable buffers, preplanning, and
joined destruction remain owned by Task 6.

## RED evidence

The initial tests established three independent configuration defects:

- direct inclusion of `polynomial/basis.hpp` selected Eigen's KissFFT default,
  while other project include routes selected PocketFFT;
- opposite, MKL, DUCC, and too-late selector combinations compiled instead of
  failing at the configured boundary; and
- an invalid project backend value configured successfully.

The expanded FFTW solver matrix also preserved a later-task concurrency RED.
With the legacy OpenMP runtime enabled, the degree-3,883 catalog case crashed
inside concurrent `fftw_plan_dft_1d` calls. A debugger backtrace located the
fault in FFTW planner hash-table access (`htab_lookup`) from two NLFT forward
branches. The same case passed all nine assertions with one execution lane,
and the explicitly serial FFTW configuration passed all 43 solver cases. This
distinguishes planner concurrency from a coefficient, recurrence, or
certification defect.

## Backend and package contract

`quest_qsvt_FFT_BACKEND` is a strict cache string with default `POCKETFFT`.
`qsvt_config` exports exactly one Eigen selector and owns all backend include
or link requirements. The generated Eigen configuration header rejects
selector multiplicity, selectors inconsistent with the configured choice, and
selection after Eigen's FFT module has already been included.

The three public QSP include routes that could establish Eigen first now include
the generated configuration explicitly. The PocketFFT include/install
requirement moved from `utilities` to `qsvt_config`, and its header is installed
only in PocketFFT mode.

FFTW mode finds, links, and exports all three precision packages:

- `FFTW3::fftw3`;
- `FFTW3::fftw3f`; and
- `FFTW3::fftw3l`.

The package config resolves these dependencies before importing project
targets. The optional vcpkg `fftw` feature requests only core `fftw3` with
default features disabled; it does not select the project backend. Active
documentation records both required configure switches and the
GPL-2.0-or-later or commercial FFTW distribution condition without relicensing
QuEST-QSVT.

## Tests and independent oracles

Separate translation units cover consumer-first Eigen inclusion and all public
QSP FFT-bearing routes. Structural assertions check the actual
`Eigen::default_fft_impl<Real>` base for `float`, `double`, and `long double`.
The ordinary focused backend target depends on the header-order probes, so
removing a required configuration include is a build failure.

Independent runtime oracles cover:

- the forward exponent/sign against a direct DFT;
- inverse normalization and roundtrip;
- real and complex orthonormal DCT-II values against direct cosine sums; and
- complex Monomial and Laurent convolution against direct quadratic
  coefficient convolution.

The standalone installed consumer includes Eigen before `qsp_utils`, verifies
the imported backend variable, selector definition, and dependency targets,
then compiles, links, and runs the direct-DFT and roundtrip checks in all three
precisions.

## GREEN verification

Both GCC Debug trees were configured from the same preset. The FFTW serial
tree additionally used:

```text
-DVCPKG_MANIFEST_FEATURES=fftw
-Dquest_qsvt_FFT_BACKEND=FFTW
-DCMAKE_DISABLE_FIND_PACKAGE_OpenMP=TRUE
```

Final focused results were:

| Check | PocketFFT | FFTW serial |
|---|---:|---:|
| Backend DFT/DCT/convolution oracles | 162 assertions / 9 cases | 162 / 9 |
| DCT suite | 95 / 11 | 95 / 11 |
| Polynomial suite | process success / 108 cases | 4,532 / 108 |
| NLFT suite | 358 / 22 | 358 / 22 |
| Weiss suite | 319 / 18 | 319 / 18 |
| QSP solver suite | 3,256 / 43 | 3,256 / 43 |
| Selector/configuration rejection cases | 5 / 5 | 5 / 5 |

Additional gates:

- `fft_backend_header_order_probes`: built under both backends;
- `public_header_checks`: built under both backends;
- PocketFFT installed consumer: configured, built, linked, and returned zero;
- FFTW serial installed consumer: configured, built, linked, and returned zero;
- `documentation_checks`: passed;
- `jq empty vcpkg.json`: passed;
- `git diff --check`: passed; and
- two independent final reviews: approved with no remaining findings.

The PocketFFT polynomial command encountered one existing Catch2
`failed-but-ok`/`mayfail` stochastic golden-refinement case in one local run and
still returned success; the independent final review rerun completed all 4,532
assertions. No production arithmetic or tolerance was changed in this task.

## Deferred FFTW concurrency requirements

The retained OpenMP crash proves Task 6 must not use a shared stock Eigen FFTW
engine. The later graph implementation must use exclusive lanes, exact
transform-kind/signature ownership, stable buffers, serialized planning and
destruction, and teardown joined before the public future becomes ready.
FFTW remains single-threaded internally while HPX owns task parallelism.

Planner/prewarm work, lane memory, and profiler events remain operational
telemetry; they must not alter certified Weiss work, workspace, residual, or
solver report authority.
