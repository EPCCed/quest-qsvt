# FFT Chebyshev interpolation

Include `qsp_approximation_interpolation.hpp` and link installed
`quest_qsvt::qsp_utils`. In `qsp_tools::approximation`, select
`FftChebyshev<InterpolationGrid::extrema, Real>` or
`FftChebyshev<InterpolationGrid::roots, Real>`. Both are concrete strategies for
the existing `approximate()` fixed-degree operation and tuple-based
`approximate_tolerance()` operation. They support `float`, `double`, and
`long double`; existing approximation defaults are unchanged.

The target needs point evaluation on the complete recorded physical interval.
Its returned values must represent the same function throughout an operation.
Excluded fitting gaps are unsupported because no extension through them is
implied. Maps whose stored affine transformation does not reproduce both
physical endpoints are rejected before evaluating the target. The result keeps
the physical mapping, fitting interval, normalization, strict slack, requested
later admission margin, method name, and native precision.

## Grid and coefficient conventions

For requested degree `d`, the result stores `d+1` ascending Chebyshev
coefficients, with an unhalved constant. Degree zero samples the mapped
midpoint. For positive degree, extrema nodes are `cos(j*pi/d)` and root nodes
are `cos((j+1/2)*pi/(d+1))`, in descending order. Exact endpoint and midpoint
identities are preserved. The common request applies its recorded
`output_scale()` once to each physical target value.

The extrema implementation reflects the interior samples into an array of
length `2*d`, takes its FFT, divides the first `d+1` bins by `d`, and halves
the first and last coefficients. Root interpolation converts the existing
orthonormal FFT DCT-II using `sqrt(2/(d+1))` and divides the constant by
`sqrt(2)`. Neither method performs high-degree conversion to monomials. The
installed `utils::transform::dct1` remains the dense orthonormal reference.
The extrema construction follows
[Battles and Trefethen, sections 1, 2 and 5](https://doi.org/10.1137/S1064827503430126);
the midpoint convention at degree zero is explicit here.

Requested parity projects coefficients in the standard coordinate. That can
change the target, so a successful fixed-degree construction supplies no
fitting-error claim. Use the recorded map with `evaluate(physical_x)` or the
standard-coordinate polynomial with subsequent synthesis.

## Fixed degree and bounded search

`InterpolationOptions<Real>` controls a relative `coefficient_tolerance`,
optional `chop`, and producer work and workspace limits. Chopping is disabled
by default. When enabled, a suffix is zeroed only if its coefficients are below
`max(coefficient_tolerance, 8*epsilon)` times the largest coefficient magnitude,
the vector has at least five entries, and the suffix has at least
`max(2,N/4)` entries. The output keeps its requested `d+1` storage length.
This suffix heuristic is not the published `standardChop` algorithm and does
not establish uniform target error. See
[Aurentz and Trefethen, section 2 and appendix](https://doi.org/10.1145/2998442)
for finite-sample aliasing and coefficient-chopping limitations.

Fixed-degree construction never silently searches for a larger degree.
For bounded adaptive resolution, pass a tuple containing the selected strategy
to `approximate_tolerance()` and explicitly select its fitting-error criterion,
degree schedule, and shared limits. Additive degrees remain the default;
`DegreeSchedule::doubling` visits `d,2*d,4*d,...`, with zero advancing to one.
Equispaced-sample acceptance is a numerical estimate, independent of coefficient
chopping. These methods cannot provide a uniform-bound acceptance observation.

Each search stage owns its previous completed sample grid. Exact rational-angle
identities reuse common nodes without comparing floating-point cosines. Degrees
4, 8, and 16 require 17 construction calls on the extrema grid and 29 on the root
grid; independent acceptance samples are additional. The sample owner is
destroyed before the next retry stage or return. Reusing a strategy value for
another target or request always starts with an empty cache.

The plan counts old and new samples during replacement, coefficients, FFT
extension/output, root-transform weights, and descriptors. The shared search
adds candidate retention and optional history. `max_work` and
`max_workspace_bytes` in the method options bound the producer; request
`max_result_bytes` and search limits additionally govern the existing common
ownership paths. Work is a deterministic tariff, not elapsed time, and modeled
payload excludes allocator bookkeeping, callable-owned memory, and opaque FFT
backend workspace. Rejection occurs before target evaluation or grid allocation.

Both supported executors use the same ordered sampling and FFT implementation;
selecting an HPX executor does not parallelize this constructor. Construction
uses nearest rounding and restores the caller mode on success and failure.
Synthesis uses the caller's explicit sequenced or scheduled executor normally.

## Synthesis and validation

Pass the immutable result to `make_approximation_phase_request()` or
`run_approximation_qsp()`, or use the explicit method with `run_function_qsp()`.
The actual prepared polynomial must still pass normal contractivity admission
at the requested margin. A sampled fit or coefficient-resolution observation
does not supply that admission evidence. Completed approximation retention,
admitted-target reuse, and optional synthesis analysis keep their existing
independent contracts.

`unit_tests_approximation_interpolation` checks both grids and executors,
mapping/parity/rounding, scoped sample reuse, bounded search and retries,
resource rejection, and synthesis admission/failure retention. The installed
FFT consumer exercises both strategies at all three supported precisions.
`interpolation_actual_output` exports eight representative installed-API
coefficient arrays for independent 80/120-digit direct-cosine and Clenshaw
checks in `test/qsp_tools/remez/mathematics/interpolation_actual_outputs.wl`.
Those are numerical cross-checks, not uniform certificates or performance
measurements. The earlier [comparison adapters](../development/interpolation_experiment.md)
remain available separately; comparison campaigns are not required to use
these installed strategies.
