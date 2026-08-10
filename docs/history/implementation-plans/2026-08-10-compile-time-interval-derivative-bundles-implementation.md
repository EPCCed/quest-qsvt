# Compile-time interval derivative bundles implementation plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use
> `superpowers:subagent-driven-development` (recommended) or
> `superpowers:executing-plans` to implement this plan task-by-task. Steps use
> checkbox (`- [ ]`) syntax for tracking.

**Goal:** Replace fixed first/second/third interval-derivative APIs with
immutable, compile-time capability bundles and use those bundles to make the
stationary-inflection certificate mathematically sound.

**Architecture:** `interval_derivative.hpp` will provide two private-construction
bundle families behind public factories: one generated from a single autodiff
callable and one explicitly declared from callbacks sharing one smooth source
function. `CriticalPointFinder` will own one bundle constrained to orders 1 and
2 and will enable the strict-third-derivative proof only with `if constexpr`
when order 3 is present. Every numerical evaluation returns `std::expected`;
order selection, capability checks, and callback dispatch are compile-time.

**Tech Stack:** C++23 concepts, non-type template parameter packs,
`constexpr` algorithms, `std::expected` monadic operations, `std::tuple`,
autodiff `HigherOrderDual<Order, interval_t<T>>`, directed interval rounding,
Catch2, CMake public `FILE_SET` checks.

## Global constraints

- Derivative orders are positive, unique, strictly increasing compile-time
  constants; there is no runtime-order API and no project maximum order.
- Numerical interval evaluation remains runtime because it depends on the
  floating-point environment and `scoped_rounding`.
- Both bundle families own one immutable source of derivative provenance and
  expose only constrained `evaluate<Order>` operations.
- Explicit callback bundles are a documented proof-assumption boundary and
  cannot be directly constructed from unrelated callbacks.
- Order zero remains ordinary function evaluation and is not a derivative
  capability.
- Numerical failures use `std::expected`; no empty-interval sentinel or
  unchecked `.value()` is permitted.
- The fixed aliases, tuple factory, through-third factory, C3 special-case
  bundle, optional finder callback, and sentinel type must all be absent from
  the final tree.
- Keep the existing `qsp_utils` public header `FILE_SET`; do not introduce a
  new installed header, target, or compatibility wrapper.
- Preserve the untracked `plan/qsvt_correctness_audit.md` byte-for-byte and do
  not stage it. Preserve `CMakeUserPresets.json` byte-for-byte.
- Work only in `/private/tmp/quest-qsvt-qsp-correctness-certification` on
  `codex/qsp-correctness-certification`.
- The pre-existing uncommitted C3-specific changes in `finder.hpp`,
  `interval_derivative.hpp`, and `critical_finder_tests.cpp` are input to this
  migration; retain their valid evidence/tests while replacing their
  fixed-order architecture.

---

## File structure

- `src/qsp_tools/utils/include/interval_derivative.hpp`
  - Owns interval derivative errors, order-pack validation, generated and
    declared bundle implementations, capability concepts, and both factories.
- `src/qsp_tools/utils/include/critical_points/finder.hpp`
  - Owns critical-point evidence, pure proof selection, derivative-error
    mapping, the bundle-based finder, and finder factories.
- `test/qsp_tools/interval_derivative_tests.cpp`
  - Independently tests the derivative bundle public contract and numeric
    containment through order 5.
- `test/qsp_tools/critical_finder_tests.cpp`
  - Tests bundle integration and the mathematical conditions for extrema and
    stationary-inflection certificates.
- `test/qsp_tools/CMakeLists.txt`
  - Registers the new focused bundle test source in `unit_tests_critical`.
- `src/qsp_tools/utils/include/remez.hpp`
  - Remains source-compatible through the scalar-function finder factory; only
    a regression assertion is required unless compilation reveals a real
    migration error.
- `docs/history/implementation-plans/2026-08-10-compile-time-interval-derivative-bundles-design.md`
  - Records final implementation/verification status after all gates pass.

---

### Task 1: Generated compile-time derivative bundle

**Files:**

- Create: `test/qsp_tools/interval_derivative_tests.cpp`
- Modify: `test/qsp_tools/CMakeLists.txt:38-44`
- Modify: `src/qsp_tools/utils/include/interval_derivative.hpp:1-181`

**Interfaces:**

- Consumes: `interval_t<T>`, `interval_real`, `qi::scoped_rounding`,
  `scalar_value_t`, and autodiff `HigherOrderDual<Order, interval_t<T>>`.
- Produces:

```cpp
enum struct IntervalDerivativeError : std::uint8_t {
    DirectedRoundingFailure,
    CallbackFailure,
    InvalidEnclosure,
    NonFiniteEnclosure,
    ArithmeticInvariantFailure
};

struct generated_interval_derivative_provenance {};
struct declared_shared_interval_derivative_provenance {};

template <interval_real T>
using IntervalDerivativeEvaluation =
        std::expected<interval_t<T>, IntervalDerivativeError>;

template <std::size_t... Orders>
concept valid_interval_derivative_orders =
        interval_derivative_detail::valid_order_pack<Orders...>();

template <typename Bundle, std::size_t Order, interval_real T>
concept interval_derivative_evaluator_for =
        std::remove_cvref_t<Bundle>::template supports<Order> &&
        requires(Bundle const& bundle, interval_t<T> const& value) {
            { bundle.template evaluate<Order>(value) } ->
                    std::same_as<IntervalDerivativeEvaluation<T>>;
        };

template <typename Bundle, interval_real T, std::size_t... Orders>
concept interval_derivative_bundle_for =
        (interval_derivative_evaluator_for<Bundle, Orders, T> && ...);

template <std::size_t... Orders, typename Function>
    requires valid_interval_derivative_orders<Orders...>
[[nodiscard]] auto make_interval_derivatives(Function&& function);
```

The returned type exposes:

```cpp
template <std::size_t Order>
static constexpr bool supports = ((Order == Orders) || ...);

template <std::size_t Order, typename Argument>
    requires supports<Order>
[[nodiscard]] auto evaluate(Argument const& value) const
        -> IntervalDerivativeEvaluation<
                scalar_value_t<std::remove_cvref_t<Argument>>>;
```

- [ ] **Step 1: Register the focused test source**

Add `interval_derivative_tests.cpp` to the existing target without creating a
new executable:

```cmake
target_sources(
    unit_tests_critical
    PRIVATE critical_finder_tests.cpp
            critical_contractor_tests.cpp
            critical_root_isolation_tests.cpp
            interval_derivative_tests.cpp
)
```

- [ ] **Step 2: Write compile-time RED tests for the order-pack contract**

Define dependent concepts so rejected calls remain well-formed test code:

```cpp
template <std::size_t... Orders>
concept can_generate_derivatives = requires(polynomial_function function) {
    qsp_tools::critical_point::make_interval_derivatives<Orders...>(
            std::move(function));
};

template <typename Bundle, std::size_t Order>
concept can_evaluate = requires(Bundle const& bundle, interval_type const& x) {
    bundle.template evaluate<Order>(x);
};

STATIC_REQUIRE(can_generate_derivatives<1>);
STATIC_REQUIRE(can_generate_derivatives<1, 2, 3>);
STATIC_REQUIRE(can_generate_derivatives<1, 2, 3, 4, 5>);
STATIC_REQUIRE_FALSE(can_generate_derivatives<0>);
STATIC_REQUIRE_FALSE(can_generate_derivatives<1, 1>);
STATIC_REQUIRE_FALSE(can_generate_derivatives<2, 1>);

using one_three = decltype(
        qsp_tools::critical_point::make_interval_derivatives<1, 3>(
                polynomial_function{}));
STATIC_REQUIRE(one_three::template supports<1>);
STATIC_REQUIRE_FALSE(one_three::template supports<2>);
STATIC_REQUIRE(one_three::template supports<3>);
STATIC_REQUIRE(can_evaluate<one_three, 1>);
STATIC_REQUIRE_FALSE(can_evaluate<one_three, 2>);
```

- [ ] **Step 3: Run the compile RED gate**

Run:

```bash
cmake --build out/build/unix-clang-debug-core \
  --target unit_tests_critical --parallel 1
```

Expected: compilation fails because the variadic factory, bundle capabilities,
and `IntervalDerivativeError` do not exist. Record the first diagnostic in the
task report.

- [ ] **Step 4: Write runtime RED tests for derivatives 1 through 5**

Use a materialized result so autodiff never retains a lazy expression past the
call:

```cpp
struct fifth_power {
    template <typename Scalar>
    [[nodiscard]] auto operator()(Scalar const& x) const -> Scalar {
        return Scalar{x * x * x * x * x};
    }
};

auto derivatives =
        qsp_tools::critical_point::make_interval_derivatives<1, 2, 3, 4, 5>(
                fifth_power{});
auto const x = interval_type::point(2.0);

REQUIRE(derivatives.evaluate<1>(x));
CHECK(derivatives.evaluate<1>(x)->contains(80.0));
CHECK(derivatives.evaluate<2>(x)->contains(160.0));
CHECK(derivatives.evaluate<3>(x)->contains(240.0));
CHECK(derivatives.evaluate<4>(x)->contains(240.0));
CHECK(derivatives.evaluate<5>(x)->contains(120.0));
```

Add a non-singleton cubic test on `[-0.25, 0.5]` requiring containment of the
analytic first-, second-, and third-derivative ranges. Add a move-only function
with a deleted copy constructor and a `const` call operator; require the bundle
to be movable, non-copyable, and evaluable after construction. Evaluate once
with the scalar argument `2.0` as well and require the same interval result as
the singleton interval input, preserving the existing scalar-admission
contract.

- [ ] **Step 5: Implement constexpr order-pack validation**

Use a single constant-evaluated predicate and a fold for membership:

```cpp
namespace interval_derivative_detail {

template <std::size_t... Orders>
[[nodiscard]] consteval auto valid_order_pack() -> bool {
    if constexpr (sizeof...(Orders) == 0) {
        return false;
    } else {
        constexpr std::array values{Orders...};
        return values.front() > 0 &&
               std::ranges::adjacent_find(values, std::greater_equal{}) ==
                       values.end();
    }
}

template <std::size_t Order, std::size_t... Orders>
inline constexpr bool contains_order_v = ((Order == Orders) || ...);

}  // namespace interval_derivative_detail
```

Make the factory unavailable through a `requires` clause when this predicate
is false. Do not use a runtime assertion or a class-body `static_assert` as the
primary rejection mechanism.

- [ ] **Step 6: Implement validated expected-returning evaluation**

Create one pure validator used by both bundle families:

```cpp
template <interval_real T>
[[nodiscard]] auto validate_derivative_image(interval_t<T> image)
        -> IntervalDerivativeEvaluation<T> {
    if (image.is_empty()) {
        return std::unexpected(IntervalDerivativeError::InvalidEnclosure);
    }
    if (!std::isfinite(image.lower_unchecked()) ||
        !std::isfinite(image.upper_unchecked())) {
        return std::unexpected(IntervalDerivativeError::NonFiniteEnclosure);
    }
    if (image.lower_unchecked() > image.upper_unchecked()) {
        return std::unexpected(
                IntervalDerivativeError::ArithmeticInvariantFailure);
    }
    return image;
}
```

Implement generated evaluation with one generic order:

```cpp
template <std::size_t Order, typename Argument>
    requires supports<Order> &&
             interval_derivative_detail::interval_derivative_argument<Argument>
[[nodiscard]] auto evaluate(Argument const& value) const
        -> IntervalDerivativeEvaluation<
                interval_derivative_detail::derivative_scalar_t<Argument>> {
    using scalar_type =
            interval_derivative_detail::derivative_scalar_t<Argument>;
    auto rounding = qi::scoped_rounding::create();
    if (!rounding) {
        return std::unexpected(
                IntervalDerivativeError::DirectedRoundingFailure);
    }
    try {
        using dual_type =
                autodiff::HigherOrderDual<Order, interval_t<scalar_type>>;
        dual_type x{interval_derivative_detail::make_derivative_seed(value)};
        auto image = autodiff::derivative<Order>(
                function_, autodiff::wrt(x), autodiff::at(x));
        return interval_derivative_detail::validate_derivative_image(
                interval_t<scalar_type>{image});
    } catch (...) {
        return std::unexpected(IntervalDerivativeError::CallbackFailure);
    }
}
```

Store `std::decay_t<Function>` behind a private-construction generated bundle;
expose no mutable accessor, and publish only
`using provenance_type = generated_interval_derivative_provenance` from the
concrete type. Retain the old fixed factory only as a temporary build bridge
until Task 3 removes it and every fixed alias in the same commit.
The empty explicit order-pack assertion is intentionally added in Task 3,
because the temporary no-template-argument overload would otherwise satisfy
`make_interval_derivatives<>(function)` during this intermediate commit.

- [ ] **Step 7: Run generated-bundle tests GREEN**

Run:

```bash
cmake --build out/build/unix-clang-debug-core \
  --target unit_tests_critical --parallel 1
./out/build/unix-clang-debug-core/test/qsp_tools/unit_tests_critical \
  "[interval_derivative][generated]" --reporter compact
```

Expected: all generated-bundle cases and assertions pass; existing critical
tests continue to compile through the temporary bridge.

- [ ] **Step 8: Commit the generated bundle**

Stage only the new test source, its CMake registration, and
`interval_derivative.hpp`:

```bash
git add test/qsp_tools/interval_derivative_tests.cpp \
        test/qsp_tools/CMakeLists.txt \
        src/qsp_tools/utils/include/interval_derivative.hpp
git diff --cached --check
git commit -m "feat(qsp): generate compile-time interval derivatives"
```

---

### Task 2: Explicit shared-callback derivative bundle

**Files:**

- Modify: `src/qsp_tools/utils/include/interval_derivative.hpp`
- Modify: `test/qsp_tools/interval_derivative_tests.cpp`

**Interfaces:**

- Consumes: `IntervalDerivativeError`, `IntervalDerivativeEvaluation<T>`,
  `valid_interval_derivative_orders`, and the evaluator/bundle concepts from
  Task 1.
- Produces:

```cpp
template <std::size_t... Orders, typename... Callbacks>
    requires valid_interval_derivative_orders<Orders...> &&
             (sizeof...(Orders) == sizeof...(Callbacks))
[[nodiscard]] auto make_shared_interval_derivatives(
        Callbacks&&... callbacks);
```

The result supports exactly `Orders...`, owns a tuple of decayed callbacks,
uses the same constrained `evaluate<Order>` interface, and carries a declared
shared-function provenance tag distinct from the generated provenance tag.

- [ ] **Step 1: Write RED capability and construction tests**

Test nonconsecutive order-to-callback dispatch and construction boundaries:

```cpp
auto shared = qsp_tools::critical_point::make_shared_interval_derivatives<1, 3,
                                                                           5>(
        [](interval_type const&) { return interval_type::point(1.0); },
        [](interval_type const&) { return interval_type::point(3.0); },
        [](interval_type const&) { return interval_type::point(5.0); });

CHECK(shared.evaluate<1>(interval_type::point(0.0))->contains(1.0));
CHECK(shared.evaluate<3>(interval_type::point(0.0))->contains(3.0));
CHECK(shared.evaluate<5>(interval_type::point(0.0))->contains(5.0));
STATIC_REQUIRE_FALSE(decltype(shared)::template supports<2>);
STATIC_REQUIRE_FALSE(std::is_default_constructible_v<decltype(shared)>);
STATIC_REQUIRE_FALSE(std::is_aggregate_v<decltype(shared)>);
```

Add a dependent factory concept and require that one callback cannot satisfy
orders `<1,2>`, invalid packs remain rejected, and the concrete result is not
constructible directly from its callback types.

- [ ] **Step 2: Run the explicit-bundle RED gate**

Run:

```bash
cmake --build out/build/unix-clang-debug-core \
  --target unit_tests_critical --parallel 1
```

Expected: compilation fails on the absent
`make_shared_interval_derivatives<Orders...>` factory.

- [ ] **Step 3: Write RED failure-contract tests**

Cover direct and monadic callbacks independently:

```cpp
using error = qsp_tools::critical_point::IntervalDerivativeError;
using result = qsp_tools::critical_point::IntervalDerivativeEvaluation<double>;

auto fallible = qsp_tools::critical_point::make_shared_interval_derivatives<1>(
        [](interval_type const&) -> result {
            return std::unexpected(error::CallbackFailure);
        });
REQUIRE_FALSE(fallible.evaluate<1>(interval_type::point(0.0)));
CHECK(fallible.evaluate<1>(interval_type::point(0.0)).error() ==
      error::CallbackFailure);
```

Add separate callbacks returning an empty interval, an infinite interval, and
throwing an exception. Require `InvalidEnclosure`, `NonFiniteEnclosure`, and
`CallbackFailure`, respectively. Set the floating-point mode to
`FE_TONEAREST`, evaluate a valid callback, and require the mode to be restored
afterward. Define a callback returning
`std::expected<interval_type, foreign_error>` and require it not to satisfy
`interval_derivative_evaluator_for`; then wrap it with `transform_error` to
`IntervalDerivativeError` and require the mapped callback to evaluate. This
proves that foreign error domains are converted explicitly before they can
enter a finder certificate.

- [ ] **Step 4: Implement order-indexed tuple dispatch**

Compute the callback index at compile time and normalize either supported
callback result shape:

```cpp
template <std::size_t Order, std::size_t... Orders>
[[nodiscard]] consteval auto order_index() -> std::size_t {
    constexpr std::array values{Orders...};
    return static_cast<std::size_t>(
            std::ranges::find(values, Order) - values.begin());
}

template <std::size_t Order, typename Argument>
    requires supports<Order>
[[nodiscard]] auto evaluate(Argument const& value) const
        -> IntervalDerivativeEvaluation<derivative_scalar_t<Argument>> {
    auto rounding = qi::scoped_rounding::create();
    if (!rounding) {
        return std::unexpected(
                IntervalDerivativeError::DirectedRoundingFailure);
    }
    try {
        auto&& callback = std::get<order_index<Order, Orders...>()>(callbacks_);
        auto result = std::invoke(callback, value);
        using expected_type =
                IntervalDerivativeEvaluation<derivative_scalar_t<Argument>>;
        if constexpr (std::same_as<std::remove_cvref_t<decltype(result)>,
                                   expected_type>) {
            return std::move(result).and_then(
                    [](auto image) { return validate_derivative_image(image); });
        } else {
            return validate_derivative_image(
                    interval_t<derivative_scalar_t<Argument>>{result});
        }
    } catch (...) {
        return std::unexpected(IntervalDerivativeError::CallbackFailure);
    }
}
```

Constrain evaluation so unsupported callback return types remove the overload.
Use the same inaccessible factory key/private constructor strategy as the
generated bundle. The only supported public construction path is
`make_shared_interval_derivatives<Orders...>`.

- [ ] **Step 5: Add provenance concept assertions**

Expose a common shared-source marker and distinct provenance types:

```cpp
using provenance_type = declared_shared_interval_derivative_provenance;

template <typename Bundle, interval_real T, std::size_t... Orders>
concept shared_interval_derivative_bundle_for =
        interval_derivative_bundle_for<Bundle, T, Orders...> &&
        requires {
            typename std::remove_cvref_t<Bundle>::provenance_type;
        } &&
        (std::same_as<
                 typename std::remove_cvref_t<Bundle>::provenance_type,
                 generated_interval_derivative_provenance> ||
         std::same_as<
                 typename std::remove_cvref_t<Bundle>::provenance_type,
                 declared_shared_interval_derivative_provenance>);
```

Require both generated and declared bundles to satisfy
`interval_derivative_bundle_for<Bundle, double, 1>`, while their
`provenance_type` values remain different. This marker is the type-level
precondition consumed by the finder; it is not a runtime claim verifier.

- [ ] **Step 6: Run explicit-bundle tests GREEN**

Run:

```bash
cmake --build out/build/unix-clang-debug-core \
  --target unit_tests_critical --parallel 1
./out/build/unix-clang-debug-core/test/qsp_tools/unit_tests_critical \
  "[interval_derivative][shared]" --reporter compact
```

Expected: construction, dispatch, provenance, error, and rounding-restoration
cases pass.

- [ ] **Step 7: Commit the declared bundle**

```bash
git add src/qsp_tools/utils/include/interval_derivative.hpp \
        test/qsp_tools/interval_derivative_tests.cpp
git diff --cached --check
git commit -m "feat(qsp): declare shared derivative capabilities"
```

---

### Task 3: Bundle-based finder and strict-third certificate

**Files:**

- Modify: `src/qsp_tools/utils/include/critical_points/finder.hpp:16-847`
- Modify: `src/qsp_tools/utils/include/interval_derivative.hpp`
- Modify: `test/qsp_tools/critical_finder_tests.cpp:1-441`
- Verify unchanged consumer: `src/qsp_tools/utils/include/remez.hpp:191-193`

**Interfaces:**

- Consumes:
  `shared_interval_derivative_bundle_for<Bundle, T, 1, 2>`,
  `Bundle::supports<3>`, `Bundle::evaluate<Order>`, bundle provenance, and
  `IntervalDerivativeError`.
- Produces:

```cpp
enum struct ClassificationProofKind : std::uint8_t {
    CompleteStationaryNeighborhood,
    ExactStationaryMonotonicity,
    StrictThirdDerivativeMonotonicity
};

template <interval_real T, typename Derivatives>
    requires shared_interval_derivative_bundle_for<Derivatives, T, 1, 2>
class CriticalPointFinder;

template <interval_real T, typename Derivatives>
    requires shared_interval_derivative_bundle_for<Derivatives, T, 1, 2>
[[nodiscard]] auto make_critical_point_finder(
        Derivatives derivatives,
        RootIsolationConfig<T> config = {});

template <interval_real T, typename Function>
    requires (!shared_interval_derivative_bundle_for<Function, T, 1, 2>)
[[nodiscard]] auto make_critical_point_finder(
        Function function,
        RootIsolationConfig<T> config = {});
```

The scalar-function overload generates
`make_interval_derivatives<1,2,3>(function)`. Direct `(first, second)` and
special C3 overloads are removed.

- [ ] **Step 1: Migrate test helpers to explicit bundles**

Replace direct callback construction with:

```cpp
template <typename FirstDerivative, typename SecondDerivative>
auto classify(FirstDerivative first,
              SecondDerivative second,
              RootIsolationConfig<double> const& config = {}) {
    auto derivatives =
            qsp_tools::critical_point::make_shared_interval_derivatives<1, 2>(
                    std::move(first), std::move(second));
    auto finder = qsp_tools::critical_point::make_critical_point_finder<double>(
            std::move(derivatives), config);
    return finder(interval_type{-1.0, 1.0});
}
```

The order-3 helper must use
`make_shared_interval_derivatives<1,2,3>`. Migrate the fallible callback case to
return `IntervalDerivativeEvaluation<double>`; its error is mapped by the
finder rather than returned as `CriticalPointError` by the callback.

- [ ] **Step 2: Add finder capability RED tests**

Require a two-order bundle to construct a finder and lack the third proof at
compile time. Require a bundle containing only order 1 or orders 2 and 3 to be
rejected by a dependent `can_make_finder` concept. Require the scalar-function
factory to produce a finder whose partial cubic can use the order-3 proof. Now
that the transitional no-order factory is removed in this task, also add
`STATIC_REQUIRE_FALSE(can_generate_derivatives<>)` to the order-pack tests.

Run:

```bash
cmake --build out/build/unix-clang-debug-core \
  --target unit_tests_critical --parallel 1
```

Expected: the fixed callback-based `CriticalPointFinder` and special C3 bundle
cannot satisfy the new tests.

- [ ] **Step 3: Implement the pure error mapping**

Add an exhaustive constexpr mapping and use `transform_error` at the finder
boundary:

```cpp
[[nodiscard]] constexpr auto map_interval_derivative_error(
        IntervalDerivativeError error) -> CriticalPointError {
    switch (error) {
        case IntervalDerivativeError::DirectedRoundingFailure:
            return CriticalPointError::DirectedRoundingFailure;
        case IntervalDerivativeError::CallbackFailure:
        case IntervalDerivativeError::InvalidEnclosure:
        case IntervalDerivativeError::NonFiniteEnclosure:
            return CriticalPointError::CallbackFailure;
        case IntervalDerivativeError::ArithmeticInvariantFailure:
            return CriticalPointError::ArithmeticInvariantFailure;
    }
    return CriticalPointError::ArithmeticInvariantFailure;
}

template <std::size_t Order, interval_real T, typename Derivatives>
[[nodiscard]] auto evaluate_derivative(
        Derivatives const& derivatives,
        interval_t<T> const& domain) -> ContractorEvaluation<T> {
    return derivatives.template evaluate<Order>(domain).transform_error(
            map_interval_derivative_error);
}
```

Do not map errors through empty intervals or a boolean validity field.

- [ ] **Step 4: Replace callback fields with one bundle**

Refactor the finder to store:

```cpp
Derivatives derivatives_;
RootIsolationConfig<T> config_;
```

Create local order-1 and order-2 adapters for `isolate_roots` by invoking
`evaluate_derivative<1>` and `evaluate_derivative<2>`. All classification
evaluations use the same bundle. Remove `NoThirdDerivative`, the optional third
callback template parameter/member, all `take_*_derivative` operations, and
the separate callback constructors.

- [ ] **Step 5: Preserve independent classification evidence axes**

Keep the uncommitted evidence fields that record exact stationary first and
second derivatives, optional left/right third-derivative enclosures,
`ClassificationProofKind`, and an optional stationary-uniqueness domain.

The pure proof selector must apply this order:

```cpp
if (zero_region_conflict) {
    return no_proof;
}
if (strict_third_certificate) {
    return {ClassificationProofKind::StrictThirdDerivativeMonotonicity,
            classification_domain};
}
if (exact_stationary_point && minimum_direction != maximum_direction) {
    return {ClassificationProofKind::ExactStationaryMonotonicity,
            std::nullopt};
}
if (stationary_neighborhood_complete && complete_one_sided_proof) {
    return {ClassificationProofKind::CompleteStationaryNeighborhood,
            classification_domain};
}
return no_proof;
```

`ExactStationaryMonotonicity` certifies a local extremum but leaves uniqueness
unset. Exact root existence alone never enables a partial stationary
inflection.

- [ ] **Step 6: Enable order 3 only as a compile-time capability**

Within evidence construction:

```cpp
if constexpr (std::remove_cvref_t<Derivatives>::template supports<3>) {
    if (candidate.exact_point && candidate_is_strictly_interior) {
        left_third = evaluate_derivative<3>(derivatives_, left);
        right_third = evaluate_derivative<3>(derivatives_, right);
    }
}
```

The strict-third certificate is true only when all of these hold:

1. `x0` is an exact singleton strictly inside one connected nondegenerate
   classification domain;
2. `f'(x0)` and `f''(x0)` are exactly `[0,0]`;
3. `f'''` has the same strict positive sign on both complete closed sides, or
   the same strict negative sign on both complete closed sides;
4. all three orders carry the generated/shared provenance marker; and
5. no exact stationary zero region conflicts with the classification.

Record `StrictThirdDerivativeMonotonicity` and the full classification domain
as the derived stationary-uniqueness domain. Do not infer this proof from
representative samples.

- [ ] **Step 7: Complete positive and adversarial classification tests**

Retain and strengthen these cases:

- `x^4`: partial repeated stationary root remains a certified local minimum;
  its uniqueness evidence remains unset and its order-3 proof is absent.
- `x^3` with a `<1,2>` bundle: partial report remains `Undetermined`.
- Flat-near-root first/second callback fixture: distant strict samples remain
  `Undetermined`.
- `x^3` with `<1,2,3>` and `f'''=[6,6]`: partial report is a stationary
  inflection with a positive strict-third proof and uniqueness domain.
- `-x^3` with `<1,2,3>` and `f'''=[-6,-6]`: the symmetric negative proof is
  certified.
- `x^2+x^3`: exact `f''(0)` is nonzero, so the result is not a stationary
  inflection and carries no strict-third proof; do not require a stronger
  classification than the available interval evidence proves.
- `x^4` considered as an inflection candidate: `f'''=24x` lacks one common
  strict sign and cannot produce the strict-third proof.
- A candidate at the classification-domain endpoint and a callback pair with
  opposite third-derivative signs both remain uncertified.

For the generated cubic, use:

```cpp
auto finder = qsp_tools::critical_point::make_critical_point_finder<double>(
        []<typename Scalar>(Scalar const& x) -> Scalar {
            return Scalar{x * x * x};
        },
        config);
```

- [ ] **Step 8: Remove every fixed-order compatibility surface**

Delete these symbols and their comments:

```text
interval_dual
interval_dual_2nd
interval_dual_3rd
make_interval_derivatives(Func&&) without an order pack
make_interval_derivatives_through_third
SharedC3DerivativeBundle
make_shared_c3_derivative_bundle
is_shared_c3_derivative_bundle_v
NoThirdDerivative
```

The only finder construction paths after this step are a compile-time bundle
or a scalar function that generates `<1,2,3>` internally.

- [ ] **Step 9: Run focused finder gates GREEN**

Run:

```bash
cmake --build out/build/unix-clang-debug-core \
  --target unit_tests_critical --parallel 1
./out/build/unix-clang-debug-core/test/qsp_tools/unit_tests_critical \
  "[classification]" --reporter compact
./out/build/unix-clang-debug-core/test/qsp_tools/unit_tests_critical \
  "[interval_derivative]" --reporter compact
```

Expected: every classification and derivative-bundle case passes. Then run the
entire critical binary and require exit code zero.

- [ ] **Step 10: Verify the Remez scalar-function consumer**

Run:

```bash
cmake --build out/build/unix-clang-debug-core \
  --target unit_tests_remez --parallel 1
./out/build/unix-clang-debug-core/test/qsp_tools/unit_tests_remez \
  --reporter compact
```

Expected: the existing scalar-function call at `remez.hpp:191` compiles through
the generated `<1,2,3>` factory and the full Remez binary exits zero. Change
`remez.hpp` only if the new public contract exposes a genuine compiler or
failure-propagation defect.

- [ ] **Step 11: Commit the finder migration**

```bash
git add src/qsp_tools/utils/include/interval_derivative.hpp \
        src/qsp_tools/utils/include/critical_points/finder.hpp \
        test/qsp_tools/critical_finder_tests.cpp
git diff --cached --check
git commit -m "fix(qsp): certify critical points from derivative bundles"
```

If `remez.hpp` required a real migration edit, stage it in this commit and
record the reason in the implementation report.

---

### Task 4: Public-boundary verification and design closure

**Files:**

- Modify:
  `docs/history/implementation-plans/2026-08-10-compile-time-interval-derivative-bundles-design.md`
- Verify: all files changed by Tasks 1-3
- Preserve: `plan/qsvt_correctness_audit.md`, `CMakeUserPresets.json`

**Interfaces:**

- Consumes: the final bundle/finder API and every focused test from Tasks 1-3.
- Produces: a verified source break with no fixed-order surface and a design
  document marked implemented only after all required gates succeed.

- [ ] **Step 1: Prove the removed API is absent**

Run each search separately and expect exit code 1 with no matches:

```bash
rg -n "interval_dual|interval_dual_2nd|interval_dual_3rd" src test
rg -n "make_interval_derivatives_through_third" src test
rg -n "SharedC3DerivativeBundle|make_shared_c3_derivative_bundle" src test
rg -n "NoThirdDerivative" src test
```

Search the surviving calls and inspect each one:

```bash
rg -n "make_interval_derivatives|make_shared_interval_derivatives|evaluate<" \
  src/qsp_tools test/qsp_tools
```

Every derivative order must be explicit at compile time.

- [ ] **Step 2: Run full focused build and runtime gates**

Run:

```bash
cmake --build out/build/unix-clang-debug-core \
  --target unit_tests_critical unit_tests_remez unit_tests_qsp_solvers \
           public_header_checks \
  --parallel 1

./out/build/unix-clang-debug-core/test/qsp_tools/unit_tests_critical \
  --reporter compact
./out/build/unix-clang-debug-core/test/qsp_tools/unit_tests_remez \
  --reporter compact
./out/build/unix-clang-debug-core/test/qsp_tools/unit_tests_qsp_solvers \
  --reporter compact
```

Expected: all three binaries and `public_header_checks` exit zero. Record exact
case/assertion counts from this fresh run; do not reuse the pre-migration
counts.

- [ ] **Step 3: Verify protected files and diff hygiene**

Run:

```bash
shasum -a 256 plan/qsvt_correctness_audit.md CMakeUserPresets.json
git diff --check
git status --short
```

Require these exact protected hashes:

```text
d3830a8ec225f507b74026dc1f597edd85dd995a42493030891c4477201ea725  plan/qsvt_correctness_audit.md
cb710629b89912146a02944e73c39968174b01597af745741853596086b69b97  CMakeUserPresets.json
```

The audit must remain untracked and unstaged. No unrelated file may appear in
the scoped diff.

- [ ] **Step 4: Mark the approved design implemented**

After Steps 1-3 pass, change only the status line to:

```markdown
Status: implemented and verified
```

Run `git diff --check` again. This historical document is excluded from active
manual navigation, so no generated documentation artifact changes are needed.

- [ ] **Step 5: Request two-stage review**

Use `superpowers:requesting-code-review` for:

1. spec/API review: order-pack constraints, private construction, expected
   errors, absence of runtime order selection, and source-break completeness;
2. mathematical review: shared-C3 provenance, exact first/second witnesses,
   strict full-side third derivatives, interior connected domain, uniqueness
   evidence, and adversarial negative cases.

Address every Critical or Important finding with a fresh RED/GREEN cycle and
rerun Steps 1-3 afterward.

- [ ] **Step 6: Commit design closure**

```bash
git add docs/history/implementation-plans/2026-08-10-compile-time-interval-derivative-bundles-design.md
git diff --cached --check
git commit -m "docs(qsp): record verified derivative bundles"
```

Confirm afterward that the worktree contains only the protected untracked
audit before continuing to the next QSP correctness task.
