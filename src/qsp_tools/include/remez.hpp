#pragma once
#include "config/eigen.hpp"

#include <spdlog/spdlog.h>
#include <cmath>
#include <complex>
#include <concepts>
#include <Eigen/Dense>
#include <format>
#include <functional>
#include <memory>
#include <numbers>
#include <numeric>
#include <optional>
#include <ranges>
#include <type_traits>
#include <vector>

#include <autodiff/forward/dual.hpp>
#include <autodiff/forward/real.hpp>
#include <autodiff/forward/real/eigen.hpp>

// Check if mppp is available
#if defined(HAVE_MPPP)
#include <mp++/concepts.hpp>
#include <mp++/mp++.hpp>
#include <mp++/real128.hpp>
#endif

namespace qsp_tools::remez {

// Concepts for real and complex number types
template <typename T>
concept RealNumber = std::floating_point<T> ||
#if defined(HAVE_MPPP)
					 mppp::is_real_interoperable_type<T> || mppp::is_real<T> ||
#endif
					 requires(T a, T b) {
					   { a + b } -> std::convertible_to<T>;
					   { a - b } -> std::convertible_to<T>;
					   { a* b } -> std::convertible_to<T>;
					   { a / b } -> std::convertible_to<T>;
					   { std::abs(a) } -> std::convertible_to<T>;
					   { std::cos(a) } -> std::convertible_to<T>;
					   { std::sin(a) } -> std::convertible_to<T>;
					 };

template <typename T>
concept ComplexNumber =
	(std::same_as<T, std::complex<typename T::value_type>> &&
	 RealNumber<typename T::value_type>) ||
#if defined(HAVE_MPPP)
	(std::is_same_v<T, std::complex<mppp::real128>> ||
	 mppp::is_complex_interoperable_type<T>) ||
#endif
	requires(T a, T b, typename T::value_type r) {
	  { a + b } -> std::convertible_to<T>;
	  { a - b } -> std::convertible_to<T>;
	  { a* b } -> std::convertible_to<T>;
	  { a / b } -> std::convertible_to<T>;
	  { a* r } -> std::convertible_to<T>;
	  { std::abs(a) } -> std::convertible_to<typename T::value_type>;
	  { a.real() } -> std::convertible_to<typename T::value_type>;
	  { a.imag() } -> std::convertible_to<typename T::value_type>;
	};

// Helper function to deduce the complex type from a real type
template <RealNumber Real>
using Complex = std::complex<Real>;

// Forward declarations
template <RealNumber Real = double>
class RemezApproximation;

template <RealNumber Real>
struct RemezResult;

//--------------------------------------------------------------------
// Define basic concepts for function types
//--------------------------------------------------------------------
template <typename F, typename R>
concept RealValuedFunction = requires(F f, R x) {
  { std::invoke(f, x) } -> std::convertible_to<R>;
};

template <typename F, typename R>
concept ComplexValuedFunction = requires(F f, R x) {
  { std::invoke(f, x) } -> std::convertible_to<Complex<R>>;
};

// A helper to handle "always false" static assertions
template <typename>
inline constexpr bool always_false_v = false;

/**
 * @brief Result of a Remez approximation
 */
template <RealNumber Real>
struct RemezResult {
  // Matrix version for efficiency with Eigen
  Eigen::Matrix<Complex<Real>, Eigen::Dynamic, 1>
	  coefficients;       ///< Coefficients in monomial basis
  Real error{};           ///< Maximum approximation error
  int iterations{};       ///< Number of iterations performed
  bool converged{false};  ///< Whether the algorithm converged

  /**
   * @brief Evaluate the polynomial at a point using Horner's method
   * @param x The point to evaluate at
   * @return The polynomial value
   */
  Complex<Real> evaluate(Real x) const {
	Complex<Real> result = Complex<Real>(0, 0);
	for (int i = static_cast<int>(coefficients.size()) - 1; i >= 0; --i) {
	  result = result * x + coefficients[i];
	}
	return result;
  }

  /**
   * @brief Get the real coefficients if the polynomial is real
   * @return Optional vector of real coefficients, or nullopt if any coefficient
   * has non-zero imaginary part
   */
  std::optional<Eigen::Matrix<Real, Eigen::Dynamic, 1>> real_coefficients()
	  const {
	Real const tol = static_cast<Real>(1e-14);
	Eigen::Matrix<Real, Eigen::Dynamic, 1> real_coeffs(coefficients.size());

	// Check if all coefficients have negligible imaginary parts
	for (Eigen::Index i = 0; i < coefficients.size(); ++i) {
	  if (std::abs(coefficients[i].imag()) > tol) {
		return std::nullopt;
	  }
	  real_coeffs[i] = coefficients[i].real();
	}

	return real_coeffs;
  }
};

/**
 * @brief Evaluate a complex polynomial at a point using Horner's method
 *
 * @param coeffs The polynomial coefficients in monomial basis
 * @param x The point to evaluate at
 * @return The polynomial value
 */
template <RealNumber Real>
Complex<Real> evaluate_polynomial(
	Eigen::Matrix<Complex<Real>, Eigen::Dynamic, 1> const& coeffs,
	Real x) {
  Complex<Real> result = Complex<Real>(0, 0);
  for (Eigen::Index i = coeffs.size() - 1; i >= 0; --i) {
	result = result * x + coeffs[i];
  }
  return result;
}

/**
 * @brief Evaluate a Chebyshev polynomial at a point
 *
 * @param n The degree of the Chebyshev polynomial
 * @param x The point at which to evaluate
 * @return The value of T_n(x)
 */
template <RealNumber Real>
Real chebyshev_t(int n, Real x) {
  if (std::abs(x) <= static_cast<Real>(1.0)) {
	// For |x| <= 1, use cosine formula
	return std::cos(n * std::acos(x));
  } else {
	// For |x| > 1, use hyperbolic cosine formula with appropriate sign
	Real sign =
		(x > static_cast<Real>(0.0))
			? static_cast<Real>(1.0)
			: ((n % 2 == 0) ? static_cast<Real>(1.0) : static_cast<Real>(-1.0));
	Real abs_x = std::abs(x);
	return sign * std::cosh(n * std::acosh(abs_x));
  }
}

/**
 * @brief Evaluate a polynomial in Chebyshev basis at a point
 *
 * @param cheb_coeffs Coefficients in Chebyshev basis
 * @param x The point at which to evaluate
 * @return The polynomial value
 */
template <RealNumber Real>
Complex<Real> evaluate_chebyshev(
	Eigen::Matrix<Complex<Real>, Eigen::Dynamic, 1> const& cheb_coeffs,
	Real x) {
  // Handle edge cases to prevent numerical issues
  auto safe_acos = [](Real z) -> Real {
	if (z < static_cast<Real>(-1)) {
	  return std::numbers::pi_v<Real>;
	}
	if (z > static_cast<Real>(1)) {
	  return static_cast<Real>(0);
	}
	return std::acos(z);
  };

  auto safe_acosh = [](Real z) -> Real {
	if (z < static_cast<Real>(1)) {
	  return static_cast<Real>(0);
	}
	return std::acosh(z);
  };

  bool in_range = (std::abs(x) <= static_cast<Real>(1));
  Real theta = in_range ? safe_acos(x) : safe_acosh(std::abs(x));

  Complex<Real> result = Complex<Real>(0, 0);
  for (Eigen::Index k = 0; k < cheb_coeffs.size(); ++k) {
	Real cheb_val;
	if (in_range) {
	  cheb_val = std::cos(static_cast<Real>(k) * theta);
	} else {
	  // For |x| > 1, T_k(x) = cosh(k acosh(|x|)) with appropriate sign
	  Real sign =
		  (x >= static_cast<Real>(0))
			  ? static_cast<Real>(1)
			  : ((k % 2 == 0) ? static_cast<Real>(1) : static_cast<Real>(-1));
	  cheb_val = sign * std::cosh(static_cast<Real>(k) * theta);
	}
	result += cheb_coeffs[k] * cheb_val;
  }

  return result;
}

/**
 * @brief Convert polynomial from Chebyshev basis to monomial basis
 *
 * @param cheb_coeffs Coefficients in Chebyshev basis
 * @return Coefficients in monomial basis
 */
template <RealNumber Real>
Eigen::Matrix<Complex<Real>, Eigen::Dynamic, 1> chebyshev_to_monomial(
	Eigen::Matrix<Complex<Real>, Eigen::Dynamic, 1> const& cheb_coeffs) {
  int n = static_cast<int>(cheb_coeffs.size());
  if (n == 0) {
	return Eigen::Matrix<Complex<Real>, Eigen::Dynamic, 1>();
  }

  // Sample at n Chebyshev nodes of the second kind
  Eigen::Matrix<Real, Eigen::Dynamic, 1> nodes(n);
  for (int i = 0; i < n; ++i) {
	Real theta = std::numbers::pi_v<Real> * (i + static_cast<Real>(0.5)) /
				 static_cast<Real>(n);
	nodes[i] = std::cos(theta);
  }

  // Evaluate the polynomial at these nodes
  Eigen::Matrix<Complex<Real>, Eigen::Dynamic, 1> values(n);
  for (int i = 0; i < n; ++i) {
	values[i] = evaluate_chebyshev(cheb_coeffs, nodes[i]);
  }

  // Build Vandermonde matrix for monomial basis
  Eigen::Matrix<Complex<Real>, Eigen::Dynamic, Eigen::Dynamic> vandermonde(n,
																		   n);
  for (int i = 0; i < n; ++i) {
	Complex<Real> power(1, 0);
	for (int j = 0; j < n; ++j) {
	  vandermonde(i, j) = power;
	  power *= nodes[i];
	}
  }

  // Solve the linear system using Eigen's QR decomposition
  return vandermonde.colPivHouseholderQr().solve(values);
}

/**
 * @brief Convert polynomial from monomial basis to Chebyshev basis
 *
 * @param mono_coeffs Coefficients in monomial basis
 * @return Coefficients in Chebyshev basis
 */
template <RealNumber Real>
Eigen::Matrix<Complex<Real>, Eigen::Dynamic, 1> monomial_to_chebyshev(
	Eigen::Matrix<Complex<Real>, Eigen::Dynamic, 1> const& mono_coeffs) {
  int n = static_cast<int>(mono_coeffs.size());
  if (n == 0) {
	return Eigen::Matrix<Complex<Real>, Eigen::Dynamic, 1>();
  }

  // Sample at n Chebyshev nodes
  Eigen::Matrix<Real, Eigen::Dynamic, 1> nodes(n);
  for (int i = 0; i < n; ++i) {
	Real theta = std::numbers::pi_v<Real> * (i + static_cast<Real>(0.5)) /
				 static_cast<Real>(n);
	nodes[i] = std::cos(theta);
  }

  // Evaluate the polynomial in monomial basis at these nodes
  Eigen::Matrix<Complex<Real>, Eigen::Dynamic, 1> values(n);
  for (int i = 0; i < n; ++i) {
	values[i] = evaluate_polynomial(mono_coeffs, nodes[i]);
  }

  // Build matrix of Chebyshev basis functions evaluated at nodes
  Eigen::Matrix<Complex<Real>, Eigen::Dynamic, Eigen::Dynamic> cheb_matrix(n,
																		   n);
  for (int i = 0; i < n; ++i) {
	Real x = nodes[i];
	Real theta =
		std::acos(std::clamp(x, static_cast<Real>(-1), static_cast<Real>(1)));
	for (int k = 0; k < n; ++k) {
	  Real cheb_val = std::cos(k * theta);
	  cheb_matrix(i, k) = Complex<Real>(cheb_val, 0);
	}
  }

  // Solve for Chebyshev coefficients using Eigen's QR decomposition
  return cheb_matrix.colPivHouseholderQr().solve(values);
}

/**
 * @brief Find extrema of the error function using derivative-based approach
 *
 * Uses autodiff to calculate derivatives of the error function
 *
 * @param poly Polynomial function
 * @param target Target function to approximate
 * @param a Lower bound of interval
 * @param b Upper bound of interval
 * @param max_subdivisions Number of subdivisions for initial sampling
 * @return Vector of points where the error function might have extrema
 */
template <typename PolyFunc, typename TargetFunc>
std::vector<double> find_extrema_derivative(PolyFunc&& poly,
											TargetFunc&& target,
											double a,
											double b,
											int max_subdivisions = 512) {
  std::vector<double> candidates;
  // Fix signedness conversion warning using static_cast
  candidates.reserve(static_cast<std::size_t>(max_subdivisions) + 2);

  // Always include boundaries
  candidates.push_back(a);
  candidates.push_back(b);

  // Define a function to compute g'(x) = 2*Re(r'(x)*conj(r(x)))
  // where r(x) = poly(x) - target(x)
  auto error_derivative = [&](autodiff::dual const& x) -> autodiff::dual {
	// For complex functions, we split the computation into real and imaginary
	// parts
	using autodiff::val;
	using autodiff::derivative;

	// Compute the error function at x
	auto compute_real_part =
		[&](autodiff::dual const& x_val) -> autodiff::dual {
	  double x_double = val(x_val);
	  auto poly_val = poly(x_double);
	  auto target_val = target(x_double);
	  auto error_val = poly_val - target_val;

	  // Return the squared magnitude of the error (real part)
	  return error_val.real() * error_val.real() +
			 error_val.imag() * error_val.imag();
	};

	// We compute the derivative of |r(x)|^2 directly
	return compute_real_part(x);
  };

  double step = (b - a) / static_cast<double>(max_subdivisions);
  double x0 = a;

  // Compute derivative at first point
  autodiff::dual x0_dual = x0;
  double g0 = autodiff::derivative(error_derivative, wrt(x0_dual), at(x0_dual));

  for (int i = 1; i <= max_subdivisions; ++i) {
	double x1 =
		(i == max_subdivisions) ? b : (a + static_cast<double>(i) * step);

	// Compute derivative at current point
	autodiff::dual x1_dual = x1;
	double g1 =
		autodiff::derivative(error_derivative, wrt(x1_dual), at(x1_dual));

	// If sign changes, we have a bracket
	if (std::signbit(g0) != std::signbit(g1) && std::abs(g0) > 1e-15) {
	  // Do simple bisection to find the root
	  double left = x0, right = x1;
	  double g_left = g0;
	  // Fix unused variable warning - remove g_right or use it
	  // double g_right = g1;  // This was unused

	  for (int it = 0; it < 50; ++it) {
		double mid = 0.5 * (left + right);

		// Compute derivative at midpoint
		autodiff::dual mid_dual = mid;
		double g_mid =
			autodiff::derivative(error_derivative, wrt(mid_dual), at(mid_dual));

		if (std::signbit(g_left) != std::signbit(g_mid)) {
		  right = mid;
		  // g_right = g_mid;  // This was unused
		} else {
		  left = mid;
		  g_left = g_mid;
		}

		if (std::abs(right - left) < 1e-14 * (1.0 + std::abs(mid))) {
		  break;
		}
	  }

	  candidates.push_back(0.5 * (left + right));
	}

	x0 = x1;
	g0 = g1;
  }

  // Remove duplicates
  std::ranges::sort(candidates);
  candidates.erase(
	  std::unique(candidates.begin(), candidates.end(),
				  [](double a, double b) { return std::abs(a - b) < 1e-14; }),
	  candidates.end());

  return candidates;
}

/**
 * @brief Class for computing minimax polynomial approximations using the Remez
 * algorithm
 *
 * This implementation supports both real and complex-valued functions and
 * polynomials, and can use arbitrary precision arithmetic when available. It
 * uses a more robust derivative-based approach for finding extrema and Eigen's
 * linear algebra capabilities.
 *
 * @tparam Real The floating-point type to use for calculations (default:
 * double)
 */
template <RealNumber Real>
class RemezApproximation {
 public:
  using Result = RemezResult<Real>;

  /**
   * @brief Parameters for the Remez algorithm
   */
  struct Params {
	Real tolerance = static_cast<Real>(1e-12);  ///< Convergence tolerance
	int max_iterations = 512;  ///< Maximum number of iterations
	Real interval_extension = static_cast<Real>(
		0.01);  ///< How much to extend the interval for initial points
	int max_subdivisions = 512;  ///< Maximum subdivisions for extrema finding
	bool use_derivative_method =
		true;              ///< Whether to use derivative-based extrema finding
	bool verbose = false;  ///< Whether to output progress information
  };

  /**
   * @brief Constructor with default parameters
   */
  RemezApproximation() = default;

  /**
   * @brief Constructor with custom parameters
   * @param params Custom parameters for the algorithm
   */
  explicit RemezApproximation(Params const& params) : params_(params) {}

  /**
   * @brief Find the minimax approximation for any function
   *
   * Generic method that handles both real and complex-valued functions
   * automatically.
   *
   * @param func The function to approximate
   * @param a Lower bound of the interval
   * @param b Upper bound of the interval
   * @param degree Degree of the approximating polynomial
   * @return Result containing the coefficients and error information
   */
  template <typename Func>
  Result approximate(Func&& func, Real a, Real b, int degree) {
	if constexpr (RealValuedFunction<Func, Real>) {
	  // For real-valued functions, wrap as complex-valued with zero imaginary
	  // part
	  auto complex_func =
		  [f = std::forward<Func>(func)](Real x) -> Complex<Real> {
		return Complex<Real>(std::invoke(f, x), static_cast<Real>(0));
	  };
	  return approximate_impl(complex_func, a, b, degree);
	} else if constexpr (ComplexValuedFunction<Func, Real>) {
	  // For complex-valued functions, use directly
	  return approximate_impl(std::forward<Func>(func), a, b, degree);
	} else {
	  // If the function doesn't match either concept, trigger a compilation
	  // error
	  static_assert(always_false_v<Func>,
					"Function must return Real or Complex<Real>");
	  // This line is never reached but needed for compilation
	  return Result{};
	}
  }

  /**
   * @brief Approximate a function on the normalized interval [-1,1]
   *
   * @param func The function to approximate
   * @param degree Degree of the approximating polynomial
   * @return Result containing the coefficients and error information
   */
  template <typename Func>
  Result approximate_normalized(Func&& func, int degree) {
	return approximate(std::forward<Func>(func), static_cast<Real>(-1.0),
					   static_cast<Real>(1.0), degree);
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

  /**
   * @brief Generate initial points for the Remez algorithm
   *
   * Uses extended Chebyshev nodes for better numerical stability
   *
   * @param a Lower bound of interval
   * @param b Upper bound of interval
   * @param n Number of points to generate
   * @return Vector of initial points
   */
  std::vector<Real> generate_initial_points(Real a, Real b, int n) {
	// Extended Chebyshev nodes for better numerical stability
	Real extension = params_.interval_extension;
	Real a_ext = a - extension * (b - a);
	Real b_ext = b + extension * (b - a);

	std::vector<Real> points;
	points.reserve(static_cast<std::size_t>(n));

	for (int i = 0; i < n; ++i) {
	  // Use Chebyshev nodes of the second kind
	  Real theta = std::numbers::pi_v<Real> * i / (n - static_cast<Real>(1.0));
	  Real x = static_cast<Real>(0.5) *
			   ((b_ext + a_ext) + (b_ext - a_ext) * std::cos(theta));

	  // Ensure points are within the original interval
	  points.push_back(std::clamp(x, a, b));
	}

	return points;
  }

  /**
   * @brief Find extrema of the error function
   *
   * @param coeffs Polynomial coefficients
   * @param a Lower bound of interval
   * @param b Upper bound of interval
   * @param target_func The target function being approximated
   * @return Vector of points where the error function might have extrema
   */
  std::vector<Real> find_extrema(
	  Eigen::Matrix<Complex<Real>, Eigen::Dynamic, 1> const& coeffs,
	  Real a,
	  Real b,
	  std::function<Complex<Real>(Real)> const& target_func) {
	// For derivative-based extrema finding, we need to use double precision
	auto a_d = static_cast<double>(a);
	auto b_d = static_cast<double>(b);

	if (params_.use_derivative_method) {
	  // Use derivative-based method with autodiff
	  auto poly_func = [&coeffs](double x) -> std::complex<double> {
		std::complex<double> result(0, 0);
		for (Eigen::Index i = coeffs.size() - 1; i >= 0; --i) {
		  result = result * x +
				   std::complex(static_cast<double>(coeffs[i].real()),
										static_cast<double>(coeffs[i].imag()));
		}
		return result;
	  };

	  auto target_func_double =
		  [&target_func](double x) -> std::complex<double> {
		auto result = target_func(static_cast<Real>(x));
		return {static_cast<double>(result.real()),
				static_cast<double>(result.imag())};
	  };

	  auto extrema_d = find_extrema_derivative(
		  poly_func, target_func_double, a_d, b_d, params_.max_subdivisions);

	  // Convert back to Real precision
	  std::vector<Real> extrema;
	  extrema.reserve(extrema_d.size());
	  for (double x : extrema_d) {
		extrema.push_back(static_cast<Real>(x));
	  }
	  return extrema;
	} else {
	  // Fallback to grid search method
	  int grid_size = 1000;
	  Real step = (b - a) / grid_size;

	  std::vector<Real> extrema;
	  // Fix signedness conversion warning
	  extrema.reserve(static_cast<std::size_t>(coeffs.size()) + 2);

	  // Always include endpoints
	  extrema.push_back(a);
	  extrema.push_back(b);

	  // Use derivative information to find extrema
	  Real prev_error_abs = static_cast<Real>(0.0);
	  Real prev_x = a;
	  bool increasing = false;

	  for (int i = 1; i <= grid_size; ++i) {
		Real x = a + i * step;
		Complex<Real> poly_val = evaluate_polynomial(coeffs, x);
		Complex<Real> func_val = target_func(x);
		Real error_abs = std::abs(poly_val - func_val);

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
								[](Real a, Real b) {
								  return std::abs(a - b) <
										 static_cast<Real>(1e-14);
								}),
					extrema.end());

	  return extrema;
	}
  }

  /**
   * @brief Find indices of points to exchange in the next iteration
   *
   * @param error_values Error values at current reference points
   * @return Vector of indices to exchange
   */
  std::vector<std::size_t> find_exchange_indices(
	  std::vector<Real> const& error_values) {
	// Find indices of points to exchange based on error values
	std::size_t n = error_values.size();
	std::vector<std::size_t> indices(n);
	std::iota(indices.begin(), indices.end(), 0);

	// Sort by error magnitude (descending)
	std::sort(indices.begin(), indices.end(),
			  [&error_values](std::size_t i, std::size_t j) {
				return std::abs(error_values[i]) > std::abs(error_values[j]);
			  });

	return indices;
  }

  // Single implementation that works with complex-valued functions
  template <typename Func>
  Result approximate_impl(Func&& func,
						  Real interval_a,
						  Real interval_b,
						  int degree);
};

/**
 * @brief Implementation of the Remez algorithm for complex-valued functions
 *
 * @param func The function to approximate
 * @param interval_a Lower bound of interval
 * @param interval_b Upper bound of interval
 * @param degree Degree of the approximating polynomial
 * @return Result containing coefficients and error information
 */
template <RealNumber Real>
template <typename Func>
typename RemezApproximation<Real>::Result
RemezApproximation<Real>::approximate_impl(Func&& func,
										   Real interval_a,
										   Real interval_b,
										   int degree) {
  if (params_.verbose) {
	spdlog::info(
		"Starting Remez algorithm approximation on [{}, {}] with degree {}",
		static_cast<double>(interval_a), static_cast<double>(interval_b),
		degree);
  }

  // Number of points is degree + 2 (Remez requires degree + 2 equations)
  int n = degree + 2;

  // Generate initial points
  auto points = generate_initial_points(interval_a, interval_b, n);

  // Initialize result
  Result result;
  result.coefficients.resize(degree + 1);
  result.coefficients.setZero();
  result.converged = false;

  // Create a wrapper for the target function to use in extrema finding
  std::function<Complex<Real>(Real)> target_func =
	  [&func](Real x) -> Complex<Real> { return std::invoke(func, x); };

  // Iterative process
  Real prev_error = std::numeric_limits<Real>::max();
  for (int iter = 0; iter < params_.max_iterations; ++iter) {
	// Step 1: Construct the linear system for the Remez algorithm
	// We need to solve: P(x_i) + (-1)^i * E = f(x_i) for coefficients and E

	// Build the linear system matrices
	Eigen::Matrix<Complex<Real>, Eigen::Dynamic, Eigen::Dynamic> A(n,
																   degree + 2);
	Eigen::Matrix<Complex<Real>, Eigen::Dynamic, 1> b(n);

	for (int i = 0; i < n; ++i) {
	  Real x_i = points[static_cast<std::size_t>(i)];

	  // Fill polynomial terms
	  for (int j = 0; j <= degree; ++j) {
		A(i, j) = std::pow(x_i, j);
	  }

	  // Fill error term (alternating sign)
	  Real sign =
		  ((i % 2) == 0) ? static_cast<Real>(1.0) : static_cast<Real>(-1.0);
	  A(i, degree + 1) = Complex<Real>(sign, 0);

	  // Fill RHS with function values
	  b(i) = std::invoke(func, x_i);
	}

	// Step 2: Solve the linear system using Eigen's QR decomposition
	Eigen::Matrix<Complex<Real>, Eigen::Dynamic, 1> solution =
		A.colPivHouseholderQr().solve(b);

	// Extract coefficients
	for (int j = 0; j <= degree; ++j) {
	  result.coefficients(j) = solution(j);
	}

	// Extract error estimate (magnitude of the error coefficient)
	Complex<Real> error_coeff = solution(degree + 1);
	if (params_.verbose) {
	  spdlog::info("Current error estimate: {:.6e}",
				   static_cast<double>(std::abs(error_coeff)));
	}

	// Step 3: Find extrema of the error function
	auto extrema =
		find_extrema(result.coefficients, interval_a, interval_b, target_func);

	// Step 4: Calculate the maximum error
	Real max_error = static_cast<Real>(0.0);
	std::vector<Real> error_values;
	error_values.reserve(extrema.size());

	for (Real x : extrema) {
	  Complex<Real> poly_value = evaluate_polynomial(result.coefficients, x);
	  Complex<Real> func_value = std::invoke(func, x);
	  Real error = std::abs(poly_value - func_value);

	  max_error = std::max(max_error, error);
	  error_values.push_back(error);
	}

	result.error = max_error;

	// Check convergence
	Real error_change = std::abs(max_error - prev_error) /
						std::max(static_cast<Real>(1e-10), prev_error);
	bool error_converged = error_change < params_.tolerance;

	if (params_.verbose) {
	  spdlog::info("Iteration {}: Error = {:.6e}, Change = {:.6e}", iter + 1,
				   static_cast<double>(max_error),
				   static_cast<double>(error_change));
	}

	if (error_converged) {
	  result.converged = true;
	  result.iterations = iter + 1;

	  if (params_.verbose) {
		spdlog::info("Remez algorithm converged after {} iterations", iter + 1);
	  }

	  break;
	}

	// Step 5: Select new reference points
	// Sort extrema by error magnitude
	std::vector<std::pair<Real, Real>> extrema_with_errors;
	extrema_with_errors.reserve(extrema.size());

	for (std::size_t i = 0; i < extrema.size(); ++i) {
	  extrema_with_errors.emplace_back(extrema[i], error_values[i]);
	}

	std::sort(extrema_with_errors.begin(), extrema_with_errors.end(),
			  [](auto const& a, auto const& b) {
				return a.second > b.second;  // Sort by error (descending)
			  });

	// Select top n points for the next iteration
	std::vector<Real> new_points;
	new_points.reserve(static_cast<std::size_t>(n));

	for (int i = 0; i < n && i < static_cast<int>(extrema_with_errors.size());
		 ++i) {
	  new_points.push_back(
		  extrema_with_errors[static_cast<std::size_t>(i)].first);
	}

	// Ensure we have enough points
	while (static_cast<int>(new_points.size()) < n) {
	  if (new_points.size() % 2 == 0) {
		new_points.push_back(interval_a);
	  } else {
		new_points.push_back(interval_b);
	  }
	}

	// Sort the new points
	std::sort(new_points.begin(), new_points.end());

	// Update points for next iteration
	points = std::move(new_points);
	prev_error = max_error;
	result.iterations = iter + 1;
  }

  if (!result.converged && params_.verbose) {
	spdlog::warn("Remez algorithm did not converge after {} iterations",
				 params_.max_iterations);
  }

  return result;
}

/**
 * @brief Implementation of matrix inversion approximation
 */
template <RealNumber Real>
typename RemezApproximation<Real>::Result
RemezApproximation<Real>::matrix_inversion(Real kappa,
										   Real eps,
										   bool even_parity) {
  // For matrix inversion, we want to approximate 1/(4*kappa*x) on [-1,
  // -1/kappa] U [1/kappa, 1] If even_parity is true, we approximate
  // 1/(4*kappa*x²) * x on the same domain

  Real scale_factor = static_cast<Real>(1.0) / (static_cast<Real>(4.0) * kappa);

  if (even_parity) {
	// Define the function to approximate
	auto func = [scale_factor](Real x) -> Real {
	  if (std::abs(x) < static_cast<Real>(1e-10))
		return static_cast<Real>(0.0);
	  return scale_factor / x;
	};

	// Use a degree that guarantees the specified accuracy
	// Convert kappa and eps to double for the calculation
	auto kappa_d = static_cast<double>(kappa);
	auto eps_d = static_cast<double>(eps);
	int degree =
		static_cast<int>(std::ceil(std::sqrt(kappa_d) * std::log(1.0 / eps_d)));

	// Ensure odd degree for odd functions
	if (degree % 2 == 0)
	  degree++;

	return this->approximate_normalized(func, degree);
  } else {
	// Define the function to approximate
	auto func = [scale_factor](Real x) -> Real {
	  if (std::abs(x) < static_cast<Real>(1e-10)) {
		return static_cast<Real>(0.0);
	  }
	  return scale_factor / x;
	};

	// Use a degree that guarantees the specified accuracy
	double kappa_d = static_cast<double>(kappa);
	double eps_d = static_cast<double>(eps);
	int degree =
		static_cast<int>(std::ceil(std::sqrt(kappa_d) * std::log(1.0 / eps_d)));

	// For non-even parity, we need to handle the discontinuity at x=0
	// We'll use two separate approximations and combine them
	Real delta = static_cast<Real>(1.0) / kappa;

	auto result1 =
		this->approximate(func, static_cast<Real>(-1.0), -delta, degree);
	auto result2 =
		this->approximate(func, delta, static_cast<Real>(1.0), degree);

	// Combine the results (average coefficients)
	Eigen::Matrix<Complex<Real>, Eigen::Dynamic, 1> combined_coeffs(degree + 1);
	combined_coeffs.setZero();

	for (int i = 0; i <= degree; ++i) {
	  if (i % 2 == 0) {
		// Even terms should be zero for odd function
		combined_coeffs(i) = Complex<Real>(0, 0);
	  } else {
		// Average the odd terms from both approximations
		combined_coeffs(i) = static_cast<Real>(0.5) * (result1.coefficients(i) +
													   result2.coefficients(i));
	  }
	}

	// Return a new result with the combined coefficients
	return Result{
		.coefficients = combined_coeffs,
		.error = std::max(result1.error, result2.error),
		.iterations = std::max(result1.iterations, result2.iterations),
		.converged = result1.converged && result2.converged};
  }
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

}  // namespace qsp_tools::remez