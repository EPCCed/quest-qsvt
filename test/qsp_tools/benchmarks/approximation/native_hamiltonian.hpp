#pragma once
#include <boost/math/policies/policy.hpp>
#include <boost/math/special_functions/bessel.hpp>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>
#include <new>
#include "native_contract.hpp"

namespace test::approximation_bench {
// Independent integer-order calls retain Boost's stable recurrence selection.
// Explicit binary64 arithmetic: no hidden promotion or precision retry.
using HamiltonianBesselPolicy = boost::math::policies::policy<
    boost::math::policies::promote_float<false>,
    boost::math::policies::promote_double<false>,
    boost::math::policies::max_series_iterations<100000>,
    boost::math::policies::underflow_error<boost::math::policies::throw_on_error>,
    boost::math::policies::denorm_error<boost::math::policies::throw_on_error>>;

[[nodiscard]] inline auto hamiltonian_construction(Request const& input)
    -> Construction {
  auto result = Construction{};
  result.target_evaluations = 0;
  auto const begin = std::chrono::steady_clock::now();
  auto finish = [&]() -> Construction {
    result.elapsed_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now()-begin).count();
    return std::move(result);
  };
  auto fail = [&](std::string code, std::optional<Resource> resource = {}) {
    result.failure = Failure{"approximation", std::move(code), 0, resource};
  };
  bool const cosine = input.target == "cosine" || input.target == "hamiltonian_cosine";
  bool const sine = input.target == "sine" || input.target == "hamiltonian_sine";
  auto const tau = input.target_parameters.effective_time;
  if (input.method != "jacobi_anger_fixed" || (!cosine && !sine) || input.physical_domain != std::array{-1.0,1.0} ||
      input.target_parameters.map_center != 0 || input.target_parameters.map_radius != 1 ||
      (cosine && input.parity != "even") || (sine && input.parity != "odd")) {
    fail("unsupported_request"); return finish();
  }
  if (!std::isfinite(tau) || input.degree < 0 || !std::isfinite(input.output_scale) ||
      !std::isfinite(input.normalization) || !(input.normalization > 0) ||
      !std::isfinite(input.strict_slack) || input.strict_slack < 0 || input.strict_slack >= 1 ||
      input.output_scale != (1-input.strict_slack)/input.normalization) {
    fail("invalid_request"); return finish();
  }
  auto const count = static_cast<std::size_t>(input.degree)+1;
  if (count > input.max_coefficients) {
    fail("resource_limit",Resource{"coefficients",count,input.max_coefficients}); return finish();
  }
  if (count > std::numeric_limits<std::size_t>::max()/sizeof(double)) {
    fail("resource_overflow"); return finish();
  }
  auto const bytes = count*sizeof(double);
  // Reservation units are special-function iterations, not measured FLOPs.
  // Each call admits two capped iterations plus the integer recurrence.
  auto const per_call = 200000U + 2*count;
  auto const calls = tau == 0 ? std::size_t{0} : (count+(cosine ? 1U : 0U))/2;
  if (calls > std::numeric_limits<std::size_t>::max()/per_call) {
    fail("resource_overflow"); return finish();
  }
  auto const work = calls*per_call;
  if (bytes > input.max_workspace_bytes) {
    fail("resource_limit",Resource{"bytes",bytes,input.max_workspace_bytes}); return finish();
  }
  if (work > input.max_work) {
    fail("resource_limit",Resource{"logical_work",work,input.max_work}); return finish();
  }
  result.charged_work = work;
  result.peak_workspace_bytes = bytes;
  result.output_owned_bytes = bytes;
  try {
    result.coefficients.assign(count,0.0);
    if (tau == 0) {
      if (cosine) result.coefficients[0] = input.output_scale;
      return finish();
    }
    for (std::size_t n = cosine ? 0U : 1U; n < count; n += 2) {
      auto const bessel = boost::math::cyl_bessel_j(static_cast<int>(n),std::abs(tau),HamiltonianBesselPolicy{});
      auto const sign = ((n/2)%2 == 0 ? 1.0 : -1.0) * (sine && tau < 0 ? -1.0 : 1.0);
      auto const value = input.output_scale * (n == 0 ? 1.0 : 2.0) * sign * bessel;
      // The library can return an underflowed zero before consulting policy.
      if (!std::isfinite(value) || bessel == 0 || value == 0 ||
          std::fpclassify(value) == FP_SUBNORMAL) {
        result.coefficients.clear(); fail("unresolved_coefficient_precision"); return finish();
      }
      result.coefficients[n] = value;
    }
  } catch (std::bad_alloc const&) {
    result.coefficients.clear(); fail("allocation_failure");
  } catch (std::exception const&) {
    result.coefficients.clear(); fail("coefficient_evaluation_failure");
  }
  return finish();
}
}  // namespace test::approximation_bench
