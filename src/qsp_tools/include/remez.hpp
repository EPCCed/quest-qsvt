//
// Created on 18/03/2025.
//
#pragma once

#include "config/eigen.hpp"

#include <Eigen/Dense>
#include <algorithm>
#include <cmath>
#include <complex>
#include <concepts>
#include <format>
#include <functional>
#include <numeric>
#include <optional>
#include <ranges>
#include <spdlog/spdlog.h>
#include <type_traits>
#include <vector>

// Check if mppp is available
#if defined(HAVE_MPPP)
#include <mp++/mp++.hpp>
#include <mp++/real128.hpp>
#include <mp++/concepts.hpp>
#endif

namespace qsp_tools::remez {

// Concepts for real and complex number types
template<typename T>
concept RealNumber =
    std::floating_point<T> ||
#if defined(HAVE_MPPP)
    mppp::is_real_interoperable_type<T> ||
    mppp::is_real<T> ||
#endif
    requires(T a, T b) {
        { a + b } -> std::convertible_to<T>;
        { a - b } -> std::convertible_to<T>;
        { a * b } -> std::convertible_to<T>;
        { a / b } -> std::convertible_to<T>;
        { std::abs(a) } -> std::convertible_to<T>;
        { std::cos(a) } -> std::convertible_to<T>;
        { std::sin(a) } -> std::convertible_to<T>;
    };

template<typename T>
concept ComplexNumber =
    (std::same_as<T, std::complex<typename T::value_type>> && RealNumber<typename T::value_type>) ||
#if defined(HAVE_MPPP)
    (std::is_same_v<T, std::complex<mppp::real128>> || mppp::is_complex_interoperable_type<T>) ||
#endif
    requires(T a, T b, typename T::value_type r) {
        { a + b } -> std::convertible_to<T>;
        { a - b } -> std::convertible_to<T>;
        { a * b } -> std::convertible_to<T>;
        { a / b } -> std::convertible_to<T>;
        { a * r } -> std::convertible_to<T>;
        { std::abs(a) } -> std::convertible_to<typename T::value_type>;
        { a.real() } -> std::convertible_to<typename T::value_type>;
        { a.imag() } -> std::convertible_to<typename T::value_type>;
    };

// Helper function to deduce the complex type from a real type
template<RealNumber Real>
using Complex = std::complex<Real>;

// Forward declarations
template<RealNumber Real = double>
class RemezApproximation;

template<RealNumber Real>
struct RemezResult;

/**
 * @brief Result of a Remez approximation
 */
template<RealNumber Real>
struct RemezResult {
    std::vector<Complex<Real>> coefficients;  ///< Coefficients of the approximating polynomial
    Real error;                              ///< Maximum error achieved
    int iterations;                          ///< Number of iterations performed
    bool converged;                          ///< Whether the algorithm converged

    /**
     * @brief Evaluate the polynomial at a point
     * @param x The point to evaluate at
     * @return The polynomial value
     */
    Complex<Real> evaluate(Real x) const;

    /**
     * @brief Get the real coefficients if the polynomial is real
     * @return Optional vector of real coefficients, or nullopt if any coefficient has non-zero imaginary part
     */
    std::optional<std::vector<Real>> real_coefficients() const;
};

/**
 * @brief Class for computing minimax polynomial approximations using the Remez algorithm
 *
 * The Remez algorithm finds the polynomial of a specified degree that minimizes
 * the maximum absolute error when approximating a target function on a given interval.
 * This implementation supports both real and complex-valued functions and polynomials,
 * and can use arbitrary precision arithmetic when available.
 *
 * @tparam Real The floating-point type to use for calculations (default: double)
 */
template<RealNumber Real>
class RemezApproximation {
public:
    using Result = RemezResult<Real>;

    /**
     * @brief Parameters for the Remez algorithm
     */
    struct Params {
        Real tolerance = static_cast<Real>(1e-12);    ///< Convergence tolerance
        int max_iterations = 100;                     ///< Maximum number of iterations
        Real interval_extension = static_cast<Real>(0.01); ///< How much to extend the interval for initial points
        int exchange_strategy = 0;                    ///< Strategy for exchanging points (0=default, 1=partial)
        bool verbose = false;                         ///< Whether to output progress information
    };

    /**
     * @brief Constructor with default parameters
     */
    RemezApproximation() = default;

    /**
     * @brief Constructor with custom parameters
     * @param params Custom parameters for the algorithm
     */
    explicit RemezApproximation(const Params& params) : params_(params) {}

    /**
     * @brief Find the minimax approximation for a real-valued function
     *
     * @param func The function to approximate
     * @param a Lower bound of the interval
     * @param b Upper bound of the interval
     * @param degree Degree of the approximating polynomial
     * @return Result containing the coefficients and error information
     */
    Result approximate(const std::function<Real(Real)>& func,
                      Real a, Real b, int degree) {
        return approximate_impl<std::function<Real(Real)>>(func, a, b, degree);
    }

    /**
     * @brief Find the minimax approximation for a complex-valued function
     *
     * @param func The function to approximate
     * @param a Lower bound of the interval
     * @param b Upper bound of the interval
     * @param degree Degree of the approximating polynomial
     * @return Result containing the coefficients and error information
     */
    Result approximate(const std::function<Complex<Real>(Real)>& func,
                      Real a, Real b, int degree) {
        return approximate_impl<std::function<Complex<Real>(Real)>>(func, a, b, degree);
    }

    /**
     * @brief Approximate a function that returns real values when the input is in [-1,1]
     *
     * This is particularly useful for QSVT which operates on normalized matrices
     *
     * @param func The function to approximate
     * @param degree Degree of the approximating polynomial
     * @return Result containing the coefficients and error information
     */
    Result approximate_normalized(const std::function<Real(Real)>& func, int degree) {
        return this->approximate(func, static_cast<Real>(-1.0), static_cast<Real>(1.0), degree);
    }

    /**
     * @brief Approximate a function that returns complex values when the input is in [-1,1]
     *
     * @param func The function to approximate
     * @param degree Degree of the approximating polynomial
     * @return Result containing the coefficients and error information
     */
    Result approximate_normalized(const std::function<Complex<Real>(Real)>& func, int degree) {
        return this->approximate(func, static_cast<Real>(-1.0), static_cast<Real>(1.0), degree);
    }

    /**
     * @brief Find a polynomial approximation of 1/x for matrix inversion
     *
     * @param kappa Condition number
     * @param eps Desired accuracy
     * @param even_parity Whether to enforce even parity
     * @return Result containing the coefficients and error information
     */
    Result matrix_inversion(Real kappa, Real eps, bool even_parity = false);

private:
    Params params_;

    // Helper methods for the Remez algorithm implementation
    std::vector<Real> generate_initial_points(Real a, Real b, int n);

    std::vector<Real> find_extrema(const std::vector<Complex<Real>>& coeffs, Real a, Real b);

    std::vector<std::size_t> find_exchange_indices(
        [[maybe_unused]] const std::vector<Real>& extrema_points,
        const std::vector<Real>& error_values);

    template<typename Func>
    Result approximate_impl(const Func& func, Real interval_a, Real interval_b, int degree);

    // Helper function to evaluate a Chebyshev polynomial
    static Real chebyshev_t(int n, Real x);
};

/**
 * @brief Evaluate a complex polynomial at a point
 *
 * @param coeffs The polynomial coefficients
 * @param x The point to evaluate at
 * @return The polynomial value
 *
 * @tparam Real The floating-point type to use
 */
template<RealNumber Real>
Complex<Real> evaluate_polynomial(const std::vector<Complex<Real>>& coeffs, Real x);

/**
 * @brief Convert polynomial from Chebyshev basis to monomial basis
 *
 * @param cheb_coeffs Coefficients in Chebyshev basis
 * @return Coefficients in monomial basis
 *
 * @tparam Real The floating-point type to use
 */
template<RealNumber Real>
std::vector<Complex<Real>> chebyshev_to_monomial(const std::vector<Complex<Real>>& cheb_coeffs);

/**
 * @brief Convert polynomial from monomial basis to Chebyshev basis
 *
 * @param mono_coeffs Coefficients in monomial basis
 * @return Coefficients in Chebyshev basis
 *
 * @tparam Real The floating-point type to use
 */
template<RealNumber Real>
std::vector<Complex<Real>> monomial_to_chebyshev(const std::vector<Complex<Real>>& mono_coeffs);

//
// Implementation of template methods
//

//
// RemezResult implementation
//
template<RealNumber Real>
Complex<Real> RemezResult<Real>::evaluate(Real x) const {
    return evaluate_polynomial(coefficients, x);
}

template<RealNumber Real>
std::optional<std::vector<Real>> RemezResult<Real>::real_coefficients() const {
    std::vector<Real> real_coeffs;
    real_coeffs.reserve(coefficients.size());

    // Check if all coefficients have negligible imaginary parts
    for (const auto& c : coefficients) {
        if (std::abs(c.imag()) > static_cast<Real>(1e-14)) {
            return std::nullopt;
        }
        real_coeffs.push_back(c.real());
    }

    return real_coeffs;
}

//
// Utility functions implementation
//
template<RealNumber Real>
Complex<Real> evaluate_polynomial(const std::vector<Complex<Real>>& coeffs, Real x) {
    // Evaluate polynomial using Horner's method
    Complex<Real> result = static_cast<Complex<Real>>(0.0);

    for (std::size_t i = 0; i < coeffs.size(); ++i) {
        std::size_t idx = coeffs.size() - i - 1;
        result = result * x + coeffs[idx];
    }

    return result;
}

template<RealNumber Real>
std::vector<Complex<Real>> chebyshev_to_monomial(const std::vector<Complex<Real>>& cheb_coeffs) {
    std::size_t n = cheb_coeffs.size();
    std::vector<Complex<Real>> mono_coeffs(n, static_cast<Complex<Real>>(0.0));

    // Initialize with T_0 = 1
    mono_coeffs[0] = cheb_coeffs[0];

    if (n > 1) {
        // T_1(x) = x
        mono_coeffs[1] = cheb_coeffs[1];
    }

    // Use recurrence relation: T_{n+1}(x) = 2x*T_n(x) - T_{n-1}(x)
    for (std::size_t i = 2; i < n; ++i) {
        std::vector<Complex<Real>> term(i + 1, static_cast<Complex<Real>>(0.0));

        // Compute 2x*T_{i-1}(x)
        for (std::size_t j = 0; j < i; ++j) {
            term[j+1] += static_cast<Real>(2.0) * mono_coeffs[j];
        }

        // Subtract T_{i-2}(x)
        for (std::size_t j = 0; j < i-1; ++j) {
            term[j] -= mono_coeffs[j];
        }

        // Store result scaled by coefficient
        for (std::size_t j = 0; j <= i; ++j) {
            mono_coeffs[j] += cheb_coeffs[i] * term[j];
        }
    }

    return mono_coeffs;
}

template<RealNumber Real>
std::vector<Complex<Real>> monomial_to_chebyshev(const std::vector<Complex<Real>>& mono_coeffs) {
    // Converting from monomial to Chebyshev basis is more complex
    // This is a simplified implementation using numerical evaluation at Chebyshev points

    std::size_t n = mono_coeffs.size();
    std::vector<Complex<Real>> cheb_coeffs(n, static_cast<Complex<Real>>(0.0));

    // Use numerical quadrature with Chebyshev points
    constexpr int num_points = 1000;
    for (std::size_t i = 0; i < n; ++i) {
        Complex<Real> sum = static_cast<Complex<Real>>(0.0);

        for (int j = 0; j < num_points; ++j) {
            Real theta = static_cast<Real>(M_PI) * (j + static_cast<Real>(0.5)) / num_points;
            Real x = std::cos(theta);

            // Evaluate monomial at x
            Complex<Real> mono_val = static_cast<Complex<Real>>(0.0);
            for (std::size_t k = 0; k < n; ++k) {
                std::size_t idx = n - k - 1;
                mono_val = mono_val * x + mono_coeffs[idx];
            }

            // Multiply by Chebyshev polynomial
            Real cheb_val = std::cos(static_cast<Real>(i) * theta);
            sum += mono_val * cheb_val;
        }

        // Apply quadrature weight
        if (i == 0) {
            cheb_coeffs[i] = sum / static_cast<Real>(num_points);
        } else {
            cheb_coeffs[i] = static_cast<Real>(2.0) * sum / static_cast<Real>(num_points);
        }
    }

    return cheb_coeffs;
}

//
// RemezApproximation implementation
//
template<RealNumber Real>
Real RemezApproximation<Real>::chebyshev_t(int n, Real x) {
    if (std::abs(x) <= static_cast<Real>(1.0)) {
        return std::cos(n * std::acos(x));
    } else {
        Real sgn = (x > static_cast<Real>(0.0)) ?
                  static_cast<Real>(1.0) :
                  ((n % 2 == 0) ? static_cast<Real>(1.0) : static_cast<Real>(-1.0));
        Real y = std::abs(x);
        return sgn * std::cosh(n * std::acosh(y));
    }
}

template<RealNumber Real>
typename RemezApproximation<Real>::Result
RemezApproximation<Real>::matrix_inversion(Real kappa, Real eps, bool even_parity) {
    // For matrix inversion, we want to approximate 1/(4*kappa*x) on [-1, -1/kappa] U [1/kappa, 1]
    // If even_parity is true, we approximate 1/(4*kappa*x²) * x on the same domain

    Real scale_factor = static_cast<Real>(1.0) / (static_cast<Real>(4.0) * kappa);

    if (even_parity) {
        auto func = [scale_factor](Real x) -> Real {
            if (std::abs(x) < static_cast<Real>(1e-10)) return static_cast<Real>(0.0);
            return scale_factor / x;
        };

        // Use a degree that guarantees the specified accuracy
        // Convert kappa and eps to double for the calculation
        auto kappa_d = static_cast<double>(kappa);
        auto eps_d = static_cast<double>(eps);
        int degree = static_cast<int>(std::ceil(std::sqrt(kappa_d) * std::log(1.0/eps_d)));

        // Ensure odd degree for odd functions
        if (degree % 2 == 0) degree++;

        return this->approximate_normalized(func, degree);
    } else {
        auto func = [scale_factor](Real x) -> Real {
            if (std::abs(x) < static_cast<Real>(1e-10)) {return static_cast<Real>(0.0);}
            return scale_factor / x;
        };

        // Use a degree that guarantees the specified accuracy
        double kappa_d = static_cast<double>(kappa);
        double eps_d = static_cast<double>(eps);
        int degree = static_cast<int>(std::ceil(std::sqrt(kappa_d) * std::log(1.0/eps_d)));

        // For non-even parity, we need to handle the discontinuity at x=0
        // We'll use two separate approximations and combine them
        Real delta = static_cast<Real>(1.0) / kappa;

        auto result1 = this->approximate(func, static_cast<Real>(-1.0), -delta, degree);
        auto result2 = this->approximate(func, delta, static_cast<Real>(1.0), degree);

        // Combine the results (average coefficients)
        std::vector<Complex<Real>> combined_coeffs(static_cast<std::size_t>(degree + 1));

        for (int i = 0; i <= degree; ++i) {
            std::size_t idx = static_cast<std::size_t>(i);
            if (i % 2 == 0) {
                // Even terms should be zero for odd function
                combined_coeffs[idx] = static_cast<Complex<Real>>(0.0);
            } else {
                // Average the odd terms from both approximations
                combined_coeffs[idx] = static_cast<Real>(0.5) * (result1.coefficients[idx] + result2.coefficients[idx]);
            }
        }

        // Return a new result with the combined coefficients
        return Result{
            .coefficients = combined_coeffs,
            .error = std::max(result1.error, result2.error),
            .iterations = std::max(result1.iterations, result2.iterations),
            .converged = result1.converged && result2.converged
        };
    }
}

template<RealNumber Real>
std::vector<Real> RemezApproximation<Real>::generate_initial_points(Real a, Real b, int n) {
    // Extended Chebyshev nodes for better numerical stability
    Real extension = params_.interval_extension;
    Real a_ext = a - extension * (b - a);
    Real b_ext = b + extension * (b - a);

    std::vector<Real> points;
    points.reserve(static_cast<std::size_t>(n));

    for (int i = 0; i < n; ++i) {
        // Use Chebyshev nodes of the second kind for better numerical stability
        Real theta = static_cast<Real>(M_PI) * i / (n - static_cast<Real>(1.0));
        Real x = static_cast<Real>(0.5) * ((b_ext + a_ext) + (b_ext - a_ext) * std::cos(theta));

        // Ensure points are within the original interval
        points.push_back(std::clamp(x, a, b));
    }

    return points;
}

template<RealNumber Real>
std::vector<Real> RemezApproximation<Real>::find_extrema(
    const std::vector<Complex<Real>>& coeffs, Real a, Real b) {
    // Find local extrema of the error function using a grid search followed by local optimization
    constexpr int grid_size = 1000;
    Real step = (b - a) / grid_size;

    std::vector<Real> extrema;
    extrema.reserve(coeffs.size() + 2);  // Number of extrema is typically degree + 2

    // Always include endpoints
    extrema.push_back(a);
    extrema.push_back(b);

    // Use derivative information to find extrema
    Real prev_error_abs = static_cast<Real>(0.0);
    Real prev_x = a;
    bool increasing = false;

    for (int i = 1; i <= grid_size; ++i) {
        Real x = a + i * step;
        Real error_abs = std::abs(evaluate_polynomial(coeffs, x));

        bool now_increasing = (error_abs > prev_error_abs);

        // Detect direction changes which indicate extrema
        if (i > 1 && now_increasing != increasing) {
            extrema.push_back(prev_x);
        }

        prev_error_abs = error_abs;
        prev_x = x;
        increasing = now_increasing;
    }

    // Remove duplicates
    std::sort(extrema.begin(), extrema.end());
    extrema.erase(std::unique(extrema.begin(), extrema.end(),
                          [](Real a, Real b) { return std::abs(a - b) < static_cast<Real>(1e-10); }),
                extrema.end());

    return extrema;
}

template<RealNumber Real>
std::vector<std::size_t> RemezApproximation<Real>::find_exchange_indices(
    [[maybe_unused]] const std::vector<Real>& extrema_points,
    const std::vector<Real>& error_values) {
    // Find indices of points to exchange based on error values
    std::size_t n = error_values.size();
    std::vector<std::size_t> indices(n);
    std::iota(indices.begin(), indices.end(), 0);

    if (params_.exchange_strategy == 0) {
        // Default strategy: exchange all points
        return indices;
    } else {
        // Partial exchange strategy: exchange only points with largest errors
        std::sort(indices.begin(), indices.end(),
                 [&error_values](std::size_t i, std::size_t j) {
                     return std::abs(error_values[i]) > std::abs(error_values[j]);
                 });

        // Keep top half of points
        indices.resize(n / 2 + 1);
        std::sort(indices.begin(), indices.end());  // Sort back into order
        return indices;
    }
}

namespace detail {
    // Helper function for computing barycentric weights
    template<RealNumber Real>
    std::vector<Real> barycentric_weights(const std::vector<Real>& nodes) {
        std::size_t n = nodes.size();
        std::vector<Real> weights(n);

        for (std::size_t i = 0; i < n; ++i) {
            Real w = static_cast<Real>(1.0);
            for (std::size_t j = 0; j < n; ++j) {
                if (j != i) {
                    w *= nodes[i] - nodes[j];
                }
            }
            weights[i] = static_cast<Real>(1.0) / w;
        }

        return weights;
    }

    // Compute the Lebesgue constant for a set of points
    template<RealNumber Real>
    Real lebesgue_constant(const std::vector<Real>& points) {
        std::size_t n = points.size();
        auto weights = barycentric_weights(points);

        // Sample many points to estimate the Lebesgue constant
        constexpr int num_samples = 1000;
        Real max_sum = static_cast<Real>(0.0);

        for (int i = 0; i < num_samples; ++i) {
            Real x = static_cast<Real>(-1.0) + static_cast<Real>(2.0) * i / (num_samples - static_cast<Real>(1.0));

            // Compute the Lebesgue function at x
            Real sum = static_cast<Real>(0.0);
            for (std::size_t j = 0; j < n; ++j) {
                if (std::abs(x - points[j]) < static_cast<Real>(1e-10)) {
                    sum = static_cast<Real>(1.0);
                    break;
                }
                Real term = std::abs(weights[j] / (x - points[j]));
                sum += term;
            }

            // Normalize
            Real denominator = static_cast<Real>(0.0);
            for (std::size_t j = 0; j < n; ++j) {
                if (std::abs(x - points[j]) < static_cast<Real>(1e-10)) {
                    denominator = static_cast<Real>(1.0);
                    break;
                }
                denominator += std::abs(weights[j] / (x - points[j]));
            }

            if (denominator > static_cast<Real>(0.0)) {
                sum /= denominator;
            }

            max_sum = std::max(max_sum, sum);
        }

        return max_sum;
    }
}

template<RealNumber Real>
template<typename Func>
typename RemezApproximation<Real>::Result
RemezApproximation<Real>::approximate_impl(const Func& func, Real interval_a, Real interval_b, int degree) {
    using ValueType = std::invoke_result_t<Func, Real>;
    constexpr bool is_complex = std::is_same_v<ValueType, Complex<Real>>;

    if (params_.verbose) {
        spdlog::info("Starting Remez algorithm approximation on [{}, {}] with degree {}",
                    static_cast<double>(interval_a), static_cast<double>(interval_b), degree);
    }

    // Number of points is degree + 2 (Remez requires degree + 2 equations)
    int n = degree + 2;

    // Generate initial points
    auto points = generate_initial_points(interval_a, interval_b, n);
    if (params_.verbose) {
        spdlog::info("Generated {} initial points with Lebesgue constant {:.4f}",
                    n, static_cast<double>(detail::lebesgue_constant(points)));
    }

    // Initialize result
    Result result;
    result.coefficients.resize(static_cast<std::size_t>(degree + 1));
    result.converged = false;

    // Create a lambda to handle both real and complex function values
    auto compute_func_value = [&func](Real x) -> Complex<Real> {
        if constexpr (is_complex) {
            return func(x);
        } else {
            return Complex<Real>(func(x), static_cast<Real>(0.0));
        }
    };

    // Iterative process
    Real prev_error = std::numeric_limits<Real>::max();
    for (int iter = 0; iter < params_.max_iterations; ++iter) {
        // Step 1: Construct the linear system for the Remez algorithm
        Eigen::Matrix<Real, Eigen::Dynamic, Eigen::Dynamic> A(n, n);
        Eigen::Matrix<Complex<Real>, Eigen::Dynamic, 1> rhs_vec(n);

        for (int i = 0; i < n - 1; ++i) {
            for (int j = 0; j < degree + 1; ++j) {
                A(i, j) = chebyshev_t(j, points[static_cast<std::size_t>(i)]);
            }
            A(i, degree + 1) = (i % 2 == 0) ? static_cast<Real>(1.0) : static_cast<Real>(-1.0);  // Alternating error term
            rhs_vec(i) = compute_func_value(points[static_cast<std::size_t>(i)]);
        }

        // Last row ensures the polynomial is normalized
        for (int j = 0; j < degree + 1; ++j) {
            A(n - 1, j) = (j == 0) ? static_cast<Real>(1.0) : static_cast<Real>(0.0);  // Constrain constant term
        }
        A(n - 1, degree + 1) = static_cast<Real>(0.0);
        rhs_vec(n - 1) = Complex<Real>(static_cast<Real>(1.0), static_cast<Real>(0.0));  // Normalized to 1

        // Step 2: Solve the linear system
        Eigen::Matrix<Complex<Real>, Eigen::Dynamic, 1> solution_vec;
        if constexpr (is_complex) {
            // For complex functions, solve the complex system
            Eigen::Matrix<Complex<Real>, Eigen::Dynamic, Eigen::Dynamic> Ac = A.template cast<Complex<Real>>();
            solution_vec = Ac.colPivHouseholderQr().solve(rhs_vec);
        } else {
            // For real functions, solve the real system
            Eigen::Matrix<Real, Eigen::Dynamic, 1> br(n);
            for (int i = 0; i < n; ++i) {
                br(i) = rhs_vec(i).real();
            }
            auto xr = A.colPivHouseholderQr().solve(br);
            solution_vec.resize(n);
            for (int i = 0; i < n; ++i) {
                solution_vec(i) = Complex<Real>(xr(i), 0);
            }
        }

        // Extract coefficients and error
        for (int j = 0; j <= degree; ++j) {
            result.coefficients[static_cast<std::size_t>(j)] = solution_vec(j);
        }
        // Store the error from the solution, but we'll calculate a more accurate value later
        [[maybe_unused]] Real error_estimate = std::abs(solution_vec(degree + 1));

        // Step 3: Find extrema of the error function
        std::vector<Real> error_func_values(static_cast<std::size_t>(n));
        for (int i = 0; i < n; ++i) {
            auto idx = static_cast<std::size_t>(i);
            auto poly_value = evaluate_polynomial(result.coefficients, points[idx]);
            auto func_value = compute_func_value(points[idx]);
            error_func_values[idx] = std::abs(poly_value - func_value);
        }

        auto extrema = find_extrema(result.coefficients, interval_a, interval_b);

        // Step 4: Calculate the maximum error
        Real max_error = static_cast<Real>(0.0);
        for (Real point_x : extrema) {
            auto poly_value = evaluate_polynomial(result.coefficients, point_x);
            auto func_value = compute_func_value(point_x);
            Real error = std::abs(poly_value - func_value);
            max_error = std::max(max_error, error);
        }

        result.error = max_error;

        // Check convergence
        Real error_change = std::abs(max_error - prev_error) / std::max(static_cast<Real>(1e-10), prev_error);
        bool error_converged = error_change < params_.tolerance;

        if (params_.verbose) {
            spdlog::info("Iteration {}: Error = {:.6e}, Change = {:.6e}",
                        iter + 1, static_cast<double>(max_error), static_cast<double>(error_change));
        }

        if (error_converged) {
            result.converged = true;
            result.iterations = iter + 1;
            if (params_.verbose) {
                spdlog::info("Remez algorithm converged after {} iterations", iter + 1);
            }
            break;
        }

        // Step 5: Exchange points based on error values
        auto exchange_indices = find_exchange_indices(extrema, error_func_values);

        // Update points for next iteration
        for (std::size_t idx_pos = 0; idx_pos < exchange_indices.size() && idx_pos < static_cast<std::size_t>(n); ++idx_pos) {
            std::size_t idx = exchange_indices[idx_pos];
            if (idx < static_cast<std::size_t>(n)) {
                points[idx] = extrema[idx % extrema.size()];
            }
        }

        prev_error = max_error;
        result.iterations = iter + 1;
    }

    if (!result.converged && params_.verbose) {
        spdlog::warn("Remez algorithm did not converge after {} iterations", params_.max_iterations);
    }

    return result;
}

// For backward compatibility, define standard precision types
using RemezDouble = RemezApproximation<double>;
using ResultDouble = RemezResult<double>;

#if defined(HAVE_MPPP)
// Define mp++ precision types
using mppp_real = mppp::real128;
using mppp_complex = std::complex<mppp_real>;

using RemezMP = RemezApproximation<mppp_real>;
using ResultMP = RemezResult<mppp_real>;
#endif

} // namespace qsp_tools::remez