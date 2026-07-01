module;
#include <cmath>
#include <complex>
#include <expected>

#include <fmt/format.h>

export module qsp.utils.polynomial:formatter;
import :laurent_norm;

export {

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
}

export namespace qsp_tools::polynomial {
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
