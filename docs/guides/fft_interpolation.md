# FFT Chebyshev interpolation

`qsp_approximation_interpolation.hpp`, part of the installed
`quest_qsvt::qsp_utils` target, provides two interpolation strategies in
`qsp_tools::approximation`: `FftChebyshev<InterpolationGrid::extrema, Real>` on
Chebyshev extrema and `FftChebyshev<InterpolationGrid::roots, Real>` on
Chebyshev roots. Both can be used with the fixed-degree `approximate()`
operation and, inside a tuple, with `approximate_tolerance()`. They support
`float`, `double` and `long double`, and do not change any default.

The target must be evaluable at any point of the recorded physical interval,
and must represent the same function throughout an operation. Fitting sets
with gaps are not supported, since interpolation implies nothing about the
function inside a gap. A map whose stored affine transformation does not
reproduce both physical endpoints is rejected before the target is evaluated.
The result records the physical map, the fitting interval, the normalization,
the strict slack, the admission margin required later, the method name and the
native precision.

## Grids and coefficients

For degree `d`, the result stores `d+1` Chebyshev coefficients in increasing
order, with the constant coefficient not halved. Degree zero samples the
midpoint of the mapped interval. For positive degree, the extrema nodes are
`cos(j*pi/d)` and the root nodes `cos((j+1/2)*pi/(d+1))`, in decreasing order;
the endpoint and midpoint values are reproduced exactly. The scale
`output_scale()` is applied once to each physical target value.

On the extrema grid the interior samples are reflected into an array of length
`2*d`, which is transformed by an FFT; the first `d+1` bins are divided by `d`
and the first and last coefficients halved. On the root grid the orthonormal
FFT-based DCT-II is rescaled by `sqrt(2/(d+1))` and the constant divided by
`sqrt(2)`. Neither method converts to monomials at high degree. The dense
orthonormal transform `utils::transform::dct1` serves as a reference. The
extrema construction follows
[Battles and Trefethen, sections 1, 2 and 5](https://doi.org/10.1137/S1064827503430126),
with the midpoint convention at degree zero added here.

A requested parity is imposed by projecting the coefficients in the standard
coordinate. Since this can change the function represented, a fixed-degree
construction makes no claim about the fitting error. The approximation can be
evaluated through the recorded map with `evaluate(physical_x)`, or passed in
the standard coordinate to synthesis.

## Fixed degree and bounded search

`InterpolationOptions<Real>` sets a relative `coefficient_tolerance`, an
optional `chop`, and limits on work and workspace. Chopping is disabled by
default. When enabled, a trailing block of coefficients is set to zero only if
every coefficient in it is below `max(coefficient_tolerance, 8*epsilon)` times
the largest coefficient in magnitude, the vector has at least five entries,
and the block has at least `max(2,N/4)` entries; the output keeps its length of
`d+1`. This heuristic is not the published `standardChop` algorithm and gives no
uniform bound on the error; for the limitations of aliasing and chopping with
finitely many samples, see
[Aurentz and Trefethen, section 2 and appendix](https://doi.org/10.1145/2998442).

A fixed-degree construction never moves to a larger degree of its own accord.
For adaptive resolution within bounds, pass a tuple containing the strategy to
`approximate_tolerance()`, choosing the fitting-error criterion, the degree
schedule and the shared limits. Degrees increase additively by default;
`DegreeSchedule::doubling` visits `d, 2d, 4d, ...`, with zero followed by one.
Acceptance on equispaced samples is a numerical estimate, independent of
chopping, and these methods cannot provide acceptance by a uniform bound.

Each stage of a search retains the sample grid of its previous completed
attempt. Nodes shared between degrees are identified through exact identities
of rational angles, without comparing floating-point cosines; degrees 4, 8 and
16, for example, need 17 evaluations of the target on the extrema grid and 29 on
the root grid, plus any separate acceptance samples. The retained samples are
released before the next retry stage or before returning, and a strategy value
reused for another target or request starts with no cached samples.

The resource plan counts old and new samples during replacement, the
coefficients, the FFT input and output, the weights of the root transform and
the object descriptors; the shared search adds candidate retention and the
optional history. `max_work` and `max_workspace_bytes` bound the construction,
while `max_result_bytes` and the search limits bound the shared retention as
usual. Work is a deterministic count rather than elapsed time, and the modelled
storage excludes allocator overheads, memory owned by the callable and private
FFT workspace. A request that exceeds a limit is rejected before the target is
evaluated or a grid allocated.

Both executors use the same ordered sampling and FFT; choosing an HPX executor
does not parallelize this construction. Construction rounds to nearest and
restores the caller's rounding mode, whether it succeeds or fails. Synthesis
then uses the caller's executor as usual.

## Synthesis

Pass the result to `make_approximation_phase_request()` or
`run_approximation_qsp()`, or use the method with `run_function_qsp()`. The
prepared polynomial must still pass the ordinary contractivity admission at the
required margin; neither a sampled fit nor the resolution of the coefficients
counts as evidence of contractivity. Retention of the approximation, reuse of
an admitted target and optional analysis behave as for any other method.

`unit_tests_approximation` covers both grids and both executors, the map,
parity and rounding, reuse of samples, bounded search and retries, resource
limits, and admission and retention in synthesis.
