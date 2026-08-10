# Compile-time interval derivative bundles

Status: approved design, pending implementation

## Problem

The critical-point implementation currently names first-, second-, and
third-order interval autodiff types and factories separately. Extending a
certificate to another derivative order therefore requires another alias,
callable, overload, and optional runtime branch. That duplicates numerical
control flow, weakens shared-function provenance, and makes derivative
capabilities harder to express in the type system.

The replacement must preserve directed-rounding inclusion, typed failure
propagation, and the mathematical requirement that all derivatives used by one
certificate belong to the same underlying function. Derivative order is a
compile-time property. Runtime-selected derivative orders are outside the
project contract.

## Public design

The primary generated API is an immutable variadic bundle:

```cpp
auto derivatives = make_interval_derivatives<1, 2, 3>(function);

auto first = derivatives.evaluate<1>(x);
auto third = derivatives.evaluate<3>(x);
```

`make_interval_derivatives<Orders...>` owns one immutable source callable and
returns a generated bundle supporting exactly the listed orders. The order
pack must be strictly increasing, unique, and positive. There is no arbitrary
maximum order: instantiation is limited only by the supported autodiff
operation and compiler resources.

`evaluate<Order>` participates in overload resolution only when `Order` is in
the bundle. It returns `std::expected<interval_t<T>,
IntervalDerivativeError>`. It constructs
`autodiff::HigherOrderDual<Order, interval_t<T>>` through one generic template,
evaluates the derivative under the directed-rounding guard, and validates the
resulting enclosure before returning it.

Explicit derivative callbacks use a parallel declaration boundary:

```cpp
auto derivatives = make_shared_interval_derivatives<1, 2, 3>(
        first_callback, second_callback, third_callback);
```

This factory is an explicit mathematical assertion that the callbacks enclose
the named derivatives of one shared sufficiently smooth function. The
resulting declared bundle has private construction, owns its callbacks
immutably, and satisfies the same bundle concept as an autodiff-generated
bundle. Callers cannot obtain the shared-provenance typestate by directly
aggregating unrelated callables.

The common capability concept is expressed by derivative order rather than by
concrete bundle type. A consumer can require orders 1 and 2, query order 3 with
`if constexpr`, and remain independent of whether the bundle was generated or
explicitly declared.

## Compile-time and runtime responsibilities

Template and `constexpr` machinery owns:

- validating and normalizing the derivative-order pack;
- selecting `HigherOrderDual<Order, interval_t<T>>`;
- checking whether a bundle supports an order;
- dispatching `evaluate<Order>` without runtime switches;
- enabling certificate overloads only when their derivative capabilities are
  present; and
- retaining generated versus explicitly declared provenance in the bundle
  type.

Actual interval derivative evaluation is intentionally runtime work. The
strict inclusion contract depends on the process floating-point environment
and `scoped_rounding`, which cannot be constant-evaluated. The implementation
must not describe numerical derivative values as compile-time evaluated merely
because order selection is compile-time.

Order zero is not part of the derivative bundle. Ordinary function evaluation
remains a separate callback, avoiding a second meaning for the derivative API.

## Failure contract

Bundle evaluation is monadic and non-throwing for numerical control flow.
`IntervalDerivativeError` distinguishes at least:

- failure to establish directed rounding;
- callback/evaluation failure;
- an empty or otherwise invalid enclosure;
- a non-finite enclosure; and
- an internal arithmetic invariant failure.

Generated and declared bundles validate every returned enclosure. Declared
callbacks either return an interval directly or an expected interval with the
same derivative error type; callers with another error type map it before
declaring shared provenance.

Critical-point adapters map derivative errors explicitly to
`CriticalPointError` using `transform_error` or an equivalent pure mapping.
They do not encode failures as empty intervals, inspect boolean validity flags,
or call unchecked `.value()`.

## Critical-point integration

The critical finder owns a derivative bundle rather than separate first-,
second-, optional-third callables.

- Root isolation is enabled by the compile-time presence of orders 1 and 2.
- Local minimum and maximum evidence continues to use exact stationarity plus
  full closed-side first-derivative monotonicity. This proves the extremum but
  does not claim root uniqueness.
- A partial stationary inflection cannot be certified from exact existence and
  representative samples. It requires either a complete/root-unique stationary
  neighborhood or an order-3 bundle satisfying the strict-third-derivative
  multiplicity certificate.
- The multiplicity certificate requires an interior exact point `x0`, exact
  enclosures `f'(x0) = f''(x0) = [0,0]`, connected nondegenerate left and right
  neighborhoods, and same-sign strict enclosures for `f'''` on both full
  closed sides. The bundle provenance supplies the shared-C3 precondition.
  The evidence records `StrictThirdDerivativeMonotonicity` and its derived
  stationary-uniqueness domain.

For a generated finder, the scalar-function factory creates a
`make_interval_derivatives<1, 2, 3>` bundle. An explicit two-derivative bundle
can isolate and classify extrema but leaves a partial repeated inflection
`Undetermined`. Adding order 3 changes that capability at compile time without
an optional runtime state.

## Source break and migration

Remove the fixed-order surface rather than wrapping it:

- first-/second-/third-specific interval-dual aliases;
- the fixed first-and-second `make_interval_derivatives` implementation;
- `make_interval_derivatives_through_third`;
- `SharedC3DerivativeBundle` as a special-case type;
- optional/sentinel third-derivative storage in the finder; and
- overloads whose only purpose is selecting a fixed maximum order.

Internal and public callers migrate to generated or explicitly declared
compile-time bundles. No runtime-order dispatcher, deprecated alias, or
value-only compatibility wrapper is retained.

## Verification

Compile-time tests require:

- order packs `1`, `1,2`, `1,2,3`, and a higher order such as `5`;
- `supports<Order>` and `evaluate<Order>` availability for present orders;
- rejection through concepts/requires expressions of order zero, duplicate
  orders, non-increasing packs, and unavailable-order evaluation;
- finder construction from bundles containing orders 1 and 2;
- compile-time absence of the third-derivative certificate for a two-order
  bundle; and
- private construction of explicitly shared bundles.

Runtime tests independently check derivatives 1 through 5 of a polynomial
against analytic formulas, interval containment on non-singleton inputs,
directed-rounding/error mapping, non-finite and empty callback results, and
move-only immutable source callables where supported.

Critical classification tests retain the quartic repeated minimum, require a
two-derivative partial cubic and a flat-near-root adversarial callback to remain
`Undetermined`, and certify positive and negative cubics only through the
strict order-3 proof. `x^2+x^3` must reject that proof because `f''(0)` is not
zero; `x^4` must reject it because the third derivative has no common strict
sign.

Run the full critical, Remez, QSP solver, and installed-public-header gates,
plus `git diff --check` and protected-file hashes.

## Non-goals

- No runtime derivative-order selection or type erasure.
- No compile-time numerical interval evaluation under a simulated rounding
  mode.
- No symbolic differentiation engine.
- No arbitrary project maximum derivative order.
- No claim that an explicit callback bundle verifies shared provenance at
  runtime; its factory is a documented proof-assumption boundary.
- No compatibility wrappers for the fixed-order API.
