#pragma once

#include "poly_base.hpp"

#include <range/v3/iterator/operations.hpp>
#include <range/v3/range/conversion.hpp>
#include <range/v3/view/concat.hpp>
#include <range/v3/view/drop.hpp>
#include <range/v3/view/reverse.hpp>
#include <range/v3/view/take_while.hpp>

namespace qsp_tools::polynomial {

namespace detail {
template <typename Scalar>
auto cheb_to_monomial(Polynomial<Scalar, Basis::Chebyshev> const& p)
		-> std::expected<Polynomial<Scalar, Basis::Monomial>, PolynomialError>;

template <typename Scalar>
auto monomial_to_cheb(Polynomial<Scalar, Basis::Monomial> const& p)
		-> std::expected<Polynomial<Scalar, Basis::Chebyshev>, PolynomialError>;

template <Basis To, typename Scalar>
auto monomial_to_orthogonal(Polynomial<Scalar, Basis::Monomial> const& p)
		-> std::expected<Polynomial<Scalar, To>, PolynomialError>;

template <typename Scalar, Basis From>
auto orthogonal_to_monomial(Polynomial<Scalar, From> const& p)
		-> std::expected<Polynomial<Scalar, Basis::Monomial>, PolynomialError>;
}  // namespace detail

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

	struct UncheckedTag {};

	[[nodiscard]] static constexpr auto valid_exponent_range(Eigen::Index count,
	                                                         int offset) noexcept
			-> bool {
		if (count < 0 || count > std::numeric_limits<int>::max()) {
			return false;
		}
		if (count == 0) {
			return true;
		}
		auto const last = static_cast<std::int64_t>(offset) +
		                  static_cast<std::int64_t>(count) - 1;
		return last >= std::numeric_limits<int>::min() &&
		       last <= std::numeric_limits<int>::max();
	}

	[[nodiscard]] static constexpr auto checked_int(std::int64_t value) noexcept
			-> std::optional<int> {
		if (value < std::numeric_limits<int>::min() ||
		    value > std::numeric_limits<int>::max()) {
			return std::nullopt;
		}
		return static_cast<int>(value);
	}

	[[nodiscard]] static constexpr auto checked_range_count(int first,
	                                                        int last) noexcept
			-> std::optional<int> {
		if (first > last) {
			return 0;
		}
		auto const count =
				static_cast<std::int64_t>(last) - static_cast<std::int64_t>(first) + 1;
		if (count > std::numeric_limits<int>::max()) {
			return std::nullopt;
		}
		return static_cast<int>(count);
	}

	explicit Polynomial(UncheckedTag,
	                    Eigen::VectorX<Scalar> coeffs,
	                    int offset,
	                    BasisParams<real_t<Scalar>> params) noexcept
			: coeffs_(std::move(coeffs)), offset_(offset), params_(params) {}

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
	 * @param params  Validated basis parameters (Hermite convention,
	 * Laguerre/Jacobi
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
		if (!valid_exponent_range(coeffs_.size(), offset_)) {
			throw std::length_error(
					"polynomial coefficient storage exceeds the integer exponent range");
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

	/** Construct a polynomial through the typed exponent/allocation boundary. */
	[[nodiscard]] static auto create(Vec coeffs,
	                                 int offset = 0,
	                                 BasisParams<real_type> params = {})
			-> std::expected<Polynomial, PolynomialError> {
		if constexpr (B != Basis::Laurent) {
			offset = 0;
		}
		if (!valid_exponent_range(coeffs.size(), offset)) {
			return std::unexpected(PolynomialError::ExponentRangeOverflow);
		}
		return Polynomial{UncheckedTag{}, std::move(coeffs), offset, params};
	}

	/** Construct initializer-list storage through the typed boundary. */
	[[nodiscard]] static auto create(std::initializer_list<Scalar> coefficients,
	                                 int offset = 0,
	                                 BasisParams<real_type> params = {})
			-> std::expected<Polynomial, PolynomialError> {
		if (coefficients.size() >
		    static_cast<std::size_t>(std::numeric_limits<int>::max())) {
			return std::unexpected(PolynomialError::ExponentRangeOverflow);
		}
		try {
			Vec values = Vec::Map(coefficients.begin(),
			                      static_cast<Eigen::Index>(coefficients.size()));
			return create(std::move(values), offset, params);
		} catch (std::bad_alloc const&) {
			return std::unexpected(PolynomialError::AllocationFailure);
		}
	}

	// Size and exponent range
	/**
	 * @brief Number of stored coefficients (allocated length).
	 */
	[[nodiscard]] auto size() const -> int {
		if (!valid_exponent_range(coeffs_.size(), offset_)) {
			throw std::length_error(
					"polynomial coefficient storage exceeds the integer exponent range");
		}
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
		auto const last = static_cast<std::int64_t>(offset_) +
		                  static_cast<std::int64_t>(size()) - 1;
		return {offset_, static_cast<int>(last)};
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
		std::vector<int> idx;
		idx.reserve(static_cast<std::size_t>(size()));
		for (int index = 0; index < size(); ++index) {
			idx.push_back(static_cast<int>(static_cast<std::int64_t>(offset_) +
			                               static_cast<std::int64_t>(index)));
		}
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
			for (auto k = static_cast<std::int64_t>(emin);
			     k <= 0 && -k <= static_cast<std::int64_t>(emax); ++k) {
				auto const index =
						static_cast<Eigen::Index>(k - static_cast<std::int64_t>(offset_));
				auto const reflected_index =
						static_cast<Eigen::Index>(-k - static_cast<std::int64_t>(offset_));
				auto const& ak = coeffs_[index];
				auto const& a_mk = coeffs_[reflected_index];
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

	[[nodiscard]] auto ensure_capacity_for_exponent(int e)
			-> std::expected<void, PolynomialError> {
		int const lo = offset_;
		auto const hi = size() == 0
		                    ? static_cast<std::int64_t>(offset_) - 1
		                    : static_cast<std::int64_t>(offset_) + size() - 1;

		if (size() > 0 && e >= lo && static_cast<std::int64_t>(e) <= hi) {
			return {};
		}

		try {
			if constexpr (B == Basis::Laurent) {
				if (size() == 0) {
					coeffs_.resize(1);
					coeffs_.setZero();
					offset_ = e;
					return {};
				}
				if (e < offset_) {
					auto const prepend_wide = static_cast<std::int64_t>(offset_) - e;
					auto const new_size = prepend_wide + size();
					if (new_size > std::numeric_limits<int>::max()) {
						return std::unexpected(PolynomialError::ExponentRangeOverflow);
					}
					auto const prepend = static_cast<int>(prepend_wide);
					Vec newc(static_cast<int>(new_size));
					newc.head(prepend).setZero();
					newc.tail(size()) = coeffs_;
					coeffs_.swap(newc);
					offset_ = e;
				} else {
					auto const append_wide = static_cast<std::int64_t>(e) - hi;
					auto const new_size = static_cast<std::int64_t>(size()) + append_wide;
					if (new_size > std::numeric_limits<int>::max()) {
						return std::unexpected(PolynomialError::ExponentRangeOverflow);
					}
					auto const append = static_cast<int>(append_wide);
					auto const newN = static_cast<int>(new_size);
					coeffs_.conservativeResize(newN);
					coeffs_.tail(append).setZero();
				}
			} else {
				// Non-Laurent: only allow nonnegative exponents; negative handled by
				// caller as warn+no-op
				if (e < 0)
					return {};
				if (size() == 0) {
					auto const new_size = static_cast<std::int64_t>(e) + 1;
					if (new_size > std::numeric_limits<int>::max()) {
						return std::unexpected(PolynomialError::ExponentRangeOverflow);
					}
					coeffs_.resize(static_cast<int>(new_size));
					coeffs_.setZero();
					offset_ = 0;
					return {};
				}
				auto const hi2 = static_cast<std::int64_t>(offset_) + size() - 1;
				if (e > hi2) {
					auto const append_wide = static_cast<std::int64_t>(e) - hi2;
					auto const new_size = static_cast<std::int64_t>(size()) + append_wide;
					if (new_size > std::numeric_limits<int>::max()) {
						return std::unexpected(PolynomialError::ExponentRangeOverflow);
					}
					auto const append = static_cast<int>(append_wide);
					auto const newN = static_cast<int>(new_size);
					coeffs_.conservativeResize(newN);
					coeffs_.tail(append).setZero();
				}
			}
		} catch (std::bad_alloc const&) {
			return std::unexpected(PolynomialError::AllocationFailure);
		}
		return {};
	}

	struct CoeffProxy {
		Polynomial& p;
		int e;

		// Read as value (0 if out-of-range)
		operator Scalar() const { return static_cast<Polynomial const&>(p).at(e); }

		// Assign with auto-grow / warn+no-op for negative on non-Laurent
		CoeffProxy& operator=(Scalar const& v) {
			if constexpr (B != Basis::Laurent) {
				if (e < 0) {
					spdlog::warn(
							"Attempt to set coefficient at negative exponent {} on "
							"non-Laurent basis {}; ignoring.",
							e, static_cast<int>(B));
					return *this;  // no-op
				}
			}
			auto result = p.set_coefficient(e, v);
			if (!result) {
				if (result.error() == PolynomialError::AllocationFailure) {
					throw std::bad_alloc{};
				}
				throw std::length_error(
						"polynomial coefficient growth exceeds the exponent range");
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
	// Dense coefficient accessor for *all* bases. The mutable view permits
	// element updates but cannot resize the owning storage and invalidate the
	// sealed exponent range.
	auto coeffs_dense() -> Eigen::Ref<Vec> { return coeffs_; }
	auto coeffs_dense() const -> Vec const& { return coeffs_; }

	/** Set one coefficient, growing storage only when the full range is valid. */
	[[nodiscard]] auto set_coefficient(int exponent, Scalar const& value)
			-> std::expected<void, PolynomialError> {
		if constexpr (B != Basis::Laurent) {
			if (exponent < 0) {
				return std::unexpected(PolynomialError::InvalidArgument);
			}
		}
		auto const current_index = static_cast<std::int64_t>(exponent) - offset_;
		if (current_index >= 0 && current_index < size()) {
			coeffs_[static_cast<Eigen::Index>(current_index)] = value;
			return {};
		}
		auto const old_offset = offset_;
		Vec old_coefficients;
		try {
			old_coefficients = coeffs_;
		} catch (std::bad_alloc const&) {
			return std::unexpected(PolynomialError::AllocationFailure);
		}
		auto capacity = ensure_capacity_for_exponent(exponent);
		if (!capacity) {
			offset_ = old_offset;
			coeffs_.swap(old_coefficients);
			return std::unexpected(capacity.error());
		}
		auto const index = static_cast<std::int64_t>(exponent) - offset_;
		if (index < 0 || index >= coeffs_.size()) {
			offset_ = old_offset;
			coeffs_.swap(old_coefficients);
			return std::unexpected(PolynomialError::ExponentRangeOverflow);
		}
		coeffs_[static_cast<Eigen::Index>(index)] = value;
		return {};
	}

	// Basis-specific "coeffs()" API:
	//  - Laurent: returns a sparse map<int, Scalar> snapshot (exponent -> coeff).
	//  - Other bases: returns the Eigen vector.
	template <Basis BB = B>
		requires(BB == Basis::Laurent)
	auto coeffs() const -> std::map<int, Scalar> {
		std::map<int, Scalar> out;
		for (int i = 0; i < size(); ++i) {
			int const e = static_cast<int>(static_cast<std::int64_t>(offset_) + i);
			out.emplace(e, coeffs_[i]);
		}
		return out;
	}

	template <Basis BB = B>
		requires(BB != Basis::Laurent)
	auto coeffs() -> Eigen::Ref<Vec> {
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
		auto const i = static_cast<std::int64_t>(exponent) - offset_;
		if (i < 0 || i >= size()) {
			return Scalar{};
		}
		return coeffs_[static_cast<Eigen::Index>(i)];
	}

	// WRITE: like std::vector::at — throws if not currently stored in the buffer,
	// or if exponent is not supported by this basis.
	auto at(int exponent) -> Scalar& {
		// Basis support check
		if (!basis_allows_negative_indices() && exponent < 0) {
			throw std::out_of_range("negative exponent not supported by this basis");
		}
		auto const i = static_cast<std::int64_t>(exponent) - offset_;
		if (i < 0 || i >= size()) {
			throw std::out_of_range(
					"coefficient index is outside the allocated range");
		}
		return coeffs_[static_cast<Eigen::Index>(i)];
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

	/** Extract an exponent window, preserving the legacy zero-padded shape. */
	[[nodiscard]] auto try_truncate(int m, int n) const
			-> std::expected<Polynomial, PolynomialError> {
		if (m > n) {
			return Polynomial{};
		}
		int const first_index = B == Basis::Laurent ? m : 0;
		if (n < first_index) {
			return Polynomial{};
		}
		auto const count = checked_range_count(first_index, n);
		if (!count) {
			return std::unexpected(PolynomialError::ExponentRangeOverflow);
		}
		try {
			Vec values(*count);
			for (int index = 0; index < *count; ++index) {
				auto const exponent =
						static_cast<int>(static_cast<std::int64_t>(first_index) + index);
				values[index] =
						exponent < m ? Scalar{} : std::as_const(*this).at(exponent);
			}
			return Polynomial{UncheckedTag{}, std::move(values), first_index,
			                  params_};
		} catch (std::bad_alloc const&) {
			return std::unexpected(PolynomialError::AllocationFailure);
		} catch (std::length_error const&) {
			return std::unexpected(PolynomialError::ResourceOverflow);
		}
	}

	/**
	 * @brief Extract sub-polynomial with exponents in [m, n] (inclusive).
	 *
	 * This compatibility wrapper throws only when the typed allocation boundary
	 * cannot be represented. Prefer `try_truncate()` in failure-sensitive code.
	 */
	auto truncate(int m, int n) const -> Polynomial {
		auto result = try_truncate(m, n);
		if (result) {
			return std::move(*result);
		}
		if (result.error() == PolynomialError::AllocationFailure) {
			throw std::bad_alloc{};
		}
		throw std::length_error("truncated polynomial exceeds resource limits");
	}

	/**
	 * @brief Euclidean norm of the coefficient vector.
	 */
	auto l2_norm() const -> Scalar { return coeffs_dense().template lpNorm<2>(); }

	// ----------------------------------------------------------------------------------------
	// Arithmetic (same basis only)
	// ----------------------------------------------------------------------------------------
	friend auto operator+(Polynomial const& a, Polynomial const& b)
			-> std::expected<Polynomial, PolynomialError> try {
		if (!a.params_.template compatible_with<B>(b.params_)) {
			return std::unexpected(PolynomialError::IncompatibleBasisParameters);
		}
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
		auto const n = checked_range_count(emin, emax);
		if (!n) {
			return std::unexpected(PolynomialError::ExponentRangeOverflow);
		}

		Vec c;
		try {
			c = Vec::Zero(*n);
		} catch (std::bad_alloc const&) {
			return std::unexpected(PolynomialError::AllocationFailure);
		}
		for (int index = 0; index < *n; ++index) {
			auto const exponent =
					static_cast<int>(static_cast<std::int64_t>(emin) + index);
			c[index] = a.at(exponent) + b.at(exponent);
		}

		return Polynomial{UncheckedTag{}, std::move(c), emin, a.params_};
	} catch (std::bad_alloc const&) {
		return std::unexpected(PolynomialError::AllocationFailure);
	} catch (std::length_error const&) {
		return std::unexpected(PolynomialError::ResourceOverflow);
	}

	friend auto operator-(Polynomial const& a, Polynomial const& b)
			-> std::expected<Polynomial, PolynomialError> try {
		if (!a.params_.template compatible_with<B>(b.params_)) {
			return std::unexpected(PolynomialError::IncompatibleBasisParameters);
		}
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
		auto const n = checked_range_count(emin, emax);
		if (!n) {
			return std::unexpected(PolynomialError::ExponentRangeOverflow);
		}

		Vec c;
		try {
			c = Vec::Zero(*n);
		} catch (std::bad_alloc const&) {
			return std::unexpected(PolynomialError::AllocationFailure);
		}
		for (int index = 0; index < *n; ++index) {
			auto const exponent =
					static_cast<int>(static_cast<std::int64_t>(emin) + index);
			c[index] = a.at(exponent) - b.at(exponent);
		}

		return Polynomial{UncheckedTag{}, std::move(c), emin, a.params_};
	} catch (std::bad_alloc const&) {
		return std::unexpected(PolynomialError::AllocationFailure);
	} catch (std::length_error const&) {
		return std::unexpected(PolynomialError::ResourceOverflow);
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
		try {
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
				auto const shifted_offset =
						checked_int(static_cast<std::int64_t>(offset_) - 1);
				if (!shifted_offset) {
					return std::unexpected(PolynomialError::ExponentRangeOverflow);
				}
				Vec c(n);  // same length; shift offset down
				for (int i = 0; i < n; ++i) {
					int const e =
							static_cast<int>(static_cast<std::int64_t>(offset_) + i);
					c[i] = Scalar(e) * coeffs_[i];  // d/dx x^e = e x^{e-1}
				}
				return Polynomial{UncheckedTag{}, std::move(c), *shifted_offset,
				                  params_};
			} else {
				return this->template convert_to<Basis::Monomial>()
				    .and_then(
								[](auto const& monomial) { return monomial.derivative(); })
				    .and_then([](auto const& derivative) {
							return derivative.template convert_to<B>();
						});
			}
		} catch (std::bad_alloc const&) {
			return std::unexpected(PolynomialError::AllocationFailure);
		} catch (std::length_error const&) {
			return std::unexpected(PolynomialError::ResourceOverflow);
		}
	}

	auto integral_impl() const -> std::expected<Polynomial, PolynomialError> {
		try {
			if constexpr (B == Basis::Monomial) {
				int const n = size();
				if (n == std::numeric_limits<int>::max()) {
					return std::unexpected(PolynomialError::ResourceOverflow);
				}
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
						return std::unexpected(
								PolynomialError::InvalidArgument);  // log term
					}
				}
				int const n = size();
				auto const shifted_offset =
						checked_int(static_cast<std::int64_t>(offset_) + 1);
				auto const shifted_last =
						checked_int(static_cast<std::int64_t>(emax) + 1);
				if (!shifted_offset || !shifted_last) {
					return std::unexpected(PolynomialError::ExponentRangeOverflow);
				}
				Vec c(n);  // same length; shift offset up
				c.setZero();
				for (int i = 0; i < n; ++i) {
					int const e =
							static_cast<int>(static_cast<std::int64_t>(offset_) + i);
					if (e == -1) {
						continue;
					}
					auto c_clamp = [](Scalar val) {
						auto tol = machine_threshold<Scalar>();
						return (std::abs(val) > tol) ? val : Scalar{0};
					}(coeffs_[i]);
					c[i] = c_clamp / Scalar(e + 1);  // ∫ x^e dx = x^{e+1}/(e+1)
				}
				return Polynomial{UncheckedTag{}, std::move(c), *shifted_offset,
				                  params_};
			} else {
				return this->template convert_to<Basis::Monomial>()
				    .and_then([](auto const& monomial) { return monomial.integral(); })
				    .and_then([](auto const& integral) {
							return integral.template convert_to<B>();
						});
			}
		} catch (std::bad_alloc const&) {
			return std::unexpected(PolynomialError::AllocationFailure);
		} catch (std::length_error const&) {
			return std::unexpected(PolynomialError::ResourceOverflow);
		}
	}

	// ----------------------------------------------------------------------------------------
	// Composition: p(q(x)) — implemented in monomial via Horner; others convert
	// ----------------------------------------------------------------------------------------
	auto compose_impl(Polynomial const& inner)
			-> std::expected<Polynomial, PolynomialError> {
		if constexpr (B == Basis::Monomial) {
			std::expected<Polynomial, PolynomialError> acc{
					Polynomial{Vec::Zero(1), 0, params_}};
			for (int i = size() - 1; i >= 0; --i) {
				acc = std::move(acc).and_then([this, &inner, i](Polynomial current) {
					return (current * inner).and_then([this, i](Polynomial product) {
						return product +
						       Polynomial{Vec::Constant(1, coeffs_[i]), 0, params_};
					});
				});
			}
			return acc;
		} else {
			return this->template convert_to<Basis::Monomial>().and_then(
					[&inner](auto const& outer_monomial) {
						return inner.template convert_to<Basis::Monomial>()
				        .and_then([&outer_monomial](auto const& inner_monomial) {
									return outer_monomial.compose(inner_monomial);
								})
				        .and_then([](auto const& composed) {
									return composed.template convert_to<B>();
								});
					});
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

	[[nodiscard]] auto shift_impl(int offset)
			-> std::expected<void, PolynomialError> {
		if (size() == 0) {
			return {};
		}
		auto const [first, last] = allocated_range_impl();
		auto const shifted_first = checked_int(static_cast<std::int64_t>(first) +
		                                       static_cast<std::int64_t>(offset));
		auto const shifted_last = checked_int(static_cast<std::int64_t>(last) +
		                                      static_cast<std::int64_t>(offset));
		if (!shifted_first || !shifted_last) {
			return std::unexpected(PolynomialError::ExponentRangeOverflow);
		}
		offset_ = *shifted_first;
		return {};
	}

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
			return detail::cheb_to_monomial(*this);
		} else if constexpr (B == Basis::Monomial && To == Basis::Chebyshev) {
			return detail::monomial_to_cheb(*this);
		} else if constexpr (B == Basis::Laurent && To == Basis::Monomial) {
			auto [emin, _] = allocated_range_impl();
			if (emin < 0) {
				return std::unexpected(PolynomialError::UnsupportedBasisConversion);
			}
			return Polynomial<Scalar, Basis::Monomial>{coeffs_, 0, params_};
		} else if constexpr (B == Basis::Chebyshev && To == Basis::Laurent) {
			auto const converted_size =
					static_cast<std::int64_t>(coeffs_.rows()) * 2 - 1;
			if (coeffs_.rows() > 0 &&
			    converted_size > std::numeric_limits<int>::max()) {
				return std::unexpected(PolynomialError::ExponentRangeOverflow);
			}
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
				auto const reflected = -static_cast<std::int64_t>(k);
				if (reflected < std::numeric_limits<int>::min() ||
				    reflected > std::numeric_limits<int>::max()) {
					return std::unexpected(PolynomialError::ExponentRangeOverflow);
				}
				if (std::abs(this->at(k) - this->at(static_cast<int>(reflected))) >
				    machine_threshold<Scalar>()) {
					return std::unexpected(PolynomialError::UnsupportedBasisConversion);
					;
				}
			}
			auto const zero_index = -static_cast<std::int64_t>(offset_);
			if (zero_index < 0 || zero_index >= coeffs_.size()) {
				return std::unexpected(PolynomialError::UnsupportedBasisConversion);
			}

			Vec n_coeffs = coeffs_(Eigen::seq(static_cast<Eigen::Index>(zero_index),
			                                  Eigen::indexing::last)) *
			               Scalar{2};
			n_coeffs(0) /= Scalar{2};
			return Polynomial<Scalar, Basis::Chebyshev>{std::move(n_coeffs), 0,
			                                            params_};

		} else if constexpr (B == Basis::Monomial && To == Basis::Laurent) {
			return Polynomial<Scalar, Basis::Laurent>{coeffs_, 0, params_};
		} else if constexpr (B == Basis::Monomial &&
		                     (To == Basis::Hermite || To == Basis::Laguerre ||
		                      To == Basis::Jacobi)) {
			return detail::monomial_to_orthogonal<To>(*this);
		} else if constexpr ((B == Basis::Hermite || B == Basis::Laguerre ||
		                      B == Basis::Jacobi) &&
		                     To == Basis::Monomial) {
			return detail::orthogonal_to_monomial(*this);
		} else if constexpr (To == Basis::Monomial) {
			return this->template convert_to<Basis::Monomial>().transform(
					[params = params_](auto const& monomial) {
						return Polynomial<Scalar, To>{monomial.coeffs_dense(), 0, params};
					});
		} else {
			return this->template convert_to<Basis::Monomial>().and_then(
					[](auto const& monomial) {
						return monomial.template convert_to<To>();
					});
		}
	}

 private:
	Vec coeffs_;
	int offset_ = 0;  // only meaningful for Laurent
	BasisParams<real_type> params_{};
};

}  // namespace qsp_tools::polynomial
