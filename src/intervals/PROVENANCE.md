# Interval Library Provenance

`src/intervals` contains the in-tree QuEST-QSVT interval arithmetic target
`quest_qsvt::intervals`, exposed through `<intervals.hpp>` in namespace
`quest_qsvt::intervals`.

The design is influenced by:

- W. F. Mascarenhas, "Moore: Interval Arithmetic in Modern C++",
  arXiv:1611.09567.
- Moritz Beutel's `intervals` reference implementation:
  <https://github.com/mbeutel/intervals>.

The Moritz Beutel reference is licensed under the Boost Software License 1.0
and carries this copyright notice:

> Copyright 2022 Moritz Beutel

This target is an in-tree QuEST-QSVT implementation. No vendored source tree is
copied into `src/intervals`.

Interval arithmetic in this target relies on strict directed rounding. Consumers
must compile with compiler support for floating-point environment rounding; the
CMake target currently applies `-frounding-math` for GNU, Clang, and AppleClang
and requires arithmetic/math operations to run under the `scoped_rounding` guard.

The elementary `exp` and `log` enclosures rely on the platform math library
honoring the active directed rounding mode. They are covered by focused tests on
supported configurations, but this is an implementation dependency rather than a
portable guarantee from the C++ standard.
