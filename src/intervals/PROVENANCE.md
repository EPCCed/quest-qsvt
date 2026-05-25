# Interval Library Provenance

`src/intervals` contains the in-tree QuEST-QSVT interval arithmetic target
`quest_qsvt::intervals`, exposed through `<intervals.hpp>` in namespace
`quest_qsvt::intervals`.

The design is influenced by:

- R. E. Moore's interval analysis work, as archived in the main checkout at
  `docs/theory/1611.09567v1.pdf`.
- Moritz Beutel's `intervals` reference implementation, archived in the main
  checkout at `docs/theory/intervals-master`.

The Moritz Beutel reference is licensed under the Boost Software License 1.0
and carries this copyright notice:

> Copyright 2022 Moritz Beutel

This target is an in-tree QuEST-QSVT implementation. No vendored source tree is
copied into `src/intervals`; the archived reference material remains under
`docs/theory` for provenance and design comparison.

Interval arithmetic in this target relies on strict directed rounding. Consumers
must compile with compiler support for floating-point environment rounding; the
CMake target currently applies `-frounding-math` for GNU, Clang, and AppleClang
and requires arithmetic/math operations to run under the `scoped_rounding` guard.
