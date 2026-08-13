//
// Nonlinear Laurent Fourier Transform (NLFT) utilities for QSP/QSVT.
//
#pragma once
#include "config/eigen.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <expected>
#include <functional>
#include <limits>
#include <new>
#include <numbers>
#include <optional>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include <fmt/format.h>
#include <spdlog/spdlog.h>
#include <Eigen/Eigen>
#include <range/v3/to_container.hpp>
#include <range/v3/view/concat.hpp>
#include <unsupported/Eigen/FFT>

#include "detail/task_runtime.hpp"
#include "function_info.hpp"
#include "polynomial.hpp"
#include "qsp_utils_export.hpp"
#include "weiss.hpp"

namespace qsp_tools::nlft {

using polynomial::Basis;
using polynomial::Laurent;
using polynomial::Polynomial;
using polynomial::schwarz_transform;

/**
 * @file nlft.hpp
 * @brief Forward and inverse nonlinear Fourier transform between reflection
 *        coefficients and paired Laurent polynomials.
 *
 * This module provides a divide-and-conquer implementation of the forward and
 * inverse NLFT used to shuttle between a sequence of reflection coefficients
 * `gamma` and a pair of Laurent polynomials `(a, b)` satisfying the Weiss/
 * scattering relations used elsewhere in qsp_tools. The routines are
 * templated over complex scalar types and rely on polynomial operations
 * (addition, multiplication, conjugation, shifting, truncation) defined in the
 * polynomial utilities.
 *
 * High-level API:
 * - `forward_transform(gamma) -> (a(z), b(z))`
 * - `inverse_transform(a(z), b(z)) -> (gamma, xi_n(z), eta_n(z))`
 *
 * Numerics and domains:
 * - All polynomials here are Laurent series represented with explicit offsets.
 * - The inverse routine is written in terms of `a_star` (conjugate of `a`),
 *   while the public wrapper accepts `a` and performs conjugation internally.
 * - Errors from polynomial operations are translated to `NLFTError`.
 */

/**
 * @brief Error codes for NLFT operations.
 */
enum class NLFTError : std::uint8_t {
	InvalidInput,
	MultiplyFailed,
	SizeMismatch,
	FftDomain,
	ResourceLimit,
};

// ----------------------------
// Types
// ----------------------------

/**
 * @brief Forward transform output state holding Laurent polynomials a and b.
 *
 * @tparam Scalar Complex scalar type satisfying `complex_number`.
 */
template <complex_number Scalar>
struct ForwardState {
	Laurent<Scalar> a_poly;
	Laurent<Scalar> b_poly;
};

template <complex_number Scalar>
using ForwardResult = std::expected<ForwardState<Scalar>, NLFTError>;

/**
 * @brief Inverse transform output with reflection coefficients and auxiliaries.
 *
 * Produces the sequence `gamma` and the degree-n auxiliary polynomials
 * `xi_n(z)` and `eta_n(z)` required by the recursion.
 */
template <complex_number Scalar>
struct InverseState {
	// Combined output for one recursion
	std::vector<Scalar> gamma;  // length n
	Laurent<Scalar> xi;         // ξ_n(z), offset 0
	Laurent<Scalar> eta;        // η_n(z), offset 0
};

template <complex_number Scalar>
using InverseResult = std::expected<InverseState<Scalar>, NLFTError>;

// ----------------------------
// Helpers
// ----------------------------

namespace details {
constexpr auto task_coefficient_cutoff = 2048;
constexpr auto session_task_event = std::size_t{0};
constexpr auto forward_recursion_task_event = std::size_t{1};
constexpr auto forward_product_task_event = std::size_t{2};
constexpr auto inverse_input_product_task_event = std::size_t{3};
constexpr auto inverse_output_product_task_event = std::size_t{4};
constexpr auto solver_session_task_event = std::size_t{5};
constexpr auto solver_weiss_begin_task_event = std::size_t{6};
constexpr auto solver_weiss_end_task_event = std::size_t{7};

/** @cond INTERNAL */
enum class TaskTestEvent : std::uint8_t {
	Session = session_task_event,
	ForwardRecursion = forward_recursion_task_event,
	ForwardProduct = forward_product_task_event,
	InverseInputProduct = inverse_input_product_task_event,
	InverseOutputProduct = inverse_output_product_task_event,
	SolverSession = solver_session_task_event,
	SolverWeissBegin = solver_weiss_begin_task_event,
	SolverWeissEnd = solver_weiss_end_task_event,
};

enum class TaskTestFailure : std::uint8_t {
	None,
	BadAlloc,
	LengthError,
	InvalidInput,
};

using task_test_hook = TaskTestFailure (*)(TaskTestEvent, std::size_t) noexcept;
QSP_UTILS_EXPORT auto invoke_task_test_hook(TaskTestEvent event,
                                            std::size_t index) noexcept
		-> TaskTestFailure;
/** @endcond */

template <complex_number Scalar>
auto finite_scalar(Scalar const& value) -> bool {
	using std::isfinite;
	return isfinite(std::real(value)) && isfinite(std::imag(value));
}

/** Return 1/sqrt(1+|value|^2) without overflowing |value|. */
template <complex_number Scalar>
auto inverse_scattering_norm(Scalar const& value)
		-> std::optional<real_t<Scalar>> {
	using real_type = real_t<Scalar>;
	using std::abs;
	using std::isfinite;

	auto const real_magnitude = abs(std::real(value));
	auto const imaginary_magnitude = abs(std::imag(value));
	if (!isfinite(real_magnitude) || !isfinite(imaginary_magnitude)) {
		return std::nullopt;
	}
	auto const scale =
			std::max({real_type{1}, real_magnitude, imaginary_magnitude});
	auto const inverse_scale = real_type{1} / scale;
	auto const denominator = std::hypot(inverse_scale, real_magnitude / scale,
	                                    imaginary_magnitude / scale);
	auto const inverse_norm = inverse_scale / denominator;
	if (!isfinite(inverse_norm) || !(inverse_norm > real_type{0})) {
		return std::nullopt;
	}
	return inverse_norm;
}

template <complex_number Scalar>
auto finite_polynomial(Laurent<Scalar> const& poly) -> bool {
	return poly.coeffs_dense().allFinite();
}

template <complex_number Scalar>
auto finite_inverse_state(InverseState<Scalar> const& state) -> bool {
	return std::ranges::all_of(state.gamma, finite_scalar<Scalar>) &&
	       finite_polynomial(state.xi) && finite_polynomial(state.eta);
}

inline auto support_end_fits(int offset, int degree) -> bool {
	return degree >= 0 && offset <= std::numeric_limits<int>::max() - degree;
}

/**
 * @brief Map polynomial-layer errors to NLFT error codes (and log).
 */
inline auto map_error(polynomial::PolynomialError const& err) noexcept
		-> NLFTError {
	switch (err) {
		case polynomial::PolynomialError::InvalidArgument:
		case polynomial::PolynomialError::InvalidBasisParameters:
		case polynomial::PolynomialError::IncompatibleBasisParameters:
		case polynomial::PolynomialError::ExponentRangeOverflow:
			return NLFTError::InvalidInput;
		case polynomial::PolynomialError::SizeMismatch:
			return NLFTError::SizeMismatch;
		case polynomial::PolynomialError::UnsupportedBasisConversion:
		case polynomial::PolynomialError::NotLaurent:
			return NLFTError::FftDomain;
		case polynomial::PolynomialError::ResourceOverflow:
		case polynomial::PolynomialError::AllocationFailure:
			return NLFTError::ResourceLimit;
	}
	return NLFTError::MultiplyFailed;
}

inline auto promote_error(polynomial::PolynomialError const& err) -> NLFTError {
	spdlog::error("Polynomial multiply() failed\n{}", err);
	return map_error(err);
}

template <typename Result>
[[nodiscard]] auto task_resource_error() noexcept ->
		typename Result::error_type {
	using error_type = typename Result::error_type;
	if constexpr (std::is_same_v<error_type, NLFTError>) {
		return NLFTError::ResourceLimit;
	} else {
		static_assert(std::is_same_v<error_type, polynomial::PolynomialError>);
		return polynomial::PolynomialError::AllocationFailure;
	}
}

template <typename Result>
[[nodiscard]] auto task_invalid_error() noexcept ->
		typename Result::error_type {
	using error_type = typename Result::error_type;
	if constexpr (std::is_same_v<error_type, NLFTError>) {
		return NLFTError::InvalidInput;
	} else {
		static_assert(std::is_same_v<error_type, polynomial::PolynomialError>);
		return polynomial::PolynomialError::InvalidArgument;
	}
}

template <typename Result, typename Operation>
auto capture_task_result(Result& slot,
                         std::size_t event,
                         std::size_t index,
                         Operation&& operation) noexcept -> void {
	try {
		switch (invoke_task_test_hook(static_cast<TaskTestEvent>(event), index)) {
			case TaskTestFailure::None:
				break;
			case TaskTestFailure::BadAlloc:
				throw std::bad_alloc{};
			case TaskTestFailure::LengthError:
				throw std::length_error{"injected NLFT task length error"};
			case TaskTestFailure::InvalidInput:
				slot = std::unexpected(task_invalid_error<Result>());
				return;
		}
		slot = std::invoke(std::forward<Operation>(operation));
	} catch (std::bad_alloc const&) {
		slot = std::unexpected(task_resource_error<Result>());
	} catch (std::length_error const&) {
		slot = std::unexpected(task_resource_error<Result>());
	}
}

inline auto observe_task_event(TaskTestEvent event) noexcept -> void {
	static_cast<void>(invoke_task_test_hook(event, 0));
}

inline auto observe_session() noexcept -> void {
	observe_task_event(static_cast<TaskTestEvent>(session_task_event));
}

inline auto observe_solver_session() noexcept -> void {
	observe_task_event(static_cast<TaskTestEvent>(solver_session_task_event));
}

inline auto observe_solver_weiss_begin() noexcept -> void {
	observe_task_event(static_cast<TaskTestEvent>(solver_weiss_begin_task_event));
}

inline auto observe_solver_weiss_end() noexcept -> void {
	observe_task_event(static_cast<TaskTestEvent>(solver_weiss_end_task_event));
}

inline auto log_forward_subtree_failure(NLFTError error) -> void {
	spdlog::error("Forward NLFT task subtree failed after join with error {}",
	              static_cast<int>(error));
}

/** Return the first typed failure, preserving deterministic left-to-right
 * order. */
template <typename FirstResult, typename SecondResult>
[[nodiscard]] auto first_failure(FirstResult const& first,
                                 SecondResult const& second)
		-> std::optional<NLFTError> {
	static_assert(std::is_same_v<typename FirstResult::error_type, NLFTError> &&
	              std::is_same_v<typename SecondResult::error_type, NLFTError>);
	if (!first) {
		return first.error();
	}
	if (!second) {
		return second.error();
	}
	return std::nullopt;
}

/** Translate allocation exceptions at an expected-returning public boundary. */
template <typename Operation>
[[nodiscard]] auto translate_resource_exceptions(Operation&& operation)
		-> decltype(std::forward<Operation>(operation)()) {
	using result_type = decltype(std::forward<Operation>(operation)());
	static_assert(std::is_same_v<typename result_type::error_type, NLFTError>);
	try {
		return std::forward<Operation>(operation)();
	} catch (std::bad_alloc const&) {
		return std::unexpected(NLFTError::ResourceLimit);
	} catch (std::length_error const&) {
		return std::unexpected(NLFTError::ResourceLimit);
	}
}

/**
 * @brief Combine two `expected` values with a binary operation if both are ok.
 */
template <class T, class E, class F>
auto lift2(std::expected<T, E> x, std::expected<T, E> y, F&& combine)
		-> std::expected<T, E> {
	return std::move(x).and_then(
			[rhs = std::move(y),
	     operation = std::forward<F>(combine)](T lhs) mutable {
				return std::move(rhs).and_then([&lhs, &operation](T rhs_value) mutable {
					return std::invoke(operation, std::move(lhs), std::move(rhs_value));
				});
			});
}

// -----------------------------------------
// Core recursion: Algorithm 1 (inverse NLFT)
// Input: a_star, b  (both Laurent, offset=0), length n = size()
// Output: gamma (length n), and ξ_n, η_n polynomials (offset=0).
// -----------------------------------------
/**
 * @brief Inverse NLFT divide-and-conquer recursion (internal).
 *
 * Implements the inverse transform from the paired Laurent polynomials
 * `(a_star, b)` to reflection coefficients `gamma`, returning also the
 * auxiliary polynomials `(xi_n, eta_n)` used by the recurrence. The base case
 * `n=1` extracts a single reflection coefficient; larger n are split at
 * `m=ceil(n/2)` and solved recursively (up then down), combining via polynomial
 * products and `sharp()/conjugate()` operations.
 *
 * @tparam Scalar Complex scalar type.
 * @param a_star Conjugate of a(z) with offset 0, length n.
 * @param b      b(z) with offset 0, length n.
 * @return InverseResult containing {gamma, xi_n, eta_n} or an error code.
 */
template <typename Scalar>
auto inverse_transform_impl(Laurent<Scalar> const& a_star,
                            Laurent<Scalar> const& b,
                            bool tasking_enabled = true)
		-> InverseResult<Scalar> {
	namespace views = ranges::views;
	using real_type = real_t<Scalar>;
	int const n = a_star.size();

	if (n == 0) {
		return InverseState{.gamma = {},
		                    .xi = Laurent<Scalar>({}),
		                    .eta = Laurent<Scalar>({Scalar{1}})};
	}

	// Base case: n=1 (Algorithm 1, Step 1)
	if (n == 1) {
		Scalar a00 = a_star.at(0);
		Scalar b00 = b.at(0);
		if (a00 == Scalar{}) {
			spdlog::error("NLIFFT: a*[0] is zero");
			return std::unexpected(NLFTError::InvalidInput);
		}

		Scalar F0 = b00 / a00;
		if (!finite_scalar(F0)) {
			return std::unexpected(NLFTError::InvalidInput);
		}
		auto const inverse_norm = inverse_scattering_norm(F0);
		if (!inverse_norm) {
			return std::unexpected(NLFTError::InvalidInput);
		}

		return InverseState{
				.gamma = {{F0}},
				.xi = Laurent<Scalar>({F0 * *inverse_norm}),
				.eta = Laurent<Scalar>({Scalar{*inverse_norm, real_type{0}}})};
	}

	int const m = (n % 2) ? n / 2 + 1 : n / 2;  // ceil(n/2)
	if (tasking_enabled && n > task_coefficient_cutoff) {
		auto up_result = inverse_transform_impl(
				a_star.truncate(0, m - 1), b.truncate(0, m - 1), tasking_enabled);
		if (!up_result) {
			return std::unexpected(up_result.error());
		}
		auto& [F_up, xi_m, eta_m] = up_result.value();
		using ProductResult = decltype(eta_m * b);
		auto input_products = std::array<ProductResult, 4>{
				std::unexpected(polynomial::PolynomialError::AllocationFailure),
				std::unexpected(polynomial::PolynomialError::AllocationFailure),
				std::unexpected(polynomial::PolynomialError::AllocationFailure),
				std::unexpected(polynomial::PolynomialError::AllocationFailure)};
		auto multiply_inputs = [&](std::size_t begin, std::size_t end) noexcept {
			for (auto index = begin; index < end; ++index) {
				capture_task_result(input_products[index],
				                    inverse_input_product_task_event, index,
				                    [&]() -> ProductResult {
															switch (index) {
																case 0:
																	return eta_m.conjugate() * a_star;
																case 1:
																	return xi_m.conjugate() * b;
																case 2:
																	return eta_m * b;
																default:
																	return xi_m * a_star;
															}
														});
			}
		};
		qsp_tools::detail::task_runtime::for_each_block(4, 1, multiply_inputs);

		for (auto const index : {std::size_t{0}, std::size_t{1}}) {
			if (!input_products[index]) {
				return std::unexpected(promote_error(input_products[index].error()));
			}
		}
		auto am_star_result = (std::move(input_products[0].value()) +
		                       std::move(input_products[1].value()))
		                          .transform_error(promote_error);
		if (!am_star_result) {
			return std::unexpected(am_star_result.error());
		}

		for (auto const index : {std::size_t{2}, std::size_t{3}}) {
			if (!input_products[index]) {
				return std::unexpected(promote_error(input_products[index].error()));
			}
		}
		auto bm_result = (std::move(input_products[2].value()) -
		                  std::move(input_products[3].value()))
		                     .transform_error(promote_error);
		if (!bm_result) {
			return std::unexpected(bm_result.error());
		}
		auto& bm = bm_result.value();
		if (!bm.try_shift(-m)) {
			return std::unexpected(NLFTError::InvalidInput);
		}

		auto down_result =
				inverse_transform_impl(am_star_result->truncate(0, n - m - 1),
		                           bm.truncate(0, n - m - 1), tasking_enabled);
		if (!down_result) {
			return std::unexpected(down_result.error());
		}
		auto& [F_down, xi_mn, eta_mn] = down_result.value();
		auto output_products = std::array<ProductResult, 4>{
				std::unexpected(polynomial::PolynomialError::AllocationFailure),
				std::unexpected(polynomial::PolynomialError::AllocationFailure),
				std::unexpected(polynomial::PolynomialError::AllocationFailure),
				std::unexpected(polynomial::PolynomialError::AllocationFailure)};
		auto multiply_outputs = [&](std::size_t begin, std::size_t end) noexcept {
			for (auto index = begin; index < end; ++index) {
				capture_task_result(output_products[index],
				                    inverse_output_product_task_event, index,
				                    [&]() -> ProductResult {
															switch (index) {
																case 0:
																	return eta_m.sharp() * xi_mn;
																case 1:
																	return xi_m * eta_mn;
																case 2:
																	return eta_m * eta_mn;
																default:
																	return xi_m.sharp() * xi_mn;
															}
														});
			}
		};
		qsp_tools::detail::task_runtime::for_each_block(4, 1, multiply_outputs);

		for (auto const index : {std::size_t{0}, std::size_t{1}}) {
			if (!output_products[index]) {
				return std::unexpected(promote_error(output_products[index].error()));
			}
		}
		auto xi_result = (std::move(output_products[0].value()) +
		                  std::move(output_products[1].value()))
		                     .transform_error(promote_error);
		if (!xi_result) {
			return std::unexpected(xi_result.error());
		}

		for (auto const index : {std::size_t{2}, std::size_t{3}}) {
			if (!output_products[index]) {
				return std::unexpected(promote_error(output_products[index].error()));
			}
		}
		auto eta_result = (std::move(output_products[2].value()) -
		                   std::move(output_products[3].value()))
		                      .transform_error(promote_error);
		if (!eta_result) {
			return std::unexpected(eta_result.error());
		}

		return InverseState{
				.gamma = views::concat(F_up, F_down) | ranges::to_vector,
				.xi = std::move(xi_result.value()),
				.eta = std::move(eta_result.value())};
	}

	return inverse_transform_impl(a_star.truncate(0, m - 1), b.truncate(0, m - 1),
	                              tasking_enabled)
	    .and_then([&a_star, &b, m, n,
	               tasking_enabled](auto&& up_res) -> InverseResult<Scalar> {
				auto& [F_up, xi_m, eta_m] = up_res;
				auto am_star_res =
						lift2((eta_m.conjugate() * a_star).transform_error(promote_error),
		              (xi_m.conjugate() * b).transform_error(promote_error),
		              [](auto&& t3, auto&& t4) {
										return (t3 + t4).transform_error(promote_error);
									});
				if (!am_star_res) {
					return std::unexpected(am_star_res.error());
				}
				auto& am_star = am_star_res.value();

				auto bm_res = lift2((eta_m * b).transform_error(promote_error),
		                        (xi_m * a_star).transform_error(promote_error),
		                        [](auto&& t3, auto&& t4) {
															return (t3 - t4).transform_error(promote_error);
														});
				if (!bm_res) {
					return std::unexpected(bm_res.error());
				}
				auto& bm = bm_res.value();

				if (!bm.try_shift(-m)) {
					return std::unexpected(NLFTError::InvalidInput);
				}

				return inverse_transform_impl(am_star.truncate(0, n - m - 1),
		                                  bm.truncate(0, n - m - 1),
		                                  tasking_enabled)
		        .and_then([&eta_m, &xi_m,
		                   F_up](auto&& down_res) -> InverseResult<Scalar> {
							auto& [F_down, xi_mn, eta_mn] = down_res;
							auto xi_n_res =
									lift2((eta_m.sharp() * xi_mn).transform_error(promote_error),
			                  (xi_m * eta_mn).transform_error(promote_error),
			                  [](auto&& t3, auto&& t4) {
													return (t3 + t4).transform_error(promote_error);
												});
							if (!xi_n_res) {
								return std::unexpected(xi_n_res.error());
							}
							auto& xi_n = xi_n_res.value();

							auto eta_n_res =
									lift2((eta_m * eta_mn).transform_error(promote_error),
			                  (xi_m.sharp() * xi_mn).transform_error(promote_error),
			                  [](auto&& t3, auto&& t4) {
													return (t3 - t4).transform_error(promote_error);
												});
							if (!eta_n_res) {
								return std::unexpected(eta_n_res.error());
							}
							auto& eta_n = eta_n_res.value();

							return InverseState{
									.gamma = views::concat(F_up, F_down) | ranges::to_vector,
									.xi = std::move(xi_n),
									.eta = std::move(eta_n)};
						});
			});
}

// -----------------------------------------
/**
 * @brief Forward NLFT recursion producing paired Laurent polynomials.
 *
 * Given a contiguous slice of reflection coefficients `gamma[inf:sup)`,
 * returns the pair `(a, b)` corresponding to that segment using a balanced
 * recursion with polynomial products and conjugations.
 *
 * @tparam Scalar Complex scalar type.
 * @param gamma  Full sequence of reflection coefficients.
 * @param inf    Start index (inclusive) into `gamma`.
 * @param sup    End index (exclusive) into `gamma`.
 * @return ForwardResult with `(a, b)` or an error code.
 */
template <complex_number Scalar>
auto forward_transform_impl(std::vector<Scalar> const& gamma,
                            int inf,
                            int sup,
                            bool inside_task = false,
                            bool tasking_enabled = true)
		-> ForwardResult<Scalar> {
	if (sup - inf <= 0) {
		return ForwardState{
				.a_poly = Laurent<Scalar>({{1.0, 0.0}}),
				.b_poly = Laurent<Scalar>({{0.0, 0.0}}),
		};
	}
	if (sup - inf <= 1) {
		using real_type = real_t<Scalar>;
		auto const F = gamma[static_cast<std::size_t>(inf)];
		auto const inverse_norm = inverse_scattering_norm(F);
		if (!inverse_norm) {
			return std::unexpected(NLFTError::InvalidInput);
		}
		return ForwardState{
				.a_poly = Laurent<Scalar>({Scalar{*inverse_norm, real_type{0}}}),
				.b_poly = Laurent<Scalar>({F * *inverse_norm}, inf)};
	}

	int const mid = inf + (sup - inf) / 2;
	if (tasking_enabled && sup - inf > task_coefficient_cutoff) {
		auto recursion_results = std::array<ForwardResult<Scalar>, 2>{
				std::unexpected(NLFTError::ResourceLimit),
				std::unexpected(NLFTError::ResourceLimit)};
		auto recursion = [&](std::size_t index) noexcept {
			capture_task_result(
					recursion_results[index], forward_recursion_task_event, index, [&] {
						return index == 0 ? forward_transform_impl(gamma, inf, mid, true,
				                                               tasking_enabled)
				                      : forward_transform_impl(gamma, mid, sup, true,
				                                               tasking_enabled);
					});
		};
		qsp_tools::detail::task_runtime::run_pair(recursion);
		if (auto const failure =
		        first_failure(recursion_results[0], recursion_results[1]);
		    failure) {
			if (!inside_task) {
				log_forward_subtree_failure(*failure);
			}
			return std::unexpected(*failure);
		}

		auto& [a1, b1] = recursion_results[0].value();
		auto& [a2, b2] = recursion_results[1].value();
		using ProductResult = decltype(a1 * a2);
		auto products = std::array<ProductResult, 4>{
				std::unexpected(polynomial::PolynomialError::AllocationFailure),
				std::unexpected(polynomial::PolynomialError::AllocationFailure),
				std::unexpected(polynomial::PolynomialError::AllocationFailure),
				std::unexpected(polynomial::PolynomialError::AllocationFailure)};
		auto multiply = [&](std::size_t begin, std::size_t end) noexcept {
			for (auto index = begin; index < end; ++index) {
				capture_task_result(products[index], forward_product_task_event, index,
				                    [&]() -> ProductResult {
															switch (index) {
																case 0:
																	return a1 * a2;
																case 1:
																	return b1 * b2.conjugate();
																case 2:
																	return a1 * b2;
																default:
																	return b1 * a2.conjugate();
															}
														});
			}
		};
		qsp_tools::detail::task_runtime::for_each_block(4, 1, multiply);
		for (auto const& product : products) {
			if (!product) {
				return std::unexpected(inside_task ? map_error(product.error())
				                                   : promote_error(product.error()));
			}
		}
		auto map_product_error = [inside_task](auto const& error) {
			return inside_task ? map_error(error) : promote_error(error);
		};

		auto a_poly_res =
				(std::move(products[0].value()) - std::move(products[1].value()))
						.transform_error(map_product_error);
		if (!a_poly_res) {
			return std::unexpected(a_poly_res.error());
		}
		auto b_poly_res =
				(std::move(products[2].value()) + std::move(products[3].value()))
						.transform_error(map_product_error);
		if (!b_poly_res) {
			return std::unexpected(b_poly_res.error());
		}
		return ForwardState{.a_poly = std::move(a_poly_res.value()),
		                    .b_poly = std::move(b_poly_res.value())};
	}

	auto up_res =
			forward_transform_impl(gamma, inf, mid, inside_task, tasking_enabled);
	auto down_res =
			forward_transform_impl(gamma, mid, sup, inside_task, tasking_enabled);
	if (auto const failure = first_failure(up_res, down_res); failure) {
		return std::unexpected(*failure);
	}
	auto& [a1, b1] = up_res.value();
	auto& [a2, b2] = down_res.value();
	auto map_product_error = [inside_task](auto const& error) {
		return inside_task ? map_error(error) : promote_error(error);
	};

	auto a_poly_res =
			lift2((a1 * a2).transform_error(map_product_error),
	          (b1 * b2.conjugate()).transform_error(map_product_error),
	          [&map_product_error](auto&& t3, auto&& t4) {
							return (t3 - t4).transform_error(map_product_error);
						});
	auto b_poly_res =
			lift2((a1 * b2).transform_error(map_product_error),
	          (b1 * a2.conjugate()).transform_error(map_product_error),
	          [&map_product_error](auto&& t3, auto&& t4) {
							return (t3 + t4).transform_error(map_product_error);
						});
	if (auto const failure = first_failure(a_poly_res, b_poly_res); failure) {
		return std::unexpected(*failure);
	}

	return ForwardState{.a_poly = a_poly_res.value(),
	                    .b_poly = b_poly_res.value()};
}

}  // namespace details

/**
 * @brief Inverse NLFT: recover reflection coefficients and auxiliaries.
 *
 * Validates the exact support shape emitted by `forward_transform`, removes
 * the output-only delay from `b`, and calls the internal recursion with
 * `a.conjugate()`. On success, returns the complete `gamma` sequence along with
 * `(xi_n, eta_n)`.
 *
 * @tparam Scalar Complex scalar type.
 * @param a Laurent polynomial a(z), with degree-n support `[-n, 0]`.
 * @param b Laurent polynomial b(z), with equally sized delayed support
 *          `[offset, offset + n]` representable by `int`.
 * @return InverseResult with `{gamma, xi_n, eta_n}` or an error.
 */
template <typename Scalar>
auto inverse_transform(Laurent<Scalar> const& a, Laurent<Scalar> const& b)
		-> InverseResult<Scalar> {
	auto result =
			InverseResult<Scalar>{std::unexpected(NLFTError::ResourceLimit)};
	auto session = [&]() noexcept {
		details::observe_session();
		result =
				details::translate_resource_exceptions([&]() -> InverseResult<Scalar> {
					if (a.size() != b.size()) {
						spdlog::error("Inverse NLTF: size mismatch a={} vs b={}.", a.size(),
				                  b.size());
						return std::unexpected(NLFTError::SizeMismatch);
					}
					if (a.size() <= 0 || !details::finite_polynomial(a) ||
			        !details::finite_polynomial(b)) {
						return std::unexpected(NLFTError::InvalidInput);
					}

					int const degree = a.size() - 1;
					if (a.offset() != -degree ||
			        !details::support_end_fits(b.offset(), degree)) {
						return std::unexpected(NLFTError::InvalidInput);
					}

					Laurent<Scalar> canonical_b{b.coeffs_dense(), 0, b.params()};
					auto result =
							details::inverse_transform_impl(a.conjugate(), canonical_b);
					if (result && !details::finite_inverse_state(*result)) {
						return std::unexpected(NLFTError::InvalidInput);
					}
					return result;
				});
	};
	qsp_tools::detail::task_runtime::run_session(session);
	return result;
}

/**
 * @brief Forward NLFT: construct (a, b) from reflection coefficients.
 *
 * Applies the recursive constructor to `gamma[0:size)` and truncates the
 * resulting Laurent polynomials to the canonical degree range. `offset` is an
 * output-only support delay applied once to `b`; it never indexes `gamma`.
 *
 * @tparam Scalar Complex scalar type.
 * @param gamma  Reflection coefficients (length n+1 for degree n output).
 * @param offset Optional output support delay for b(z).
 * @return ForwardResult with `{a(z), b(z)}` or an error.
 */
template <typename Scalar>
auto forward_transform(std::vector<Scalar> const& gamma, int offset = 0)
		-> ForwardResult<Scalar> {
	auto result =
			ForwardResult<Scalar>{std::unexpected(NLFTError::ResourceLimit)};
	auto session = [&]() noexcept {
		details::observe_session();
		result =
				details::translate_resource_exceptions([&]() -> ForwardResult<Scalar> {
					if (gamma.empty() ||
			        gamma.size() >
			            static_cast<std::size_t>(std::numeric_limits<int>::max()) ||
			        !std::ranges::all_of(gamma, details::finite_scalar<Scalar>)) {
						return std::unexpected(NLFTError::InvalidInput);
					}

					int const count = static_cast<int>(gamma.size());
					int const n = count - 1;
					if (!details::support_end_fits(offset, n)) {
						return std::unexpected(NLFTError::InvalidInput);
					}

					auto res = details::forward_transform_impl(gamma, 0, count);
					if (!res) {
						return std::unexpected(res.error());
					}
					auto& val = res.value();

					auto& [a, b] = val;
					auto a_out = a.truncate(-n, 0);
					auto canonical_b = b.truncate(0, n);
					auto b_out = Laurent<Scalar>{canonical_b.coeffs_dense(), offset,
			                                 canonical_b.params()};
					if (!details::finite_polynomial(a_out) ||
			        !details::finite_polynomial(b_out)) {
						return std::unexpected(NLFTError::InvalidInput);
					}

					return ForwardState<Scalar>{.a_poly = std::move(a_out),
			                                .b_poly = std::move(b_out)};
				});
	};
	qsp_tools::detail::task_runtime::run_session(session);
	return result;
}

}  // namespace qsp_tools::nlft
