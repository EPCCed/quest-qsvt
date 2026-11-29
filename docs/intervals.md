# Interval library

The interval library is the CMake target `quest_qsvt::intervals`. Include
`<intervals.hpp>` and use the namespace `quest_qsvt::intervals`.

All interval arithmetic in the QSP and QSVT code uses this library rather than
Boost.Interval, and the installed QSP utilities and transforms depend on it.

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

Arithmetic and the elementary functions require strict directed rounding. A
`scoped_rounding` guard must be alive around these operations, and the target
is compiled with `-frounding-math` on GCC, Clang and AppleClang. Omitting the
guard is a contract violation and terminates the program rather than silently
computing in the ambient rounding mode. The library is always built; a
compiler for which directed rounding is not implemented is rejected at
configuration time.

Endpoints are currently restricted to the IEEE floating-point types `float`,
`double` and `long double`. The endpoint policy is defined in
`intervals/traits.hpp`: `production_endpoint_types` is a Boost.MP11 type list
used in compile-time checks, and `production_endpoint_table` a Boost.Hana table
of the same types. The public concepts distinguish these floating-point
endpoints from integral endpoints, from future multiprecision endpoints and
from unsupported types; integral and multiprecision endpoints cannot yet be
used in `interval<T>`.

A bare interval, `interval<T>`, represents a closed real interval, with an
explicit empty state. Empty intervals are held in a canonical form and
propagate through arithmetic and set operations.

A decorated interval, `decorated_interval<T>`, carries one of the IEEE 1788
decorations `ill`, `trv`, `def`, `dac` and `com`. Invalid decorated intervals
become NaI (not an interval), and arithmetic combines decorations
conservatively.

`fmt` can format bare and decorated intervals, signs, finite sets, parse
errors, the exactness of a parse, and parsed results. The spellings are stable
and in lower case, so that they can be used in tests, logs and diagnostics:

```cpp
using namespace quest_qsvt::intervals;

fmt::format("{}", interval<double>{1.0, 2.0}); // "[1, 2]"
fmt::format("{}", decorated_interval<double>{interval<double>{1.0, 2.0},
                                             decoration::com}); // "[1, 2]_com"
fmt::format("{}", sign_set{sign::negative, sign::zero}); // "{negative, zero}"
fmt::format("{}", parse_error::invalid_endpoint); // "invalid_endpoint"
```

Interval literals are parsed by `parse_interval<T>()` from
`<intervals/parse.hpp>`, which `<intervals.hpp>` also includes. The parser
returns `std::expected<parsed_interval<T>, parse_error>` and records whether the
value was represented exactly or widened outwards:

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

The accepted literals are `empty`; bracketed intervals such as `[lo, hi]` and
`[lo,hi]`; bare scalars, which denote point intervals; and the spellings of
infinity accepted by `strtold`, such as `inf`, `infinity` and `-inf`. Leading and
trailing ASCII white space is ignored. Malformed input, invalid endpoints,
inverted bounds and trailing characters are reported as structured
`parse_error` values. A finite decimal that the endpoint type cannot represent
exactly becomes an interval widened outwards with `std::nextafter`.

The supported functions are `abs`, `sqrt`, `cbrt`, `exp`, `log`, the inverse
trigonometric functions, `sin`, `cos`, `tan`, `floor`, `ceil`, `round` and
`frac`. `asin` and `acos` intersect their input with `[-1, 1]`, returning the
empty interval for an input entirely outside it. The periodic functions return
the full range when argument reduction cannot be certified, and `tan` returns
the whole real line when the input may contain a pole. `frac` returns the
conservative enclosure `[0, 1]` for an interval that contains an integer or has
width at least one, and `round` rounds half-integers away from zero, as the C++
standard library does.

Functions whose enclosures depend on the platform's mathematics library also
require an active `scoped_rounding` guard, and widen the library's results
outwards with `std::nextafter` where exact directed rounding is unavailable.
