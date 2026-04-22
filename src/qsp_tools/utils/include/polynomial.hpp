//
// Created by Erich Essmann on 20/08/2025.
//
#pragma once

#include <algorithm>
#include <bit>
#include <cassert>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <initializer_list>
#include <limits>
#include <map>
#include <numbers>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include <Eigen/Eigen>
#include <unsupported/Eigen/FFT>

#include <Eigen/src/Core/Matrix.h>
#include <Eigen/src/Core/util/Constants.h>
#include <Eigen/src/SVD/BDCSVD.h>
#include <fmt/format.h>
#include <spdlog/spdlog.h>
#include <range/v3/view/iota.hpp>

#include "formatter.hpp"

#include "chebyshev.hpp"
#include "dct.hpp"
#include "function_info.hpp"
#include "golden_search.hpp"

namespace qsp_tools::polynomial {
/**
 * @file polynomial.hpp
 * @brief Basis-agnostic polynomial representation with evaluation and algebra.
 *
 * This header defines a templated `Polynomial<Scalar, Basis>` type supporting
 * common orthogonal bases (Monomial, Chebyshev, Hermite, Laguerre, Jacobi) and
 * the Laurent basis (allowing negative exponents). It provides:
 * - Dense coefficient storage with an optional exponent offset (Laurent only).
 * - Evaluation in the native basis (Horner, Clenshaw, three-term recurrences).
 * - Arithmetic (+, −, scalar×, polynomial× via `multiply`).
 * - Derivative/integral with basis-preserving fast paths and conversion
 * fallbacks.
 * - Composition and basic structure queries (support, orders, symmetry).
 * - Utilities: Schwarz transform, conjugate, sharp, and sup-norm estimation.
 *
 * Numerical notes:
 * - The monomial basis becomes ill-conditioned at high degree; prefer
 *   Chebyshev when possible. Derivative/integral may convert through monomial
 *   when a direct rule isn’t implemented for the basis.
 * - For Laurent evaluation at x = 0 with negative powers, the function may
 *   diverge; a guard returns +∞ for real x in such cases.
 */
// ------------------------------------------------------------------------------------------
// Basis and parameters
// ------------------------------------------------------------------------------------------
/**
 * @brief Supported polynomial bases.
 */
enum class Basis : uint8_t {
	Monomial,
	Chebyshev,
	Hermite,
	Laguerre,
	Jacobi,
	Laurent
};

/**
 * @brief Parameters for certain families of orthogonal polynomials.
 */
template <floating_point Real>
struct BasisParams {
	// Hermite: 0=probabilists He_n, 1=physicists H_n
	int hermite_kind = 1;
	// Laguerre: alpha ≥ -1
	Real laguerre_alpha = Real{0};
	// Jacobi: alpha, beta > -1 (Legendre at 0,0)
	Real jacobi_alpha = Real{0};
	Real jacobi_beta = Real{0};
};

// ------------------------------------------------------------------------------------------
// Traits & helpers
// ------------------------------------------------------------------------------------------

/**
 * @brief Relative magnitude threshold for trimming and comparisons.
 */
template <typename Scalar>
constexpr auto machine_threshold() -> real_t<Scalar> {
	return std::numeric_limits<real_t<Scalar>>::epsilon() * real_t<Scalar>(10);
}

template <typename T>
constexpr char var_symbol_v = complex_number<T> ? 'z' : 'x';

/**
 * @brief Error codes for polynomial operations and conversions.
 */
enum class PolynomialError : uint8_t {
	SizeMismatch,
	UnsupportedBasisConversion,
	NotLaurent,
	InvalidArgument
};

// Forward declaration so operator* can call it (ADL-friendly)
template <typename Scalar, Basis B>
class Polynomial;

template <typename Scalar, Basis B>
auto multiply(Polynomial<Scalar, B> const& a, Polynomial<Scalar, B> const& b)
		-> std::expected<Polynomial<Scalar, B>, PolynomialError>;

template <typename PolyScalar, Basis B, typename Scalar>
auto evaluate(Polynomial<PolyScalar, B> const& p, Scalar const& x)
		-> evaluation_result_t<typename Polynomial<PolyScalar, B>::Vec, Scalar>;

template <typename Scalar>
auto schwarz_transform(Polynomial<Scalar, Basis::Laurent> const& poly)
		-> Polynomial<Scalar, Basis::Laurent>;

template <typename Scalar>
auto conjugate(Polynomial<Scalar, Basis::Laurent> const& poly)
		-> Polynomial<Scalar, Basis::Laurent>;

template <typename Scalar>
auto sharp(Polynomial<Scalar, Basis::Laurent> const& poly)
		-> Polynomial<Scalar, Basis::Laurent>;

/**
 * @brief Generate all n-th roots of unity on the unit circle.
 *
 * Returns ω_k = exp(i 2π k / n) for k = 0..n-1 as a lazy view; collect to a
 * container with ranges if needed.
 */
template <floating_point Real>
auto generate_roots_of_unity(std::size_t n) {
	namespace views = ranges::views;
	using complex_type = std::complex<Real>;

	constexpr auto two_pi = Real{2} * std::numbers::pi_v<Real>;
	auto const angle_step = two_pi / static_cast<Real>(n);

	auto roots = views::iota(0, static_cast<int>(n)) |
	             views::transform([angle_step](int k) -> complex_type {
								 auto const angle = angle_step * static_cast<Real>(k);
								 return {std::cos(angle), std::sin(angle)};
							 });

	return roots;
}

// ------------------------------------------------------------------------------------------
// PolyBase
// ------------------------------------------------------------------------------------------
/**
 * @brief CRTP-like base exposing convenience forwarders for Polynomial.
 *
 * Provides user-facing methods that call small `_impl` hooks on the derived
 * `Polynomial` type. Includes support queries, trimming, shifting, evaluation,
 * and coordinate utilities.
 */
struct PolyBase {
	// Forwarders that call small *_impl hooks on the concrete type
	template <typename Self>
	auto allocated_range(this Self const& self) {
		return self.allocated_range_impl();
	}

	template <typename Self>
	auto support(this Self const& self) -> std::vector<int> {
		return self.support_impl();
	}

	template <typename Self>
	auto support(this Self const& self, real_t<typename Self::scalar_type> tol)
			-> std::vector<int> {
		return self.support_impl(tol);
	}

	template <typename Self>
	auto min_order(this Self const& self,
	               real_t<typename Self::scalar_type> tol =
	                   machine_threshold<typename Self::scalar_type>())
			-> std::optional<int> {
		return self.min_order_impl(tol);
	}

	template <typename Self>
	auto max_order(this Self const& self,
	               real_t<typename Self::scalar_type> tol =
	                   machine_threshold<typename Self::scalar_type>())
			-> std::optional<int> {
		return self.max_order_impl(tol);
	}

	template <typename Self>
	auto effective_order(this Self const& self) -> int {
		auto support = self.support();
		int max = support.back();
		int min = support.front();

		if (max == min) {
			return max;
		}
		if (max > min && min >= 0) {
			return max;
		}
		return std::abs(max - min);
	}

	template <typename Self>
	auto is_symmetric(this Self const& self,
	                  real_t<typename Self::scalar_type> tol =
	                      machine_threshold<typename Self::scalar_type>())
			-> bool {
		return self.is_symmetric_impl(tol);
	}

	template <typename Self>
		requires(Self::basis_v == Basis::Laurent)
	auto schwarz_transform(this Self const& self) {
		using polynomial::schwarz_transform;
		return schwarz_transform(self);
	}

	template <typename Self, typename X>
	auto evaluate(this Self const& self, X const& x) {
		using polynomial::evaluate;  // enable ADL
		return evaluate(self, x);
	}

	template <typename Self>
	/**
	 * @brief Formal derivative, basis-preserving when supported.
	 */
	auto derivative(this Self const& self) {
		return self.derivative_impl();
	}

	template <typename Self>
	/**
	 * @brief Indefinite integral with zero constant term.
	 */
	auto integral(this Self const& self) {
		return self.integral_impl();
	}

	template <typename Self>
	/**
	 * @brief Composition p(q(x)) computed in monomial basis when needed.
	 */
	auto compose(this Self& self, Self& inner) {
		return self.compose_impl(inner);
	}

	template <typename Self>
		requires(Self::basis_v == Basis::Laurent)
	auto conjugate(this Self const& self) {
		using polynomial::conjugate;
		return conjugate(self);
	}

	template <typename Self>
		requires(Self::basis_v == Basis::Laurent)
	auto sharp(this Self const& self) {
		using polynomial::sharp;
		return sharp(self);
	}

	template <typename Self>
	/**
	 * @brief In-place removal of leading/trailing near-zero coefficients.
	 */
	void trim(this Self& self,
	          real_t<typename Self::scalar_type> tol =
	              machine_threshold<typename Self::scalar_type>()) {
		self.trim_impl(tol);
	}

	template <typename Self>
	/**
	 * @brief Return a trimmed copy (see `trim`).
	 */
	auto trimmed(this Self const& self,
	             real_t<typename Self::scalar_type> tol =
	                 machine_threshold<typename Self::scalar_type>()) -> Self {
		return self.trimmed_impl(tol);
	}

	template <typename Self>
	/**
	 * @brief Shift exponent offset by integer amount (Laurent aware).
	 */
	auto shift(this Self& self, int offset) -> Self& {
		self.shift_impl(offset);
		return self;
	}

	template <typename Self>
	/**
	 * @brief Evaluate p on all n-th roots of unity in order k=0..n-1.
	 *
	 * Uses an FFT-based method for Laurent/Monomial bases, and direct evaluation
	 * otherwise. Returns a vector of complex values.
	 */
	auto evaluate_at_roots_of_unity(this Self const& self, std::size_t n)
			-> std::vector<std::complex<real_t<typename Self::scalar_type>>> {
		using Scalar = typename Self::scalar_type;
		using real_type = real_t<Scalar>;
		using complex_type = std::complex<real_type>;
		using Vec = Eigen::VectorX<complex_type>;

		if (n == 0) [[unlikely]] {
			spdlog::error("roots of unity: n must be positive, n -> {}", n);
			return {};
		}

		// Optimize for small cases
		if (n == 1) [[unlikely]] {
			return {complex_type{self.evaluate(real_type{1})}};
		}

		if (n == 2) [[unlikely]] {
			return {
					complex_type{self.evaluate(real_type{1})},  // ω₀ = 1
					complex_type{self.evaluate(real_type{-1})}  // ω₁ = -1
			};
		}

		if constexpr (Self::basis_v == Basis::Laurent ||
		              Self::basis_v == Basis::Monomial) {
			spdlog::debug("evaluate_at_roots_of_unity: Using FFT route");
			auto const [emin, emax] = self.allocated_range();
			Eigen::Index const L = static_cast<Eigen::Index>(emax - emin + 1);

			// 1) cast coefficients to complex once (contiguous vector)
			Vec c(L);
			if constexpr (qsp_tools::complex_number<Scalar>) {
				c = self.coeffs_dense().template cast<complex_type>();
			} else {
				c = self.coeffs_dense().template cast<real_type>().unaryExpr(
						[](real_type x) { return complex_type(x, real_type{0}); });
			}

			// 2) fold to length n via strided row-sums (layout-proof)
			Vec folded = Vec::Zero(static_cast<Eigen::Index>(n));
			Eigen::Index const rows = static_cast<Eigen::Index>(n);
			Eigen::Index const upto = std::min<Eigen::Index>(rows, L);
			for (Eigen::Index r = 0; r < upto; ++r) {
				// elements: c[r], c[r+n], c[r+2n], ...
				Eigen::Index const len = (L - r + rows - 1) / rows;  // ceil((L - r)/n)
				Eigen::Map<Vec const, 0, Eigen::InnerStride<>> strided(
						c.data() + r, len, Eigen::InnerStride<>(rows));
				folded[r] = strided.sum();
			}
			// (r >= L) remain zero by initialization

			// 3) positive-exponent DFT: F[j] = Σ_r folded[r] e^{+i 2π j r / n}
			Eigen::FFT<real_type> fft;
			fft.SetFlag(Eigen::FFT<real_type>::Unscaled);
			Vec F(static_cast<Eigen::Index>(n));
			fft.inv(F, folded);  // Eigen's inv is unscaled and uses +i phase

			// 4) global shift by emin: multiply by ω^{j·emin} using a recurrence
			std::vector<complex_type> out(n);
			real_type const theta =
					(real_type(2) * std::numbers::pi_v<real_type> / real_type(n)) *
					real_type(emin);
			complex_type const w(std::cos(theta), std::sin(theta));
			complex_type phase(1, 0);
			for (std::size_t j = 0; j < n; ++j) {
				out[j] = phase * F(static_cast<Eigen::Index>(j));
				phase *= w;
			}
			return out;
		}
		// General case: generate all n-th roots of unity
		else {
			return generate_roots_of_unity<real_type>(n) |
			       ranges::views::transform([&self](complex_type root) {
							 return complex_type{self.evaluate(root)};
						 }) |
			       ranges::to_vector;
		}
	}

	template <typename Self>
	/**
	 * @brief Return pairs (ω_k, p(ω_k)) for all n-th roots of unity.
	 */
	constexpr auto roots_of_unity_with_values(this Self const& self,
	                                          std::size_t n)
			-> std::pair<
					std::vector<std::complex<real_t<typename Self::scalar_type>>>,
					std::vector<std::complex<real_t<typename Self::scalar_type>>>> {
		using real_type = real_t<typename Self::scalar_type>;
		using complex_type = std::complex<real_type>;

		if (n == 0) [[unlikely]] {
			spdlog::error("roots of unity: n must be positive, n -> {}", n);
			return {};
		}

		auto roots = generate_roots_of_unity<real_type>(n) | ranges::to_vector;
		auto values = roots | ranges::views::transform([&self](complex_type root) {
										return complex_type{self.evaluate(root)};
									}) |
		              ranges::to_vector;

		return {std::move(roots), std::move(values)};
	}

 private:
	/**
	 * @brief FFT-based evaluation for monomial polynomials.
	 *
	 * Evaluates p(ω_k) at n-th roots of unity using a DFT of the zero-padded
	 * coefficient vector. Returns values in order k=0..n-1.
	 */
	template <typename Scalar>
	static auto evaluate_monomial_via_fft(
			Polynomial<Scalar, Basis::Monomial> const& p,
			std::size_t n) -> std::vector<std::complex<real_t<Scalar>>> {
		using real_type = real_t<Scalar>;
		using complex_type = std::complex<real_type>;

		// Prepare coefficient vector for FFT
		std::vector<complex_type> fft_input(n, complex_type{0});

		auto const& coeffs = p.coeffs_dense();
		auto const poly_size = std::min(static_cast<std::size_t>(coeffs.size()), n);

		// Copy polynomial coefficients (zero-padded)
		for (std::size_t i = 0; i < poly_size; ++i) {
			fft_input[i] = complex_type{coeffs[static_cast<Eigen::Index>(i)]};
		}

		// Perform DFT using Eigen's FFT
		Eigen::FFT<real_type> fft_engine;
		std::vector<complex_type> result(n);
		fft_engine.fwd(result, fft_input);

		return result;
	}
};

// ------------------------------------------------------------------------------------------
// The core class
// ------------------------------------------------------------------------------------------
/**
 * @brief Dense polynomial in basis `B` with scalar coefficients `Scalar`.
 *
 * Representation:
 * - Stores coefficients as an `Eigen::VectorX<Scalar>` in increasing exponent
 *   order relative to an integer offset. For non-Laurent bases the offset is
 *   forced to 0. For Laurent, negative exponents are allowed via the offset.
 * - Basis-specific evaluation is provided via free `evaluate` overloads.
 *
 * Key operations:
 * - Arithmetic: `+`, `-`, scalar multiply, and polynomial multiply via
 *   `multiply(a, b)` (basis-preserving).
 * - Calculus: `derivative()` and `integral()` with fast paths when available.
 * - Utilities: `trim`, `shift`, `support`, `min/max/effective_order`,
 *   `is_symmetric`, and root-of-unity evaluation helpers.
 */
template <typename Scalar, Basis B>
class Polynomial : public PolyBase {
	friend PolyBase;

 public:
	using scalar_type = Scalar;
	using real_type = real_t<Scalar>;
	static constexpr Basis basis_v = B;

	using Vec = Eigen::VectorX<Scalar>;

	/**
	 * @brief Default-construct an empty polynomial (size 0, offset 0).
	 */
	Polynomial() = default;

	// For Laurent, offset_ may be non-zero; for other bases we force it to 0.
	/**
	 * @brief Construct from a dense coefficient vector and optional offset.
	 *
	 * For non-Laurent bases, a non-zero offset is ignored (forced to 0).
	 *
	 * @param coeffs  Dense coefficients in increasing exponent order.
	 * @param offset  Exponent of coeffs[0]; may be negative for Laurent basis.
	 * @param params  Basis parameters (Hermite kind, Laguerre/Jacobi
	 * \f$\alpha\f$,β).
	 */
	explicit Polynomial(Vec coeffs,
	                    int offset = 0,
	                    BasisParams<real_type> params = {})
			: coeffs_(std::move(coeffs)), offset_(offset), params_(params) {
		if constexpr (B != Basis::Laurent) {
			if (offset_ != 0) {
				spdlog::warn(
						"Non-zero offset supplied to non-Laurent basis; forcing offset=0.");
				offset_ = 0;
			}
		}
	}

	/**
	 * @brief Construct from an initializer list, optional offset and params.
	 */
	Polynomial(std::initializer_list<Scalar> c,
	           int offset = 0,
	           BasisParams<real_type> params = {})
			: Polynomial(Vec::Map(c.begin(), static_cast<long>(c.size())),
	                 offset,
	                 params) {}

	// Size and exponent range
	/**
	 * @brief Number of stored coefficients (allocated length).
	 */
	[[nodiscard]] auto size() const -> int {
		return static_cast<int>(coeffs_.size());
	}

 protected:
	/**
	 * @brief Internal: return allocated exponent range [emin, emax].
	 */
	[[nodiscard]] auto allocated_range_impl() const -> std::pair<int, int> {
		if (size() == 0) {
			return {0, -1};
		}
		return {offset_, offset_ + size() - 1};
	}

	// Sparse support & min/max orders (by magnitude > tol)
	/**
	 * @brief Return exponents whose coefficient magnitude exceeds tol.
	 */
	auto support_impl(real_type tol) const -> std::vector<int> {
		std::vector<int> idx;
		idx.reserve(static_cast<size_t>(size()));
		for (int i = 0; i < size(); ++i) {
			auto const a = coeffs_[i];
			real_type const mag = std::abs(a);
			if (mag > tol) {
				idx.push_back(offset_ + i);
			}
		}
		return idx;
	}

	/**
	 * @brief Internal: full allocated support (without magnitude filtering).
	 */
	auto support_impl() const -> std::vector<int> {
		std::vector<int> idx =
				ranges::views::iota(offset_, offset_ + coeffs_.rows()) |
				ranges::to_vector;
		return idx;
	}

	/**
	 * @brief Smallest exponent with significant coefficient (>|tol|).
	 */
	auto min_order_impl(real_type tol) const -> std::optional<int> {
		auto s = support_impl(tol);
		if (s.empty()) {
			return std::nullopt;
		}
		return s.front();
	}

	/**
	 * @brief Largest exponent with significant coefficient (>|tol|).
	 */
	auto max_order_impl(real_type tol) const -> std::optional<int> {
		auto s = support_impl(tol);
		if (s.empty()) {
			return std::nullopt;
		}
		return s.back();
	}

	/**
	 * @brief Effective order span: max(minus)min over significant support.
	 */
	auto effective_order_impl(real_type tol) const -> std::optional<int> {
		auto s = support_impl(tol);
		if (s.empty()) {
			return std::nullopt;
		}
		return s.back() - s.front();
	}

	/**
	 * @brief Check conjugate-symmetry of coefficients within tolerance.
	 */
	auto is_symmetric_impl(real_type tol) const -> bool {
		if (size() <= 1) {
			return true;
		}
		if constexpr (B == Basis::Laurent) {
			auto [emin, emax] = allocated_range_impl();
			for (int k = emin; k <= 0 && -k <= emax; ++k) {
				auto const& ak = coeffs_[k - offset_];
				auto const& a_mk = coeffs_[-k - offset_];
				auto diff = ak - (complex_number<Scalar> ? std::conj(a_mk) : a_mk);
				real_type const d = std::abs(diff);
				if (d > tol) {
					return false;
				}
			}
			return true;
		} else {
			for (int i = 0, j = size() - 1; i < j; ++i, --j) {
				auto diff = coeffs_[i] - (complex_number<Scalar> ? std::conj(coeffs_[j])
				                                                 : coeffs_[j]);
				real_type const d = std::abs(diff);
				if (d > tol) {
					return false;
				}
			}
			return true;
		}
	}

	/**
	 * @brief Whether this basis permits negative exponents (Laurent only).
	 */
	static constexpr bool basis_allows_negative_indices() {
		if constexpr (B == Basis::Laurent) {
			return true;
		}
		return false;
	}

	void ensure_capacity_for_exponent(int e) {
		int const lo = offset_;
		int const hi = offset_ + size() - 1;

		if (size() > 0 && e >= lo && e <= hi) {
			return;
		}

		if constexpr (B == Basis::Laurent) {
			if (size() == 0) {
				coeffs_.resize(1);
				coeffs_.setZero();
				offset_ = e;
				return;
			}
			if (e < offset_) {
				int const prepend = offset_ - e;
				Vec newc(prepend + size());
				newc.head(prepend).setZero();
				newc.tail(size()) = coeffs_;
				coeffs_.swap(newc);
				offset_ = e;
			} else {
				int const append = e - hi;
				int const newN = size() + append;
				coeffs_.conservativeResize(newN);
				coeffs_.tail(append).setZero();
			}
		} else {
			// Non-Laurent: only allow nonnegative exponents; negative handled by
			// caller as warn+no-op
			if (e < 0)
				return;
			if (size() == 0) {
				coeffs_.resize(e + 1);
				coeffs_.setZero();
				offset_ = 0;
				return;
			}
			int const hi2 = offset_ + size() - 1;  // typically 0..N-1
			if (e > hi2) {
				int const append = e - hi2;
				int const newN = size() + append;
				coeffs_.conservativeResize(newN);
				coeffs_.tail(append).setZero();
			}
		}
	}

	struct CoeffProxy {
		Polynomial& p;
		int e;

		// Read as value (0 if out-of-range)
		operator Scalar() const { return static_cast<Polynomial const&>(p).at(e); }

		// Assign with auto-grow / warn+no-op for negative on non-Laurent
		CoeffProxy& operator=(Scalar const& v) {
			if constexpr (B == Basis::Laurent) {
				p.ensure_capacity_for_exponent(e);
				p.coeffs_[e - p.offset_] = v;
			} else {
				if (e < 0) {
					spdlog::warn(
							"Attempt to set coefficient at negative exponent {} on "
							"non-Laurent basis {}; ignoring.",
							e, static_cast<int>(B));
					return *this;  // no-op
				}
				p.ensure_capacity_for_exponent(e);
				p.coeffs_[e - p.offset_] = v;
			}
			return *this;
		}

		CoeffProxy& operator+=(Scalar const& v) {
			*this = Scalar(Scalar(*this) + v);
			return *this;
		}

		CoeffProxy& operator-=(Scalar const& v) {
			*this = Scalar(Scalar(*this) - v);
			return *this;
		}
	};

 public:
	// Dense coefficient accessor for *all* bases (exposes underlying storage)
	auto coeffs_dense() -> Vec& { return coeffs_; }
	auto coeffs_dense() const -> Vec const& { return coeffs_; }

	// Basis-specific "coeffs()" API:
	//  - Laurent: returns a sparse map<int, Scalar> snapshot (exponent -> coeff).
	//  - Other bases: returns the Eigen vector.
	template <Basis BB = B>
		requires(BB == Basis::Laurent)
	auto coeffs() const -> std::map<int, Scalar> {
		std::map<int, Scalar> out;
		for (int i = 0; i < size(); ++i) {
			int const e = offset_ + i;
			out.emplace(e, coeffs_[i]);
		}
		return out;
	}

	template <Basis BB = B>
		requires(BB != Basis::Laurent)
	auto coeffs() -> Vec& {
		return coeffs_;
	}

	template <Basis BB = B>
		requires(BB != Basis::Laurent)
	auto coeffs() const -> Vec const& {
		return coeffs_;
	}

	// Offset is meaningful for Laurent
	[[nodiscard]] auto offset() const -> int { return offset_; }
	auto params() const -> BasisParams<real_type> const& { return params_; }

	// READ: zero if out-of-range (any basis)
	/**
	 * @brief Bounds-checked coefficient access by exponent.
	 *
	 * For bases that disallow negative exponents, requesting e<0 throws.
	 * @throws std::out_of_range if exponent outside the allocated range.
	 */
	auto at(int exponent) const -> Scalar {
		int const i = exponent - offset_;
		if (i < 0 || i >= size()) {
			return Scalar{};
		}
		return coeffs_[i];
	}

	// WRITE: like std::vector::at — throws if not currently stored in the buffer,
	// or if exponent is not supported by this basis.
	auto at(int exponent) -> Scalar& {
		// Basis support check
		if (!basis_allows_negative_indices() && exponent < 0) {
			throw std::out_of_range("negative exponent not supported by this basis");
		}
		int const i = exponent - offset_;
		if (i < 0 || i >= size()) {
			throw std::out_of_range(
					"coefficient index is outside the allocated range");
		}
		return coeffs_[i];
	}

	template <typename Self>
	/**
	 * @brief Coefficient access by exponent (read or write via proxy).
	 *
	 * Const objects return by value and clamp to zero outside support; mutable
	 * objects return a proxy enabling sparse-like writes that grow the range.
	 */
	auto operator[](this Self& self, int exponent) {
		using P = std::remove_reference_t<Self>;  // P is Polynomial<Scalar,B> [cv
		// stripped]
		using ScalarT = typename P::scalar_type;

		if constexpr (std::is_const_v<P>) {
			// read path (const): return by value, zero if outside support
			return static_cast<ScalarT>(self.at(exponent));
		} else {
			// write-capable path: return proxy
			return typename P::CoeffProxy{self, exponent};
		}
	}

	/**
	 * @brief Extract sub-polynomial with exponents in [m, n] (inclusive).
	 */
	auto truncate(int m, int n) const -> Polynomial {
		auto cs = ranges::views::iota(m, n + 1) |
		          ranges::views::transform([this](int const e) -> Scalar {
								return this->operator[](e);
							}) |
		          ranges::to_vector;
		auto c_vec =
				Eigen::Map<Vec>(cs.data(), static_cast<Eigen::Index>(cs.size()));

		return Polynomial{std::move(c_vec), m, params_};
	}

	/**
	 * @brief Euclidean norm of the coefficient vector.
	 */
	auto l2_norm() const -> Scalar { return coeffs_dense().template lpNorm<2>(); }

	// ----------------------------------------------------------------------------------------
	// Arithmetic (same basis only)
	// ----------------------------------------------------------------------------------------
	friend auto operator+(Polynomial const& a, Polynomial const& b)
			-> Polynomial {
		if (a.size() == 0) {
			return b;
		}
		if (b.size() == 0) {
			return a;
		}

		auto [emin_a, emax_a] = a.allocated_range_impl();
		auto [emin_b, emax_b] = b.allocated_range_impl();
		int const emin = std::min(emin_a, emin_b);
		int const emax = std::max(emax_a, emax_b);
		int const n = emax - emin + 1;

		Vec c = Vec::Zero(n);
		for (int e = emin; e <= emax; ++e) {
			c[e - emin] = a.at(e) + b.at(e);
		}

		return Polynomial{std::move(c), emin, a.params_};
	}

	friend auto operator-(Polynomial const& a, Polynomial const& b)
			-> Polynomial {
		if (a.size() == 0) {
			return Polynomial{-b.coeffs_, b.offset_, b.params_};
		}
		if (b.size() == 0) {
			return a;
		}

		auto [emin_a, emax_a] = a.allocated_range_impl();
		auto [emin_b, emax_b] = b.allocated_range_impl();
		int const emin = std::min(emin_a, emin_b);
		int const emax = std::max(emax_a, emax_b);
		int const n = emax - emin + 1;

		Vec c = Vec::Zero(n);
		for (int e = emin; e <= emax; ++e) {
			c[e - emin] = a.at(e) - b.at(e);
		}

		return Polynomial{std::move(c), emin, a.params_};
	}

	friend auto operator*(Scalar s, Polynomial const& p) -> Polynomial {
		return Polynomial{p.coeffs_ * s, p.offset_, p.params_};
	}

	friend auto operator*(Polynomial const& p, Scalar s) -> Polynomial {
		return s * p;
	}

	friend auto operator*(Polynomial const& a, Polynomial const& b)
			-> std::expected<Polynomial, PolynomialError> {
		return multiply(a, b);
	}

 protected:
	// ----------------------------------------------------------------------------------------
	// Derivative / Integral (return same basis when possible; fall back via
	// Monomial)
	// ----------------------------------------------------------------------------------------
	auto derivative_impl() const -> std::expected<Polynomial, PolynomialError> {
		if constexpr (B == Basis::Monomial) {
			if (size() == 0) {
				return Polynomial{};
			}
			if (size() == 1) {
				return Polynomial{Vec::Zero(0), 0, params_};
			}
			Vec c(size() - 1);
			for (int i = 1; i < size(); ++i) {
				c[i - 1] = Scalar(i) * coeffs_[i];
			}
			return Polynomial{std::move(c), 0, params_};
		} else if constexpr (B == Basis::Laurent) {
			int const n = size();
			if (n == 0) {
				return Polynomial{};
			}
			Vec c(n);  // same length; shift offset down
			for (int i = 0; i < n; ++i) {
				int const e = offset_ + i;
				c[i] = Scalar(e) * coeffs_[i];  // d/dx x^e = e x^{e-1}
			}
			return Polynomial{std::move(c), offset_ - 1, params_};
		} else {
			auto m = this->template convert_to<Basis::Monomial>();
			if (!m) {
				return std::unexpected(m.error());
			}
			auto md = m->derivative();
			if (!md) {
				return std::unexpected(md.error());
			}
			return md->template convert_to<B>();
		}
	}

	auto integral_impl() const -> std::expected<Polynomial, PolynomialError> {
		if constexpr (B == Basis::Monomial) {
			int const n = size();
			Vec c(n + 1);
			c.setZero();
			for (int i = 0; i < n; ++i) {
				c[i + 1] = coeffs_[i] / Scalar(i + 1);  // C=0
			}
			return Polynomial{std::move(c), 0, params_};
		} else if constexpr (B == Basis::Laurent) {
			auto [emin, emax] = allocated_range_impl();
			if (emin <= -1 && -1 <= emax) {
				auto const a_m1 = at(-1);
				real_type const mag = std::abs(a_m1);
				if (mag > machine_threshold<Scalar>()) {
					return std::unexpected(PolynomialError::InvalidArgument);  // log term
				}
			}
			int const n = size();
			Vec c(n);  // same length; shift offset up
			c.setZero();
			for (int i = 0; i < n; ++i) {
				int const e = offset_ + i;
				if (e == -1) {
					continue;
				}
				auto c_clamp = [](Scalar val) {
					auto tol = machine_threshold<Scalar>();
					return (std::abs(val) > tol) ? val : Scalar{0};
				}(coeffs_[i]);
				c[i] = c_clamp / Scalar(e + 1);  // ∫ x^e dx = x^{e+1}/(e+1)
			}
			return Polynomial{std::move(c), offset_ + 1, params_};
		} else {
			auto m = this->template convert_to<Basis::Monomial>();
			if (!m) {
				return std::unexpected(m.error());
			}
			auto mi = m->integral_impl();
			if (!mi) {
				return std::unexpected(mi.error());
			}
			return mi->template convert_to<B>();
		}
	}

	// ----------------------------------------------------------------------------------------
	// Composition: p(q(x)) — implemented in monomial via Horner; others convert
	// ----------------------------------------------------------------------------------------
	auto compose_impl(Polynomial const& inner)
			-> std::expected<Polynomial, PolynomialError> {
		if constexpr (B == Basis::Monomial) {
			Polynomial acc{Vec::Zero(1), 0, params_};  // 0
			for (int i = size() - 1; i >= 0; --i) {
				auto tmp = acc * inner;
				if (!tmp) {
					return std::unexpected(tmp.error());
				}
				acc = tmp.value();
				acc = acc + Polynomial{Vec::Constant(1, coeffs_[i]), 0, params_};
			}
			return acc;
		} else {
			auto this_m = this->template convert_to<Basis::Monomial>();
			auto inner_m = inner.template convert_to<Basis::Monomial>();
			if (!this_m || !inner_m) {
				return std::unexpected(PolynomialError::UnsupportedBasisConversion);
			}
			auto out_m = this_m->compose_impl(inner_m.value());
			if (!out_m) {
				return std::unexpected(out_m.error());
			}
			return out_m->template convert_to<B>();
		}
	}

	// Remove leading/trailing ~zeros with range-v3 + std::span, update offset_ to
	// preserve semantics.
	void trim_impl(real_type tol) {
		namespace rs = ranges;
		namespace rv = ranges::views;

		int const n = size();
		if (n == 0) {
			offset_ = 0;
			return;
		}

		auto is_small = [&](Scalar const& a) -> bool { return std::abs(a) <= tol; };

		// span over contiguous Eigen storage
		std::span<Scalar const> s{coeffs_.data(), static_cast<size_t>(n)};

		// count leading/trailing “small” using functional views
		int lead{};
		if constexpr (B == Basis::Laurent) {
			lead = static_cast<int>(rs::distance(s | rv::take_while(is_small)));
		} else {
			lead = 0;
		}
		if (lead == n) {
			// all zero → canonicalize to empty/offset=0
			coeffs_.resize(0);
			offset_ = 0;
			return;
		}
		int const trail = static_cast<int>(
				rs::distance((s | rv::reverse) | rv::take_while(is_small)));
		int const keep = n - lead - trail;

		// materialize middle window once
		Eigen::VectorX<Scalar> newc = coeffs_.segment(lead, keep);
		coeffs_.swap(newc);

		// shift logical exponents only for bases that have a meaningful offset
		// range
		if constexpr (B == Basis::Laurent || B == Basis::Monomial) {
			offset_ += lead;
		} else {
			// Chebyshev/Hermite/Laguerre/Jacobi: offset remains 0 by design
		}
	}

	auto trimmed_impl(real_type tol) const -> Polynomial {
		Polynomial out = *this;
		out.trim_impl(tol);
		return out;
	}

	auto shift_impl(int offset) -> void { offset_ += offset; }

 public:
	// ----------------------------------------------------------------------------------------
	// Basis conversion
	// ----------------------------------------------------------------------------------------
	template <Basis To>
	auto convert_to() const
			-> std::expected<Polynomial<Scalar, To>, PolynomialError> {
		namespace views = ranges::views;
		if constexpr (To == B) {
			return Polynomial<Scalar, To>{coeffs_, offset_, params_};
		} else if constexpr (B == Basis::Chebyshev && To == Basis::Monomial) {
			return chebyshev_to_monomial(*this);
		} else if constexpr (B == Basis::Monomial && To == Basis::Chebyshev) {
			return monomial_to_chebyshev(*this);
		} else if constexpr (B == Basis::Laurent && To == Basis::Monomial) {
			auto [emin, _] = allocated_range_impl();
			if (emin < 0) {
				return std::unexpected(PolynomialError::UnsupportedBasisConversion);
			}
			return Polynomial<Scalar, Basis::Monomial>{coeffs_, 0, params_};
		} else if constexpr (B == Basis::Chebyshev && To == Basis::Laurent) {
			auto const new_coeffs =
					views::concat(views::reverse(coeffs_), views::drop(coeffs_, 1)) |
					ranges::to_vector;
			Vec new_vec = Eigen::Map<Vec const>(
					new_coeffs.data(), static_cast<Eigen::Index>(new_coeffs.size()));
			Polynomial<Scalar, Basis::Laurent> out(
					std::move(new_vec), -static_cast<int>(coeffs_.rows()) + 1, params_);
			out[0] = Scalar{2} * out[0];
			return (Scalar{1} / Scalar{2}) * out;
		} else if constexpr (B == Basis::Laurent && To == Basis::Chebyshev) {
			for (int k : this->support()) {
				if (std::abs(this->at(k) - this->at(-k)) >
				    machine_threshold<Scalar>()) {
					return std::unexpected(PolynomialError::UnsupportedBasisConversion);
					;
				}
			}

			Vec n_coeffs = coeffs_(Eigen::seq(-offset_, Eigen::indexing::last)) * Scalar{2};
			n_coeffs(0) /= Scalar{2};
			return Polynomial<Scalar, Basis::Chebyshev>{std::move(n_coeffs), 0,
			                                            params_};

		} else if constexpr (B == Basis::Monomial && To == Basis::Laurent) {
			return Polynomial<Scalar, Basis::Laurent>{coeffs_, 0, params_};
		} else if constexpr (B == Basis::Monomial &&
		                     (To == Basis::Hermite || To == Basis::Laguerre ||
		                      To == Basis::Jacobi)) {
			return monomial_to_orthogonal<To>(*this);
		} else if constexpr ((B == Basis::Hermite || B == Basis::Laguerre ||
		                      B == Basis::Jacobi) &&
		                     To == Basis::Monomial) {
			return orthogonal_to_monomial<B>(*this);
		} else {
			auto to_m = this->template convert_to<Basis::Monomial>();
			if (!to_m) {
				return std::unexpected(PolynomialError::UnsupportedBasisConversion);
			}
			if constexpr (To == Basis::Monomial) {
				return Polynomial<Scalar, To>{to_m->coeffs_, 0, params_};
			}
			return to_m->template convert_to<To>();
		}
	}

 private:
	// =======================================
	// Basis transforms
	// =======================================

	static auto chebyshev_to_monomial(Polynomial const& p)
			-> std::expected<Polynomial<Scalar, Basis::Monomial>, PolynomialError> {
		int const n = p.size();
		if (n == 0) {
			return Polynomial<Scalar, Basis::Monomial>{};
		}
		auto vec_coeff = chebyshev::chebyshev_to_monomial(p.coeffs());
		return Polynomial<Scalar, Basis::Monomial>{std::move(vec_coeff), 0,
		                                           p.params_};
	}

	static auto monomial_to_chebyshev(Polynomial const& p)
			-> std::expected<Polynomial<Scalar, Basis::Chebyshev>, PolynomialError> {
		int const n = p.size();
		if (n == 0) {
			return Polynomial<Scalar, Basis::Chebyshev>{};
		}
		auto vec_coeff = chebyshev::monomial_to_chebyshev(p.coeffs());
		return Polynomial<Scalar, Basis::Chebyshev>{std::move(vec_coeff), 0,
		                                            p.params_};
	}

	template <Basis To>
	static auto monomial_to_orthogonal(Polynomial const& p)
			-> std::expected<Polynomial<Scalar, To>, PolynomialError> {
		static_assert(To == Basis::Hermite || To == Basis::Laguerre ||
		              To == Basis::Jacobi);
		int const n = p.size();
		if (n == 0) {
			return Polynomial<Scalar, To>{};
		}

		// Build lower-triangular matrix L: mon = L * ortho
		std::vector<Eigen::VectorX<Scalar>> P(static_cast<size_t>(n),
		                                      Eigen::VectorX<Scalar>::Zero(n));

		auto shift_x = [&](Eigen::VectorX<Scalar> const& v) {
			Eigen::VectorX<Scalar> o = Eigen::VectorX<Scalar>::Zero(n);
			for (int i = 0; i + 1 < n; ++i) {
				o[i + 1] = v[i];
			}
			return o;
		};

		if constexpr (To == Basis::Hermite) {
			bool const phys = (p.params_.hermite_kind == 1);
			P[0][0] = Scalar{1};
			if (n > 1) {
				P[1][1] = Scalar{1};
			}
			for (std::uint32_t k = 1; k + 1 < static_cast<size_t>(n); ++k) {
				if (phys) {
					P[k + 1] = Scalar(2) * shift_x(P[k]) - Scalar(2 * k) * P[k - 1];
				} else {
					P[k + 1] = shift_x(P[k]) - Scalar(k) * P[k - 1];
				}
			}
		} else if constexpr (To == Basis::Laguerre) {
			real_type const a = p.params_.laguerre_alpha;
			P[0][0] = Scalar{1};
			if (n > 1) {
				P[1][0] = Scalar(1 + a);
				P[1][1] = Scalar(-1);
			}
			for (std::uint32_t k = 1; k + 1 < static_cast<size_t>(n); ++k) {
				P[k + 1] = ((Scalar((2 * k) + 1 + a) * P[k] - shift_x(P[k])) -
				            Scalar(k + a) * P[k - 1]) /
				           Scalar(k + 1);
			}
		} else {
			// Jacobi
			real_type const a = p.params_.jacobi_alpha;
			real_type const b = p.params_.jacobi_beta;
			P[0][0] = Scalar{1};
			if (n > 1) {
				P[1][0] = Scalar((a - b) / 2), P[1][1] = Scalar((a + b + 2) / 2);
			}
			for (std::uint32_t k = 1; k + 1 < static_cast<size_t>(n); ++k) {
				real_type k2ab = (2 * k) + a + b;
				real_type A_temp =
						((k2ab + 1) * (k2ab + 2)) / (2.0 * (k + 1) * (k + a + b + 1));
				real_type B_temp = (a * a - b * b) / (2.0 * (k + 1) * (k + a + b + 1));
				real_type C_temp = ((k + a) * (k + b)) / ((k + 1) * (k + a + b + 1));
				P[k + 1] = Scalar(A_temp) * shift_x(P[k]) + Scalar(B_temp) * P[k] -
				           Scalar(C_temp) * P[k - 1];
			}
		}
		// Build M with columns = monomial coefficients of basis polynomials.
		Eigen::MatrixX<Scalar> M = Eigen::MatrixX<Scalar>::Zero(n, n);
		for (int j = 0; j < n; ++j) {
			M.col(j) = P[static_cast<size_t>(j)];
		}
		// Solve M * c = mon  (least squares for robustness)
		Eigen::BDCSVD<Eigen::MatrixX<Scalar>, Eigen::ComputeThinU | Eigen::ComputeThinV> svd(M);
		Eigen::VectorX<Scalar> c = svd.solve(p.coeffs_);

		return Polynomial<Scalar, To>{std::move(c), 0, p.params_};
	}

	template <Basis From>
	static auto orthogonal_to_monomial(Polynomial<Scalar, From> const& p)
			-> std::expected<Polynomial<Scalar, Basis::Monomial>, PolynomialError> {
		static_assert(From == Basis::Hermite || From == Basis::Laguerre ||
		              From == Basis::Jacobi);
		// Mirror of above: expand basis polynomials into monomials then combine.
		int const n = p.size();
		if (n == 0) {
			return Polynomial<Scalar, Basis::Monomial>{};
		}

		std::vector<Eigen::VectorX<Scalar>> P(static_cast<size_t>(n),
		                                      Eigen::VectorX<Scalar>::Zero(n));
		auto shift_x = [&](Eigen::VectorX<Scalar> const& v) {
			Eigen::VectorX<Scalar> o = Eigen::VectorX<Scalar>::Zero(n);
			for (int i = 0; i + 1 < n; ++i) {
				o[i + 1] = v[i];
			}
			return o;
		};

		if constexpr (From == Basis::Hermite) {
			bool const phys = (p.params_.hermite_kind == 1);
			P[0][0] = Scalar{1};
			if (n > 1) {
				P[1][1] = Scalar{1};
			}
			for (std::uint32_t k = 1; k + 1 < static_cast<std::uint32_t>(n); ++k) {
				if (phys) {
					P[k + 1] = Scalar(2) * shift_x(P[k]) - Scalar(2 * k) * P[k - 1];
				} else {
					P[k + 1] = shift_x(P[k]) - Scalar(k) * P[k - 1];
				}
			}
		} else if constexpr (From == Basis::Laguerre) {
			real_type const a = p.params_.laguerre_alpha;
			P[0][0] = Scalar{1};
			if (n > 1) {
				P[1][0] = Scalar(1 + a);
				P[1][1] = Scalar(-1);
			}
			for (std::uint32_t k = 1; k + 1 < static_cast<std::uint32_t>(n); ++k) {
				P[k + 1] = ((Scalar((2 * k) + 1 + a) * P[k] - shift_x(P[k])) -
				            (Scalar(k) + a) * P[k - 1]) /
				           Scalar(k + 1);
			}
		} else {
			// Jacobi
			real_type const a = p.params_.jacobi_alpha;
			real_type const b = p.params_.jacobi_beta;
			P[0][0] = Scalar{1};
			if (n > 1) {
				P[1][0] = Scalar((a - b) / 2), P[1][1] = Scalar((a + b + 2) / 2);
			}
			for (std::uint32_t k = 1; k + 1 < static_cast<std::uint32_t>(n); ++k) {
				real_type k2ab = (2 * k) + a + b;
				real_type A_temp =
						((k2ab + 1) * (k2ab + 2)) / (2.0 * (k + 1) * (k + a + b + 1));
				real_type B_temp = (a * a - b * b) / (2.0 * (k + 1) * (k + a + b + 1));
				real_type C_temp = ((k + a) * (k + b)) / ((k + 1) * (k + a + b + 1));
				P[(k + 1)] = Scalar(A_temp) * shift_x(P[k]) + Scalar(B_temp) * P[k] -
				             Scalar(C_temp) * P[(k - 1)];
			}
		}

		Eigen::VectorX<Scalar> mon = Eigen::VectorX<Scalar>::Zero(n);
		for (int k = 0; k < n; ++k) {
			mon += p.coeffs_[k] * P[static_cast<size_t>(k)];
		}

		return Polynomial<Scalar, Basis::Monomial>{std::move(mon), 0, p.params_};
	}

	Vec coeffs_;
	int offset_ = 0;  // only meaningful for Laurent
	BasisParams<real_type> params_{};
};

// =================================
// Multiplication kernels
// =================================

// --- Monomial & Laurent: FFT convolution with explicit 1/Nfft normalization
template <typename Scalar, Basis B>
	requires(B == Basis::Monomial || B == Basis::Laurent)
auto multiply(Polynomial<Scalar, B> const& a, Polynomial<Scalar, B> const& b)
		-> std::expected<Polynomial<Scalar, B>, PolynomialError> {
	using real_type = real_t<Scalar>;
	using complex_type = std::complex<real_type>;

	auto [emin_a, emax_a] = a.allocated_range();
	auto [emin_b, emax_b] = b.allocated_range();
	int const emin = emin_a + emin_b;
	int const n = a.size() + b.size() - 1;
	if (n <= 0) {
		return Polynomial<Scalar, B>{};
	}

	if (a.size() == 1) {
		auto a_coeff = a.coeffs_dense()[0];
		auto b_coeffs = b.coeffs_dense();

		return Polynomial<Scalar, B>(a_coeff * b_coeffs, emin, b.params());
	}
	if (b.size() == 1) {
		auto b_coeff = b.coeffs_dense()[0];
		auto a_coeffs = a.coeffs_dense();

		return Polynomial<Scalar, B>(b_coeff * a_coeffs, emin, a.params());
	}

	auto const Nfft = std::bit_ceil<size_t>(static_cast<size_t>(n));

	// FFT (unscaled both ways) + explicit 1/Nfft to be portable
	Eigen::FFT<real_type> fft;
	fft.SetFlag(Eigen::FFT<real_type>::Unscaled);

	Eigen::VectorX<complex_type> va(Nfft);
	Eigen::VectorX<complex_type> vb(Nfft);
	va.setZero();
	vb.setZero();

	// Load data into complex buffers
	for (int i = 0; i < a.size(); ++i) {
		if constexpr (complex_number<Scalar>) {
			va[i] =
					complex_type(a.coeffs_dense()[i].real(), a.coeffs_dense()[i].imag());
		} else {
			va[i] = complex_type(static_cast<real_type>(a.coeffs_dense()[i]),
			                     real_type{0});
		}
	}
	for (int i = 0; i < b.size(); ++i) {
		if constexpr (complex_number<Scalar>) {
			vb[i] =
					complex_type(b.coeffs_dense()[i].real(), b.coeffs_dense()[i].imag());
		} else {
			vb[i] = complex_type(static_cast<real_type>(b.coeffs_dense()[i]),
			                     real_type{0});
		}
	}

	Eigen::VectorX<complex_type> fa(Nfft);
	Eigen::VectorX<complex_type> fb(Nfft);
	fft.fwd(fa, va);
	fft.fwd(fb, vb);

	Eigen::VectorX<complex_type> fc = (fa.array() * fb.array()).matrix();

	Eigen::VectorX<complex_type> vc(Nfft);
	fft.inv(vc, fc);

	real_type const invN = real_type(1) / real_type(Nfft);
	vc *= invN;

	typename Polynomial<Scalar, B>::Vec c(n);
	for (int i = 0; i < n; ++i) {
		if constexpr (complex_number<Scalar>) {
			c[i] = Scalar(vc[i].real(), vc[i].imag());
		} else {
			c[i] = static_cast<Scalar>(vc[i].real());
		}
	}

	return Polynomial<Scalar, B>{std::move(c), emin, a.params()};
}

// --- Chebyshev (real): DCT-III to values, pointwise multiply, DCT-II back
// (orthonormal) ---
template <typename Scalar, Basis B>
	requires(B == Basis::Chebyshev && !complex_number<Scalar>)
auto multiply(Polynomial<Scalar, B> const& a, Polynomial<Scalar, B> const& b)
		-> std::expected<Polynomial<Scalar, B>, PolynomialError> {
	using real_type = real_t<Scalar>;
	using real_vec = Eigen::VectorX<real_type>;
	using scalar_vec = typename Polynomial<Scalar, B>::Vec;

	int const na = a.size();
	int const nb = b.size();
	if (na == 0 || nb == 0) {
		return Polynomial<Scalar, B>{};
	}
	int const N = na + nb - 1;

	scalar_vec ac = scalar_vec::Zero(N);
	ac.head(na) = a.coeffs_dense();
	scalar_vec bc = scalar_vec::Zero(N);
	bc.head(nb) = b.coeffs_dense();

	auto scale_to_dct3 = [&](scalar_vec const& c) -> real_vec {
		real_vec X = c.template cast<real_type>();
		real_type const s = std::sqrt(real_type(2) / real_type(N));
		if (N > 0) {
			X[0] /=
					(s / std::numbers::sqrt2_v<real_type>);  // divide by s*\f$\alpha\f$0
		}
		for (int k = 1; k < N; ++k) {
			X[k] /= s;  // divide by s*\f$\alpha\f$k
		}
		return X;
	};

	real_vec Xa = scale_to_dct3(ac);
	real_vec Xb = scale_to_dct3(bc);

	// Values on Gauss nodes
	auto ya = utils::transform::dct3(Xa);
	auto yb = utils::transform::dct3(Xb);

	real_vec y = (ya.array() * yb.array()).matrix();

	// Back to Chebyshev coefficients
	auto Xc = utils::transform::dct2(y);

	auto scale_from_dct2 = [&](real_vec const& X) -> scalar_vec {
		real_vec c = X;
		real_type const s = std::sqrt(real_type(2) / real_type(N));
		if (N > 0) {
			c[0] *=
					(s /
			     std::numbers::sqrt2_v<real_type>);  // multiply by s*\f$\alpha\f$0
		}
		for (int k = 1; k < N; ++k) {
			c[k] *= s;  // multiply by s*\f$\alpha\f$k
		}
		return c.template cast<Scalar>();
	};

	scalar_vec c = scale_from_dct2(Xc);
	return Polynomial<Scalar, B>{std::move(c), a.offset() + b.offset(),
	                             a.params()};
}

// --- Chebyshev (complex): identity T_m T_n = ½(T_{m+n}+T_|m-n|) ---
template <typename Scalar, Basis B>
	requires(B == Basis::Chebyshev && complex_number<Scalar>)
auto multiply(Polynomial<Scalar, B> const& a, Polynomial<Scalar, B> const& b)
		-> std::expected<Polynomial<Scalar, B>, PolynomialError> {
	using Vec = typename Polynomial<Scalar, B>::Vec;
	int const na = a.size();
	int const nb = b.size();
	if (na == 0 || nb == 0) {
		return Polynomial<Scalar, B>{};
	}

	Vec c = Vec::Zero(na + nb - 1);
	for (int i = 0; i < na; ++i) {
		for (int j = 0; j < nb; ++j) {
			auto prod = a.coeffs_dense()[i] * b.coeffs_dense()[j];
			c[i + j] += Scalar(0.5) * prod;
			c[std::abs(i - j)] += Scalar(0.5) * prod;
		}
	}
	return Polynomial<Scalar, B>{std::move(c), a.offset() + b.offset(),
	                             a.params()};
}

// --- Hermite: linearization (probabilists/physicists) ---
template <typename Scalar, Basis B>
	requires(B == Basis::Hermite)
auto multiply(Polynomial<Scalar, B> const& a, Polynomial<Scalar, B> const& b)
		-> std::expected<Polynomial<Scalar, B>, PolynomialError> {
	using Vec = typename Polynomial<Scalar, B>::Vec;
	int const na = a.size();
	int const nb = b.size();
	if (na == 0 || nb == 0) {
		return Polynomial<Scalar, B>{};
	}

	bool const phys = (a.params().hermite_kind == 1);
	Vec out = Vec::Zero(na + nb - 1);

	auto binom = [](int n, int k) -> long double {
		if (k < 0 || k > n) {
			return 0.L;
		}
		if (k == 0 || k == n) {
			return 1.L;
		}
		long double r = 1;
		for (int i = 1; i <= k; ++i) {
			r = r * (n - k + i) / i;
		}
		return r;
	};
	auto fact = [](int k) -> long double {
		long double r = 1;
		for (int i = 2; i <= k; ++i) {
			r *= i;
		}
		return r;
	};

	for (int m = 0; m < na; ++m) {
		for (int n = 0; n < nb; ++n) {
			auto const am = a.coeffs_dense()[m];
			auto const bn = b.coeffs_dense()[n];
			int const t = std::min(m, n);
			for (int k = 0; k <= t; ++k) {
				long double coef = fact(k) * binom(m, k) * binom(n, k);
				if (phys) {
					coef *= std::ldexp(1.L, k);  // 2^k
				}
				int const deg = m + n - (2 * k);
				out[deg] += Scalar(coef) * am * bn;
			}
		}
	}
	return Polynomial<Scalar, B>{std::move(out), a.offset() + b.offset(),
	                             a.params()};
}

// --- Default fallback for other bases: convert -> Monomial -> multiply ->
// convert back ---
template <typename Scalar, Basis B>
	requires(B != Basis::Monomial && B != Basis::Laurent &&
           B != Basis::Chebyshev && B != Basis::Hermite)
auto multiply(Polynomial<Scalar, B> const& a, Polynomial<Scalar, B> const& b)
		-> std::expected<Polynomial<Scalar, B>, PolynomialError> {
	auto am = a.template convert_to<Basis::Monomial>();
	auto bm = b.template convert_to<Basis::Monomial>();
	if (!am || !bm) {
		return std::unexpected(PolynomialError::UnsupportedBasisConversion);
	}

	auto cm = multiply(am.value(), bm.value());
	if (!cm) {
		return std::unexpected(cm.error());
	}

	return cm->template convert_to<B>();
}

// =========================
// evaluation kernels
// =========================

// --- Monomial: Horner ---
/**
 * @brief Evaluate in monomial basis via Horner’s method.
 */
template <typename PolyScalar, Basis B, typename Scalar>
	requires(B == Basis::Monomial)
auto evaluate(Polynomial<PolyScalar, B> const& p, Scalar const& x)
		-> evaluation_result_t<typename Polynomial<PolyScalar, B>::Vec, Scalar> {
	using result_type =
			evaluation_result_t<typename Polynomial<PolyScalar, B>::Vec, Scalar>;
	result_type acc = Scalar{};
	for (int i = p.size() - 1; i >= 0; --i) {
		acc = static_cast<result_type>(p.coeffs_dense()[i]) + x * acc;
	}
	return acc;
}

/**
 * @brief Evaluate in Laurent basis via Horner on shifted exponents.
 *
 * Computes \f$P(x)=x^{m}\sum_{k=0}^{n-1} c_k x^k\f$ where \f$m\f$ is the
 * Laurent offset. This avoids per-term `pow` calls in hot paths.
 * Guards against x=0 with negative exponents for real x by returning +∞.
 */
template <typename PolyScalar, Basis B, typename Scalar>
	requires(B == Basis::Laurent)
auto evaluate(Polynomial<PolyScalar, B> const& p, Scalar const& x)
		-> evaluation_result_t<typename Polynomial<PolyScalar, B>::Vec, Scalar> {
	using real_type = real_t<Scalar>;
	using result_type =
			evaluation_result_t<typename Polynomial<PolyScalar, B>::Vec, Scalar>;
	auto const n = p.size();
	if (n == 0) {
		return result_type{};
	}

	int const emin = p.offset();
	if constexpr (!complex_number<Scalar>) {
		if (emin < 0 && x == Scalar{0}) {
			spdlog::error("Laurent evaluate at 0 with negative order");
			return result_type{std::numeric_limits<real_type>::infinity()};
		}
	}

	auto pow_nonnegative = [](result_type base, int exp) -> result_type {
		result_type out = result_type{1};
		while (exp > 0) {
			if ((exp & 1) != 0) {
				out *= base;
			}
			exp >>= 1;
			if (exp > 0) {
				base *= base;
			}
		}
		return out;
	};

	// Horner on the non-negative part: q(x) = sum_i c_i x^i
	result_type q = static_cast<result_type>(p.coeffs_dense()[n - 1]);
	for (int i = n - 2; i >= 0; --i) {
		q = static_cast<result_type>(p.coeffs_dense()[i]) +
		    (result_type{x} * q);
	}

	if (emin == 0) {
		return q;
	}
	if (emin > 0) {
		return q * pow_nonnegative(result_type{x}, emin);
	}

	auto denom = pow_nonnegative(result_type{x}, -emin);
	return q / denom;
}

/**
 * @brief Evaluate Chebyshev expansion using Clenshaw’s algorithm.
 */
template <typename PolyScalar, Basis B, typename Scalar>
	requires(B == Basis::Chebyshev)
auto evaluate(Polynomial<PolyScalar, B> const& p, Scalar const& x)
		-> evaluation_result_t<typename Polynomial<PolyScalar, B>::Vec, Scalar> {
	return chebyshev::evaluate_chebyshev(p.coeffs_dense(), x);
}

/**
 * @brief Evaluate Hermite expansion via three-term recurrence.
 *
 * Supports probabilists (He_n) and physicists (H_n) variants selected by
 * `BasisParams.hermite_kind`.
 */
template <typename PolyScalar, Basis B, typename Scalar>
	requires(B == Basis::Hermite)
auto evaluate(Polynomial<PolyScalar, B> const& p, Scalar const& x)
		-> evaluation_result_t<typename Polynomial<PolyScalar, B>::Vec, Scalar> {
	using result_type =
			evaluation_result_t<typename Polynomial<PolyScalar, B>::Vec, Scalar>;

	auto size = p.size();
	auto const& coeffs = p.coeffs_dense();

	if (size == 0) {
		return result_type{};
	}
	if (size == 1) {
		return result_type{coeffs[0]};
	}
	bool const phys = (p.params().hermite_kind == 1);
	result_type y0 = result_type{1};
	result_type y1 = phys ? result_type(2) * result_type(x) : result_type(x);
	result_type acc = (coeffs[0] * y0) + (coeffs[1] * y1);
	for (int n = 1; n + 1 < size; ++n) {
		result_type y2 = phys ? ((result_type(2) * result_type(x) * y1) -
		                         (result_type(2 * n) * y0))
		                      : ((result_type(x) * y1) - (result_type(n) * y0));
		acc += coeffs[n + 1] * y2;
		y0 = y1;
		y1 = y2;
	}
	return acc;
}

/**
 * @brief Evaluate Laguerre(\f$\alpha\f$) expansion via three-term recurrence.
 *
 * Uses \f$L_0=1, L_1=1+\alpha−x\f$ and \f$(k+1)L_{k+1}=(2k+1+\alpha−x)L_k −
 * (k+\alpha)L_{k−1}\f$.
 */
template <typename PolyScalar, Basis B, typename Scalar>
	requires(B == Basis::Laguerre)
auto evaluate(Polynomial<PolyScalar, B> const& p, Scalar const& x)
		-> evaluation_result_t<typename Polynomial<PolyScalar, B>::Vec, Scalar> {
	using result_type =
			evaluation_result_t<typename Polynomial<PolyScalar, B>::Vec, Scalar>;

	using real_type = real_t<Scalar>;
	auto size = p.size();
	auto const& coeffs = p.coeffs_dense();

	real_type const a = p.params().laguerre_alpha;
	if (size == 0) {
		return result_type{};
	}
	result_type L0 = result_type{1};
	if (size == 1) {
		return result_type{coeffs[0]} * L0;
	}
	result_type L1 = result_type(1 + a) - result_type(x);
	result_type acc = (coeffs[0] * L0) + (coeffs[1] * L1);
	for (int k = 1; k + 1 < size; ++k) {
		result_type L2 = ((result_type((2 * k) + 1 + a) - result_type(x)) * L1 -
		                  result_type(k + a) * L0) /
		                 result_type(k + 1);
		acc += coeffs[k + 1] * L2;
		L0 = L1;
		L1 = L2;
	}
	return acc;
}

/**
 * @brief Evaluate Jacobi(\f$\alpha\f$,\f$\beta\f$) expansion via three-term
 * recurrence.
 *
 * Valid for generic \f$\alpha,\beta > −1\f$. Reduces to Legendre for
 * \f$\alpha=\beta=0\f$.
 */
template <typename PolyScalar, Basis B, typename Scalar>
	requires(B == Basis::Jacobi)
auto evaluate(Polynomial<PolyScalar, B> const& p, Scalar const& x)
		-> evaluation_result_t<typename Polynomial<PolyScalar, B>::Vec, Scalar> {
	using result_type =
			evaluation_result_t<typename Polynomial<PolyScalar, B>::Vec, Scalar>;
	using real_type = real_t<Scalar>;
	auto size = p.size();
	auto const& coeffs = p.coeffs_dense();
	auto const params = p.params();

	real_type const a = params.jacobi_alpha;
	real_type const b = params.jacobi_beta;
	if (size == 0) {
		return result_type{};
	}
	result_type P0 = result_type{1};
	if (size == 1) {
		return coeffs[0] * P0;
	}
	result_type P1 = (result_type(a - b) / result_type(2)) +
	                 ((result_type(a + b + 2) / result_type(2)) * result_type(x));
	result_type acc = (coeffs[0] * P0) + (coeffs[1] * P1);
	for (int n = 1; n + 1 < size; ++n) {
		real_type k2ab = (2 * n) + a + b;
		real_type A_temp =
				((k2ab + 1) * (k2ab + 2)) / (2.0 * (n + 1) * (n + a + b + 1));
		real_type B_temp = ((a * a - b * b)) / (2.0 * (n + 1) * (n + a + b + 1));
		real_type C_temp = ((n + a) * (n + b)) / ((n + 1) * (n + a + b + 1));
		result_type P2 = (result_type(A_temp) * result_type(x) * P1) +
		                 (result_type(B_temp) * P1) - (result_type(C_temp) * P0);
		acc += coeffs[n + 1] * P2;
		P0 = P1;
		P1 = P2;
	}
	return acc;
}

template <typename PolyScalar, Basis B, typename Scalar>
auto evaluate(Polynomial<PolyScalar, B> const& /*unused*/,
              Scalar const& /*unused*/)
		-> evaluation_result_t<typename Polynomial<PolyScalar, B>::Vec, Scalar> {
	// Should never be called - Base case
	assert(false);
	return 0;
}

template <typename Scalar, Basis B>
auto multiply(Polynomial<Scalar, B> const& /*unused*/,
              Polynomial<Scalar, B> const& /*unused*/)
		-> std::expected<Polynomial<Scalar, B>, PolynomialError> {
	// Should never be called - Base case
	assert(false);
	return std::unexpected(PolynomialError::UnsupportedBasisConversion);
}

// ----------------------------------------------------------------------------------------
// Schwarz transform (only Laurent)
// ----------------------------------------------------------------------------------------
/**
 * @brief Analytic signal: p + i H[p] (Hilbert transform) for Laurent series.
 */
template <typename Scalar>
auto schwarz_transform(Polynomial<Scalar, Basis::Laurent> const& poly)
		-> Polynomial<Scalar, Basis::Laurent> {
	using Vec = typename Polynomial<Scalar, Basis::Laurent>::Vec;
	using complex_t = std::complex<real_t<Scalar>>;
	constexpr complex_t im{0.0, 1.0};

	auto hilbert = [](Polynomial<Scalar, Basis::Laurent> const& p) {
		auto h_coeffs =
				ranges::views::enumerate(p.coeffs_dense()) |
				ranges::views::transform([&p](auto pair) {
					auto signum = [](auto val) -> int {
						return static_cast<int>(val > auto{0}) -
				           static_cast<int>(val < auto{0});
					};

					auto& [index, coeff] = pair;
					int k = static_cast<int>(index) + p.offset();
					int s = signum(k);

					if (s == 0) {
						return Scalar{0};
					}

					return complex_t(0.0, 1.0) * static_cast<real_t<Scalar>>(s) * coeff;
				}) |
				ranges::to_vector;
		Vec h_vec = Eigen::Map<Vec>(h_coeffs.data(),
		                            static_cast<Eigen::Index>(h_coeffs.size()));
		return Polynomial<Scalar, Basis::Laurent>(std::move(h_vec), p.offset(),
		                                          p.params());
	};

	auto h_poly = hilbert(poly);

	return (poly + (im * h_poly)).trimmed();
}

template <typename Scalar>
auto conjugate(Polynomial<Scalar, Basis::Laurent> const& poly)
		-> Polynomial<Scalar, Basis::Laurent> {
	using Vec = typename Polynomial<Scalar, Basis::Laurent>::Vec;
	Vec coeffs = poly.coeffs_dense().conjugate().reverse();
	return Polynomial<Scalar, Basis::Laurent>(
			std::move(coeffs), -(poly.offset() + poly.size() - 1), poly.params());
}

template <typename Scalar>
auto sharp(Polynomial<Scalar, Basis::Laurent> const& poly)
		-> Polynomial<Scalar, Basis::Laurent> {
	auto p_conj = poly.conjugate();
	auto order = poly.effective_order();

	return Polynomial<Scalar, Basis::Laurent>(
			p_conj.coeffs_dense(), p_conj.offset() + order + 1, poly.params());
}

// ----------------------------------------------------------------------------------------
// Supremum norm
// ----------------------------------------------------------------------------------------

// Generic 3-term builder: \f$x \psi_k = \alpha_k \psi_{k+1} + \beta_k \psi_k +
// \gamma_k \psi_{k-1}\f$
template <typename Scalar,
          Basis B,
          typename AlphaF,
          typename BetaF,
          typename GammaF>
auto make_colleague_matrix_three_term(
		Polynomial<Scalar, B> const& poly,
		AlphaF alpha,
		BetaF beta,
		GammaF gamma,
		real_t<Scalar> tol = machine_threshold<Scalar>())
		-> Eigen::MatrixX<Scalar> {
	using Mat = Eigen::MatrixX<Scalar>;
	using Vec = Eigen::VectorX<Scalar>;

	// degree n = max index with |c_n|>tol
	int const degree = poly.max_order(tol).value_or(0);
	if (degree <= 0) {
		return Mat(0, 0);
	}
	int n = degree;  // degree
	int N = n;         // matrix size is n×n

	// coefficients c_0..c_n
	Vec c = poly.coeffs_dense();
	c.conservativeResize(n + 1);
	Scalar cn = c[n];
	if (std::abs(cn) <= tol) {
		return Mat(0, 0);
	}

	// Precompute diagonals:
	//   main diag:  \f$\beta_0..\beta_{N-1}\f$
	//   superdiag:  \f$\alpha_0..\alpha_{N-2}\f$
	//   subdiag:    \f$\gamma_1..\gamma_{N-1}\f$
	Vec main = Vec::Zero(N);
	Vec super = Vec::Zero(std::max(0, N - 1));
	Vec sub = Vec::Zero(std::max(0, N - 1));

	for (int k = 0; k < N; ++k)
		main[k] = beta(k);
	for (int k = 0; k < N - 1; ++k)
		super[k] = alpha(k);
	for (int k = 1; k < N; ++k)
		sub[k - 1] = gamma(k);

	// J = tridiagonal(main, super, sub)
	Mat C = Mat::Zero(N, N);
	C.diagonal() = main;
	if (N > 1) {
		C.diagonal(1) = super;
		C.diagonal(-1) = sub;
	}

	// Rank-1 correction on the last row:  C_{N-1,:} -= (\f$\alpha\f$_{n-1}/c_n)
	// [c_0..c_{n-1}]
	Scalar s = alpha(n - 1) / cn;
	C.row(N - 1).noalias() -= (s * c.head(n).transpose());

	return C;
}

// --------------------------- MONOMIAL (classic companion)
template <typename Scalar>
auto make_collegue_matrix(Polynomial<Scalar, Basis::Monomial> const& poly)
		-> Eigen::MatrixX<Scalar> {
	using Mat = Eigen::MatrixX<Scalar>;
	auto tol = machine_threshold<Scalar>();

	auto poly_trimmed = poly.trimmed(tol);
	auto const mat_size = poly_trimmed.size();
	Mat mat_c = Mat::Zero(mat_size, mat_size);
	if (mat_size < 2) {
		return mat_c;
	}

	mat_c.diagonal(-1).setOnes();
	mat_c.col(mat_size - 1) = -poly_trimmed.coeffs_dense();

	return mat_c;
}

// --------------------------- CHEBYSHEV T_k ---------------------------
template <typename Scalar>
auto make_collegue_matrix(Polynomial<Scalar, Basis::Chebyshev> const& poly)
		-> Eigen::MatrixX<Scalar> {
	// x T0 = T1
	auto alpha = [](int k) -> Scalar {
		return (k == 0) ? Scalar(1) : Scalar(0.5);
	};
	auto beta = [](int) -> Scalar { return Scalar(0); };
	auto gamma = [](int k) -> Scalar {
		return (k > 0) ? Scalar(0.5) : Scalar(0);
	};

	return make_colleague_matrix_three_term(poly, alpha, beta, gamma);
}

// --------------------------- HERMITE (probabilists/physicists)
template <typename Scalar>
auto make_collegue_matrix(Polynomial<Scalar, Basis::Hermite> const& poly)
		-> Eigen::MatrixX<Scalar> {
	bool const phys = (poly.params().hermite_kind == 1);
	// x H_k = (1/2)H_{k+1} + 0*H_k + k H_{k-1}     (physicists)
	// x He_k = (1)  He_{k+1} + 0*He_k + k He_{k-1} (probabilists)
	auto alpha = [phys](int) -> Scalar { return phys ? Scalar(0.5) : Scalar(1); };
	auto beta = [](int) -> Scalar { return Scalar(0); };
	auto gamma = [](int k) -> Scalar { return Scalar(k); };
	return make_colleague_matrix_three_term(poly, alpha, beta, gamma);
}

// --------------------------- LAGUERRE  L_k^{(a)} ---------------------------
template <typename Scalar>
auto make_collegue_matrix(Polynomial<Scalar, Basis::Laguerre> const& poly)
		-> Eigen::MatrixX<Scalar> {
	using Real = real_t<Scalar>;
	Real const a = poly.params().laguerre_alpha;
	// From your evaluate(): (k+1)L_{k+1} = (2k+1+a - x)L_k - (k+a)L_{k-1}
	// ⇒ x L_k = (2k+1+a)L_k - (k+1)L_{k+1} - (k+a)L_{k-1}
	auto alpha = [](int k) -> Scalar { return Scalar(-(k + 1)); };
	auto beta = [a](int k) -> Scalar { return Scalar(Real(2 * k + 1) + a); };
	auto gamma = [a](int k) -> Scalar { return Scalar(-(k + a)); };
	return make_colleague_matrix_three_term(poly, alpha, beta, gamma);
}

// --------------------------- JACOBI  P_k^{(a,b)} ---------------------------
template <typename Scalar>
auto make_collegue_matrix(Polynomial<Scalar, Basis::Jacobi> const& poly)
		-> Eigen::MatrixX<Scalar> {
	using Mat = Eigen::MatrixX<Scalar>;
	using Real = real_t<Scalar>;

	auto const tol = machine_threshold<Scalar>();
	int const degree = poly.max_order(tol).value_or(0);
	if (degree <= 0) {
		return Mat(0, 0);
	}

	Real const a = poly.params().jacobi_alpha;
	Real const b = poly.params().jacobi_beta;

	auto A = [a, b](int k) -> Real {
		return (Real(2) * (k + 1) * (k + a + b + 1)) /
		       ((Real(2) * k + a + b + 1) * (Real(2) * k + a + b + 2));
	};
	auto B = [a, b](int k) -> Real {
		return (b * b - a * a) /
		       ((Real(2) * k + a + b) * (Real(2) * k + a + b + 2));
	};
	auto C = [a, b](int k) -> Real {
		return (Real(2) * (k + a) * (k + b)) /
		       ((Real(2) * k + a + b) * (Real(2) * k + a + b + 1));
	};

	return make_colleague_matrix_three_term(poly, A, B, C);
}

// ------------------------------------------------------------------------------------------
// Supremum norm on [a,b] via colleague/companion of P'(x)  (all bases except
// Laurent)
// ------------------------------------------------------------------------------------------

template <typename Scalar>
struct SupNormResult {
	using real_type = real_t<Scalar>;
	real_type value{};     // max |P(x)|
	real_type x_argmax{};  // arg max
};

template <typename Scalar, Basis B>
	requires(B != Basis::Laurent)
auto sup_norm_on_interval(Polynomial<Scalar, B> const& p,
                          real_t<Scalar> a,
                          real_t<Scalar> b,
                          real_t<Scalar> tol_im = real_t<Scalar>(1e-12),
                          real_t<Scalar> tol_bd = machine_threshold<Scalar>())
		-> std::expected<SupNormResult<Scalar>, PolynomialError> {
	using real_type = real_t<Scalar>;
	using complex_type = std::complex<real_type>;
	using RMat = Eigen::MatrixX<real_type>;

	if (std::isnan(a) || std::isnan(b)) {
		spdlog::error("sup_norm_on_interval: NaN interval endpoints");
		return std::unexpected(PolynomialError::InvalidArgument);
	}
	if (b < a) {
		std::swap(a, b);
	}

	// Quick exits: empty / constant polynomial
	int const degree = p.max_order(machine_threshold<Scalar>()).value_or(-1);
	if (degree < 0) {
		// Zero polynomial -> norm 0 at endpoints
		real_type Pa = std::abs(p.evaluate(a));
		(void)Pa;  // silence warn; value always zero
		return SupNormResult<Scalar>{real_type(0), a};
	}
	if (degree == 0) {
		// Constant: just |c0|
		real_type v = std::abs(p.evaluate(a));  // same at b
		return SupNormResult<Scalar>{v, a};
	}

	// Endpoints (always candidates)
	auto P_at = [&](real_type x) -> real_type {
		Scalar y = p.evaluate(x);
		return std::abs(y);
	};

	real_type best_val = real_type(-1);
	real_type best_x = a;

	auto consider = [&](real_type x) {
		real_type v = P_at(x);
		if (!(v <= best_val)) {
			// handles NaN safely: NaN won't replace
			best_val = v;
			best_x = x;
		}
	};

	consider(a);
	consider(b);

	// Derivative for interior critical points
	auto d_exp = p.derivative();
	if (!d_exp) {
		spdlog::warn("sup_norm_on_interval: derivative failed");
		// Fall back to endpoints only
		return SupNormResult<Scalar>{best_val, best_x};
	}
	auto const& pd = d_exp.value();

	// Colleague/companion of P'(x)
	Eigen::MatrixX<Scalar> C = make_collegue_matrix(pd);
	if (C.size() <= 1) {
		// No interior criticals; endpoints already considered
		return SupNormResult<Scalar>{best_val, best_x};
	}

	// Work in real arithmetic for eigen solve (robust, even if Scalar is complex)
	RMat Creal = C.real();
	Eigen::EigenSolver<RMat> es(Creal, /* computeEigenvectors = */ false);
	auto evals = es.eigenvalues();  // complex<R>

	real_type const bd_pad =
			tol_bd *
			std::max<real_type>(real_type(1), std::max(std::abs(a), std::abs(b)));

	// Gather real eigenvalues in [a,b] (with tolerances); clamp inside
	for (int i = 0; i < evals.size(); ++i) {
		complex_type z = evals[i];
		if (std::abs(z.imag()) <= tol_im) {
			real_type x = z.real();
			if (x >= a - bd_pad && x <= b + bd_pad) {
				// Clamp to the interval to be safe
				real_type xc = std::min(std::max(x, a), b);
				consider(xc);
			}
		}
	}

	// Done
	if (!(best_val >= real_type(0))) {
		// Should never happen unless everything NaN
		spdlog::error("sup_norm_on_interval: no valid candidate values found");
		return std::unexpected(PolynomialError::InvalidArgument);
	}
	return SupNormResult<Scalar>{best_val, best_x};
}

// ------------------------------------------------------------------------------------------
// Supremum norm over a complex disc using your golden_search optimizer
// ------------------------------------------------------------------------------------------

template <typename Scalar>
struct DiscSupNormResultGS {
	using Real = real_t<Scalar>;
	Real value{};                 // max |P(z)|
	std::complex<Real> z_argmax;  // argmax point on the circle
	Real theta{};                 // angle ∈ [0, 2π)
};

namespace details {
template <typename Real>
Real wrap_0_2pi(Real th) {
	Real twoPi = Real(2) * std::numbers::pi_v<Real>;
	Real r = std::fmod(th, twoPi);
	if (r < Real(0)) {
		r += twoPi;
	}
	return r;
}

// maximize φ on [L,U] by minimizing -φ via golden_search
template <typename F, typename Real>
auto golden_maximize(F&& phi,
                     Real L,
                     Real U,
                     qsp_tools::golden_search::GoldenConfig<Real> cfg)
		-> std::expected<std::pair<Real, Real>,
                     qsp_tools::golden_search::GoldenSearchError> {
	auto neg_phi = [&](Real t) -> Real { return -phi(t); };
	auto opt =
			qsp_tools::golden_search::golden_section_minimise(neg_phi, L, U, cfg);
	if (!opt)
		return std::unexpected(opt.error());
	Real th = *opt;
	Real val = phi(th);
	return std::pair{th, val};
}
}  // namespace details

// Main entry (complex Scalar, non-Laurent bases)
template <typename Scalar, Basis B>
	requires(B != Basis::Laurent && complex_number<Scalar>)
auto sup_norm_on_disc(
		Polynomial<Scalar, B> const& p,
		std::complex<real_t<Scalar>> c,
		real_t<Scalar> R,
		int coarse_N = 1024,  // >= 8, preferably power-of-two
		int refine_peaks = 8,
		qsp_tools::golden_search::GoldenConfig<real_t<Scalar>> cfg = {})
		-> std::expected<DiscSupNormResultGS<Scalar>, PolynomialError> {
	using Real = real_t<Scalar>;
	using C = std::complex<Real>;

	if (R < Real(0) || !std::isfinite(R)) {
		spdlog::error("sup_norm_on_disc_golden: invalid radius");
		return std::unexpected(PolynomialError::InvalidArgument);
	}
	if (coarse_N < 8)
		coarse_N = 8;

	int const degree = p.max_order(machine_threshold<Scalar>()).value_or(-1);
	if (degree < 0) {
		// zero polynomial
		return DiscSupNormResultGS<Scalar>{Real(0), c, Real(0)};
	}
	if (degree == 0 || R == Real(0)) {
		Real v = std::abs(p.evaluate(c));
		return DiscSupNormResultGS<Scalar>{v, c, Real(0)};
	}

	auto z_of = [&](Real th) -> C {
		return c + C(R * std::cos(th), R * std::sin(th));
	};
	auto phi = [&](Real th) -> Real { return std::abs(p.evaluate(z_of(th))); };

	// 1) coarse sampling on [0, 2π)
	Real const twoPi = Real(2) * std::numbers::pi_v<Real>;
	Real const dth = twoPi / Real(coarse_N);
	Eigen::VectorX<Real> vals(coarse_N);

	Real best_val = Real(-std::numeric_limits<double>::infinity());
	Real best_th = Real(0);
	for (int k = 0; k < coarse_N; ++k) {
		Real th = Real(k) * dth;
		Real v = phi(th);
		vals[k] = v;
		if (v > best_val) {
			best_val = v;
			best_th = th;
		}
	}

	// 2) pick local peaks to refine
	struct Peak {
		int idx;
		Real val;
	};
	std::vector<Peak> peaks;
	peaks.reserve(static_cast<size_t>(refine_peaks));
	for (int k = 0; k < coarse_N; ++k) {
		int km = (k - 1 + coarse_N) % coarse_N;
		int kp = (k + 1) % coarse_N;
		if (vals[k] >= vals[km] && vals[k] >= vals[kp]) {
			peaks.push_back({k, vals[k]});
		}
	}
	if (peaks.empty()) {
		for (int k = 0; k < coarse_N; ++k)
			peaks.push_back({k, vals[k]});
	}
	std::sort(peaks.begin(), peaks.end(),
	          [](auto const& peak_a, auto const& peak_b) {
							return peak_a.val > peak_b.val;
						});
	if (static_cast<int>(peaks.size()) > refine_peaks)
		peaks.resize(static_cast<size_t>(refine_peaks));

	// 3) refine each peak using your golden_search
	Real glob_best_val = best_val;
	Real glob_best_th = best_th;

	for (auto const& pk : peaks) {
		Real center = Real(pk.idx) * dth;
		Real L = details::wrap_0_2pi(center - dth);
		Real U = details::wrap_0_2pi(center + dth);

		auto refine_split =
				[&](Real val_a, Real val_b) -> std::optional<std::pair<Real, Real>> {
			auto got = details::golden_maximize(phi, val_a, val_b, cfg);
			if (!got) {
				spdlog::warn("golden refine failed ({}); skipping bracket",
				             static_cast<int>(got.error()));
				return std::nullopt;
			}
			return *got;
		};

		// handle periodic wrap
		if (U < L) {
			auto left = refine_split(Real(0), U);
			auto right = refine_split(L, twoPi);
			if (left && (!right || left->second >= right->second)) {
				if (left->second > glob_best_val) {
					glob_best_val = left->second;
					glob_best_th = left->first;
				}
			} else if (right) {
				if (right->second > glob_best_val) {
					glob_best_val = right->second;
					glob_best_th = right->first;
				}
			}
		} else {
			if (auto res = refine_split(L, U)) {
				if (res->second > glob_best_val) {
					glob_best_val = res->second;
					glob_best_th = res->first;
				}
			}
		}
	}

	C z_star = z_of(details::wrap_0_2pi(glob_best_th));
	return DiscSupNormResultGS<Scalar>{glob_best_val, z_star,
	                                   details::wrap_0_2pi(glob_best_th)};
}

namespace details::laurent {
template <typename Scalar>
struct SupNormConfig {
	int initial_M = 257;
	int topK = 8;
	int levels = 3;
	int refine_M = 512;
	bool golden_polish = true;
	real_t<Scalar> golden_tol = machine_threshold<real_t<Scalar>>();
	int stagnation_patience = 2;
	real_t<Scalar> stagnation_rel_improve = real_t<Scalar>(1e-8);
};

template <typename Scalar>
auto has_negative_support(Polynomial<Scalar, Basis::Laurent> const& p,
                          real_t<Scalar> tol = machine_threshold<Scalar>())
		-> bool {
	return p.min_order(tol)
			.transform([](int min_order) { return min_order < 0; })
			.value_or(false);
}

// ---------------------------------------------------------------------------
// Adaptive, multi-peak "brute" sup search on [a,b] that stays in-domain.
// Directly adapted from your test oracles (with tiny mechanical tweaks).
// ---------------------------------------------------------------------------
template <typename P, typename Real>
static auto adaptive_sup_interval(P const& p,
                                  Real a,
                                  Real b,
                                  SupNormConfig<Real> config = {})
		-> std::pair<Real, Real> {
	using std::abs;
	if (b < a) {
		std::swap(a, b);
	}
	auto eval_f = [&](Real x) -> Real { return abs(p.evaluate(x)); };

	auto const deg = std::max(1, p.effective_order());
	auto const topK = std::max(1, config.topK);
	auto const levels = std::max(0, config.levels);
	auto const target_initial = static_cast<int>(std::bit_ceil(
			static_cast<unsigned>(std::clamp(2 * deg, 128, 1024))));
	auto const target_refine = static_cast<int>(std::bit_ceil(
			static_cast<unsigned>(std::clamp(4 * deg, 256, 2048))));
	auto const initial_M = std::max(3, std::max(config.initial_M, target_initial));
	auto const refine_M = std::max(3, std::max(config.refine_M, target_refine));
	auto const stagnation_patience = std::max(1, config.stagnation_patience);
	auto const stagnation_rel = std::max(Real(0), config.stagnation_rel_improve);
	bool const use_cache = deg >= 128;

	std::unordered_map<Real, Real> eval_cache;
	if (use_cache) {
		eval_cache.reserve(static_cast<size_t>(initial_M + levels * topK * 4));
	}
	auto eval_cached = [&](Real x) -> Real {
		if (!use_cache) {
			return eval_f(x);
		}
		if (auto const it = eval_cache.find(x); it != eval_cache.end()) {
			return it->second;
		}
		Real const val = eval_f(x);
		eval_cache.emplace(x, val);
		return val;
	};

	struct Window {
		Real L{}, U{}, best_val{-std::numeric_limits<Real>::infinity()}, best_x{};
	};

	auto sample_window = [&](Window w, int N) -> Window {
		N = std::max(N, 3);
		Real best = w.best_val;
		Real arg = w.best_x;
		Real const h = (w.U - w.L) / Real(N - 1);
		for (int i = 0; i < N; ++i) {
			Real x = std::clamp(w.L + h * Real(i), a, b);
			Real v = eval_cached(x);
			if (v > best) {
				best = v;
				arg = x;
			}
		}
		return Window{w.L, w.U, best, arg};
	};

	Window best{a, b};
	best = sample_window(best, initial_M);

	std::vector<Window> cur;
	cur.reserve(static_cast<size_t>(topK));
	cur.push_back(best);
	int stagnant_levels = 0;

	for (int lev = 0; lev < levels; ++lev) {
		Real const prev_best = best.best_val;
		std::vector<Window> next;
		next.reserve(static_cast<size_t>(topK) * 3);
		Real width_now = (b - a) / Real(Real(8) * (lev + 1));
		for (auto const& w : cur) {
			Real half = std::min(width_now, (w.U - w.L) / Real(2));
			auto make_clamped = [&](Real center) -> Window {
				Real L = std::max(a, center - half);
				Real U = std::min(b, center + half);
				if (U <= L) {
					L = std::max(a, center - (half * Real(0.5)));
					U = std::min(b, center + (half * Real(0.5)));
				}
				return Window{L, U};
			};
			next.push_back(make_clamped(w.best_x));
			next.push_back(make_clamped((Real(3) * w.L + w.U) / Real(4)));
			next.push_back(make_clamped((w.L + Real(3) * w.U) / Real(4)));
		}

		for (auto& w : next)
			w = sample_window(w, refine_M);

		std::ranges::sort(next, [](auto const& A, auto const& B) {
			return A.best_val > B.best_val;
		});

		std::vector<Window> picked;
		for (auto const& w : next) {
			bool overlaps = std::ranges::any_of(
					picked, [&](auto const& q) { return !(w.U <= q.L || q.U <= w.L); });
			if (!overlaps) {
				picked.push_back(w);
			}
			if (static_cast<int>(picked.size()) >= topK) {
				break;
			}
		}
		if (picked.empty()) {
			picked.push_back(best);
		}
		cur.swap(picked);

		if (cur.front().best_val > best.best_val) {
			best = cur.front();
		}
		Real const improve = best.best_val - prev_best;
		Real const scale = std::max(std::abs(prev_best), Real(1));
		if (improve <= scale * stagnation_rel) {
			++stagnant_levels;
		} else {
			stagnant_levels = 0;
		}
		if (stagnant_levels >= stagnation_patience) {
			break;
		}
	}

	if (config.golden_polish) {
		using qsp_tools::golden_search::golden_section_minimise;
		using qsp_tools::golden_search::GoldenConfig;
		Real const sample_step =
				(b - a) / Real(std::max(refine_M - 1, 1));
		Real const polish_tol =
				std::max(config.golden_tol, sample_step / Real(8));
		auto neg_phi = [&](Real x) -> Real { return -eval_cached(x); };
		auto cfg = GoldenConfig<Real>{.tolerance = polish_tol,
		                              .max_iterations = 512,
		                              .verbose_output = false};
		if (auto opt = golden_section_minimise(neg_phi, best.L, best.U, cfg)) {
			Real x = *opt, v = eval_cached(x);
			if (v >= best.best_val) {
				best.best_val = v;
				best.best_x = x;
			}
		}
	}

	return {best.best_val, best.best_x};
}

// ---------------------------------------------------------------------------
// Adaptive, multi-peak "brute" sup search on a circle |z-c|=R (disc boundary).
// Directly adapted from your test oracles (with tiny mechanical tweaks).
// ---------------------------------------------------------------------------
template <typename P, typename Real>
static auto adaptive_sup_disc(P const& p,
                              std::complex<Real> c,
                              Real R,
                              SupNormConfig<Real> config = {})
		-> std::pair<Real, std::complex<Real>> {
	using complex_type = std::complex<Real>;
	using std::abs;
	Real const twoPi = Real(2) * std::numbers::pi_v<Real>;
	auto const deg = std::max(1, p.effective_order());
	auto const topK = std::max(1, config.topK);
	auto const levels = std::max(0, config.levels);
	auto const target_initial = static_cast<int>(std::bit_ceil(
			static_cast<unsigned>(std::clamp(2 * deg, 128, 1024))));
	auto const target_refine = static_cast<int>(std::bit_ceil(
			static_cast<unsigned>(std::clamp(4 * deg, 256, 2048))));
	auto const initial_M = std::max(4, std::max(config.initial_M, target_initial));
	auto const refine_M = std::max(4, std::max(config.refine_M, target_refine));
	auto const stagnation_patience = std::max(1, config.stagnation_patience);
	auto const stagnation_rel = std::max(Real(0), config.stagnation_rel_improve);
	bool const use_cache = deg >= 128;

	auto wrap = [&](Real th) -> Real { return details::wrap_0_2pi(th); };
	auto z_of = [&](Real th) -> complex_type {
		return c + complex_type(R * std::cos(th), R * std::sin(th));
	};
	auto phi_raw = [&](Real th) -> Real { return abs(p.evaluate(z_of(th))); };

	std::unordered_map<Real, Real> phi_cache;
	if (use_cache) {
		phi_cache.reserve(static_cast<size_t>(initial_M + levels * topK * 4));
	}
	auto phi = [&](Real th) -> Real {
		Real const t = wrap(th);
		if (!use_cache) {
			return phi_raw(t);
		}
		if (auto const it = phi_cache.find(t); it != phi_cache.end()) {
			return it->second;
		}
		Real const val = phi_raw(t);
		phi_cache.emplace(t, val);
		return val;
	};

	struct Arc {
		Real L{}, U{};
		Real best_val{-std::numeric_limits<Real>::infinity()};
		Real best_th{};
	};

	auto sample_arc = [&](Arc a, int M) -> Arc {
		M = std::max(M, 4);
		auto scan = [&](Real L, Real U, Arc cur) -> Arc {
			Real h = (U - L) / Real(M - 1);
			for (int i = 0; i < M; ++i) {
				Real th = L + h * Real(i);
				Real v = phi(th);
				if (v > cur.best_val) {
					cur.best_val = v;
					cur.best_th = th;
				}
			}
			return cur;
		};
		if (a.U < a.L) {
			Arc left{Real(0), a.U, a.best_val, a.best_th};
			Arc right{a.L, twoPi, a.best_val, a.best_th};
			left = scan(left.L, left.U, left);
			right = scan(right.L, right.U, right);
			return (left.best_val >= right.best_val) ? left : right;
		}
		return scan(a.L, a.U, a);
	};

	Arc best{Real(0), twoPi};
	best = sample_arc(best, initial_M);

	std::vector<Arc> cur;
	cur.reserve(static_cast<size_t>(topK));
	cur.push_back(best);
	int stagnant_levels = 0;

	for (int lev = 0; lev < levels; ++lev) {
		Real const prev_best = best.best_val;
		std::vector<Arc> next;
		next.reserve(static_cast<size_t>(3 * cur.size()));
		Real span = twoPi / Real(Real(6) * (lev + 1));
		auto mk_arc = [&](Real center) -> Arc {
			Real L = wrap(center - span);
			Real U = wrap(center + span);
			return Arc{L, U};
		};
		auto arc_span = [&](Arc const& a) -> Real {
			return a.U >= a.L ? (a.U - a.L) : (a.U + twoPi - a.L);
		};
		auto arc_lerp = [&](Arc const& a, Real t) -> Real {
			return wrap(a.L + t * arc_span(a));
		};
		for (auto const& a : cur) {
			next.push_back(mk_arc(a.best_th));
			next.push_back(mk_arc(arc_lerp(a, Real(1) / Real(4))));
			next.push_back(mk_arc(arc_lerp(a, Real(3) / Real(4))));
		}
		for (auto& a : next) {
			a = sample_arc(a, refine_M);
		}

		std::ranges::sort(next, [](auto const& A, auto const& B) {
			return A.best_val > B.best_val;
		});

		auto arc_overlap = [&](Arc const& x, Arc const& y) -> bool {
			auto to_intervals = [&](Arc const& t) {
				if (t.U >= t.L) {
					return std::array<std::pair<Real, Real>, 2>{
							{{t.L, t.U}, {Real(-1), Real(-1)}}};
				}
				return std::array<std::pair<Real, Real>, 2>{
						{{Real(0), t.U}, {t.L, twoPi}}};
			};
			auto X = to_intervals(x);
			auto Y = to_intervals(y);
			auto ov = [](auto a, auto b) {
				return (a.first >= Real(0) && b.first >= Real(0)) &&
				       !(a.second <= b.first || b.second <= a.first);
			};
			return ov(X[0], Y[0]) || ov(X[0], Y[1]) || ov(X[1], Y[0]) ||
			       ov(X[1], Y[1]);
		};

		std::vector<Arc> picked;
		for (auto const& a : next) {
			bool overlaps = std::ranges::any_of(
					picked, [&](auto const& q) { return arc_overlap(a, q); });
			if (!overlaps) {
				picked.push_back(a);
			}
			if (static_cast<int>(picked.size()) >= topK) {
				break;
			}
		}
		if (picked.empty()) {
			picked.push_back(best);
		}
		cur.swap(picked);

		if (cur.front().best_val > best.best_val) {
			best = cur.front();
		}
		Real const improve = best.best_val - prev_best;
		Real const scale = std::max(std::abs(prev_best), Real(1));
		if (improve <= scale * stagnation_rel) {
			++stagnant_levels;
		} else {
			stagnant_levels = 0;
		}
		if (stagnant_levels >= stagnation_patience) {
			break;
		}
	}

	if (config.golden_polish) {
		using golden_search::golden_section_minimise;
		using golden_search::GoldenConfig;
		auto neg_phi = [&](Real th) -> Real { return -phi(th); };
		Real const angular_step = twoPi / Real(std::max(refine_M, 4));
		Real const polish_tol =
				std::max(config.golden_tol, angular_step / Real(8));
		auto cfg = GoldenConfig<Real>{.tolerance = polish_tol,
		                              .max_iterations = 256,
		                              .verbose_output = false};

		auto polish_arc = [&](Arc a) {
			if (a.U < a.L) {
				if (auto r = golden_section_minimise(neg_phi, Real(0), a.U, cfg)) {
					Real th = *r;
					Real v = phi(th);
					if (v > best.best_val) {
						best.best_val = v;
						best.best_th = th;
					}
				}
				if (auto r = golden_section_minimise(neg_phi, a.L, twoPi, cfg)) {
					Real th = *r;
					Real v = phi(th);
					if (v > best.best_val) {
						best.best_val = v;
						best.best_th = th;
					}
				}
			} else {
				if (auto r = golden_section_minimise(neg_phi, a.L, a.U, cfg)) {
					Real th = *r;
					Real v = phi(th);
					if (v > best.best_val) {
						best.best_val = v;
						best.best_th = th;
					}
				}
			}
		};
		polish_arc(best);
	}

	return {best.best_val, z_of(best.best_th)};
}
}  // namespace details::laurent

// ============================================================================
// Laurent on a REAL INTERVAL [a,b]
//   - Real Scalar: derivative + companion (fast/precise as before)
//   - Complex Scalar: adaptive refine + golden polish (this update)
// ============================================================================

template <typename Scalar>
	requires(!complex_number<Scalar>)
auto sup_norm_on_interval(Polynomial<Scalar, Basis::Laurent> const& p,
                          real_t<Scalar> a,
                          real_t<Scalar> b,
                          real_t<Scalar> tol_im = real_t<Scalar>(1e-12),
                          real_t<Scalar> tol_bd = machine_threshold<Scalar>())
		-> std::expected<SupNormResult<Scalar>, PolynomialError> {
	using R = real_t<Scalar>;
	using MatR = Eigen::MatrixX<R>;
	using Cx = std::complex<R>;
	if (b < a) {
		std::swap(a, b);
	}

	if (a <= R(0) && R(0) <= b &&
	    polynomial::details::laurent::has_negative_support(p)) {
		spdlog::warn(
				"sup_norm_on_interval<Laurent, real>: pole at x=0 in interval → ∞");
		return SupNormResult<Scalar>{std::numeric_limits<R>::infinity(), R(0)};
	}

	auto Pabs = [&](R x) -> R { return std::abs(p.evaluate(x)); };
	R best_val = -std::numeric_limits<R>::infinity(), best_x = a;
	auto consider = [&](R x) {
		R v = Pabs(x);
		if (!(v <= best_val)) {
			best_val = v;
			best_x = x;
		}
	};
	consider(a);
	consider(b);
	if (a < R(0) && R(0) < b &&
	    !polynomial::details::laurent::has_negative_support(p)) {
		consider(R(0));
	}

	auto d_exp = p.derivative();
	if (!d_exp) {
		return SupNormResult<Scalar>{best_val, best_x};
	}
	auto d = d_exp.value().trimmed();
	if (d.size() <= 1) {
		return SupNormResult<Scalar>{best_val, best_x};
	}

	// x^{-offset_d} * P'(x) → monomial
	Eigen::VectorX<Scalar> rc = d.coeffs_dense();
	Polynomial<Scalar, Basis::Monomial> Rmono{rc, 0, d.params()};
	Eigen::MatrixX<Scalar> C = make_collegue_matrix(Rmono);
	if (C.size() == 0) {
		return SupNormResult<Scalar>{best_val, best_x};
	}

	MatR Creal = C.real();
	Eigen::EigenSolver<MatR> es(Creal, false);
	auto evals = es.eigenvalues();

	R const bd_pad =
			tol_bd * std::max<R>(R(1), std::max(std::abs(a), std::abs(b)));
	R const zero_pad = bd_pad;
	for (int i = 0; i < evals.size(); ++i) {
		Cx z = evals[i];
		if (std::abs(z.imag()) <= tol_im) {
			R x = z.real();
			if (std::abs(x) <= zero_pad) {
				continue;  // ignore root at 0 from shift
			}
			if (x >= a - bd_pad && x <= b + bd_pad) {
				consider(std::clamp(x, a, b));
			}
		}
	}
	return SupNormResult<Scalar>{best_val, best_x};
}

template <typename Scalar>
	requires(complex_number<Scalar>)
auto sup_norm_on_interval(
		Polynomial<Scalar, Basis::Laurent> const& p,
		real_t<Scalar> a,
		real_t<Scalar> b,
		details::laurent::SupNormConfig<real_t<Scalar>> config = {})
		-> std::expected<SupNormResult<Scalar>, PolynomialError> {
	using real_type = real_t<Scalar>;
	if (b < a) {
		std::swap(a, b);
	}

	if (a <= real_type(0) && real_type(0) <= b &&
	    polynomial::details::laurent::has_negative_support(p)) {
		spdlog::warn("sup_norm_on_interval<Laurent, complex>: pole at x=0 → ∞");
		return SupNormResult<Scalar>{std::numeric_limits<real_type>::infinity(),
		                             real_type(0)};
	}

	auto [val, xarg] = details::laurent::adaptive_sup_interval(p, a, b, config);

	return SupNormResult<Scalar>{val, xarg};
}

// ============================================================================
// Laurent on a COMPLEX DISC D(c,R) — boundary search with adaptive refinement
//   (and ∞ if disc touches/contains 0 with negative support).
// ============================================================================

template <typename Scalar>
	requires(complex_number<Scalar>)
auto sup_norm_on_disc(
		Polynomial<Scalar, Basis::Laurent> const& p,
		std::complex<real_t<Scalar>> c,
		real_t<Scalar> R,
		details::laurent::SupNormConfig<real_t<Scalar>> config = {})
		-> std::expected<DiscSupNormResultGS<Scalar>, PolynomialError> {
	using Real = real_t<Scalar>;
	using C = std::complex<Real>;

	if (R < Real(0) || !std::isfinite(R)) {
		spdlog::error("sup_norm_on_disc_golden<Laurent>: invalid radius");
		return std::unexpected(PolynomialError::InvalidArgument);
	}

	if (polynomial::details::laurent::has_negative_support(p)) {
		if (std::abs(c) <= R + machine_threshold<Scalar>()) {
			spdlog::warn(
					"sup_norm_on_disc_golden<Laurent>: pole at 0 in/at disc → ∞");
			return DiscSupNormResultGS<Scalar>{std::numeric_limits<Real>::infinity(),
			                                   C(Real(0), Real(0)), Real(0)};
		}
	}

	// trivial: point-disc or zero/effective-degree missing
	if (R == Real(0)) {
		Real v = std::abs(p.evaluate(c));
		return DiscSupNormResultGS<Scalar>{v, c, Real(0)};
	}

	if (p.size() > 2000 && (std::abs(c - C{0}) < 1e-14) &&
	    (std::abs(R - Real(1)) < 1e-14)) {
		auto points = p.evaluate_at_roots_of_unity(static_cast<size_t>(
				std::max((config.initial_M + config.levels * config.refine_M),
		             4 * p.effective_order())));
		auto val = ranges::fold_left(
				(points | ranges::views::transform(
											[](C point) -> Real { return std::abs(point); })),
				Real{0}, [](Real acc, Real v) -> Real { return std::max(acc, v); });
		return DiscSupNormResultGS<Scalar>{val, c, R};
	}

	auto [val, z_star] = details::laurent::adaptive_sup_disc(p, c, R, config);

	// recover theta for completeness
	Real th = std::atan2((z_star - c).imag(), (z_star - c).real());
	th = details::wrap_0_2pi(th);
	return DiscSupNormResultGS<Scalar>{val, z_star, th};
}

// ------------------------------------------------------------------------------------------
// fmt printer
// ------------------------------------------------------------------------------------------
}  // namespace qsp_tools::polynomial

template <typename Scalar, qsp_tools::polynomial::Basis B>
struct fmt::formatter<qsp_tools::polynomial::Polynomial<Scalar, B>> {
	constexpr auto parse(format_parse_context& ctx) { return ctx.begin(); }

	template <typename FormatContext>
	auto format(qsp_tools::polynomial::Polynomial<Scalar, B> const& p,
	            FormatContext& fc) const {
		using real_type = qsp_tools::real_t<Scalar>;
		char const var = qsp_tools::polynomial::var_symbol_v<Scalar>;
		auto out = fc.out();

		auto [emin, emax] = p.allocated_range();
		bool first = true;

		for (int e = emin; e <= emax; ++e) {
			auto const a = p.at(e);
			real_type const mag = std::abs(a);
			if (mag <= qsp_tools::polynomial::machine_threshold<Scalar>()) {
				continue;
			}

			if (!first) {
				out = fmt::format_to(out, " + ");
			}
			first = false;

			// Coefficient
			if constexpr (qsp_tools::complex_number<Scalar>) {
				out = fmt::format_to(out, "({})·", a);
			} else {
				out = fmt::format_to(out, "{}·", a);
			}

			// Term by basis
			if constexpr (B == qsp_tools::polynomial::Basis::Monomial) {
				if (e == 0) {
					out = fmt::format_to(out, "1");
				} else if (e == 1) {
					out = fmt::format_to(out, "{}", var);
				} else {
					out = fmt::format_to(out, "{}^{}", var, e);
				}
			} else if constexpr (B == qsp_tools::polynomial::Basis::Laurent) {
				if (e == 0) {
					out = fmt::format_to(out, "1");
				} else {
					out = fmt::format_to(out, "{}^{}", var, e);
				}
			} else if constexpr (B == qsp_tools::polynomial::Basis::Chebyshev) {
				out = fmt::format_to(out, "T_{}({})", e, var);
			} else if constexpr (B == qsp_tools::polynomial::Basis::Hermite) {
				out = fmt::format_to(out, "H_{}({})", e, var);
			} else if constexpr (B == qsp_tools::polynomial::Basis::Laguerre) {
				out = fmt::format_to(out, "L_{}({})", e, var);
			} else {
				// Jacobi
				out = fmt::format_to(out, "P_{}({})", e, var);
			}
		}
		if (first) {
			out = fmt::format_to(out, "0");
		}
		return out;
	}
};

template <>
struct fmt::formatter<qsp_tools::polynomial::PolynomialError>
		: formatter<string_view> {
	auto format(qsp_tools::polynomial::PolynomialError polynomial_error,
	            format_context& ctx) const -> format_context::iterator;
};

namespace qsp_tools::polynomial {
// ------------------------------------------------------------------------------------------
// Convenient aliases
// ------------------------------------------------------------------------------------------
template <typename T>
using Monomial = Polynomial<T, Basis::Monomial>;
template <typename T>
using Chebyshev = Polynomial<T, Basis::Chebyshev>;
template <typename T>
using Hermite = Polynomial<T, Basis::Hermite>;
template <typename T>
using Laguerre = Polynomial<T, Basis::Laguerre>;
template <typename T>
using Jacobi = Polynomial<T, Basis::Jacobi>;
template <typename T>
using Laurent = Polynomial<T, Basis::Laurent>;

// ----------------------------------------
// Convenience aliases for typical Scalars
// ----------------------------------------
/**
 * @brief Supremum norm of a real-valued monomial polynomial on [a, b].
 */
template <typename Scalar>
	requires(!complex_number<Scalar>)
auto sup_norm(Polynomial<Scalar, Basis::Monomial> const& p, Scalar a, Scalar b)
		-> std::expected<SupNormResult<Scalar>, PolynomialError> {
	return sup_norm_on_interval<Scalar, Basis::Monomial>(p, a, b);
}

/**
 * @brief Supremum norm of a real-valued Chebyshev polynomial on [a, b].
 */
template <typename Scalar>
	requires(!complex_number<Scalar>)
auto sup_norm(Polynomial<Scalar, Basis::Chebyshev> const& p,
              real_t<Scalar> a,
              real_t<Scalar> b)
		-> std::expected<SupNormResult<Scalar>, PolynomialError> {
	return sup_norm_on_interval<Scalar, Basis::Chebyshev>(p, a, b);
}

/**
 * @brief Supremum norm of a real-valued Hermite polynomial on [a, b].
 */
template <typename Scalar>
	requires(!complex_number<Scalar>)
auto sup_norm(Polynomial<Scalar, Basis::Hermite> const& p,
              real_t<Scalar> a,
              real_t<Scalar> b)
		-> std::expected<SupNormResult<Scalar>, PolynomialError> {
	return sup_norm_on_interval<Scalar, Basis::Hermite>(p, a, b);
}

/**
 * @brief Supremum norm of a real-valued Laguerre polynomial on [a, b].
 */
template <typename Scalar>
	requires(!complex_number<Scalar>)
auto sup_norm(Polynomial<Scalar, Basis::Laguerre> const& p,
              real_t<Scalar> a,
              real_t<Scalar> b)
		-> std::expected<SupNormResult<Scalar>, PolynomialError> {
	return sup_norm_on_interval<Scalar, Basis::Laguerre>(p, a, b);
}

/**
 * @brief Supremum norm of a real-valued Jacobi polynomial on [a, b].
 */
template <typename Scalar>
	requires(!complex_number<Scalar>)
auto sup_norm(Polynomial<Scalar, Basis::Jacobi> const& p,
              real_t<Scalar> a,
              real_t<Scalar> b)
		-> std::expected<SupNormResult<Scalar>, PolynomialError> {
	return sup_norm_on_interval<Scalar, Basis::Jacobi>(p, a, b);
}
}  // namespace qsp_tools::polynomial
