#if defined(__clang__)
#pragma clang diagnostic ignored "-Wc2y-extensions"
#endif

#include "backend/quest/detail/native_cache.hpp"
#include "backend/quest/detail/numerical_proof.hpp"
#include "backend/quest/detail/unitary_certificate.hpp"

#include <catch2/catch_test_macros.hpp>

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

}  // namespace

}  // namespace qsvt_tools::backend::quest::detail
