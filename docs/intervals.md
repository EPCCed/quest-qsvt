# Interval Library

The interval library is exposed as the CMake target `quest_qsvt::intervals`.
Include `<intervals.hpp>` and use the `quest_qsvt::intervals` namespace.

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

Supported endpoint types are currently `float`, `double`, and `long double`.

Bare intervals use `interval<T>` and represent closed real intervals with an
explicit empty interval state. Empty intervals are canonicalized and propagate
through arithmetic and set operations.

Decorated intervals use `decorated_interval<T>` with IEEE-style decorations
`ill`, `trv`, `def`, `dac`, and `com`. Invalid decorated intervals become NaI
and arithmetic combines decorations conservatively.

`fmt` formatting is available for bare and decorated intervals. Current math
support covers `abs`, `sqrt`, `exp`, and `log`; parsing and trigonometric
functions are not implemented yet. The elementary `exp` and `log` enclosures
depend on the platform math library honoring the active directed rounding mode.
