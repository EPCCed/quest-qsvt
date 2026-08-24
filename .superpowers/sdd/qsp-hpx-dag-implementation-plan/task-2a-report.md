# Task 2A — inverse-NLFT Catch2 benchmark repair

## Status

DONE.  No production solver limits, Weiss options, interval settings, historical
XML, or solver benchmark scopes changed.

## RED

Before this change, the Release quick smoke was invoked as:

```sh
out/build/bazzite-gcc-release/test/qsp_tools/unit_tests_nlft \
  'Benchmark: Inverse Transformation (quick)' --rng-seed 2723225244 \
  --benchmark-samples 1 --benchmark-resamples 1 --benchmark-warmup-time 0 \
  --benchmark-no-analysis --order decl
```

It exited 42 at `Order: 2000`, after 16 passing assertions, at the old
`REQUIRE(weiss_res.has_value())`.  The failure demonstrated that the old
`BENCHMARK_ADVANCED` body repeated `weiss::complete` during Catch planning and
sampling, even though only the inverse call was metered.

## GREEN commands and results

The repaired Release target was rebuilt with:

```sh
cmake --build out/build/bazzite-gcc-release --target unit_tests_nlft -j2
env XDG_RUNTIME_DIR=/tmp cmake --build out/build/bazzite-gcc-release \
  --target unit_tests_nlft_bench_campaign -j2
env XDG_RUNTIME_DIR=/tmp out/build/bazzite-gcc-release/test/qsp_tools/unit_tests_nlft_bench_campaign --order decl
env XDG_RUNTIME_DIR=/tmp cmake --build out/build/bazzite-gcc-release --target nlft_bench_harness -j2
```

The campaign fixture target built successfully (the `XDG_RUNTIME_DIR=/tmp`
setting lets Catch2 test discovery create its listing file in this shell
environment); its executable passed `170 assertions in 18 test cases`.  The
campaign harness also rebuilt.  Its API-0.3 baseline adapter compiles the
unchanged `nlft_bench_harness.cpp` and `nlft_bench_models.hpp` source bundle;
the new fixture header is deliberately only a `unit_tests_nlft` test header,
so no 0.4-only `CompletionReport`/resource API leaks into that adapter.

Focused fixture coverage:

```sh
out/build/bazzite-gcc-release/test/qsp_tools/unit_tests_nlft '[benchmark][fixture]' --order decl
```

passed `13 assertions in 3 test cases` at the original Task 2A checkpoint.
The review follow-up added finite-recovery and inverse-preflight cases; its
focused RED/GREEN command was:

```sh
out/build/bazzite-gcc-release/test/qsp_tools/unit_tests_nlft '[benchmark][fixture]' --order decl
```

The RED finding was direct: `std::max(0.0, NaN)` and `NaN > tolerance` can
leave a malformed recovery admitted, while the legacy preparation returned a
Weiss pair without calling inverse NLFT.  The repaired command passes `19
assertions in 5 test cases`, including injected NaN and infinity recovered
components and an invalid scattering pair whose inverse error is surfaced as a
setup failure.  The normal non-benchmark suite:

```sh
out/build/bazzite-gcc-release/test/qsp_tools/unit_tests_nlft --skip-benchmarks --order decl
```

passed `358 assertions in 22 test cases` after the follow-up.  Its intentional invalid-size
coverage logs an inverse-NLFT size mismatch but exits zero.  Explicitly selecting
the hidden `[.]` four-million-order Weiss test instead fails at its pre-existing
resource-incompatible setup; Task 2A does not alter it.

Quick smoke:

```sh
out/build/bazzite-gcc-release/test/qsp_tools/unit_tests_nlft \
  'Benchmark: Inverse Transformation (quick)' --rng-seed 2723225244 \
  --benchmark-samples 1 --benchmark-resamples 1 --benchmark-warmup-time 0 \
  --benchmark-no-analysis --order decl
```

passed all required rows and `12 assertions in 1 test case`: legacy `Order:`
5, 10, 20, 50, 100, 200, 500, and 1000, then `Forward-prepared order:` 2000,
5000, 10000, and 20000.

Hidden-full smoke:

```sh
out/build/bazzite-gcc-release/test/qsp_tools/unit_tests_nlft \
  'Benchmark: Inverse Transformation (full)' --rng-seed 2723225244 \
  --benchmark-samples 1 --benchmark-resamples 1 --benchmark-warmup-time 0 \
  --benchmark-no-analysis --order decl
```

passed all five rows and `5 assertions in 1 test case`: 50000 (902.24 ms),
100000 (940.727 ms), 200000 (2.10003 s), 500000 (3.09008 s), and 1000000
(6.44491 s).  Thus the million-order fixture is feasible on this host without
changing caps; no peak-memory failure was observed.

`git diff --check` exited zero.  Builds emitted pre-existing GCC warnings in
root-isolation, polynomial/remez float defaults, Weiss/NLFT shadowing, and
vendored fmt; this change introduced no warning promoted to an error.

## Timing boundary and validation

Each required order now has its own lexical scope.  The test-case scope first
constructs and validates its pair; the advanced benchmark callback contains
only `meter.measure([&] { return nlft::inverse_transform(a, b); })`.
Consequently neither Weiss completion, coefficient generation, forward NLFT,
nor the one-time validation/untimed inverse is measured, and no high-order
pairs are cached simultaneously.

Orders 5--1000 retain the seeded `random_poly(..., 0.5, rng)` and
`weiss::complete` input class.  Their preparation requires success, exact or
certified termination, gap strictly above tolerance, residual no greater than
tolerance, and every final/peak grid/workspace/iteration/work report value no
larger than the supplied default `weiss::Options`.  The focused resource test
uses only a smaller test option and verifies that a `WorkspaceLimit` becomes a
`setup` failure; production caps remain untouched.

Orders 2000--1000000 use a deterministic, finite sine/cosine sequence with
component amplitude `1e-3/sqrt(N)`.  Its total l2 envelope is O(1e-3), avoiding
the high-order conditioning loss measured with the former `0.125/sqrt(N)`
envelope.  Setup checks canonical support, expected lengths, finiteness, exact
inverse coefficient count, then an untimed componentwise round trip.  Measured
maximum component errors for representative required orders were:

| Order | maximum error |
|---:|---:|
| 2000 | 7.93476e-19 |
| 10000 | 7.95571e-19 |
| 20000 | 1.06681e-18 |
| 100000 | 3.87154e-18 |
| 1000000 | 1.74974e-17 |

The validation allowance is `4096 * epsilon * (1 + log2(N))`.  This is a
documented conservative, cross-backend benchmark-oracle margin for inverse
recursion and polynomial products, not an unsupported two-ulps-per-level error
claim; it remains orders below the fixture amplitude at one million.  No broad
polynomial-product residual is run for large fixtures.

## Files and review

- `test/qsp_tools/nlft_inverse_benchmark_fixture.hpp`: current-API Catch-only
  fixture preparation and validation.
- `test/qsp_tools/unit_tests_nlft.cpp`: focused fixture tests and repaired
  quick/full inverse benchmark scopes.
- `test/qsp_tools/CMakeLists.txt`: declares the test-only header.

Self-review restored the exact inverse coefficient-size guard before the
three-range `transform_reduce`, kept all required row names and orders, and
confirmed the solver benchmark macros are unchanged.  The historical XML was
not modified; the forward-prepared rows use a different valid input class and
are not comparable to it.

## Review follow-up commit

Follow-up commit: `109f7f3d8c1a89e9a88cd72bc2c169c5d2cfcc00` (parent
`b42d0fe`).  It adds an untimed legacy
inverse preflight requiring success, exact coefficient count, and finite
coefficients before a Weiss fixture is admitted.  It centralizes forward
componentwise recovery validation: both vectors and the reduced maximum must
be finite before the tolerance comparison.  The Catch callback remains only
the timed inverse call.  The full smoke was re-run because the forward helper
changed; it passed all rows, including 1000000 at 6.41027 s.  The API-0.3
adapter remains isolated because the follow-up touches only the current-only
fixture header and `unit_tests_nlft.cpp`.
