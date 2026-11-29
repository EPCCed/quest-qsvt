#include "qsp_approximation_barycentric.hpp"
#include "qsp_approximation_constrained.hpp"
#include "qsp_approximation_filters.hpp"
#include "qsp_approximation_hamiltonian.hpp"
#include "qsp_approximation_reciprocal.hpp"

#include <Eigen/QR>
#include <boost/math/policies/error_handling.hpp>
#include <boost/math/policies/policy.hpp>
#include <boost/math/special_functions/bessel.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <ranges>
#include <utility>
#include <vector>

namespace qsp_tools::approximation::detail {

namespace {

// Boost must preserve the producing scalar precision. Exceptions from this
// bounded special-function boundary become typed construction failures.
using FilterBesselPolicy = boost::math::policies::policy<
		boost::math::policies::promote_float<false>,
		boost::math::policies::promote_double<false>,
		boost::math::policies::max_series_iterations<100000>,
		boost::math::policies::evaluation_error<
				boost::math::policies::throw_on_error>,
		boost::math::policies::overflow_error<
				boost::math::policies::throw_on_error>,
		boost::math::policies::domain_error<boost::math::policies::throw_on_error>,
		boost::math::policies::underflow_error<
				boost::math::policies::throw_on_error>,
		boost::math::policies::denorm_error<boost::math::policies::throw_on_error>>;

// Independent integer-order calls use Boost's stable recurrence selection.
// Disable hidden native-precision promotion and all implicit precision retries.
using JacobiAngerBesselPolicy = boost::math::policies::policy<
		boost::math::policies::promote_float<false>,
		boost::math::policies::promote_double<false>,
		boost::math::policies::max_series_iterations<100000>,
		boost::math::policies::evaluation_error<
				boost::math::policies::throw_on_error>,
		boost::math::policies::overflow_error<
				boost::math::policies::throw_on_error>,
		boost::math::policies::domain_error<boost::math::policies::throw_on_error>,
		boost::math::policies::underflow_error<
				boost::math::policies::throw_on_error>,
		boost::math::policies::denorm_error<boost::math::policies::throw_on_error>>;

}  // namespace

template <typename Real>
auto filter_affine(std::vector<Real> const& input, Real slope, Real offset)
		-> std::vector<Real> {
	auto previous = std::vector<Real>(input.size(), Real{});
	auto current = previous, next = previous, output = previous;
	previous[0] = Real{1};
	output[0] = input[0];
	if (input.size() == 1)
		return output;
	current[0] = offset;
	current[1] = slope;
	for (std::size_t j = 1; j < input.size(); ++j) {
		for (std::size_t k = 0; k <= j; ++k)
			output[k] += input[j] * current[k];
		if (j + 1 == input.size())
			break;
		std::ranges::fill(next, Real{});
		for (std::size_t k = 0; k <= j; ++k) {
			next[k] += Real{2} * offset * current[k] - previous[k];
			// 2y T_k(y) = T_(k+1)(y) + T_|k-1|(y), also at k=0.
			next[k + 1] += slope * current[k];
			next[k == 0 ? 1 : k - 1] += slope * current[k];
		}
		previous.swap(current);
		current.swap(next);
	}
	return output;
}

template <typename Real>
auto filter_erf_coefficients(int degree, Real smoothing) -> std::vector<Real> {
	auto result = std::vector<Real>(static_cast<std::size_t>(degree) + 1, Real{});
	auto const beta = Real{0.5} * smoothing * smoothing;
	auto const damping = std::exp(-beta);
	auto const prefactor =
			Real{2} * smoothing / std::sqrt(std::numbers::pi_v<Real>);
	auto scaled_bessel = [&](int order) -> Real {
		return damping *
		       boost::math::cyl_bessel_i(order, beta, FilterBesselPolicy{});
	};
	result[1] = prefactor * scaled_bessel(0);
	for (int j = 1; j <= (degree - 1) / 2; ++j) {
		auto const weight =
				prefactor * (j % 2 == 0 ? Real{1} : Real{-1}) * scaled_bessel(j);
		result[static_cast<std::size_t>(2 * j + 1)] +=
				weight / static_cast<Real>(2 * j + 1);
		result[static_cast<std::size_t>(2 * j - 1)] -=
				weight / static_cast<Real>(2 * j - 1);
	}
	return result;
}

template <typename Real>
auto filter_isolated_coefficients(int degree, Real gap) -> std::vector<Real> {
	auto const count = static_cast<std::size_t>(degree) + 1;
	auto previous = std::vector<Real>(count, Real{});
	auto current = previous, next = previous;
	previous[0] = Real{1};
	auto const square = gap * gap;
	current[0] = square / (Real{1} + square);
	current[2] = -Real{1} / (Real{1} + square);
	// D_l = cosh(2l atanh(gap)); use ratios without ever forming D_l.
	auto const q = (Real{1} - gap) / (Real{1} + gap);
	auto const q2 = q * q;
	auto power = q2;
	auto old_ratio = Real{2} * q / (Real{1} + q2);
	for (int ell = 2; ell <= degree / 2; ++ell) {
		auto const new_power = power * q2;
		auto const ratio = q * (Real{1} + power) / (Real{1} + new_power);
		auto const factor = Real{2} / ((Real{1} + gap) * (Real{1} + gap)) *
		                    (Real{1} + power) / (Real{1} + new_power);
		std::ranges::fill(next, Real{});
		for (std::size_t j = 0; j <= static_cast<std::size_t>(2 * (ell - 1));
		     j += 2) {
			next[j] += factor * square * current[j] - ratio * old_ratio * previous[j];
			// T_2 T_j = (T_(j+2) + T_|j-2|)/2, also at j=0.
			next[j + 2] -= Real{0.5} * factor * current[j];
			next[j > 2 ? j - 2 : 2 - j] -= Real{0.5} * factor * current[j];
		}
		previous.swap(current);
		current.swap(next);
		power = new_power;
		old_ratio = ratio;
	}
	return current;
}

template <critical_point::interval_real Real>
auto jacobi_anger_coefficients(int degree,
                               bool cosine,
                               Real tau,
                               Real output_scale)
		-> std::expected<Eigen::VectorX<Real>, Failure> {
	auto coefficients =
			Eigen::VectorX<Real>::Zero(static_cast<Eigen::Index>(degree) + 1).eval();
	if (tau == Real{}) {
		if (cosine)
			coefficients[0] = output_scale;
		return coefficients;
	}
	try {
		for (std::size_t n = cosine ? 0U : 1U;
		     n < static_cast<std::size_t>(coefficients.size()); n += 2U) {
			auto const bessel = boost::math::cyl_bessel_j(
					static_cast<int>(n), std::abs(tau), JacobiAngerBesselPolicy{});
			auto const sign = ((n / 2) % 2 == 0 ? Real{1} : Real{-1}) *
			                  (!cosine && tau < Real{} ? Real{-1} : Real{1});
			// Form the bounded Bessel coefficient first: doubling
			// the output scale may overflow before it is reduced.
			auto const coefficient = (n == 0 ? Real{1} : Real{2}) * sign * bessel;
			auto const value = output_scale * coefficient;
			if (!std::isfinite(value) || bessel == Real{} || value == Real{} ||
			    std::fpclassify(value) == FP_SUBNORMAL)
				return std::unexpected(Failure{.code = FailureCode::nonconvergence});
			coefficients[static_cast<Eigen::Index>(n)] = value;
		}
	} catch (std::bad_alloc const&) {
		return std::unexpected(Failure{.code = FailureCode::allocation_failure});
	} catch (std::underflow_error const&) {
		return std::unexpected(Failure{.code = FailureCode::nonconvergence});
	} catch (std::overflow_error const&) {
		return std::unexpected(Failure{.code = FailureCode::nonconvergence});
	} catch (boost::math::evaluation_error const&) {
		return std::unexpected(Failure{.code = FailureCode::nonconvergence});
	} catch (std::exception const&) {
		return std::unexpected(Failure{.code = FailureCode::construction_failure});
	}
	return coefficients;
}

template <typename Real>
auto reciprocal_scaled_coefficient(Real coefficient,
                                 Real scale,
                                 Real radius,
                                 Real gap) -> Real {
	auto coefficient_exponent = 0, scale_exponent = 0;
	auto radius_exponent = 0, gap_exponent = 0;
	auto const coefficient_fraction =
			std::frexp(coefficient, &coefficient_exponent);
	auto const scale_fraction = std::frexp(scale, &scale_exponent);
	auto const radius_fraction = std::frexp(radius, &radius_exponent);
	auto const gap_fraction = std::frexp(gap, &gap_exponent);
	return std::ldexp(
			coefficient_fraction * scale_fraction / (radius_fraction * gap_fraction),
			coefficient_exponent + scale_exponent - radius_exponent - gap_exponent);
}

template <typename Real>
auto reciprocal_explicit_coefficients(int degree,
                                      Real gap,
                                      Real radius,
                                      Real scale) -> Eigen::VectorX<Real> {
	auto const n = (degree + 1) / 2;
	auto const count = static_cast<std::size_t>(degree) + 2;
	auto previous = std::vector<Real>(count, Real{});
	auto current = previous, next = previous;
	previous[0] = Real{1};
	auto const square = gap * gap;
	auto const denominator = (Real{1} + gap) * (Real{1} + gap);
	auto const r = (Real{1} - gap) / (Real{1} + gap);
	current[0] = square / denominator;
	current[2] = -Real{1} / denominator;
	for (int j = 2; j <= n; ++j) {
		std::ranges::fill(next, Real{});
		for (std::size_t k = 0; k <= static_cast<std::size_t>(2 * (j - 1));
		     k += 2) {
			next[k] +=
					Real{2} * square / denominator * current[k] - r * r * previous[k];
			next[k + 2] -= current[k] / denominator;
			next[k > 2 ? k - 2 : 2 - k] -= current[k] / denominator;
		}
		previous.swap(current);
		current.swap(next);
	}
	auto coefficients = Eigen::VectorX<Real>::Zero(degree + 1).eval();
	auto following = Real{};
	// The nonconstant even coefficients uniquely determine the odd quotient
	// [1-C(F_n-r^2 F_(n-1))]/y. Never divide cancelling point values near y=0.
	// Recur gap times that quotient, keeping the large inverse-gap factor out
	// until it can be combined with the physical radius and output scale.
	for (int k = degree + 1; k >= 2; k -= 2) {
		auto const index = static_cast<std::size_t>(k);
		following =
				-denominator * (current[index] - r * r * previous[index]) - following;
		coefficients[k - 1] =
				reciprocal_scaled_coefficient(following, scale, radius, gap);
	}
	return coefficients;
}

template <typename Real>
auto reciprocal_windowed_coefficients(int degree,
                                      Real gap,
                                      Real radius,
                                      Real scale,
                                      int window_degree,
                                      Real smoothing)
		-> std::expected<ReciprocalWindowCoefficients<Real>, Failure> {
	auto const inverse_degree = degree - window_degree;
	auto const b = (inverse_degree + 1) / 2;
	auto probabilities =
			std::vector<Real>(static_cast<std::size_t>(b) + 1, Real{});
	probabilities[0] = Real{1};
	// Stable binomial probabilities and their complete tails, without factorials.
	for (int j = 1; j <= b; ++j)
		probabilities[0] *= static_cast<Real>(2 * j - 1) / static_cast<Real>(2 * j);
	for (int j = 1; j <= b; ++j)
		probabilities[static_cast<std::size_t>(j)] =
				probabilities[static_cast<std::size_t>(j - 1)] *
				static_cast<Real>(b - j + 1) / static_cast<Real>(b + j);
	auto inverse =
			std::vector<Real>(static_cast<std::size_t>(inverse_degree) + 1, Real{});
	auto tail = Real{};
	for (int j = b - 1; j >= 0; --j) {
		tail += probabilities[static_cast<std::size_t>(j + 1)];
		inverse[static_cast<std::size_t>(2 * j + 1)] =
				(j % 2 == 0 ? Real{4} : Real{-4}) * tail;
	}
	auto const half_width = Real{0.75} * gap;
	auto window = filter_erf_coefficients(window_degree + 1,
	                                      smoothing * (Real{1} + half_width));
	window = filter_affine(window, Real{1} / (Real{1} + half_width),
	                       half_width / (Real{1} + half_width));
	window.resize(static_cast<std::size_t>(window_degree) + 1);
	window[0] = Real{1} - window[0];
	for (std::size_t j = 1; j < window.size(); ++j)
		window[j] = j % 2 == 0 ? -window[j] : Real{};
	// RN addition followed by one representable step upward encloses each exact
	// nonnegative sum. W/L is bounded, with compensating amplitude L in g_b L;
	// the product g_b W and the requested normalization remain unchanged.
	auto l1 = Real{};
	for (auto value : window)
		l1 = std::nextafter(l1 + std::abs(value),
		                    std::numeric_limits<Real>::infinity());
	if (!std::isfinite(l1) || !(l1 > Real{}))
		return std::unexpected(Failure{.code = FailureCode::construction_failure});
	auto coefficients = Eigen::VectorX<Real>::Zero(degree + 1).eval();
	for (std::size_t j = 1; j < inverse.size(); j += 2)
		for (std::size_t k = 0; k < window.size(); k += 2) {
			auto const value = Real{0.5} * inverse[j] * window[k];
			coefficients[static_cast<Eigen::Index>(j + k)] += value;
			coefficients[static_cast<Eigen::Index>(j > k ? j - k : k - j)] += value;
		}
	for (Eigen::Index j = 1; j < coefficients.size(); j += 2)
		coefficients[j] =
				reciprocal_scaled_coefficient(coefficients[j], scale, radius);
	return ReciprocalWindowCoefficients<Real>{std::move(coefficients), l1};
}

namespace constrained {

auto basis(double y, int degree) -> std::array<double, 129> {
	auto result = std::array<double, 129>{};
	result[0] = 1;
	if (degree > 0)
		result[1] = y;
	for (int j = 2; j <= degree; ++j)
		result[static_cast<std::size_t>(j)] =
				2 * y * result[static_cast<std::size_t>(j - 1)] -
				result[static_cast<std::size_t>(j - 2)];
	return result;
}

auto evaluate(Eigen::VectorXd const& coefficients, double y) -> double {
	double first{}, second{};
	for (Eigen::Index j = coefficients.size(); j-- > 1;) {
		auto const next = coefficients[j] + 2 * y * first - second;
		second = first;
		first = next;
	}
	return coefficients[0] + y * first - second;
}

auto node(double lo, double hi, std::size_t j, std::size_t count) -> double {
	if (j == 0)
		return lo;
	if (j + 1 == count)
		return hi;
	auto const fraction =
			(1 - std::cos(std::numbers::pi * static_cast<double>(j) /
			              static_cast<double>(count - 1))) /
			2;
	return std::lerp(lo, hi, fraction);
}

auto model(std::vector<Sample> const& samples,
           std::span<int const> indices,
           int degree,
           double beta) -> Model {
	auto const rows = static_cast<Eigen::Index>(2 * samples.size() + 1);
	auto const columns = static_cast<Eigen::Index>(indices.size() + 1);
	auto result = Model{Matrix::Zero(rows, columns), Vector::Zero(rows), 0};
	for (std::size_t i = 0; i < samples.size(); ++i) {
		auto const& sample = samples[i];
		auto const phi = basis(sample.y, degree);
		auto const row = static_cast<Eigen::Index>(2 * i);
		for (std::size_t k = 0; k < indices.size(); ++k) {
			result.a(row, static_cast<Eigen::Index>(k)) =
					phi[static_cast<std::size_t>(indices[k])];
			result.a(row + 1, static_cast<Eigen::Index>(k)) =
					-phi[static_cast<std::size_t>(indices[k])];
		}
		if (sample.fitting) {
			result.a(row, columns - 1) = result.a(row + 1, columns - 1) = -1;
			result.b[row] = sample.target;
			result.b[row + 1] = -sample.target;
			result.initial_error =
					std::max(result.initial_error, std::abs(sample.target));
		} else {
			result.b[row] = result.b[row + 1] = beta;
		}
	}
	result.a(rows - 1, columns - 1) = -1;
	return result;
}

auto simplex(Model const& finite, Budget& budget) -> std::optional<Vector> {
	auto const rows = finite.a.rows(), coefficients = finite.a.cols() - 1;
	auto const variables = 2 * coefficients + 1;
	auto const columns = variables + rows + 1;
	auto tableau = Matrix::Zero(rows + 1, columns).eval();
	auto basic = std::vector<Eigen::Index>(static_cast<std::size_t>(rows));
	for (Eigen::Index i = 0; i < rows; ++i) {
		for (Eigen::Index j = 0; j < coefficients; ++j) {
			tableau(i, j) = finite.a(i, j);
			tableau(i, coefficients + j) = -finite.a(i, j);
		}
		// Free c=u-v; t=M-z. Restricting t<=M preserves the optimum because
		// c=0,t=M is feasible. All initial right sides are nonnegative.
		tableau(i, variables - 1) = -finite.a(i, coefficients);
		tableau(i, columns - 1) =
				finite.b[i] - finite.a(i, coefficients) * finite.initial_error;
		tableau(i, variables + i) = 1;
		basic[static_cast<std::size_t>(i)] = variables + i;
	}
	tableau(rows, variables - 1) = -1;
	auto const tolerance = budget.options.optimizer_tolerance;
	while (true) {
		if (!budget.iteration() ||
		    !budget.charge(multiply(static_cast<std::size_t>(rows + 1),
		                            static_cast<std::size_t>(columns))))
			return {};
		Eigen::Index entering = -1;
		// Bland entering and leaving ties are stable in declared row order.
		for (Eigen::Index j = 0; j + 1 < columns; ++j)
			if (tableau(rows, j) < -tolerance) {
				entering = j;
				break;
			}
		if (entering < 0)
			break;
		Eigen::Index leaving = -1;
		double ratio = std::numeric_limits<double>::infinity();
		for (Eigen::Index i = 0; i < rows; ++i) {
			if (tableau(i, entering) <= tolerance)
				continue;
			auto const candidate = tableau(i, columns - 1) / tableau(i, entering);
			if (candidate < ratio - tolerance ||
			    (std::abs(candidate - ratio) <= tolerance &&
			     (leaving < 0 || basic[static_cast<std::size_t>(i)] <
			                         basic[static_cast<std::size_t>(leaving)]))) {
				ratio = candidate;
				leaving = i;
			}
		}
		if (leaving < 0 || ratio < -tolerance) {
			budget.stop(FailureCode::nonconvergence);
			return {};
		}
		if (!budget.charge(
						multiply(2, multiply(static_cast<std::size_t>(rows + 1),
						                     static_cast<std::size_t>(columns)))))
			return {};
		auto const pivot = tableau(leaving, entering);
		tableau.row(leaving) /= pivot;
		for (Eigen::Index i = 0; i <= rows; ++i) {
			if (i == leaving)
				continue;
			auto const factor = tableau(i, entering);
			tableau.row(i) -= factor * tableau.row(leaving);
			tableau(i, entering) = 0;
		}
		basic[static_cast<std::size_t>(leaving)] = entering;
		if (!tableau.allFinite()) {
			budget.stop(FailureCode::nonconvergence);
			return {};
		}
	}
	auto values = Vector::Zero(variables).eval();
	for (Eigen::Index i = 0; i < rows; ++i)
		if (basic[static_cast<std::size_t>(i)] < variables)
			values[basic[static_cast<std::size_t>(i)]] = tableau(i, columns - 1);
	auto result = Vector(coefficients + 1);
	result.head(coefficients) =
			values.head(coefficients) - values.segment(coefficients, coefficients);
	result[coefficients] = finite.initial_error - values[variables - 1];
	return result;
}

auto exchange(Model const& finite, Budget& budget) -> std::optional<Vector> {
	auto const n = finite.a.cols(), rows = finite.a.rows();
	auto point = Vector::Zero(n).eval();
	point[n - 1] = finite.initial_error;
	auto objective = Vector::Zero(n).eval();
	objective[n - 1] = 1;
	auto active = std::vector<Eigen::Index>{};
	active.reserve(static_cast<std::size_t>(n));
	auto const tolerance = budget.options.optimizer_tolerance;
	auto const rank_threshold =
			64 * std::numeric_limits<double>::epsilon() * static_cast<double>(n);
	while (true) {
		if (!budget.iteration() ||
		    !budget.charge(
						add(multiply(16, multiply(static_cast<std::size_t>(n),
						                          multiply(static_cast<std::size_t>(n),
						                                   static_cast<std::size_t>(n)))),
						    multiply(4, multiply(static_cast<std::size_t>(rows),
						                         static_cast<std::size_t>(n))))))
			return {};
		auto direction = (-objective).eval();
		auto multipliers = Vector{};
		if (!active.empty()) {
			auto transposed =
					Eigen::MatrixXd(n, static_cast<Eigen::Index>(active.size()));
			for (std::size_t j = 0; j < active.size(); ++j)
				transposed.col(static_cast<Eigen::Index>(j)) =
						finite.a.row(active[j]).transpose();
			auto qr = Eigen::ColPivHouseholderQR<Eigen::MatrixXd>{transposed};
			qr.setThreshold(rank_threshold);
			if (qr.rank() != static_cast<Eigen::Index>(active.size())) {
				budget.stop(FailureCode::nonconvergence);
				return {};
			}
			multipliers = qr.solve(-objective);
			// A*P=Q*R: the first k columns of Q span the k independent
			// active normals. Project through Q rather than subtracting A times
			// ill-conditioned least-squares coefficients from the objective.
			// At full active rank the nullspace coordinates are exactly zero.
			auto coordinates = (qr.householderQ().adjoint() * direction).eval();
			coordinates.head(static_cast<Eigen::Index>(active.size())).setZero();
			direction = qr.householderQ() * coordinates;
		}
		if (!multipliers.allFinite() || !direction.allFinite() || !point.allFinite()) {
			budget.stop(FailureCode::nonconvergence);
			return {};
		}
		if (direction.norm() <= tolerance) {
			auto remove = active.size();
			for (std::size_t j = 0; j < active.size(); ++j)
				if (multipliers[static_cast<Eigen::Index>(j)] < -tolerance &&
				    (remove == active.size() || active[j] < active[remove]))
					remove = j;
			if (remove == active.size())
				return point;
			active.erase(active.begin() + static_cast<std::ptrdiff_t>(remove));
			continue;
		}
		double step = std::numeric_limits<double>::infinity();
		Eigen::Index blocker = -1;
		for (Eigen::Index i = 0; i < rows; ++i) {
			if (std::ranges::find(active, i) != active.end())
				continue;
			auto const slope = finite.a.row(i).dot(direction);
			if (slope <= tolerance)
				continue;
			auto const distance = (finite.b[i] - finite.a.row(i).dot(point)) / slope;
			if (distance < step - tolerance) {
				step = distance;
				blocker = i;
			}
		}
		if (blocker < 0 || step < -tolerance ||
		    active.size() >= static_cast<std::size_t>(n)) {
			budget.stop(FailureCode::nonconvergence);
			return {};
		}
		point += std::max(0.0, step) * direction;
		active.push_back(blocker);
	}
}

}  // namespace constrained

namespace barycentric {

template <typename Real>
auto valid_references(std::span<Real const> nodes) -> bool {
	return std::ranges::all_of(nodes, [](Real x) {
		       return std::isfinite(x) && std::abs(x) <= Real{1};
	       }) &&
	       std::ranges::adjacent_find(nodes, std::greater_equal{}) == nodes.end();
}

template <typename Real>
auto level(std::vector<Real> nodes, std::span<Real const> values)
		-> std::expected<Trial<Real>, Failure> {
	auto const count = nodes.size();
	if (count < 2 || values.size() != count || !valid_references<Real>(nodes))
		return std::unexpected(Failure{.code = FailureCode::invalid_request});
	auto trial = Trial<Real>{std::move(nodes), std::vector<Real>(count),
	                         std::vector<Real>(count), std::vector<Real>(count)};
	for (std::size_t i = 0; i < count; ++i) {
		auto sum = Sum<Real>{};
		for (std::size_t j = 0; j < count; ++j)
			if (i != j)
				sum.add(-std::log(std::abs(trial.nodes[i] - trial.nodes[j])));
		trial.log_weights[i] = sum.value();
		if (!std::isfinite(sum.value()) || !std::isfinite(values[i]))
			return std::unexpected(Failure{.code = FailureCode::construction_failure});
	}
	auto const maximum = *std::ranges::max_element(trial.log_weights);
	auto numerator = Sum<Real>{}, denominator = Sum<Real>{};
	for (std::size_t i = 0; i < count; ++i) {
		trial.log_weights[i] -= maximum;
		auto const magnitude = std::exp(trial.log_weights[i]);
		if (!(magnitude > Real{}) || !std::isfinite(magnitude))
			return std::unexpected(Failure{.code = FailureCode::construction_failure});
		trial.weights[i] = (count - 1U - i) % 2U == 0 ? magnitude : -magnitude;
		numerator.add(trial.weights[i] * values[i]);
		denominator.add(magnitude);
	}
	trial.level = numerator.value() /
	              ((count - 1U) % 2U == 0 ? denominator.value() : -denominator.value());
	for (std::size_t i = 0; i < count; ++i)
		trial.ordinates[i] = values[i] - (i % 2U == 0 ? trial.level : -trial.level);
	if (!std::isfinite(trial.level) ||
	    !std::ranges::all_of(trial.ordinates,
	                         [](Real x) { return std::isfinite(x); }))
		return std::unexpected(Failure{.code = FailureCode::construction_failure});
	return trial;
}

template <typename Real>
auto evaluate(Trial<Real> const& trial, Real point, Real limit)
		-> std::expected<Real, Failure> {
	auto const hit = std::ranges::find(trial.nodes, point);
	if (hit != trial.nodes.end())
		return trial.ordinates[static_cast<std::size_t>(hit - trial.nodes.begin())];
	auto maximum = -std::numeric_limits<Real>::infinity();
	for (std::size_t i = 0; i < trial.nodes.size(); ++i)
		maximum = std::max(
				maximum,
				trial.log_weights[i] - std::log(std::abs(point - trial.nodes[i])));
	auto numerator = Sum<Real>{}, denominator = Sum<Real>{},
			 absolute = Sum<Real>{};
	for (std::size_t i = 0; i < trial.nodes.size(); ++i) {
		auto const magnitude = std::exp(
				trial.log_weights[i] - std::log(std::abs(point - trial.nodes[i])) -
				maximum);
		// Do not multiply a tiny signed weight by the distance: that product
		// can underflow before its sign is inspected.
		auto const negative = std::signbit(trial.weights[i]) !=
		                      std::signbit(point - trial.nodes[i]);
		auto const term = negative ? -magnitude : magnitude;
		numerator.add(term * trial.ordinates[i]);
		denominator.add(term);
		absolute.add(magnitude);
	}
	auto const condition = absolute.value() / std::abs(denominator.value());
	if (!std::isfinite(condition) || condition > limit)
		return std::unexpected(Failure{.code = FailureCode::construction_failure});
	auto const result = numerator.value() / denominator.value();
	if (!std::isfinite(result))
		return std::unexpected(Failure{.code = FailureCode::construction_failure});
	return result;
}

template <typename Real>
auto convert(Trial<Real> const& trial, Real limit)
		-> std::expected<Eigen::VectorX<Real>, Failure> {
	auto const count = trial.nodes.size() - 1U;
	auto samples = std::vector<Real>(count);
	auto coefficients = Eigen::VectorX<Real>{static_cast<Eigen::Index>(count)};
	for (std::size_t j = 0; j < count; ++j) {
		auto const theta =
				std::numbers::pi_v<Real> * (static_cast<Real>(j) + Real{0.5}) /
				static_cast<Real>(count);
		auto value = evaluate(trial, std::cos(theta), limit);
		if (!value)
			return std::unexpected(value.error());
		samples[j] = *value;
	}
	for (std::size_t k = 0; k < count; ++k) {
		auto sum = Sum<Real>{};
		for (std::size_t j = 0; j < count; ++j)
			sum.add(samples[j] *
			        std::cos(std::numbers::pi_v<Real> * static_cast<Real>(k) *
			                 (static_cast<Real>(j) + Real{0.5}) /
			                 static_cast<Real>(count)));
		coefficients[static_cast<Eigen::Index>(k)] =
				sum.value() * (k == 0 ? Real{1} : Real{2}) / static_cast<Real>(count);
	}
	if (!coefficients.allFinite())
		return std::unexpected(Failure{.code = FailureCode::construction_failure});
	return coefficients;
}

template <typename Real>
auto exchange(std::vector<Sample<Real>> candidates,
              std::size_t required,
              Real minimum_magnitude) -> std::vector<Real> {
	std::erase_if(candidates, [=](auto const& sample) {
		return sample.error == Real{} ||
		       std::abs(sample.error) < minimum_magnitude;
	});
	if (candidates.empty())
		return {};
	std::ranges::sort(candidates, {}, &Sample<Real>::point);
	auto collapsed = std::vector<Sample<Real>>{};
	collapsed.reserve(candidates.size());
	for (auto const& sample : candidates) {
		if (!collapsed.empty() &&
		    std::signbit(collapsed.back().error) == std::signbit(sample.error)) {
			if (std::abs(sample.error) > std::abs(collapsed.back().error))
				collapsed.back() = sample;
		} else
			collapsed.push_back(sample);
	}
	if (collapsed.size() < required)
		return {};
	auto const strongest = static_cast<std::size_t>(
			std::ranges::max_element(collapsed, {},
			                         [](auto const& sample) {
				                         return std::abs(sample.error);
			                         }) -
			collapsed.begin());
	auto best_begin = std::size_t{};
	auto best_minimum = Real{-1};
	for (std::size_t begin = 0; begin + required <= collapsed.size(); ++begin) {
		if (strongest < begin || strongest >= begin + required)
			continue;
		auto minimum = std::numeric_limits<Real>::infinity();
		for (std::size_t i = begin; i < begin + required; ++i)
			minimum = std::min(minimum, std::abs(collapsed[i].error));
		if (minimum > best_minimum) {
			best_minimum = minimum;
			best_begin = begin;
		}
	}
	auto result = std::vector<Real>{};
	result.reserve(required);
	for (std::size_t i = best_begin; i < best_begin + required; ++i)
		result.push_back(collapsed[i].point);
	return result;
}

}  // namespace barycentric

#define QUEST_QSVT_INSTANTIATE_APPROX_KERNELS(Real)                             \
	template auto filter_affine<Real>(std::vector<Real> const&, Real, Real)       \
			-> std::vector<Real>;                                                     \
	template auto filter_erf_coefficients<Real>(int, Real) -> std::vector<Real>;  \
	template auto filter_isolated_coefficients<Real>(int, Real)                   \
			-> std::vector<Real>;                                                     \
	template auto jacobi_anger_coefficients<Real>(int, bool, Real, Real)          \
			-> std::expected<Eigen::VectorX<Real>, Failure>;                          \
	template auto reciprocal_scaled_coefficient<Real>(Real, Real, Real, Real)     \
			-> Real;                                                                  \
	template auto reciprocal_explicit_coefficients<Real>(int, Real, Real, Real)   \
			-> Eigen::VectorX<Real>;                                                  \
	template auto reciprocal_windowed_coefficients<Real>(int, Real, Real, Real,   \
	                                                     int, Real)               \
			-> std::expected<ReciprocalWindowCoefficients<Real>, Failure>;            \
	template auto barycentric::valid_references<Real>(std::span<Real const>)      \
			-> bool;                                                                  \
	template auto barycentric::level<Real>(std::vector<Real>,                     \
	                                       std::span<Real const>)                 \
			-> std::expected<barycentric::Trial<Real>, Failure>;                      \
	template auto barycentric::evaluate<Real>(barycentric::Trial<Real> const&,    \
	                                          Real, Real)                         \
			-> std::expected<Real, Failure>;                                          \
	template auto barycentric::convert<Real>(barycentric::Trial<Real> const&,     \
	                                         Real)                                \
			-> std::expected<Eigen::VectorX<Real>, Failure>;                          \
	template auto barycentric::exchange<Real>(std::vector<barycentric::Sample<Real>>, \
	                                          std::size_t, Real)                  \
			-> std::vector<Real>;

QUEST_QSVT_INSTANTIATE_APPROX_KERNELS(float)
QUEST_QSVT_INSTANTIATE_APPROX_KERNELS(double)
QUEST_QSVT_INSTANTIATE_APPROX_KERNELS(long double)

#undef QUEST_QSVT_INSTANTIATE_APPROX_KERNELS

}  // namespace qsp_tools::approximation::detail
