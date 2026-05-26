# Interval Library

The interval library is exposed as the CMake target `quest_qsvt::intervals`.
Include `<intervals.hpp>` and use the `quest_qsvt::intervals` namespace.

Status: interval modernization stages 0-8 are implemented on the
`modern-interval-library` branch. Production QSP/QSVT interval arithmetic uses
this library rather than Boost.Interval. The staged plan and acceptance baseline are
tracked in
[`docs/intervals_roadmap.md`](intervals_roadmap.md).

```cpp
#include <intervals.hpp>

auto rounding = quest_qsvt::intervals::scoped_rounding::create();
if (!rounding) {
    return;
}

using quest_qsvt::intervals::interval;

auto x = interval<double>{1.0, 2.0};
auto y = interval<double>{3.0, 4.0};
auto z = quest_qsvt::intervals::sqrt(x + y);
```

Arithmetic and interval math require strict directed rounding. Keep a
`scoped_rounding` guard alive around those operations; the target is compiled
with `-frounding-math` on supported GNU, Clang, and AppleClang configurations.
Missing the guard is treated as a contract violation and terminates instead of
silently computing under the ambient rounding mode.

The target is controlled by `quest_qsvt_ENABLE_INTERVALS`. It is enabled by
default only for GNU, Clang, and AppleClang configurations because strict
directed rounding is required. Forcing it on an unsupported compiler is a
configure-time error.

Production interval endpoints are currently limited to the IEEE floating types
`float`, `double`, and `long double`. Endpoint policy lives in
`intervals/traits.hpp`: `production_endpoint_types` is the Boost.MP11 type
list used by compile-time policy checks, and `production_endpoint_table` is the
Boost.Hana type table used by generated coverage tests. The public concepts
separate production floating endpoints from recognized integral endpoints,
future multiprecision endpoints, and unsupported types. Integral and
multiprecision endpoints are intentionally not production `interval<T>`
endpoints yet.

Bare intervals use `interval<T>` and represent closed real intervals with an
explicit empty interval state. Empty intervals are canonicalized and propagate
through arithmetic and set operations.

Decorated intervals use `decorated_interval<T>` with IEEE-style decorations
`ill`, `trv`, `def`, `dac`, and `com`. Invalid decorated intervals become NaI
and arithmetic combines decorations conservatively.

`fmt` formatting is available for bare intervals, decorated intervals, signs,
finite sets, parse errors, parse exactness, and parsed interval results.
Formatting uses stable lowercase spellings intended for tests, logs, and
diagnostics:

```cpp
using namespace quest_qsvt::intervals;

fmt::format("{}", interval<double>{1.0, 2.0}); // "[1, 2]"
fmt::format("{}", decorated_interval<double>{interval<double>{1.0, 2.0},
                                             decoration::com}); // "[1, 2]_com"
fmt::format("{}", sign_set{sign::negative, sign::zero}); // "{negative, zero}"
fmt::format("{}", parse_error::invalid_endpoint); // "invalid_endpoint"
```

Interval literals can be parsed with `parse_interval<T>()` from
`<intervals/parse.hpp>`, which is also included by `<intervals.hpp>`.
The parser returns `std::expected<parsed_interval<T>, parse_error>` and tracks
whether the parsed value was represented exactly or padded outward:

```cpp
using quest_qsvt::intervals::parse_exactness;
using quest_qsvt::intervals::parse_interval;

auto exact = parse_interval<double>("[1, 2]");
auto padded = parse_interval<double>("0.1");

if (padded && padded->exactness == parse_exactness::outward_rounded) {
    // padded->value encloses the decimal literal rather than narrowing it to
    // the nearest double.
}
```

Accepted literals are `empty`, bracketed intervals such as `[lo, hi]` and
`[lo,hi]`, bare scalar point intervals, and infinity spellings accepted by
`strtold`, including `inf`, `infinity`, and `-inf`. Leading and trailing ASCII
whitespace is ignored. Malformed input, invalid endpoint text, inverted bounds,
and trailing characters are reported as structured `parse_error` values.
Finite decimal values that are not exactly representable by the endpoint type
are converted to outward-rounded intervals with `std::nextafter`.

Current math support covers `abs`, `sqrt`, `cbrt`, `exp`, `log`, inverse
trigonometric functions, `sin`, `cos`, `tan`, `floor`, `ceil`, `round`, and
`frac`.
`asin` and `acos` intersect inputs with `[-1, 1]` and return empty for inputs
entirely outside that domain. Periodic trigonometric functions fall back to
full-range enclosures when argument reduction cannot be certified; `tan`
returns the whole real interval when an input may contain a pole. `frac` returns
a conservative `[0, 1]` enclosure for intervals that contain an integer or have
width at least one. `round` follows the C++ standard library half-away-from-zero
behavior at half-integers.

Elementary functions whose enclosures depend on runtime libm behavior require
an active `scoped_rounding` guard and pad libm endpoints outward with
`std::nextafter` where exact directed rounding is not directly available.
