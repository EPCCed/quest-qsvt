#if defined(__clang__)
#pragma clang diagnostic ignored "-Wc2y-extensions"
#endif

#include "backend/quest/detail/native_cache.hpp"
#include "backend/quest/detail/numerical_proof.hpp"
#include "backend/quest/detail/unitary_certificate.hpp"

#include <catch2/catch_test_macros.hpp>

#include <boost/multiprecision/cpp_bin_float.hpp>
#include <boost/multiprecision/cpp_dec_float.hpp>

#include <Eigen/Core>

#include <array>
#include <bit>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <type_traits>

namespace qsvt_tools::backend::quest::detail {
namespace {

using gates::Orientation;

[[nodiscard]] auto bits(double value) noexcept -> std::uint64_t {
	return std::bit_cast<std::uint64_t>(value);
}

void check_bits(qcomp actual, std::complex<double> expected) {
	CHECK(bits(actual.real()) == bits(expected.real()));
	CHECK(bits(actual.imag()) == bits(expected.imag()));
}

[[nodiscard]] auto proof_context(double epsilon, std::size_t instruction = 7U)
		-> ProofContext {
	auto fingerprint = circuit::capture_numeric_environment();
	REQUIRE(fingerprint);
	return ProofContext{
			.fingerprint = *fingerprint,
			.epsilon = epsilon,
			.instruction_index = instruction,
			.application =
					InlineApplicationKey{
							.gate_ordinal = 3U,
							.orientation = Orientation::forward,
							.normalized_parameters = {0x1234U, 0x5678U, 0x9abcU, 0U},
							.parameter_count = 3U},
	};
}

[[nodiscard]] auto unitary_flag_identity(CompMatr const& matrix) noexcept
		-> UnitaryFlagIdentity {
	return testing::UnitaryFlagIdentityProbe::capture(matrix.isApproxUnitary);
}

template <class Prover>
void check_equality_boundary(
		Prover&& prover,
		double initial_epsilon = std::numeric_limits<double>::max()) {
	auto initial = prover(proof_context(initial_epsilon));
	REQUIRE(initial);
	REQUIRE(initial->required_epsilon() > 0.0);
	auto equal = prover(proof_context(initial->required_epsilon()));
	REQUIRE(equal);
	CHECK(bits(equal->required_epsilon()) == bits(initial->required_epsilon()));
	auto below =
			prover(proof_context(std::nextafter(initial->required_epsilon(), 0.0)));
	REQUIRE_FALSE(below);
	CHECK(below.error().code == ProofIssueCode::tolerance_exceeded);
}

using HighPrecision =
		boost::multiprecision::number<boost::multiprecision::cpp_bin_float<4096>>;

class IndependentDirected final {
 public:
	[[nodiscard]] static auto add_up(double left, double right) -> double {
		return round_up(HighPrecision{left} + HighPrecision{right});
	}
	[[nodiscard]] static auto add_down(double left, double right) -> double {
		return round_down(HighPrecision{left} + HighPrecision{right});
	}
	[[nodiscard]] static auto sub_up(double left, double right) -> double {
		return round_up(HighPrecision{left} - HighPrecision{right});
	}
	[[nodiscard]] static auto sub_down(double left, double right) -> double {
		return round_down(HighPrecision{left} - HighPrecision{right});
	}
	[[nodiscard]] static auto mul_up(double left, double right) -> double {
		return round_up(HighPrecision{left} * HighPrecision{right});
	}
	[[nodiscard]] static auto mul_down(double left, double right) -> double {
		return round_down(HighPrecision{left} * HighPrecision{right});
	}
	[[nodiscard]] static auto square_up(double value) -> double {
		return mul_up(value, value);
	}
	[[nodiscard]] static auto square_down(double value) -> double {
		return std::max(0.0, mul_down(value, value));
	}
	[[nodiscard]] static auto sqrt_up(double value) -> double {
		return round_up(boost::multiprecision::sqrt(HighPrecision{value}));
	}
	[[nodiscard]] static auto sqrt_down(double value) -> double {
		return round_down(boost::multiprecision::sqrt(HighPrecision{value}));
	}
	[[nodiscard]] static auto size_up(std::size_t value) -> double {
		return round_up(HighPrecision{value});
	}
	[[nodiscard]] static auto gamma_up(std::size_t operations) -> double {
		if (operations == 0U) {
			return 0.0;
		}
		constexpr auto unit_roundoff = std::numeric_limits<double>::epsilon() / 2.0;
		auto const scaled = mul_up(size_up(operations), unit_roundoff);
		auto const denominator = sub_down(1.0, scaled);
		return std::nextafter(scaled / denominator,
		                      std::numeric_limits<double>::infinity());
	}
	[[nodiscard]] static auto omega_up(std::size_t operations, double magnitude)
			-> double {
		if (operations == 0U) {
			return 0.0;
		}
		constexpr auto unit_roundoff = std::numeric_limits<double>::epsilon() / 2.0;
		auto const count = size_up(operations);
		auto const scaled = mul_up(count, unit_roundoff);
		auto const denominator = sub_down(1.0, scaled);
		auto const numerator =
				mul_up(count, std::numeric_limits<double>::denorm_min());
		auto const absolute = std::nextafter(
				numerator / denominator, std::numeric_limits<double>::infinity());
		return add_up(mul_up(gamma_up(operations), magnitude), absolute);
	}

 private:
	[[nodiscard]] static auto round_up(HighPrecision const& exact) -> double {
		auto rounded = exact.convert_to<double>();
		while (HighPrecision{rounded} < exact) {
			rounded =
					std::nextafter(rounded, std::numeric_limits<double>::infinity());
		}
		for (auto previous =
		         std::nextafter(rounded, -std::numeric_limits<double>::infinity());
		     HighPrecision{previous} >= exact;
		     previous = std::nextafter(rounded,
		                               -std::numeric_limits<double>::infinity())) {
			rounded = previous;
		}
		return rounded;
	}
	[[nodiscard]] static auto round_down(HighPrecision const& exact) -> double {
		auto rounded = exact.convert_to<double>();
		while (HighPrecision{rounded} > exact) {
			rounded =
					std::nextafter(rounded, -std::numeric_limits<double>::infinity());
		}
		for (auto following =
		         std::nextafter(rounded, std::numeric_limits<double>::infinity());
		     HighPrecision{following} <= exact;
		     following =
		         std::nextafter(rounded, std::numeric_limits<double>::infinity())) {
			rounded = following;
		}
		return rounded;
	}
};

struct IndependentInterval final {
	double lower{};
	double upper{};
};

struct IndependentComplexInterval final {
	IndependentInterval real{};
	IndependentInterval imaginary{};
};

[[nodiscard]] auto independent_add(IndependentInterval left,
                                   IndependentInterval right)
		-> IndependentInterval {
	return {IndependentDirected::add_down(left.lower, right.lower),
	        IndependentDirected::add_up(left.upper, right.upper)};
}

[[nodiscard]] auto independent_dot(qcomp left, qcomp right)
		-> IndependentComplexInterval {
	auto const real_lower = IndependentDirected::add_down(
			IndependentDirected::mul_down(left.real(), right.real()),
			IndependentDirected::mul_down(left.imag(), right.imag()));
	auto const real_upper = IndependentDirected::add_up(
			IndependentDirected::mul_up(left.real(), right.real()),
			IndependentDirected::mul_up(left.imag(), right.imag()));
	auto const imaginary_lower = IndependentDirected::sub_down(
			IndependentDirected::mul_down(left.imag(), right.real()),
			IndependentDirected::mul_up(left.real(), right.imag()));
	auto const imaginary_upper = IndependentDirected::sub_up(
			IndependentDirected::mul_up(left.imag(), right.real()),
			IndependentDirected::mul_down(left.real(), right.imag()));
	return {{real_lower, real_upper}, {imaginary_lower, imaginary_upper}};
}

[[nodiscard]] auto independent_add(IndependentComplexInterval left,
                                   IndependentComplexInterval right)
		-> IndependentComplexInterval {
	return {independent_add(left.real, right.real),
	        independent_add(left.imaginary, right.imaginary)};
}

[[nodiscard]] auto independent_magnitude(IndependentComplexInterval value)
		-> double {
	auto const real =
			std::max(std::abs(value.real.lower), std::abs(value.real.upper));
	auto const imaginary = std::max(std::abs(value.imaginary.lower),
	                                std::abs(value.imaginary.upper));
	return IndependentDirected::sqrt_up(
			IndependentDirected::add_up(IndependentDirected::square_up(real),
	                                IndependentDirected::square_up(imaginary)));
}

[[nodiscard]] auto independent_magnitude(qcomp value) -> double {
	return IndependentDirected::sqrt_up(IndependentDirected::add_up(
			IndependentDirected::square_up(value.real()),
			IndependentDirected::square_up(value.imag())));
}

[[nodiscard]] auto independent_required_from_residual(double residual)
		-> double {
	auto const gamma = IndependentDirected::gamma_up(3U);
	auto const relative =
			IndependentDirected::mul_up(IndependentDirected::add_up(1.0, gamma),
	                                IndependentDirected::square_up(residual));
	return IndependentDirected::add_up(relative,
	                                   IndependentDirected::omega_up(3U, 0.0));
}

[[nodiscard]] auto independent_dense_required(std::size_t dimension,
                                              double gram_error,
                                              double max_row_norm) -> double {
	auto const row_squared = IndependentDirected::square_up(max_row_norm);
	auto const dot = IndependentDirected::omega_up(8U * dimension, row_squared);
	auto const subtraction_magnitude = IndependentDirected::add_up(
			IndependentDirected::add_up(row_squared, dot), 1.0);
	auto const subtraction =
			IndependentDirected::omega_up(1U, subtraction_magnitude);
	auto const residual = IndependentDirected::add_up(
			IndependentDirected::add_up(gram_error, dot), subtraction);
	return independent_required_from_residual(residual);
}

template <std::size_t Dimension, class Entry>
[[nodiscard]] auto independent_inline_dense_required(Entry&& entry) -> double {
	auto gram_error = 0.0;
	auto max_row_norm = 0.0;
	for (std::size_t row = 0U; row < Dimension; ++row) {
		auto row_squared = 0.0;
		for (std::size_t column = 0U; column < Dimension; ++column) {
			auto const value = entry(row, column);
			row_squared = IndependentDirected::add_up(
					row_squared, IndependentDirected::add_up(
													 IndependentDirected::square_up(value.real()),
													 IndependentDirected::square_up(value.imag())));
		}
		max_row_norm =
				std::max(max_row_norm, IndependentDirected::sqrt_up(row_squared));
		for (std::size_t column = 0U; column < Dimension; ++column) {
			auto sum = IndependentComplexInterval{};
			for (std::size_t inner = 0U; inner < Dimension; ++inner) {
				sum = independent_add(
						sum, independent_dot(entry(row, inner), entry(column, inner)));
			}
			auto const identity = row == column ? 1.0 : 0.0;
			sum.real.lower = IndependentDirected::sub_down(sum.real.lower, identity);
			sum.real.upper = IndependentDirected::sub_up(sum.real.upper, identity);
			gram_error = std::max(gram_error, independent_magnitude(sum));
		}
	}
	return independent_dense_required(Dimension, gram_error, max_row_norm);
}

[[nodiscard]] auto independent_axis_matrix(double angle,
                                           std::array<double, 3> const& axis)
		-> std::array<qcomp, 4> {
	auto const norm =
			std::sqrt(axis[0] * axis[0] + axis[1] * axis[1] + axis[2] * axis[2]);
	auto const cosine = std::cos(angle / 2.0);
	auto const sine = std::sin(angle / 2.0);
	auto const x = axis[0] / norm;
	auto const y = axis[1] / norm;
	auto const z = axis[2] / norm;
	return {
			qcomp{cosine, -sine * z},
			qcomp{-sine * y, -sine * x},
			qcomp{sine * y, -sine * x},
			qcomp{cosine, sine * z},
	};
}

struct IndependentProjectorTerms final {
	double diagonal_subtraction{};
	double without_diagonal_subtraction{};
	double required_epsilon{};
};

[[nodiscard]] auto independent_projector_terms(
		std::size_t dimension,
		double antihermitian,
		double idempotence,
		double max_entry,
		double max_row_norm,
		ProjectorCoefficients coefficients) -> IndependentProjectorTerms {
	auto const absolute_a = independent_magnitude(coefficients.identity);
	auto const absolute_b = independent_magnitude(coefficients.projector);
	auto const a_norm_lower = IndependentDirected::add_down(
			IndependentDirected::square_down(coefficients.identity.real()),
			IndependentDirected::square_down(coefficients.identity.imag()));
	auto const a_norm_upper = IndependentDirected::add_up(
			IndependentDirected::square_up(coefficients.identity.real()),
			IndependentDirected::square_up(coefficients.identity.imag()));
	auto const b_norm_lower = IndependentDirected::add_down(
			IndependentDirected::square_down(coefficients.projector.real()),
			IndependentDirected::square_down(coefficients.projector.imag()));
	auto const b_norm_upper = IndependentDirected::add_up(
			IndependentDirected::square_up(coefficients.projector.real()),
			IndependentDirected::square_up(coefficients.projector.imag()));
	auto const a_unit_error =
			std::max(std::abs(IndependentDirected::sub_down(a_norm_lower, 1.0)),
	             std::abs(IndependentDirected::sub_up(a_norm_upper, 1.0)));
	auto const cross_absolute =
			IndependentDirected::mul_up(absolute_a, absolute_b);
	auto const cross_real_lower = IndependentDirected::add_down(
			IndependentDirected::mul_down(coefficients.projector.real(),
	                                  coefficients.identity.real()),
			IndependentDirected::mul_down(coefficients.projector.imag(),
	                                  coefficients.identity.imag()));
	auto const cross_real_upper = IndependentDirected::add_up(
			IndependentDirected::mul_up(coefficients.projector.real(),
	                                coefficients.identity.real()),
			IndependentDirected::mul_up(coefficients.projector.imag(),
	                                coefficients.identity.imag()));
	auto const projector_factor_lower = IndependentDirected::add_down(
			IndependentDirected::mul_down(2.0, cross_real_lower), b_norm_lower);
	auto const projector_factor_upper = IndependentDirected::add_up(
			IndependentDirected::mul_up(2.0, cross_real_upper), b_norm_upper);
	auto const projector_factor = std::max(std::abs(projector_factor_lower),
	                                       std::abs(projector_factor_upper));
	auto base = a_unit_error;
	base = IndependentDirected::add_up(
			base, IndependentDirected::mul_up(cross_absolute, antihermitian));
	base = IndependentDirected::add_up(
			base, IndependentDirected::mul_up(projector_factor, max_entry));
	base = IndependentDirected::add_up(
			base, IndependentDirected::mul_up(b_norm_upper, idempotence));

	auto const b_times_p = IndependentDirected::mul_up(absolute_b, max_entry);
	auto const mu = IndependentDirected::add_up(
			IndependentDirected::omega_up(6U, b_times_p),
			IndependentDirected::omega_up(
					2U, IndependentDirected::add_up(absolute_a, b_times_p)));
	auto const row_u = IndependentDirected::add_up(
			absolute_a, IndependentDirected::mul_up(absolute_b, max_row_norm));
	auto const sqrt_dimension =
			IndependentDirected::sqrt_up(IndependentDirected::size_up(dimension));
	auto const row_hat = IndependentDirected::add_up(
			row_u, IndependentDirected::mul_up(sqrt_dimension, mu));
	auto const fill = IndependentDirected::add_up(
			IndependentDirected::mul_up(
					IndependentDirected::mul_up(IndependentDirected::mul_up(2.0, row_u),
	                                    sqrt_dimension),
					mu),
			IndependentDirected::mul_up(IndependentDirected::size_up(dimension),
	                                IndependentDirected::square_up(mu)));
	auto const row_hat_squared = IndependentDirected::square_up(row_hat);
	auto const dot =
			IndependentDirected::omega_up(8U * dimension, row_hat_squared);
	auto const subtraction = IndependentDirected::omega_up(
			1U, IndependentDirected::add_up(
							IndependentDirected::add_up(row_hat_squared, dot), 1.0));
	auto const without_residual =
			IndependentDirected::add_up(IndependentDirected::add_up(base, fill), dot);
	auto const residual =
			IndependentDirected::add_up(without_residual, subtraction);
	return {
			.diagonal_subtraction = subtraction,
			.without_diagonal_subtraction =
					independent_required_from_residual(without_residual),
			.required_epsilon = independent_required_from_residual(residual),
	};
}

[[nodiscard]] auto independent_isometry_projector_required(
		circuit::IsometryNumerics evidence,
		ProjectorCoefficients coefficients) -> double {
	auto const row_squared =
			IndependentDirected::square_up(evidence.max_row_norm_bound);
	auto const tau =
			IndependentDirected::omega_up(8U * evidence.columns, row_squared);
	auto const antihermitian = IndependentDirected::mul_up(2.0, tau);
	auto const rows = IndependentDirected::size_up(evidence.rows);
	auto idempotence = IndependentDirected::mul_up(
			row_squared, evidence.gram_operator_norm_bound);
	idempotence = IndependentDirected::add_up(
			idempotence, IndependentDirected::mul_up(
											 IndependentDirected::mul_up(
													 IndependentDirected::mul_up(2.0, rows), row_squared),
											 tau));
	idempotence = IndependentDirected::add_up(
			idempotence,
			IndependentDirected::mul_up(rows, IndependentDirected::square_up(tau)));
	idempotence = IndependentDirected::add_up(idempotence, tau);
	auto const max_entry = IndependentDirected::add_up(row_squared, tau);
	auto const max_row = IndependentDirected::add_up(
			IndependentDirected::mul_up(
					evidence.max_row_norm_bound,
					IndependentDirected::sqrt_up(IndependentDirected::add_up(
							1.0, evidence.gram_operator_norm_bound))),
			IndependentDirected::mul_up(IndependentDirected::sqrt_up(rows), tau));
	return independent_projector_terms(evidence.rows, antihermitian, idempotence,
	                                   max_entry, max_row, coefficients)
	    .required_epsilon;
}

template <class Prover>
void check_independent_boundary(
		double expected,
		Prover&& prover,
		double observation_epsilon = std::numeric_limits<double>::max()) {
	REQUIRE(expected > 0.0);
	auto observed = prover(proof_context(observation_epsilon));
	REQUIRE(observed);
	REQUIRE(bits(observed->required_epsilon()) == bits(expected));
	auto equal = prover(proof_context(expected));
	REQUIRE(equal);
	CHECK(bits(equal->required_epsilon()) == bits(expected));
	auto below = prover(proof_context(std::nextafter(expected, 0.0)));
	REQUIRE_FALSE(below);
	CHECK(below.error().code == ProofIssueCode::tolerance_exceeded);
}

TEST_CASE("Hadamard and T retain the exact selected orientation bits",
          "[quest_executor_numerical][prepared_values]") {
	constexpr auto inverse_root_two = 0x1.6a09e667f3bcdp-1;
	auto const hadamard = prepare_hadamard();
	CHECK(hadamard.matrix.numQubits == 1);
	CHECK(hadamard.matrix.numRows == 2);
	check_bits(hadamard.matrix.elems[0][0], {inverse_root_two, 0.0});
	check_bits(hadamard.matrix.elems[0][1], {inverse_root_two, 0.0});
	check_bits(hadamard.matrix.elems[1][0], {inverse_root_two, 0.0});
	check_bits(hadamard.matrix.elems[1][1], {-inverse_root_two, 0.0});

	auto const forward = prepare_t(Orientation::forward);
	auto const adjoint = prepare_t(Orientation::adjoint);
	check_bits(forward.matrix.elems[0], {1.0, 0.0});
	check_bits(forward.matrix.elems[1], {inverse_root_two, inverse_root_two});
	check_bits(adjoint.matrix.elems[0],
	           std::conj(std::complex<double>{1.0, 0.0}));
	check_bits(adjoint.matrix.elems[1], std::conj(std::complex<double>{
																					inverse_root_two, inverse_root_two}));
}

TEST_CASE("Single-qubit rotations materialize only their selected orientation",
          "[quest_executor_numerical][prepared_values]") {
	auto const angle = 0.734567890123;
	auto const half = angle / 2.0;
	auto const c = std::cos(half);
	auto const s = std::sin(half);

	auto const rotate_x_forward = prepare_rotate_x(angle, Orientation::forward);
	auto const rotate_x_adjoint = prepare_rotate_x(angle, Orientation::adjoint);
	auto const rotate_x_expected =
			std::array{std::complex<double>{c, 0.0}, std::complex<double>{0.0, -s},
	               std::complex<double>{0.0, -s}, std::complex<double>{c, 0.0}};
	for (auto row = 0; row < 2; ++row) {
		for (auto column = 0; column < 2; ++column) {
			check_bits(rotate_x_forward.matrix.elems[row][column],
			           rotate_x_expected[static_cast<std::size_t>(2 * row + column)]);
			check_bits(
					rotate_x_adjoint.matrix.elems[row][column],
					std::conj(
							rotate_x_expected[static_cast<std::size_t>(2 * column + row)]));
		}
	}

	auto const rotate_y_forward = prepare_rotate_y(angle, Orientation::forward);
	auto const rotate_y_adjoint = prepare_rotate_y(angle, Orientation::adjoint);
	auto const rotate_y_expected =
			std::array{std::complex<double>{c, 0.0}, std::complex<double>{-s, 0.0},
	               std::complex<double>{s, 0.0}, std::complex<double>{c, 0.0}};
	for (auto row = 0; row < 2; ++row) {
		for (auto column = 0; column < 2; ++column) {
			check_bits(rotate_y_forward.matrix.elems[row][column],
			           rotate_y_expected[static_cast<std::size_t>(2 * row + column)]);
			check_bits(
					rotate_y_adjoint.matrix.elems[row][column],
					std::conj(
							rotate_y_expected[static_cast<std::size_t>(2 * column + row)]));
		}
	}

	auto const rotate_z_forward = prepare_rotate_z(angle, Orientation::forward);
	auto const rotate_z_adjoint = prepare_rotate_z(angle, Orientation::adjoint);
	auto const rotate_z_expected =
			std::array{std::exp(std::complex<double>{0.0, -half}),
	               std::exp(std::complex<double>{0.0, half})};
	for (auto index = 0; index < 2; ++index) {
		auto const selected = static_cast<std::size_t>(index);
		check_bits(rotate_z_forward.matrix.elems[index],
		           rotate_z_expected[selected]);
		check_bits(rotate_z_adjoint.matrix.elems[index],
		           std::conj(rotate_z_expected[selected]));
	}
}

TEST_CASE("Axis rotation uses the exact normalized selected value",
          "[quest_executor_numerical][prepared_values]") {
	auto const angle = -0.625;
	auto const axis = std::array{2.0, -3.0, 5.0};
	auto const norm = std::sqrt(38.0);
	auto const c = std::cos(angle / 2.0);
	auto const s = std::sin(angle / 2.0);

	auto const x = axis[0] / norm;
	auto const y = axis[1] / norm;
	auto const z = axis[2] / norm;
	auto const expected = std::array{
			std::complex<double>{c, -s * z}, std::complex<double>{-s * y, -s * x},
			std::complex<double>{s * y, -s * x}, std::complex<double>{c, s * z}};
	auto forward = prepare_axis_rotation(angle, axis, Orientation::forward);
	auto adjoint = prepare_axis_rotation(angle, axis, Orientation::adjoint);
	REQUIRE(forward);
	REQUIRE(adjoint);
	for (auto row = 0; row < 2; ++row) {
		for (auto column = 0; column < 2; ++column) {
			check_bits(forward->matrix.elems[row][column],
			           expected[static_cast<std::size_t>(2 * row + column)]);
			check_bits(
					adjoint->matrix.elems[row][column],
					std::conj(expected[static_cast<std::size_t>(2 * column + row)]));
		}
	}

	auto invalid =
			prepare_axis_rotation(angle, {0.0, 0.0, 0.0}, Orientation::forward);
	REQUIRE_FALSE(invalid);
	CHECK(invalid.error() == PreparedValueIssue::invalid_axis);
}

TEST_CASE("Both SqrtSwap orientations retain exact-half matrices",
          "[quest_executor_numerical][prepared_values]") {
	auto const forward = prepare_sqrt_swap(Orientation::forward);
	auto const adjoint = prepare_sqrt_swap(Orientation::adjoint);
	CHECK(forward.matrix.numQubits == 2);
	CHECK(forward.matrix.numRows == 4);
	for (auto row = 0; row < 4; ++row) {
		for (auto column = 0; column < 4; ++column) {
			auto expected = std::complex<double>{};
			if ((row == 0 && column == 0) || (row == 3 && column == 3)) {
				expected = 1.0;
			} else if ((row == 1 || row == 2) && row == column) {
				expected = {0.5, 0.5};
			} else if ((row == 1 && column == 2) || (row == 2 && column == 1)) {
				expected = {0.5, -0.5};
			}
			check_bits(forward.matrix.elems[row][column], expected);
			check_bits(adjoint.matrix.elems[row][column], std::conj(expected));
		}
	}
}

TEST_CASE("Adjoints are literal conjugate transposes including signed zero",
          "[quest_executor_numerical][prepared_values][signed_zero]") {
	auto check_dense1 = [](PreparedCompMatr1 const& forward,
	                       PreparedCompMatr1 const& adjoint) {
		for (auto row = 0; row < 2; ++row) {
			for (auto column = 0; column < 2; ++column) {
				check_bits(adjoint.matrix.elems[row][column],
				           std::conj(forward.matrix.elems[column][row]));
			}
		}
	};
	auto check_diagonal1 = [](PreparedDiagMatr1 const& forward,
	                          PreparedDiagMatr1 const& adjoint) {
		for (auto index = 0; index < 2; ++index) {
			check_bits(adjoint.matrix.elems[index],
			           std::conj(forward.matrix.elems[index]));
		}
	};
	check_dense1(prepare_rotate_x(0.0, Orientation::forward),
	             prepare_rotate_x(0.0, Orientation::adjoint));
	check_dense1(prepare_rotate_y(0.0, Orientation::forward),
	             prepare_rotate_y(0.0, Orientation::adjoint));
	check_diagonal1(prepare_rotate_z(0.0, Orientation::forward),
	                prepare_rotate_z(0.0, Orientation::adjoint));
	auto const axis = std::array{1.0, 0.0, 0.0};
	auto axis_forward = prepare_axis_rotation(0.0, axis, Orientation::forward);
	auto axis_adjoint = prepare_axis_rotation(0.0, axis, Orientation::adjoint);
	REQUIRE(axis_forward);
	REQUIRE(axis_adjoint);
	check_dense1(*axis_forward, *axis_adjoint);
	check_diagonal1(prepare_t(Orientation::forward),
	                prepare_t(Orientation::adjoint));
	check_diagonal1(prepare_structural_shift(0.0, Orientation::forward),
	                prepare_structural_shift(0.0, Orientation::adjoint));

	auto const swap_forward = prepare_sqrt_swap(Orientation::forward);
	auto const swap_adjoint = prepare_sqrt_swap(Orientation::adjoint);
	for (auto row = 0; row < 4; ++row) {
		for (auto column = 0; column < 4; ++column) {
			check_bits(swap_adjoint.matrix.elems[row][column],
			           std::conj(swap_forward.matrix.elems[column][row]));
		}
	}
}

TEST_CASE("GQSVT structural shift and projector coefficients are selected once",
          "[quest_executor_numerical][prepared_values]") {
	auto const theta = 0.31;
	auto const phi = -0.42;
	auto const lambda = 0.27;
	auto const c = std::cos(theta);
	auto const s = std::sin(theta);
	auto const forward_expected = std::array{
			std::exp(std::complex<double>{0.0, phi + lambda}) * c,
			std::exp(std::complex<double>{0.0, phi}) * s,
			std::exp(std::complex<double>{0.0, lambda}) * s,
			std::complex<double>{-c, 0.0},
	};

	auto const forward =
			prepare_gqsvt_rotation(theta, phi, lambda, Orientation::forward);
	auto const adjoint =
			prepare_gqsvt_rotation(theta, phi, lambda, Orientation::adjoint);
	for (auto row = 0; row < 2; ++row) {
		for (auto column = 0; column < 2; ++column) {
			check_bits(forward.matrix.elems[row][column],
			           forward_expected[static_cast<std::size_t>(2 * row + column)]);
			check_bits(
					adjoint.matrix.elems[row][column],
					std::conj(
							forward_expected[static_cast<std::size_t>(2 * column + row)]));
		}
	}

	auto const shift_forward =
			prepare_structural_shift(phi, Orientation::forward);
	auto const shift_adjoint =
			prepare_structural_shift(phi, Orientation::adjoint);
	check_bits(shift_forward.matrix.elems[0], {1.0, 0.0});
	check_bits(shift_forward.matrix.elems[1],
	           std::exp(std::complex<double>{0.0, phi}));
	check_bits(shift_adjoint.matrix.elems[0],
	           std::conj(std::complex<double>{1.0, 0.0}));
	check_bits(shift_adjoint.matrix.elems[1],
	           std::conj(std::exp(std::complex<double>{0.0, phi})));

	auto const coefficients = projector_coefficients(ProjectorTransform::phase,
	                                                 phi, Orientation::adjoint);
	check_bits(coefficients.identity, std::exp(std::complex<double>{0.0, phi}));
	check_bits(coefficients.projector,
	           std::conj(std::exp(std::complex<double>{0.0, phi}) -
	                     std::exp(std::complex<double>{0.0, -phi})));
}

TEST_CASE(
		"Directed dense diagonal inline and axis proofs use direct epsilon "
		"comparison",
		"[quest_executor_numerical][proof]") {
	auto const dense = circuit::UnitaryNumerics{
			.dimension = 2U,
			.left_gram_error_bound = 0x1p-45,
			.right_gram_error_bound = 0x1p-44,
			.max_row_norm_bound = 1.0,
			.max_column_norm_bound = 1.25,
	};
	check_equality_boundary([&](ProofContext const& context) {
		return prove_dense(dense, Orientation::forward, context);
	});
	check_equality_boundary([&](ProofContext const& context) {
		return prove_diagonal(circuit::DiagonalNumerics{4U, 0x1p-42}, context);
	});
	auto const hadamard = prepare_hadamard();
	check_equality_boundary([&](ProofContext const& context) {
		return prove_inline(hadamard, context);
	});
	auto const sqrt_swap = prepare_sqrt_swap(Orientation::adjoint);
	check_equality_boundary([&](ProofContext const& context) {
		return prove_inline(sqrt_swap, context);
	});
	auto const diagonal = prepare_rotate_z(0.731, Orientation::forward);
	check_equality_boundary([&](ProofContext const& context) {
		return prove_inline(diagonal, context);
	});
	auto const axis = std::array{2.0, -3.0, 5.0};
	constexpr auto angle = 0.61;
	auto axis_value = prepare_axis_rotation(angle, axis, Orientation::forward);
	REQUIRE(axis_value);
	auto const independent_axis = independent_axis_matrix(angle, axis);
	auto const axis_reference = independent_inline_dense_required<2U>(
			[&](std::size_t row, std::size_t column) {
				return independent_axis[row * 2U + column];
			});
	check_independent_boundary(
			axis_reference,
			[&](ProofContext const& context) {
				return prove_axis_rotation(*axis_value, axis, context);
			},
			1e-6);

	auto forward = prove_dense(dense, Orientation::forward,
	                           proof_context(std::numeric_limits<double>::max()));
	auto adjoint = prove_dense(dense, Orientation::adjoint,
	                           proof_context(std::numeric_limits<double>::max()));
	REQUIRE(forward);
	REQUIRE(adjoint);
	CHECK(adjoint->required_epsilon() > forward->required_epsilon());
}

TEST_CASE(
		"Dense proof arithmetic encloses an independent high precision reference",
		"[quest_executor_numerical][proof][reference]") {
	using High = boost::multiprecision::cpp_dec_float_100;
	auto const evidence = circuit::UnitaryNumerics{
			.dimension = 8U,
			.left_gram_error_bound = 0x1.2p-38,
			.right_gram_error_bound = 0x1.2p-38,
			.max_row_norm_bound = 0x1.0000000000001p+0,
			.max_column_norm_bound = 0x1.0000000000001p+0,
	};
	auto proof = prove_dense(evidence, Orientation::forward,
	                         proof_context(std::numeric_limits<double>::max()));
	REQUIRE(proof);

	auto const u = High{std::numeric_limits<double>::epsilon()} / 2;
	auto const denorm = High{std::numeric_limits<double>::denorm_min()};
	auto omega = [&](std::size_t operations, High value) -> High {
		auto const k = High{operations};
		auto const gamma = k * u / (1 - k * u);
		auto const absolute = k * denorm / (1 - k * u);
		return High{gamma * value + absolute};
	};
	auto const row = High{evidence.max_row_norm_bound};
	auto const row_squared = row * row;
	auto const dot = omega(8U * evidence.dimension, row_squared);
	auto const subtraction = omega(1U, row_squared + dot + 1);
	auto const residual =
			High{evidence.left_gram_error_bound} + dot + subtraction;
	auto const gamma_three = High{3} * u / (1 - High{3} * u);
	auto const absolute_three = High{3} * denorm / (1 - High{3} * u);
	auto const reference =
			(1 + gamma_three) * residual * residual + absolute_three;
	CHECK(High{proof->required_epsilon()} >= reference);
}

TEST_CASE(
		"Isometry and dense projector proofs retain selected immutable evidence",
		"[quest_executor_numerical][proof][projector]") {
	auto const coefficients = ProjectorCoefficients{
			.identity = qcomp{0.999999999999, 0x1p-30},
			.projector = qcomp{-1.999999999998, -0x1p-29},
	};
	auto const isometry = circuit::IsometryNumerics{
			.rows = 4U,
			.columns = 2U,
			.gram_operator_norm_bound = 0x1p-35,
			.max_row_norm_bound = 0.75,
	};
	auto const isometry_reference =
			independent_isometry_projector_required(isometry, coefficients);
	check_independent_boundary(
			isometry_reference, [&](ProofContext const& context) {
				return prove_isometry_projector(isometry, coefficients, context);
			});
	auto zero_delta = isometry;
	zero_delta.gram_operator_norm_bound = 0.0;
	auto with_operator_bound = prove_isometry_projector(
			isometry, coefficients,
			proof_context(std::numeric_limits<double>::max()));
	auto without_operator_bound = prove_isometry_projector(
			zero_delta, coefficients,
			proof_context(std::numeric_limits<double>::max()));
	REQUIRE(with_operator_bound);
	REQUIRE(without_operator_bound);
	CHECK(with_operator_bound->required_epsilon() >
	      without_operator_bound->required_epsilon());

	auto const dense = circuit::ProjectorNumerics{
			.dimension = 4U,
			.antihermitian_error_bound = 0x1p-39,
			.left_idempotence_error_bound = 0x1p-37,
			.right_idempotence_error_bound = 0x1p-34,
			.max_entry_bound = 1.0001,
			.max_row_norm_bound = 1.01,
			.max_column_norm_bound = 1.2,
	};
	auto const dense_reference = independent_projector_terms(
			dense.dimension, dense.antihermitian_error_bound,
			dense.left_idempotence_error_bound, dense.max_entry_bound,
			dense.max_row_norm_bound, coefficients);
	check_independent_boundary(
			dense_reference.required_epsilon, [&](ProofContext const& context) {
				return prove_dense_projector(dense, ProjectorView::direct, coefficients,
		                                 context);
			});
	auto direct =
			prove_dense_projector(dense, ProjectorView::direct, coefficients,
	                          proof_context(std::numeric_limits<double>::max()));
	auto adjoint =
			prove_dense_projector(dense, ProjectorView::adjoint, coefficients,
	                          proof_context(std::numeric_limits<double>::max()));
	REQUIRE(direct);
	REQUIRE(adjoint);
	CHECK(adjoint->required_epsilon() > direct->required_epsilon());
}

TEST_CASE(
		"Dense projector evidence names direct PP-dagger and adjoint P-dagger-P",
		"[quest_executor_numerical][proof][projector][evidence]") {
	Eigen::MatrixXcd value = Eigen::MatrixXcd::Zero(4, 4);
	value << 1.0, 2.0, 0.0, 0.0, 0.0, 0.5, 1.0, 0.0, 3.0, 0.0, 0.25, 0.0, 0.0,
			0.0, 0.0, 0.125;
	auto payload = circuit::make_dense_projector(
			value, circuit::ValidationTolerance{.relative = 4.0});
	REQUIRE(payload);
	auto const evidence = circuit::PayloadNumericsAccess::numerics(**payload);
	auto bound = [](Eigen::MatrixXcd const& residual) {
		auto max_row = 0.0;
		auto max_column = 0.0;
		for (Eigen::Index row = 0; row < residual.rows(); ++row) {
			max_row = std::max(max_row, residual.row(row).cwiseAbs().sum());
		}
		for (Eigen::Index column = 0; column < residual.cols(); ++column) {
			max_column = std::max(max_column, residual.col(column).cwiseAbs().sum());
		}
		return std::sqrt(max_row * max_column);
	};
	auto const direct_reference = bound((value * value.adjoint() - value).eval());
	auto const adjoint_reference =
			bound((value.adjoint() * value - value.adjoint()).eval());
	REQUIRE(direct_reference != adjoint_reference);
	CHECK((evidence.left_idempotence_error_bound >
	       evidence.right_idempotence_error_bound) ==
	      (direct_reference > adjoint_reference));
	CHECK(evidence.max_row_norm_bound != evidence.max_column_norm_bound);
	auto const coefficients = ProjectorCoefficients{
			.identity = qcomp{1.0, 0.0}, .projector = qcomp{-2.0, 0.0}};
	auto direct =
			prove_dense_projector(evidence, ProjectorView::direct, coefficients,
	                          proof_context(std::numeric_limits<double>::max()));
	auto adjoint =
			prove_dense_projector(evidence, ProjectorView::adjoint, coefficients,
	                          proof_context(std::numeric_limits<double>::max()));
	REQUIRE(direct);
	REQUIRE(adjoint);
	CHECK((direct->required_epsilon() > adjoint->required_epsilon()) ==
	      (direct_reference > adjoint_reference));
}

TEST_CASE("General projector proof includes the mandatory diagonal subtraction",
          "[quest_executor_numerical][proof][projector][m_sub]") {
	auto const coefficients = ProjectorCoefficients{
			.identity = qcomp{0.93, 0.07},
			.projector = qcomp{-1.81, 0.13},
	};
	auto const terms = independent_projector_terms(2U, 0x1p-40, 0x1p-38, 1.001,
	                                               1.01, coefficients);
	CHECK(terms.diagonal_subtraction > 0.0);
	CHECK(terms.required_epsilon > terms.without_diagonal_subtraction);

	auto const evidence = circuit::ProjectorNumerics{
			.dimension = 2U,
			.antihermitian_error_bound = 0x1p-40,
			.left_idempotence_error_bound = 0x1p-38,
			.right_idempotence_error_bound = 0x1p-38,
			.max_entry_bound = 1.001,
			.max_row_norm_bound = 1.01,
			.max_column_norm_bound = 1.01,
	};
	auto omitted =
			prove_dense_projector(evidence, ProjectorView::direct, coefficients,
	                          proof_context(terms.without_diagonal_subtraction));
	REQUIRE_FALSE(omitted);
	CHECK(omitted.error().code == ProofIssueCode::tolerance_exceeded);
	check_independent_boundary(
			terms.required_epsilon, [&](ProofContext const& context) {
				return prove_dense_projector(evidence, ProjectorView::direct,
		                                 coefficients, context);
			});
}

TEST_CASE(
		"General coefficients bound the explicitly generated projector matrix",
		"[quest_executor_numerical][proof][projector][reference]") {
	auto const coefficients = ProjectorCoefficients{
			.identity = qcomp{0.91, -0.08},
			.projector = qcomp{-1.73, 0.21},
	};
	auto const evidence = circuit::ProjectorNumerics{
			.dimension = 2U,
			.max_entry_bound = 1.0,
			.max_row_norm_bound = 1.0,
			.max_column_norm_bound = 1.0,
	};
	auto proof =
			prove_dense_projector(evidence, ProjectorView::direct, coefficients,
	                          proof_context(std::numeric_limits<double>::max()));
	REQUIRE(proof);

	using Complex = std::complex<long double>;
	auto const a =
			Complex{static_cast<long double>(coefficients.identity.real()),
	            static_cast<long double>(coefficients.identity.imag())};
	auto const b =
			Complex{static_cast<long double>(coefficients.projector.real()),
	            static_cast<long double>(coefficients.projector.imag())};
	auto const first = a + b;
	auto const second = a;
	auto const first_error = std::norm(first) - 1.0L;
	auto const second_error = std::norm(second) - 1.0L;
	auto const exact_required =
			std::max(first_error * first_error, second_error * second_error);
	CHECK(static_cast<long double>(proof->required_epsilon()) >= exact_required);
}

TEST_CASE(
		"Proof workers reject model range nonfinite axis and checked size failures",
		"[quest_executor_numerical][proof][failure]") {
	auto const maximum = std::numeric_limits<std::size_t>::max();
	auto base = circuit::UnitaryNumerics{2U, 0.0, 0.0, 1.0, 1.0};
	auto invalid_epsilon =
			prove_dense(base, Orientation::forward, proof_context(-1.0));
	REQUIRE_FALSE(invalid_epsilon);
	CHECK(invalid_epsilon.error() ==
	      ProofIssue{ProofIssueCode::invalid_input, ProofField::epsilon});
	auto nonfinite_epsilon =
			prove_dense(base, Orientation::forward,
	                proof_context(std::numeric_limits<double>::infinity()));
	REQUIRE_FALSE(nonfinite_epsilon);
	CHECK(nonfinite_epsilon.error() ==
	      ProofIssue{ProofIssueCode::invalid_input, ProofField::epsilon});

	base.left_gram_error_bound = std::numeric_limits<double>::infinity();
	auto nonfinite =
			prove_dense(base, Orientation::forward,
	                proof_context(std::numeric_limits<double>::max()));
	REQUIRE_FALSE(nonfinite);
	CHECK(nonfinite.error().code == ProofIssueCode::invalid_input);

	base = circuit::UnitaryNumerics{std::size_t{1} << 52U, 0.0, 0.0, 1.0, 1.0};
	auto gamma_failure =
			prove_dense(base, Orientation::forward,
	                proof_context(std::numeric_limits<double>::max()));
	REQUIRE_FALSE(gamma_failure);
	CHECK(gamma_failure.error() == ProofIssue{ProofIssueCode::proof_model_range,
	                                          ProofField::dense_dot_operations});

	base.dimension = maximum / 8U + 1U;
	auto dense_overflow =
			prove_dense(base, Orientation::forward,
	                proof_context(std::numeric_limits<double>::max()));
	REQUIRE_FALSE(dense_overflow);
	CHECK(dense_overflow.error() == ProofIssue{ProofIssueCode::size_overflow,
	                                           ProofField::dense_dot_operations});

	auto isometry = circuit::IsometryNumerics{2U, maximum / 8U + 1U, 0.0, 1.0};
	auto isometry_overflow = prove_isometry_projector(
			isometry, ProjectorCoefficients{{1.0, 0.0}, {-2.0, 0.0}},
			proof_context(std::numeric_limits<double>::max()));
	REQUIRE_FALSE(isometry_overflow);
	CHECK(isometry_overflow.error() ==
	      ProofIssue{ProofIssueCode::size_overflow,
	                 ProofField::isometry_dot_operations});

	isometry = circuit::IsometryNumerics{maximum / 8U + 1U, 1U, 0.0, 1.0};
	auto projector_overflow = prove_isometry_projector(
			isometry, ProjectorCoefficients{{1.0, 0.0}, {-2.0, 0.0}},
			proof_context(std::numeric_limits<double>::max()));
	REQUIRE_FALSE(projector_overflow);
	CHECK(projector_overflow.error() ==
	      ProofIssue{ProofIssueCode::size_overflow,
	                 ProofField::projector_dot_operations});

	base = circuit::UnitaryNumerics{2U, 0.0, 0.0,
	                                std::numeric_limits<double>::max(), 1.0};
	auto arithmetic =
			prove_dense(base, Orientation::forward,
	                proof_context(std::numeric_limits<double>::max()));
	REQUIRE_FALSE(arithmetic);
	CHECK(arithmetic.error().code == ProofIssueCode::nonfinite_result);

	auto axis_value =
			prepare_axis_rotation(0.4, {1.0, 0.0, 0.0}, Orientation::forward);
	REQUIRE(axis_value);
	auto axis_failure = prove_axis_rotation(*axis_value, {0x1p-40, 0.0, 0.0},
	                                        proof_context(0x1p-39));
	REQUIRE_FALSE(axis_failure);
	CHECK(axis_failure.error() ==
	      ProofIssue{ProofIssueCode::invalid_input, ProofField::axis_norm});
}

TEST_CASE("Prepared native-call seam observes the exact selected objects",
          "[quest_executor_numerical][certificate][native_bits]") {
	auto observe = []<class Prepared>(Prepared const& prepared) {
		auto const snapshot = prepared.matrix;
		auto proof = prove_inline(
				prepared, proof_context(std::numeric_limits<double>::max()));
		REQUIRE(proof);
		auto invoked = false;
		auto result = with_prepared_native_value(
				prepared,
				[&](auto const& native_value) -> std::expected<void, NativeError> {
					invoked = true;
					CHECK(std::addressof(native_value) ==
			          std::addressof(prepared.matrix));
					CHECK(std::memcmp(std::addressof(native_value),
			                      std::addressof(snapshot), sizeof(snapshot)) == 0);
					return {};
				});
		REQUIRE(result);
		CHECK(invoked);
	};

	observe(prepare_hadamard());
	for (auto const orientation : {Orientation::forward, Orientation::adjoint}) {
		observe(prepare_t(orientation));
		observe(prepare_rotate_x(0.31, orientation));
		observe(prepare_rotate_y(-0.42, orientation));
		observe(prepare_rotate_z(0.27, orientation));
		auto axis = prepare_axis_rotation(0.19, {2.0, -3.0, 5.0}, orientation);
		REQUIRE(axis);
		observe(*axis);
		observe(prepare_sqrt_swap(orientation));
		observe(prepare_gqsvt_rotation(0.31, -0.42, 0.27, orientation));
		observe(prepare_structural_shift(-0.42, orientation));
		auto const coefficients =
				projector_coefficients(ProjectorTransform::phase, -0.42, orientation);
		auto coefficient_proof = testing::projector_proof_terms(
				2U, 0x1p-40, 0x1p-38, 1.001, 1.01, coefficients);
		REQUIRE(coefficient_proof);
		auto const snapshot = coefficients;
		auto const* observed = with_exact_native_value(
				coefficients, [](ProjectorCoefficients const& value) {
					return std::addressof(value);
				});
		CHECK(observed == std::addressof(coefficients));
		CHECK(std::memcmp(observed, std::addressof(snapshot), sizeof(snapshot)) ==
		      0);
	}
}

TEST_CASE("Certificate capability is scoped and rejects stale identities",
          "[quest_executor_numerical][certificate][identity]") {
	struct TestingApply final {
		auto operator()(CompMatr const&) -> std::expected<void, NativeError> {
			return {};
		}
	};
	using ProductionCertificateEntry =
			auto (*)(CertifiedCompMatrRef, UnitaryProof, DenseApplication const&)
					->std::expected<void, CertificateError>;
	using ErasedCertificateEntry = auto (*)(CertifiedCompMatrRef, UnitaryProof,
	                                        void*, testing::ErasedCertifiedApply)
	                                   ->std::expected<void, CertificateError>;
	using TestingCertificateEntry =
			auto (*)(CertifiedCompMatrRef, UnitaryProof, TestingApply&&)
					->std::expected<void, CertificateError>;
	STATIC_REQUIRE(std::same_as<decltype(static_cast<ProductionCertificateEntry>(
																	&with_unitary_certificate)),
	                            ProductionCertificateEntry>);
	STATIC_REQUIRE(
			std::same_as<decltype(&testing::with_unitary_certificate_erased),
	                 ErasedCertificateEntry>);
	STATIC_REQUIRE(
			std::same_as<decltype(&testing::with_unitary_certificate<TestingApply>),
	                 TestingCertificateEntry>);
	static_assert(!std::is_default_constructible_v<UnitaryCertificate>);
	static_assert(!std::is_copy_constructible_v<UnitaryCertificate>);
	static_assert(!std::is_move_constructible_v<UnitaryCertificate>);
	static_assert(!std::is_default_constructible_v<CertifiedCompMatrRef>);
	static_assert(!std::is_copy_constructible_v<CertifiedCompMatrRef>);
	static_assert(std::is_move_constructible_v<CertifiedCompMatrRef>);

	struct Fixture final {
		int flag{-1};
		CompMatr matrix{};
		std::uint64_t content_generation{11U};
		std::uint64_t ready_generation{11U};
		bool ready{true};
		Fixture() { matrix.isApproxUnitary = std::addressof(flag); }
	};
	auto expect_issue = [](auto&& result, CertificateIssueCode code) {
		REQUIRE_FALSE(result);
		REQUIRE(std::holds_alternative<CertificateIssue>(result.error()));
		CHECK(std::get<CertificateIssue>(result.error()).code == code);
	};
	auto run = [&](auto&& change_binding, auto&& change_proof,
	               CertificateIssueCode expected) {
		Fixture fixture;
		auto binding_context = proof_context(std::numeric_limits<double>::max());
		auto proof_value = prove_inline(prepare_hadamard(), binding_context);
		REQUIRE(proof_value);
		change_binding(fixture, binding_context);
		change_proof(*proof_value);
		auto capability = testing::UnitaryCertificateProbe::bind(
				fixture.matrix, std::addressof(fixture.matrix),
				unitary_flag_identity(fixture.matrix),
				std::addressof(fixture.content_generation),
				std::addressof(fixture.ready_generation), std::addressof(fixture.ready),
				11U, binding_context);
		auto calls = 0U;
		auto applied = testing::with_unitary_certificate(
				std::move(capability), std::move(*proof_value),
				[&](CompMatr const&) -> std::expected<void, NativeError> {
					++calls;
					return {};
				});
		expect_issue(applied, expected);
		CHECK(calls == 0U);
	};
	auto unchanged_binding = [](Fixture&, ProofContext&) {};
	auto unchanged_proof = [](UnitaryProof&) {};

	run([](Fixture& fixture, ProofContext&) { fixture.ready = false; },
	    unchanged_proof, CertificateIssueCode::not_ready);
	run([](Fixture& fixture, ProofContext&) { ++fixture.content_generation; },
	    unchanged_proof, CertificateIssueCode::generation_mismatch);
	run([](Fixture& fixture, ProofContext&) { ++fixture.ready_generation; },
	    unchanged_proof, CertificateIssueCode::generation_mismatch);
	run([](Fixture&,
	       ProofContext& context) { ++context.fingerprint.proof_model_version; },
	    unchanged_proof, CertificateIssueCode::fingerprint_mismatch);
	run(
			[](Fixture&, ProofContext& context) {
				context.epsilon = std::nextafter(context.epsilon, 0.0);
			},
			unchanged_proof, CertificateIssueCode::epsilon_mismatch);
	run([](Fixture&, ProofContext& context) { ++context.instruction_index; },
	    unchanged_proof, CertificateIssueCode::instruction_mismatch);
	run(
			[](Fixture&, ProofContext& context) {
				++std::get<InlineApplicationKey>(context.application)
							.normalized_parameters[0];
			},
			unchanged_proof, CertificateIssueCode::application_mismatch);
	run(
			unchanged_binding,
			[](UnitaryProof& proof) {
				proof = testing::UnitaryProofProbe::uncertified(std::move(proof));
			},
			CertificateIssueCode::uncertified_proof);

	SECTION("matching invalid default application keys") {
		Fixture fixture;
		auto context = proof_context(std::numeric_limits<double>::max());
		context.application = ApplicationKey{};
		auto proof = prove_inline(prepare_hadamard(), context);
		REQUIRE(proof);
		auto capability = testing::UnitaryCertificateProbe::bind(
				fixture.matrix, std::addressof(fixture.matrix),
				unitary_flag_identity(fixture.matrix),
				std::addressof(fixture.content_generation),
				std::addressof(fixture.ready_generation), std::addressof(fixture.ready),
				11U, context);
		auto calls = 0U;
		auto rejected = testing::with_unitary_certificate(
				std::move(capability), std::move(*proof),
				[&](CompMatr const&) -> std::expected<void, NativeError> {
					++calls;
					return {};
				});
		expect_issue(rejected, CertificateIssueCode::invalid_application);
		CHECK(calls == 0U);
	}

	SECTION("wrong matrix identity") {
		Fixture fixture;
		Fixture other;
		auto context = proof_context(std::numeric_limits<double>::max());
		auto proof = prove_inline(prepare_hadamard(), context);
		REQUIRE(proof);
		auto capability = testing::UnitaryCertificateProbe::bind(
				fixture.matrix, std::addressof(other.matrix),
				unitary_flag_identity(fixture.matrix),
				std::addressof(fixture.content_generation),
				std::addressof(fixture.ready_generation), std::addressof(fixture.ready),
				11U, context);
		auto calls = 0U;
		auto result = testing::with_unitary_certificate(
				std::move(capability), std::move(*proof),
				[&](CompMatr const&) -> std::expected<void, NativeError> {
					++calls;
					return {};
				});
		expect_issue(result, CertificateIssueCode::matrix_identity_mismatch);
		CHECK(calls == 0U);
	}
	SECTION("wrong flag identity") {
		Fixture fixture;
		auto context = proof_context(std::numeric_limits<double>::max());
		auto proof = prove_inline(prepare_hadamard(), context);
		REQUIRE(proof);
		auto capability = testing::UnitaryCertificateProbe::bind(
				fixture.matrix, std::addressof(fixture.matrix),
				unitary_flag_identity(fixture.matrix),
				std::addressof(fixture.content_generation),
				std::addressof(fixture.ready_generation), std::addressof(fixture.ready),
				11U, context);
		int replacement_flag = -1;
		fixture.matrix.isApproxUnitary = std::addressof(replacement_flag);
		auto result = testing::with_unitary_certificate(
				std::move(capability), std::move(*proof),
				[](CompMatr const&) -> std::expected<void, NativeError> { return {}; });
		expect_issue(result, CertificateIssueCode::flag_identity_mismatch);
	}
	SECTION("wrong flag state") {
		for (auto const invalid_state : std::array{0, 2, -2}) {
			Fixture fixture;
			fixture.flag = invalid_state;
			auto context = proof_context(std::numeric_limits<double>::max());
			auto proof = prove_inline(prepare_hadamard(), context);
			REQUIRE(proof);
			auto capability = testing::UnitaryCertificateProbe::bind(
					fixture.matrix, std::addressof(fixture.matrix),
					unitary_flag_identity(fixture.matrix),
					std::addressof(fixture.content_generation),
					std::addressof(fixture.ready_generation),
					std::addressof(fixture.ready), 11U, context);
			auto result = testing::with_unitary_certificate(
					std::move(capability), std::move(*proof),
					[](CompMatr const&) -> std::expected<void, NativeError> {
						return {};
					});
			expect_issue(result, CertificateIssueCode::flag_state_mismatch);
		}
	}
}

TEST_CASE("Certificate marks immediately before apply and preserves failures",
          "[quest_executor_numerical][certificate][apply]") {
	int flag = -1;
	CompMatr matrix{};
	matrix.isApproxUnitary = std::addressof(flag);
	std::uint64_t content_generation = 3U;
	std::uint64_t ready_generation = 3U;
	bool ready = true;
	auto const context = proof_context(std::numeric_limits<double>::max());
	auto make_proof = [&] {
		auto proof = prove_inline(prepare_hadamard(), context);
		REQUIRE(proof);
		return std::move(*proof);
	};
	auto make_capability = [&] {
		return testing::UnitaryCertificateProbe::bind(
				matrix, std::addressof(matrix), unitary_flag_identity(matrix),
				std::addressof(content_generation), std::addressof(ready_generation),
				std::addressof(ready), 3U, context);
	};
	auto calls = 0U;
	auto success = testing::with_unitary_certificate(
			make_capability(), make_proof(),
			[&](CompMatr const&) -> std::expected<void, NativeError> {
				CHECK(flag == 1);
				++calls;
				return {};
			});
	REQUIRE(success);
	CHECK(calls == 1U);

	auto consecutive = testing::with_unitary_certificate(
			make_capability(), make_proof(),
			[&](CompMatr const&) -> std::expected<void, NativeError> {
				CHECK(flag == 1);
				++calls;
				return {};
			});
	REQUIRE(consecutive);
	CHECK(calls == 2U);

	flag = -1;
	auto native_failure =
			NativeError{NativeErrorCode::operation_failed, NativeOperation::apply,
	                NativeResourceKind::dense, 2U};
	auto failed = testing::with_unitary_certificate(
			make_capability(), make_proof(),
			[&](CompMatr const&) -> std::expected<void, NativeError> {
				CHECK(flag == 1);
				++calls;
				return std::unexpected(native_failure);
			});
	REQUIRE_FALSE(failed);
	REQUIRE(std::holds_alternative<NativeError>(failed.error()));
	CHECK(std::get<NativeError>(failed.error()) == native_failure);
	CHECK(calls == 3U);

	flag = -1;
	auto stale = make_capability();
	++content_generation;
	auto stale_result = testing::with_unitary_certificate(
			std::move(stale), make_proof(),
			[&](CompMatr const&) -> std::expected<void, NativeError> {
				++calls;
				return {};
			});
	REQUIRE_FALSE(stale_result);
	CHECK(calls == 3U);
}

TEST_CASE("Certificate capabilities are consumed exactly once",
          "[quest_executor_numerical][certificate][single_use]") {
	int flag = -1;
	CompMatr matrix{};
	matrix.isApproxUnitary = std::addressof(flag);
	std::uint64_t content_generation = 3U;
	std::uint64_t ready_generation = 3U;
	bool ready = true;
	auto const context = proof_context(std::numeric_limits<double>::max());
	auto make_proof = [&] {
		auto proof = prove_inline(prepare_hadamard(), context);
		REQUIRE(proof);
		return std::move(*proof);
	};
	auto capability = testing::UnitaryCertificateProbe::bind(
			matrix, std::addressof(matrix), unitary_flag_identity(matrix),
			std::addressof(content_generation), std::addressof(ready_generation),
			std::addressof(ready), 3U, context);
	auto calls = 0U;
	auto apply = [&](CompMatr const&) -> std::expected<void, NativeError> {
		++calls;
		return {};
	};

	REQUIRE(testing::with_unitary_certificate(std::move(capability), make_proof(),
	                                          apply));
	CHECK(calls == 1U);
	flag = -1;
	auto reused = testing::with_unitary_certificate(std::move(capability),
	                                                make_proof(), apply);
	REQUIRE_FALSE(reused);
	REQUIRE(std::holds_alternative<CertificateIssue>(reused.error()));
	CHECK(std::get<CertificateIssue>(reused.error()).code ==
	      CertificateIssueCode::matrix_identity_mismatch);
	CHECK(calls == 1U);
}

TEST_CASE("Precompiled cache proof key survives native compilation",
          "[quest_executor_numerical][certificate][cache_identity]") {
	constexpr auto inverse_root_two = 0x1.6a09e667f3bcdp-1;
	Eigen::Matrix2cd value;
	value << inverse_root_two, inverse_root_two, inverse_root_two,
			-inverse_root_two;
	auto payload = circuit::make_unitary(value);
	REQUIRE(payload);
	QuestNativeApi api;
	auto cache =
			NativeMatrixCache<QuestNativeApi>::create(api, NativeCachePlan{1U, 0U});
	REQUIRE(cache);
	auto const precompiled_key =
			cache->dense_application_key(*payload, Orientation::forward);
	REQUIRE(precompiled_key);
	auto context = proof_context(std::numeric_limits<double>::max());
	context.application = *precompiled_key;
	auto proof = prove_dense(circuit::PayloadNumericsAccess::numerics(**payload),
	                         Orientation::forward, context);
	REQUIRE(proof);

	auto index = cache->get_or_compile(*payload, Orientation::forward);
	auto hit = cache->get_or_compile(*payload, Orientation::forward);
	REQUIRE(index);
	REQUIRE(hit);
	CHECK(hit->value() == index->value());
	CHECK(cache->dense_application_key(*index) == *precompiled_key);
	CHECK(cache->dense_application_key(*hit) == *precompiled_key);

	auto forged_context = proof_context(std::numeric_limits<double>::max());
	forged_context.application = *precompiled_key;
	std::get<DenseApplicationKey>(forged_context.application).orientation =
			Orientation::adjoint;
	auto forged_proof =
			prove_dense(circuit::PayloadNumericsAccess::numerics(**payload),
	                Orientation::forward, forged_context);
	REQUIRE(forged_proof);
	auto capability = cache->bind_dense_certificate(*index, forged_context);
	auto calls = 0U;
	auto rejected = testing::with_unitary_certificate(
			std::move(capability), std::move(*forged_proof),
			[&](CompMatr const&) -> std::expected<void, NativeError> {
				++calls;
				return {};
			});
	REQUIRE_FALSE(rejected);
	REQUIRE(std::holds_alternative<CertificateIssue>(rejected.error()));
	CHECK(std::get<CertificateIssue>(rejected.error()).code ==
	      CertificateIssueCode::application_mismatch);
	CHECK(calls == 0U);

	auto accepted = testing::with_unitary_certificate(
			cache->bind_dense_certificate(*index, context), std::move(*proof),
			[&](CompMatr const&) -> std::expected<void, NativeError> {
				++calls;
				return {};
			});
	REQUIRE(accepted);
	CHECK(calls == 1U);

	auto const& cached = testing::NativeCacheProbe::dense_matrix(*cache, *index);
	auto* original_flag = cached.isApproxUnitary;
	REQUIRE(original_flag != nullptr);
	int replacement_flag = -1;
	const_cast<CompMatr&>(cached).isApproxUnitary =
			std::addressof(replacement_flag);
	auto corrupted_proof =
			prove_dense(circuit::PayloadNumericsAccess::numerics(**payload),
	                Orientation::forward, context);
	REQUIRE(corrupted_proof);
	auto prebind_corruption = testing::with_unitary_certificate(
			cache->bind_dense_certificate(*index, context),
			std::move(*corrupted_proof),
			[&](CompMatr const&) -> std::expected<void, NativeError> {
				++calls;
				return {};
			});
	const_cast<CompMatr&>(cached).isApproxUnitary = original_flag;
	REQUIRE_FALSE(prebind_corruption);
	REQUIRE(std::holds_alternative<CertificateIssue>(prebind_corruption.error()));
	CHECK(std::get<CertificateIssue>(prebind_corruption.error()).code ==
	      CertificateIssueCode::flag_identity_mismatch);
	CHECK(calls == 1U);
}

TEST_CASE("Real QuEST sync and epsilon reset require certificate re-marking",
          "[quest_executor_numerical][certificate][quest]") {
	auto matrix = createCompMatr(1);
	auto const prepared = prepare_hadamard();
	for (auto row = 0; row < 2; ++row) {
		for (auto column = 0; column < 2; ++column) {
			matrix.cpuElems[row][column] = prepared.matrix.elems[row][column];
		}
	}
	syncCompMatr(matrix);
	REQUIRE(matrix.isApproxUnitary != nullptr);
	REQUIRE(*matrix.isApproxUnitary == -1);
	std::uint64_t content_generation = 1U;
	std::uint64_t ready_generation = 1U;
	bool ready = true;
	auto context = proof_context(getQuESTValidationEpsilon());
	auto make_proof = [&] {
		auto proof = prove_inline(prepared, context);
		REQUIRE(proof);
		return std::move(*proof);
	};
	auto qureg = createQureg(1);
	initZeroState(qureg);
	auto target = 0;
	auto targets = std::span<int>{std::addressof(target), 1U};
	auto application = DenseApplication{
			.qureg = qureg,
			.targets = targets,
			.controls = {},
			.control_states = {},
	};
	auto bind = [&] {
		return testing::UnitaryCertificateProbe::bind(
				matrix, std::addressof(matrix), unitary_flag_identity(matrix),
				std::addressof(content_generation), std::addressof(ready_generation),
				std::addressof(ready), 1U, context);
	};
	REQUIRE(with_unitary_certificate(bind(), make_proof(), application));
	REQUIRE(*matrix.isApproxUnitary == 1);
	REQUIRE(with_unitary_certificate(bind(), make_proof(), application));
	REQUIRE(*matrix.isApproxUnitary == 1);
	setQuESTValidationEpsilon(context.epsilon);
	REQUIRE(*matrix.isApproxUnitary == -1);
	REQUIRE(with_unitary_certificate(bind(), make_proof(), application));
	REQUIRE(*matrix.isApproxUnitary == 1);

	destroyQureg(qureg);
	destroyCompMatr(matrix);
}

}  // namespace

}  // namespace qsvt_tools::backend::quest::detail
