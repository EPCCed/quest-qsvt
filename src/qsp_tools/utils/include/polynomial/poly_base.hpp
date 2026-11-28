#pragma once

#include "basis.hpp"
#include "fft_lifecycle.hpp"

#include <cstdint>
#include <range/v3/range/conversion.hpp>
#include <range/v3/view/transform.hpp>

namespace qsp_tools::polynomial {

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
	auto effective_order_wide(this Self const& self) -> std::size_t {
		auto support = self.support();
		if (support.empty()) {
			return 0;
		}
		auto const first = static_cast<std::int64_t>(support.front());
		auto const last = static_cast<std::int64_t>(support.back());
		auto const magnitude = [](std::int64_t exponent) -> std::uint64_t {
			return exponent < 0 ? static_cast<std::uint64_t>(-(exponent + 1)) + 1U
			                    : static_cast<std::uint64_t>(exponent);
		};
		auto const span = static_cast<std::uint64_t>(last - first);
		return static_cast<std::size_t>(
				std::max({magnitude(first), magnitude(last), span}));
	}

	/** Legacy integer order accessor. Prefer `effective_order_wide()` at typed
	 * resource boundaries.
	 */
	template <typename Self>
	auto effective_order(this Self const& self) -> int {
		auto const order = self.effective_order_wide();
		if (order > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
			throw std::length_error("polynomial effective order exceeds int");
		}
		return static_cast<int>(order);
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
	auto try_conjugate(this Self const& self) {
		using polynomial::try_conjugate;
		return try_conjugate(self);
	}

	template <typename Self>
		requires(Self::basis_v == Basis::Laurent)
	auto sharp(this Self const& self) {
		using polynomial::sharp;
		return sharp(self);
	}

	template <typename Self>
		requires(Self::basis_v == Basis::Laurent)
	auto try_sharp(this Self const& self) {
		using polynomial::try_sharp;
		return try_sharp(self);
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
	 * @brief Shift every Laurent exponent by an integer amount.
	 */
		requires(Self::basis_v == Basis::Laurent)
	[[nodiscard]] auto try_shift(this Self& self, int offset)
			-> std::expected<void, PolynomialError> {
		return self.shift_impl(offset);
	}

	/** Compatibility wrapper preserving the legacy chainable shift API. */
	template <typename Self>
		requires(Self::basis_v == Basis::Laurent)
	auto shift(this Self& self, int offset) -> Self& {
		auto shifted = self.try_shift(offset);
		if (!shifted) {
			throw std::length_error("shifted polynomial exceeds exponent range");
		}
		return self;
	}

	template <typename Self>
	/**
	 * @brief Evaluate p on all n-th roots of unity through a typed resource
	 * boundary.
	 *
	 * Uses an FFT-based method for Laurent/Monomial bases, and direct evaluation
	 * otherwise.
	 */
	[[nodiscard]] auto try_evaluate_at_roots_of_unity(this Self const& self,
	                                                  std::size_t n)
			-> std::expected<
					std::vector<std::complex<real_t<typename Self::scalar_type>>>,
					PolynomialError> {
		using Scalar = typename Self::scalar_type;
		using real_type = real_t<Scalar>;
		using complex_type = std::complex<real_type>;
		using Vec = Eigen::VectorX<complex_type>;

		if (n == 0) [[unlikely]] {
			return std::unexpected(PolynomialError::InvalidArgument);
		}
		if (n > static_cast<std::size_t>(std::numeric_limits<int>::max()) ||
		    n > static_cast<std::size_t>(std::numeric_limits<Eigen::Index>::max()))
				[[unlikely]] {
			return std::unexpected(PolynomialError::ResourceOverflow);
		}
		try {
			// Optimize for small cases
			if (n == 1) [[unlikely]] {
				return std::vector<complex_type>{
						complex_type{self.evaluate(real_type{1})}};
			}

			if (n == 2) [[unlikely]] {
				return std::vector<complex_type>{
						complex_type{self.evaluate(real_type{1})},  // ω₀ = 1
						complex_type{self.evaluate(real_type{-1})}  // ω₁ = -1
				};
			}

			if constexpr (Self::basis_v == Basis::Laurent ||
			              Self::basis_v == Basis::Monomial) {
				spdlog::debug("evaluate_at_roots_of_unity: Using FFT route");
				auto const [emin, emax] = self.allocated_range();
				(void)emax;
				Eigen::Index const L = self.coeffs_dense().size();

				// 1) cast coefficients to complex once (contiguous vector)
				Vec c(L);
				if constexpr (qsp_tools::complex_number<Scalar>) {
					c = self.coeffs_dense().template cast<complex_type>();
				} else {
					c = self.coeffs_dense().template cast<real_type>().unaryExpr(
							[](real_type x) { return complex_type(x, real_type{0}); });
				}

				// 2) fold absolute exponents into length-n FFT bins, preserving
				// the strided summation order within each residue class.
				Vec folded = Vec::Zero(static_cast<Eigen::Index>(n));
				Eigen::Index const rows = static_cast<Eigen::Index>(n);
				Eigen::Index const upto = std::min<Eigen::Index>(rows, L);
				auto first_bin = static_cast<Eigen::Index>(
						static_cast<std::int64_t>(emin) % static_cast<std::int64_t>(rows));
				if (first_bin < 0) {
					first_bin += rows;
				}
				for (Eigen::Index r = 0; r < upto; ++r) {
					// elements: c[r], c[r+n], c[r+2n], ...
					auto const remaining = L - r;
					Eigen::Index const len =
							(remaining / rows) + ((remaining % rows) != 0 ? 1 : 0);
					Eigen::Map<Vec const, 0, Eigen::InnerStride<>> strided(
							c.data() + r, len, Eigen::InnerStride<>(rows));
					// Euclidean modular addition without overflowing r+first_bin.
					auto const bin = r < rows - first_bin
					                     ? r + first_bin
					                     : r - (rows - first_bin);
					folded[bin] = strided.sum();
				}
				// Unassigned bins remain zero by initialization.

				// 3) positive-exponent DFT: F[j] = Σ_r folded[r] e^{+i 2π j r / n}
				Vec F(static_cast<Eigen::Index>(n));
				{
#if defined(EIGEN_FFTW_DEFAULT)
					auto fft_lifecycle_lock = std::scoped_lock{
							utils::transform::fft_lifecycle::process_mutex()};
#endif
					Eigen::FFT<real_type> fft;
					fft.SetFlag(Eigen::FFT<real_type>::Unscaled);
					fft.inv(F, folded);  // Eigen's inv is unscaled and uses +i phase
				}

				// 4) the bins already include emin, so no floating phase shift
				// can accumulate error across the samples.
				std::vector<complex_type> out(n);
				for (std::size_t j = 0; j < n; ++j) {
					out[j] = F(static_cast<Eigen::Index>(j));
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
		} catch (std::bad_alloc const&) {
			return std::unexpected(PolynomialError::AllocationFailure);
		} catch (std::length_error const&) {
			return std::unexpected(PolynomialError::ResourceOverflow);
		}
	}

	template <typename Self>
	/**
	 * @brief Compatibility wrapper returning an empty vector on invalid/resource
	 * input.
	 *
	 * Prefer `try_evaluate_at_roots_of_unity()` when an empty result must be
	 * distinguished from a typed failure.
	 */
	auto evaluate_at_roots_of_unity(this Self const& self, std::size_t n)
			-> std::vector<std::complex<real_t<typename Self::scalar_type>>> {
		auto result = self.try_evaluate_at_roots_of_unity(n);
		if (!result) {
			spdlog::error("roots of unity evaluation failed: {}",
			              static_cast<int>(result.error()));
			return {};
		}
		return std::move(*result);
	}

	template <typename Self>
	[[nodiscard]] auto try_roots_of_unity_with_values(this Self const& self,
	                                                  std::size_t n)
			-> std::expected<
					std::pair<
							std::vector<std::complex<real_t<typename Self::scalar_type>>>,
							std::vector<std::complex<real_t<typename Self::scalar_type>>>>,
					PolynomialError> {
		using real_type = real_t<typename Self::scalar_type>;
		using complex_type = std::complex<real_type>;

		if (n == 0) [[unlikely]] {
			return std::unexpected(PolynomialError::InvalidArgument);
		}
		if (n > static_cast<std::size_t>(std::numeric_limits<int>::max()) ||
		    n > static_cast<std::size_t>(
								std::numeric_limits<Eigen::Index>::max())) {
			return std::unexpected(PolynomialError::ResourceOverflow);
		}
		try {
			auto roots = generate_roots_of_unity<real_type>(n) | ranges::to_vector;
			auto values = roots |
			              ranges::views::transform([&self](complex_type root) {
											return complex_type{self.evaluate(root)};
										}) |
			              ranges::to_vector;
			return std::pair{std::move(roots), std::move(values)};
		} catch (std::bad_alloc const&) {
			return std::unexpected(PolynomialError::AllocationFailure);
		} catch (std::length_error const&) {
			return std::unexpected(PolynomialError::ResourceOverflow);
		}
	}

	template <typename Self>
	/** Return pairs (ω_k, p(ω_k)); return empty vectors on typed failure. */
	auto roots_of_unity_with_values(this Self const& self, std::size_t n)
			-> std::pair<
					std::vector<std::complex<real_t<typename Self::scalar_type>>>,
					std::vector<std::complex<real_t<typename Self::scalar_type>>>> {
		auto result = self.try_roots_of_unity_with_values(n);
		if (!result) {
			spdlog::error("roots of unity evaluation failed: {}",
			              static_cast<int>(result.error()));
			return {};
		}
		return std::move(*result);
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
		std::vector<complex_type> result(n);
		{
#if defined(EIGEN_FFTW_DEFAULT)
			auto fft_lifecycle_lock =
					std::scoped_lock{utils::transform::fft_lifecycle::process_mutex()};
#endif
			Eigen::FFT<real_type> fft_engine;
			fft_engine.fwd(result, fft_input);
		}

		return result;
	}
};

}  // namespace qsp_tools::polynomial
