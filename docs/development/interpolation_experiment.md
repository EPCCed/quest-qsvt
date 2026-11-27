# FFT interpolation comparison prototype

The build-tree methods `interpolation_extrema_fft` and
`interpolation_roots_fft` compare point-callable Chebyshev construction through
the common approximation boundary. These experimental harness adapters remain
separate from the supported [installed strategies](../guides/fft_interpolation.md).
Neither grid is selected by default. The installed orthonormal
`utils::transform::dct1` remains the dense reference implementation.

## Coefficients, grids and mapping

Both methods retain full ascending coefficients, including an unhalved
constant, and use the existing Clenshaw evaluator. Degree `d` means `d+1`
stored coefficients and samples. Degree zero explicitly samples the mapped
midpoint for both grids; this convention differs from the degenerate extrema
grid in Battles–Trefethen.

| Grid | Standard nodes, ordered from positive to negative | FFT conversion |
| --- | --- | --- |
| Extrema | `cos(j*pi/d)`, `j=0,...,d` | Reflect the interior values without conjugation into length `2*d`; divide Fourier bins by `d`, then halve the constant and highest coefficients. |
| Roots | `cos((j+1/2)*pi/(d+1))`, `j=0,...,d` | Existing orthonormal FFT DCT-II, multiplied by `sqrt(2/(d+1))`; divide the constant by `sqrt(2)`. |

The extrema conversion uses the configured Eigen FFT backend and linear
explicit array storage. It does not construct a dense cosine matrix. Complex
transform tests check linearity without extending the real public
approximation result to complex coefficients. Transform lengths are checked
against Eigen's integer FFT limit before allocating transform buffers.

The callable receives physical coordinates from the request's stored affine
map. Extrema endpoints and both grids' midpoint are exact node identities.
The prototype rejects maps whose standard endpoints do not reproduce the
physical interval, including asymmetric maps caused by adjacent floating-point
endpoints. It also rejects excluded fitting gaps before calling the target;
there is no implicit extension through a gap. Requested parity projects
coefficients in the standard coordinate. This can change the original target,
so accuracy observations compare the projected stored polynomial against the
original scaled target. The common boundary applies normalization once.

The FFT extrema construction is based on
[Battles and Trefethen, sections 1, 2 and 5](https://doi.org/10.1137/S1064827503430126).
The exact normalization, complex extension and rational-angle reuse identities
were separately checked in Mathematica; native tests remain the authority for
the configured backend's floating-point behavior.

## Resolution and acceptance

Fixed-degree success means a finite completed polynomial in the requested
degree-at-most space. It does not require coefficient resolution or a target
accuracy threshold. Padding remains in the approximation object; the harness
reports actual nonzero degree separately.

The experimental resolution observation finds a suffix whose coefficient
magnitudes are below the larger of the explicit relative coefficient threshold
and `8*epsilon`, multiplied by the largest coefficient magnitude. At least
five coefficients and a suffix of at least `max(2,N/4)` coefficients are
required for the resolution flag. `sampled` leaves the coefficients intact;
`coefficient_envelope` additionally zeros that suffix when the flag is true.
The reported suffix sum estimates the change that chopping would make to this
finite polynomial, including when chopping is disabled. It is not an estimate
with a uniform guarantee for the target's unknown tail. This simple suffix rule
is **not** the published `standardChop` algorithm.

Tolerance mode uses `approximate_tolerance` with the original scaled absolute
error tolerance and independent closed equispaced fitting samples. The noise
threshold never relaxes that tolerance. Coefficient resolution and sampled
acceptance are reported separately. Neither establishes uniform target error
or contractivity. Aliasing can fool coefficient tests and finite supplementary
samples; the executable `T16` regression demonstrates the distinction.
[Aurentz and Trefethen, section 2 and the appendix](https://doi.org/10.1145/2998442)
describe these heuristic limitations and the different plateau-based
`standardChop` procedure.

The public shared search defaults to additive degrees. Explicit doubling
visits `d,2*d,4*d,...`, with zero advancing to one; it never silently inserts
the maximum degree. It retains the existing common ownership and resource
rules. Native comparison requests select no candidate/history retention;
focused public-boundary tests select last/best/history and check preservation
of completed candidates on later failure. A sampled constructor cannot fulfill
a requested uniform-bound criterion. Synthesis still performs its normal
admission on the actual stored polynomial.

## Sampling and resource observations

One explicit session holds only the previous completed grid for one immutable
callable/request interpretation. Reuse compares rational angle indices, never
floating-point cosine values. The old samples remain live until a completely
evaluated new grid and its coefficients commit. Failed callable invocations
are included in the construction call count.

For degrees `4,8,16`, extrema construction uses `5+4+8=17` target calls.
Root construction uses `5+8+16=29`: the odd sample counts share a midpoint.
Root sample-count doubling `4,8,16` instead uses `4+8+16=28` calls. These are
different schedules. Validation calls are additional and separately reported.
Both degree-doubling sessions reach a peak of `9+17=26` live sample values
before committing the last grid. No parity-based call reduction is assumed.
`retained_sample_bytes` describes the last committed grid at the construction
checkpoint; that session is destroyed before subsequent synthesis. The peak
sample field counts simultaneous old/new values, with descriptors included
separately in the constructor plan.

The constructor plan counts transactional old/new samples, coefficients,
extension, full FFT output, DCT-II weights and declared owner/array descriptors.
The shared search additionally accounts for retained candidate overlap and
requested history. Its work tariff charges sampling/indexing and coefficient
passes plus `8*L*ceil(log2(L))` for an FFT of length `L`; common validation
charges target dispatches and Clenshaw advances. This is a deterministic tariff,
not a bound on a user's callable time. Opaque backend workspace, allocator
metadata and callable-owned resources are excluded. Backend scratch stays
unavailable in the result; it is not reported as zero. Fresh-process RSS is a
separate observation.

Only the separate `profile` mode records clocks around construction target
calls and FFT conversion. These totals accumulate across attempted grids,
include failed invocations that unwind, and exclude independent acceptance
samples. Ordinary timing and RSS runs leave both clock fields unavailable.
The full construction duration also includes mapping, parity, coefficient
resolution, validation and resource bookkeeping. Construction scopes
round-to-nearest and restores the submitting rounding mode on success or
callback failure.

Sampling and FFT conversion are serial in this prototype for both executor
choices. The explicit sequenced or HPX executor continues through the common
approximation boundary and subsequent synthesis; selecting HPX does not make
this constructor parallel.

## Reproduce the comparison

`interpolation-v1.json`, generated by `materialize_interpolation.py`, is
separate from the immutable `baseline-v1.json`. It contains analytic inverse,
oscillatory Hamiltonian, limited-smoothness absolute-value, costly cosine-sum
and narrow-transition examples. Each has both grids at fixed degrees 8 and 32
and a bounded degree-doubling search starting at 4. The tolerance candidates
also exercise heuristic chopping. A separate degree-exhaustion case preserves
typed failures in the campaign. All target formulas and maps are explicit in
the manifest; case names never select hidden parameters.

Use the [comparison workflow](approximation_comparison.md) with
`--manifest test/qsp_tools/benchmarks/approximation/interpolation-v1.json`.
The same independent Decimal analysis produces matched-degree and
matched-normalized-application-accuracy groups. Failed and unrun cases remain
visible. A successful sampled fit is not a uniform proof, a smallest-degree
claim, or a default-selection decision.

Focused build targets are `approximation_native_contract` and
`approximation_interpolation_transform_contract`. The latter checks all small
real and complex Chebyshev modes for float, double and long double, both
DCT-II branches, and the existing dense DCT-I reference. Retain the ordinary
`unit_test_dct`, `unit_tests_chebyshev`, `unit_tests_fft_backend` and public
sequenced/HPX synthesis gates in the recorded comparison validation.
