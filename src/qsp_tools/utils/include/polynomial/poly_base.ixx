module;
#include <cmath>
#include <numbers>

#include <Eigen/Dense>
#include <unsupported/Eigen/FFT>
#include <spdlog/spdlog.h>
#include <range/v3/range/conversion.hpp>
#include <range/v3/view/transform.hpp>

export module qsp.utils.polynomial:poly_base;
import :basis;

export namespace qsp_tools::polynomial {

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

}  // namespace qsp_tools::polynomial
