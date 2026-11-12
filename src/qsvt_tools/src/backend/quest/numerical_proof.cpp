#include "detail/numerical_proof.hpp"

#include "circuit/numeric_bounds.hpp"

#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <complex>
#include <concepts>
#include <cstddef>
#include <expected>
#include <limits>
#include <optional>
#include <utility>

#if defined(__FAST_MATH__)
#error "numeric proofs require fast-math to be disabled"
#endif

#if defined(__FINITE_MATH_ONLY__) && __FINITE_MATH_ONLY__ != 0
#error "numeric proofs require finite-math-only to be disabled"
#endif

#if FLT_EVAL_METHOD != 0
#error "numeric proofs require FLT_EVAL_METHOD == 0"
#endif

namespace qsvt_tools::backend::quest::detail {

struct NumericalProofAccess final {
	[[nodiscard]] static auto make(double required, ProofContext context) noexcept
			-> UnitaryProof {
		return UnitaryProof{required, context};
	}
};

namespace {

static_assert(std::numeric_limits<double>::is_iec559);
static_assert(std::numeric_limits<double>::radix == 2);
static_assert(std::numeric_limits<double>::digits == 53);
static_assert(std::same_as<qreal, double>);
static_assert(std::same_as<qcomp, std::complex<double>>);

constexpr auto inverse_root_two = 0x1.6a09e667f3bcdp-1;

[[nodiscard]] auto dense1(qcomp zero_zero,
                          qcomp zero_one,
                          qcomp one_zero,
                          qcomp one_one) noexcept -> PreparedCompMatr1 {
	auto value = PreparedCompMatr1{};
	value.matrix.numQubits = 1;
	value.matrix.numRows = 2;
	value.matrix.elems[0][0] = zero_zero;
	value.matrix.elems[0][1] = zero_one;
	value.matrix.elems[1][0] = one_zero;
	value.matrix.elems[1][1] = one_one;
	return value;
}

[[nodiscard]] auto diagonal1(qcomp zero, qcomp one) noexcept
		-> PreparedDiagMatr1 {
	auto value = PreparedDiagMatr1{};
	value.matrix.numQubits = 1;
	value.matrix.numElems = 2;
	value.matrix.elems[0] = zero;
	value.matrix.elems[1] = one;
	return value;
}

[[nodiscard]] auto conjugate_transpose(
		PreparedCompMatr1 const& forward) noexcept -> PreparedCompMatr1 {
	return dense1(std::conj(forward.matrix.elems[0][0]),
	              std::conj(forward.matrix.elems[1][0]),
	              std::conj(forward.matrix.elems[0][1]),
	              std::conj(forward.matrix.elems[1][1]));
}

[[nodiscard]] auto conjugate(PreparedDiagMatr1 const& forward) noexcept
		-> PreparedDiagMatr1 {
	return diagonal1(std::conj(forward.matrix.elems[0]),
	                 std::conj(forward.matrix.elems[1]));
}

[[nodiscard]] auto conjugate_transpose(
		PreparedCompMatr2 const& forward) noexcept -> PreparedCompMatr2 {
	auto result = PreparedCompMatr2{};
	result.matrix.numQubits = 2;
	result.matrix.numRows = 4;
	for (auto row = 0; row < 4; ++row) {
		for (auto column = 0; column < 4; ++column) {
			result.matrix.elems[row][column] =
					std::conj(forward.matrix.elems[column][row]);
		}
	}
	return result;
}

[[nodiscard]] auto proof_issue(circuit::NumericBoundIssue issue,
                               ProofField field) noexcept -> ProofIssue {
	switch (issue) {
		case circuit::NumericBoundIssue::invalid_input:
			return {ProofIssueCode::invalid_input, field};
		case circuit::NumericBoundIssue::nonfinite_result:
			return {ProofIssueCode::nonfinite_result, field};
		case circuit::NumericBoundIssue::proof_model_range:
			return {ProofIssueCode::proof_model_range, field};
	}
	return {ProofIssueCode::nonfinite_result, field};
}

class ProofArithmetic final {
 public:
	[[nodiscard]] auto add(double left,
	                       double right,
	                       ProofField field = ProofField::arithmetic) -> double {
		return read(circuit::add_up(left, right), field);
	}
	[[nodiscard]] auto add_down(double left,
	                            double right,
	                            ProofField field = ProofField::arithmetic)
			-> double {
		return read(circuit::add_down(left, right), field);
	}
	[[nodiscard]] auto subtract(double left,
	                            double right,
	                            ProofField field = ProofField::arithmetic)
			-> double {
		return read(circuit::sub_up(left, right), field);
	}
	[[nodiscard]] auto subtract_down(double left,
	                                 double right,
	                                 ProofField field = ProofField::arithmetic)
			-> double {
		return read(circuit::sub_down(left, right), field);
	}
	[[nodiscard]] auto multiply(double left,
	                            double right,
	                            ProofField field = ProofField::arithmetic)
			-> double {
		return read(circuit::mul_up(left, right), field);
	}
	[[nodiscard]] auto multiply_down(double left,
	                                 double right,
	                                 ProofField field = ProofField::arithmetic)
			-> double {
		return read(circuit::mul_down(left, right), field);
	}
	[[nodiscard]] auto square(double value,
	                          ProofField field = ProofField::arithmetic)
			-> double {
		return read(circuit::square_up(value), field);
	}
	[[nodiscard]] auto square_down(double value,
	                               ProofField field = ProofField::arithmetic)
			-> double {
		return read(circuit::square_down(value), field);
	}
	[[nodiscard]] auto root(double value,
	                        ProofField field = ProofField::arithmetic) -> double {
		return read(circuit::sqrt_up(value), field);
	}
	[[nodiscard]] auto root_down(double value,
	                             ProofField field = ProofField::arithmetic)
			-> double {
		return read(circuit::sqrt_down(value), field);
	}
	[[nodiscard]] auto size(std::size_t value,
	                        ProofField field = ProofField::dimension) -> double {
		return read(circuit::size_to_up(value), field);
	}
	[[nodiscard]] auto omega(std::size_t operations,
	                         double magnitude,
	                         ProofField field) -> double {
		return read(circuit::accumulation_up(operations, magnitude), field);
	}
	[[nodiscard]] auto gamma(std::size_t operations,
	                         ProofField field = ProofField::arithmetic)
			-> double {
		return read(circuit::gamma_up(operations), field);
	}
	[[nodiscard]] auto checked_scale(std::size_t value,
	                                 std::size_t factor,
	                                 ProofField field) -> std::size_t {
		if (issue_) {
			return 0U;
		}
		if (!issue_ && factor != 0U &&
		    value > std::numeric_limits<std::size_t>::max() / factor) {
			issue_ = ProofIssue{ProofIssueCode::size_overflow, field};
			return 0U;
		}
		return value * factor;
	}
	void require_nonnegative(double value, ProofField field) noexcept {
		if (!issue_ && (!std::isfinite(value) || value < 0.0)) {
			issue_ = ProofIssue{ProofIssueCode::invalid_input, field};
		}
	}
	[[nodiscard]] auto valid() const noexcept -> bool { return !issue_; }
	[[nodiscard]] auto issue() const noexcept -> ProofIssue {
		return issue_.value_or(
				ProofIssue{ProofIssueCode::nonfinite_result, ProofField::arithmetic});
	}

 private:
	[[nodiscard]] auto read(circuit::NumericBound result, ProofField field)
			-> double {
		if (issue_) {
			return 0.0;
		}
		if (!result) {
			issue_ = proof_issue(result.error(), field);
			return 0.0;
		}
		return *result;
	}

	std::optional<ProofIssue> issue_;
};

struct Interval final {
	double lower{};
	double upper{};
};

struct ComplexInterval final {
	Interval real{};
	Interval imaginary{};
};

[[nodiscard]] auto interval_add(ProofArithmetic& proof,
                                Interval left,
                                Interval right) -> Interval {
	return {.lower = proof.add_down(left.lower, right.lower),
	        .upper = proof.add(left.upper, right.upper)};
}

[[nodiscard]] auto dot_term(ProofArithmetic& proof, qcomp left, qcomp right)
		-> ComplexInterval {
	auto const real_left = proof.multiply_down(left.real(), right.real());
	auto const real_right = proof.multiply_down(left.imag(), right.imag());
	auto const real_lower = proof.add_down(real_left, real_right);
	auto const real_upper = proof.add(proof.multiply(left.real(), right.real()),
	                                  proof.multiply(left.imag(), right.imag()));
	auto const imaginary_lower =
			proof.subtract_down(proof.multiply_down(left.imag(), right.real()),
	                        proof.multiply(left.real(), right.imag()));
	auto const imaginary_upper =
			proof.subtract(proof.multiply(left.imag(), right.real()),
	                   proof.multiply_down(left.real(), right.imag()));
	return {{real_lower, real_upper}, {imaginary_lower, imaginary_upper}};
}

[[nodiscard]] auto complex_add(ProofArithmetic& proof,
                               ComplexInterval left,
                               ComplexInterval right) -> ComplexInterval {
	return {interval_add(proof, left.real, right.real),
	        interval_add(proof, left.imaginary, right.imaginary)};
}

[[nodiscard]] auto magnitude_up(ProofArithmetic& proof, qcomp value) -> double {
	return proof.root(
			proof.add(proof.square(value.real()), proof.square(value.imag())));
}

[[nodiscard]] auto magnitude_up(ProofArithmetic& proof, ComplexInterval value)
		-> double {
	auto const real =
			std::max(std::abs(value.real.lower), std::abs(value.real.upper));
	auto const imaginary = std::max(std::abs(value.imaginary.lower),
	                                std::abs(value.imaginary.upper));
	return proof.root(proof.add(proof.square(real), proof.square(imaginary)));
}

[[nodiscard]] auto interval_abs(Interval value) noexcept -> double {
	return std::max(std::abs(value.lower), std::abs(value.upper));
}

[[nodiscard]] auto required_from_residual(ProofArithmetic& proof,
                                          double residual) -> double {
	auto const gamma = proof.gamma(3U);
	auto const relative =
			proof.multiply(proof.add(1.0, gamma), proof.square(residual));
	return proof.add(relative, proof.omega(3U, 0.0, ProofField::arithmetic));
}

[[nodiscard]] auto dense_required(ProofArithmetic& proof,
                                  std::size_t dimension,
                                  double gram_error,
                                  double max_row_norm) -> double {
	proof.require_nonnegative(gram_error, ProofField::arithmetic);
	proof.require_nonnegative(max_row_norm, ProofField::arithmetic);
	auto const operations =
			proof.checked_scale(dimension, 8U, ProofField::dense_dot_operations);
	auto const row_squared = proof.square(max_row_norm);
	auto const dot =
			proof.omega(operations, row_squared, ProofField::dense_dot_operations);
	auto const subtraction_magnitude =
			proof.add(proof.add(row_squared, dot), 1.0);
	auto const subtraction =
			proof.omega(1U, subtraction_magnitude, ProofField::dense_dot_operations);
	auto const residual = proof.add(proof.add(gram_error, dot), subtraction);
	return required_from_residual(proof, residual);
}

template <std::size_t Dimension, class Entry>
[[nodiscard]] auto inline_dense_required(ProofArithmetic& proof, Entry&& entry)
		-> double {
	auto gram_error = 0.0;
	auto max_row_norm = 0.0;
	for (std::size_t row = 0U; row < Dimension; ++row) {
		auto row_squared = 0.0;
		for (std::size_t column = 0U; column < Dimension; ++column) {
			auto const value = entry(row, column);
			row_squared = proof.add(
					row_squared,
					proof.add(proof.square(value.real()), proof.square(value.imag())));
		}
		max_row_norm = std::max(max_row_norm, proof.root(row_squared));

		for (std::size_t column = 0U; column < Dimension; ++column) {
			auto sum = ComplexInterval{};
			for (std::size_t inner = 0U; inner < Dimension; ++inner) {
				sum = complex_add(
						proof, sum,
						dot_term(proof, entry(row, inner), entry(column, inner)));
			}
			auto const identity = row == column ? 1.0 : 0.0;
			sum.real.lower = proof.subtract_down(sum.real.lower, identity);
			sum.real.upper = proof.subtract(sum.real.upper, identity);
			gram_error = std::max(gram_error, magnitude_up(proof, sum));
		}
	}
	return dense_required(proof, Dimension, gram_error, max_row_norm);
}

template <std::size_t Dimension, class Entry>
[[nodiscard]] auto inline_diagonal_required(ProofArithmetic& proof,
                                            Entry&& entry) -> double {
	auto maximum = 0.0;
	for (std::size_t index = 0U; index < Dimension; ++index) {
		auto const value = entry(index);
		auto const lower_squared = proof.add_down(proof.square_down(value.real()),
		                                          proof.square_down(value.imag()));
		auto const upper_squared =
				proof.add(proof.square(value.real()), proof.square(value.imag()));
		auto const lower = proof.root_down(std::max(0.0, lower_squared));
		auto const upper = proof.root(upper_squared);
		maximum = std::max({maximum, std::abs(proof.subtract_down(lower, 1.0)),
		                    std::abs(proof.subtract(upper, 1.0))});
	}
	return maximum;
}

[[nodiscard]] auto validate_context(ProofContext const& context)
		-> std::optional<ProofIssue> {
	if (!std::isfinite(context.epsilon) || context.epsilon < 0.0) {
		return ProofIssue{ProofIssueCode::invalid_input, ProofField::epsilon};
	}
	return std::nullopt;
}

[[nodiscard]] auto admit(double required,
                         ProofArithmetic const& arithmetic,
                         ProofContext const& context)
		-> std::expected<UnitaryProof, ProofIssue> {
	if (!arithmetic.valid()) {
		return std::unexpected(arithmetic.issue());
	}
	if (!std::isfinite(required)) {
		return std::unexpected(
				ProofIssue{ProofIssueCode::nonfinite_result, ProofField::arithmetic});
	}
	if (required > context.epsilon) {
		return std::unexpected(
				ProofIssue{ProofIssueCode::tolerance_exceeded, ProofField::epsilon});
	}
	return NumericalProofAccess::make(required, context);
}

struct ProjectorInputs final {
	std::size_t dimension{};
	double antihermitian{};
	double idempotence{};
	double max_entry{};
	double max_row_norm{};
	ProjectorCoefficients coefficients{};
};

[[nodiscard]] auto projector_terms(ProofArithmetic& proof,
                                   ProjectorInputs const& input)
		-> testing::ProjectorProofTerms {
	proof.require_nonnegative(input.antihermitian, ProofField::arithmetic);
	proof.require_nonnegative(input.idempotence, ProofField::arithmetic);
	proof.require_nonnegative(input.max_entry, ProofField::arithmetic);
	proof.require_nonnegative(input.max_row_norm, ProofField::arithmetic);
	auto const dot_operations = proof.checked_scale(
			input.dimension, 8U, ProofField::projector_dot_operations);
	auto const absolute_a = magnitude_up(proof, input.coefficients.identity);
	auto const absolute_b = magnitude_up(proof, input.coefficients.projector);
	auto const a_norm_squared = Interval{
			.lower =
					proof.add_down(proof.square_down(input.coefficients.identity.real()),
	                       proof.square_down(input.coefficients.identity.imag())),
			.upper = proof.add(proof.square(input.coefficients.identity.real()),
	                       proof.square(input.coefficients.identity.imag())),
	};
	auto const b_norm_squared = Interval{
			.lower = proof.add_down(
					proof.square_down(input.coefficients.projector.real()),
					proof.square_down(input.coefficients.projector.imag())),
			.upper = proof.add(proof.square(input.coefficients.projector.real()),
	                       proof.square(input.coefficients.projector.imag())),
	};
	auto const a_unit_error =
			interval_abs({proof.subtract_down(a_norm_squared.lower, 1.0),
	                  proof.subtract(a_norm_squared.upper, 1.0)});
	auto const cross_absolute = proof.multiply(absolute_a, absolute_b);
	auto const cross_real = Interval{
			.lower = proof.add_down(
					proof.multiply_down(input.coefficients.projector.real(),
	                            input.coefficients.identity.real()),
					proof.multiply_down(input.coefficients.projector.imag(),
	                            input.coefficients.identity.imag())),
			.upper = proof.add(proof.multiply(input.coefficients.projector.real(),
	                                      input.coefficients.identity.real()),
	                       proof.multiply(input.coefficients.projector.imag(),
	                                      input.coefficients.identity.imag())),
	};
	auto const projector_factor = Interval{
			.lower = proof.add_down(proof.multiply_down(2.0, cross_real.lower),
	                            b_norm_squared.lower),
			.upper = proof.add(proof.multiply(2.0, cross_real.upper),
	                       b_norm_squared.upper),
	};
	auto base = a_unit_error;
	base = proof.add(base, proof.multiply(cross_absolute, input.antihermitian));
	base = proof.add(
			base, proof.multiply(interval_abs(projector_factor), input.max_entry));
	base =
			proof.add(base, proof.multiply(b_norm_squared.upper, input.idempotence));

	auto const b_times_p = proof.multiply(absolute_b, input.max_entry);
	auto const mu = proof.add(proof.omega(6U, b_times_p, ProofField::arithmetic),
	                          proof.omega(2U, proof.add(absolute_a, b_times_p),
	                                      ProofField::arithmetic));
	auto const row_u =
			proof.add(absolute_a, proof.multiply(absolute_b, input.max_row_norm));
	auto const sqrt_dimension = proof.root(proof.size(input.dimension));
	auto const row_hat = proof.add(row_u, proof.multiply(sqrt_dimension, mu));
	auto const fill = proof.add(
			proof.multiply(proof.multiply(proof.multiply(2.0, row_u), sqrt_dimension),
	                   mu),
			proof.multiply(proof.size(input.dimension), proof.square(mu)));
	auto const row_hat_squared = proof.square(row_hat);
	auto const dot = proof.omega(dot_operations, row_hat_squared,
	                             ProofField::projector_dot_operations);
	auto const subtraction =
			proof.omega(1U, proof.add(proof.add(row_hat_squared, dot), 1.0),
	                ProofField::projector_dot_operations);
	auto const without_residual = proof.add(proof.add(base, fill), dot);
	auto const residual = proof.add(without_residual, subtraction);
	return testing::ProjectorProofTerms{
			.diagonal_subtraction = subtraction,
			.without_diagonal_subtraction =
					required_from_residual(proof, without_residual),
			.required_epsilon = required_from_residual(proof, residual),
	};
}

}  // namespace

auto prepare_hadamard() noexcept -> PreparedCompMatr1 {
	return dense1({inverse_root_two, 0.0}, {inverse_root_two, 0.0},
	              {inverse_root_two, 0.0}, {-inverse_root_two, 0.0});
}

auto prepare_t(gates::Orientation orientation) noexcept -> PreparedDiagMatr1 {
	auto const forward =
			diagonal1({1.0, 0.0}, {inverse_root_two, inverse_root_two});
	return orientation == gates::Orientation::forward ? forward
	                                                  : conjugate(forward);
}

auto prepare_rotate_x(double angle, gates::Orientation orientation) noexcept
		-> PreparedCompMatr1 {
	auto const half = angle / 2.0;
	auto const cosine = std::cos(half);
	auto const sine = std::sin(half);
	auto const forward =
			dense1({cosine, 0.0}, {0.0, -sine}, {0.0, -sine}, {cosine, 0.0});
	return orientation == gates::Orientation::forward
	           ? forward
	           : conjugate_transpose(forward);
}

auto prepare_rotate_y(double angle, gates::Orientation orientation) noexcept
		-> PreparedCompMatr1 {
	auto const half = angle / 2.0;
	auto const cosine = std::cos(half);
	auto const sine = std::sin(half);
	auto const forward =
			dense1({cosine, 0.0}, {-sine, 0.0}, {sine, 0.0}, {cosine, 0.0});
	return orientation == gates::Orientation::forward
	           ? forward
	           : conjugate_transpose(forward);
}

auto prepare_rotate_z(double angle, gates::Orientation orientation) noexcept
		-> PreparedDiagMatr1 {
	auto const half = angle / 2.0;
	auto const forward =
			diagonal1(std::exp(qcomp{0.0, -half}), std::exp(qcomp{0.0, half}));
	return orientation == gates::Orientation::forward ? forward
	                                                  : conjugate(forward);
}

auto prepare_axis_rotation(double angle,
                           std::array<double, 3> const& axis,
                           gates::Orientation orientation) noexcept
		-> std::expected<PreparedCompMatr1, PreparedValueIssue> {
	auto const norm =
			std::sqrt(axis[0] * axis[0] + axis[1] * axis[1] + axis[2] * axis[2]);
	if (!std::isfinite(norm) || norm == 0.0) {
		return std::unexpected(PreparedValueIssue::invalid_axis);
	}
	auto const half = angle / 2.0;
	auto const cosine = std::cos(half);
	auto const sine = std::sin(half);
	auto const x = axis[0] / norm;
	auto const y = axis[1] / norm;
	auto const z = axis[2] / norm;
	auto const forward = dense1({cosine, -sine * z}, {-sine * y, -sine * x},
	                            {sine * y, -sine * x}, {cosine, sine * z});
	return orientation == gates::Orientation::forward
	           ? forward
	           : conjugate_transpose(forward);
}

auto prepare_sqrt_swap(gates::Orientation orientation) noexcept
		-> PreparedCompMatr2 {
	auto value = PreparedCompMatr2{};
	value.matrix.numQubits = 2;
	value.matrix.numRows = 4;
	value.matrix.elems[0][0] = {1.0, 0.0};
	value.matrix.elems[1][1] = {0.5, 0.5};
	value.matrix.elems[1][2] = {0.5, -0.5};
	value.matrix.elems[2][1] = {0.5, -0.5};
	value.matrix.elems[2][2] = {0.5, 0.5};
	value.matrix.elems[3][3] = {1.0, 0.0};
	return orientation == gates::Orientation::forward
	           ? value
	           : conjugate_transpose(value);
}

auto prepare_gqsvt_rotation(double theta,
                            double phi,
                            double lambda,
                            gates::Orientation orientation) noexcept
		-> PreparedCompMatr1 {
	auto const cosine = std::cos(theta);
	auto const sine = std::sin(theta);
	// Compose finite phase factors without losing a small angle or overflowing
	// the sum of two large angles.
	auto const phi_phase = std::exp(qcomp{0.0, phi});
	auto const lambda_phase = std::exp(qcomp{0.0, lambda});
	auto const forward =
			dense1(phi_phase * lambda_phase * cosine, phi_phase * sine,
	           lambda_phase * sine, {-cosine, 0.0});
	if (orientation == gates::Orientation::forward) {
		return forward;
	}
	return dense1(std::conj(forward.matrix.elems[0][0]),
	              std::conj(forward.matrix.elems[1][0]),
	              std::conj(forward.matrix.elems[0][1]),
	              std::conj(forward.matrix.elems[1][1]));
}

auto prepare_structural_shift(double angle,
                              gates::Orientation orientation) noexcept
		-> PreparedDiagMatr1 {
	auto const forward = diagonal1({1.0, 0.0}, std::exp(qcomp{0.0, angle}));
	return orientation == gates::Orientation::forward ? forward
	                                                  : conjugate(forward);
}

auto prove_dense(circuit::UnitaryNumerics const& evidence,
                 gates::Orientation orientation,
                 ProofContext const& context)
		-> std::expected<UnitaryProof, ProofIssue> {
	if (auto invalid = validate_context(context)) {
		return std::unexpected(*invalid);
	}
	auto proof = ProofArithmetic{};
	auto const gram = orientation == gates::Orientation::forward
	                      ? evidence.left_gram_error_bound
	                      : evidence.right_gram_error_bound;
	auto const row = orientation == gates::Orientation::forward
	                     ? evidence.max_row_norm_bound
	                     : evidence.max_column_norm_bound;
	if (evidence.dimension == 0U) {
		return std::unexpected(
				ProofIssue{ProofIssueCode::invalid_input, ProofField::dimension});
	}
	proof.require_nonnegative(gram, ProofField::arithmetic);
	proof.require_nonnegative(row, ProofField::arithmetic);
	auto const required = dense_required(proof, evidence.dimension, gram, row);
	return admit(required, proof, context);
}

auto prove_diagonal(circuit::DiagonalNumerics const& evidence,
                    ProofContext const& context)
		-> std::expected<UnitaryProof, ProofIssue> {
	if (auto invalid = validate_context(context)) {
		return std::unexpected(*invalid);
	}
	if (evidence.dimension == 0U) {
		return std::unexpected(
				ProofIssue{ProofIssueCode::invalid_input, ProofField::dimension});
	}
	auto proof = ProofArithmetic{};
	proof.require_nonnegative(evidence.max_modulus_error_bound,
	                          ProofField::arithmetic);
	return admit(evidence.max_modulus_error_bound, proof, context);
}

auto prove_inline(PreparedCompMatr1 const& prepared,
                  ProofContext const& context)
		-> std::expected<UnitaryProof, ProofIssue> {
	if (auto invalid = validate_context(context)) {
		return std::unexpected(*invalid);
	}
	auto proof = ProofArithmetic{};
	auto const required = inline_dense_required<2U>(
			proof, [&](std::size_t row, std::size_t column) {
				return prepared.matrix.elems[row][column];
			});
	return admit(required, proof, context);
}

auto prove_inline(PreparedCompMatr2 const& prepared,
                  ProofContext const& context)
		-> std::expected<UnitaryProof, ProofIssue> {
	if (auto invalid = validate_context(context)) {
		return std::unexpected(*invalid);
	}
	auto proof = ProofArithmetic{};
	auto const required = inline_dense_required<4U>(
			proof, [&](std::size_t row, std::size_t column) {
				return prepared.matrix.elems[row][column];
			});
	return admit(required, proof, context);
}

auto prove_inline(PreparedDiagMatr1 const& prepared,
                  ProofContext const& context)
		-> std::expected<UnitaryProof, ProofIssue> {
	if (auto invalid = validate_context(context)) {
		return std::unexpected(*invalid);
	}
	auto proof = ProofArithmetic{};
	auto const required = inline_diagonal_required<2U>(
			proof, [&](std::size_t index) { return prepared.matrix.elems[index]; });
	return admit(required, proof, context);
}

auto prove_axis_rotation(PreparedCompMatr1 const& prepared,
                         std::array<double, 3> const& axis,
                         ProofContext const& context)
		-> std::expected<UnitaryProof, ProofIssue> {
	if (auto invalid = validate_context(context)) {
		return std::unexpected(*invalid);
	}
	auto proof = ProofArithmetic{};
	auto norm_squared = 0.0;
	for (auto const component : axis) {
		norm_squared = proof.add_down(
				norm_squared, proof.square_down(component, ProofField::axis_norm),
				ProofField::axis_norm);
	}
	auto const norm =
			proof.root_down(std::max(0.0, norm_squared), ProofField::axis_norm);
	if (!proof.valid()) {
		return std::unexpected(proof.issue());
	}
	if (!(norm > context.epsilon)) {
		return std::unexpected(
				ProofIssue{ProofIssueCode::invalid_input, ProofField::axis_norm});
	}
	auto const required = inline_dense_required<2U>(
			proof, [&](std::size_t row, std::size_t column) {
				return prepared.matrix.elems[row][column];
			});
	return admit(required, proof, context);
}

auto prove_isometry_projector(circuit::IsometryNumerics const& evidence,
                              ProjectorCoefficients const& coefficients,
                              ProofContext const& context)
		-> std::expected<UnitaryProof, ProofIssue> {
	if (auto invalid = validate_context(context)) {
		return std::unexpected(*invalid);
	}
	if (evidence.rows == 0U || evidence.columns == 0U) {
		return std::unexpected(
				ProofIssue{ProofIssueCode::invalid_input, ProofField::dimension});
	}
	auto proof = ProofArithmetic{};
	proof.require_nonnegative(evidence.gram_operator_norm_bound,
	                          ProofField::arithmetic);
	proof.require_nonnegative(evidence.max_row_norm_bound,
	                          ProofField::arithmetic);
	auto const isometry_operations = proof.checked_scale(
			evidence.columns, 8U, ProofField::isometry_dot_operations);
	(void)proof.checked_scale(evidence.rows, 8U,
	                          ProofField::projector_dot_operations);
	auto const row_squared = proof.square(evidence.max_row_norm_bound);
	auto const tau = proof.omega(isometry_operations, row_squared,
	                             ProofField::isometry_dot_operations);
	auto const antihermitian = proof.multiply(2.0, tau);
	auto const rows = proof.size(evidence.rows);
	auto idempotence =
			proof.multiply(row_squared, evidence.gram_operator_norm_bound);
	idempotence = proof.add(
			idempotence,
			proof.multiply(proof.multiply(proof.multiply(2.0, rows), row_squared),
	                   tau));
	idempotence = proof.add(idempotence, proof.multiply(rows, proof.square(tau)));
	idempotence = proof.add(idempotence, tau);
	auto const max_entry = proof.add(row_squared, tau);
	auto const max_row = proof.add(
			proof.multiply(
					evidence.max_row_norm_bound,
					proof.root(proof.add(1.0, evidence.gram_operator_norm_bound))),
			proof.multiply(proof.root(rows), tau));
	auto const terms = projector_terms(
			proof, ProjectorInputs{evidence.rows, antihermitian, idempotence,
	                           max_entry, max_row, coefficients});
	return admit(terms.required_epsilon, proof, context);
}

auto prove_dense_projector(circuit::ProjectorNumerics const& evidence,
                           ProjectorView view,
                           ProjectorCoefficients const& coefficients,
                           ProofContext const& context)
		-> std::expected<UnitaryProof, ProofIssue> {
	if (auto invalid = validate_context(context)) {
		return std::unexpected(*invalid);
	}
	if (evidence.dimension == 0U) {
		return std::unexpected(
				ProofIssue{ProofIssueCode::invalid_input, ProofField::dimension});
	}
	auto proof = ProofArithmetic{};
	auto const idempotence = view == ProjectorView::direct
	                             ? evidence.left_idempotence_error_bound
	                             : evidence.right_idempotence_error_bound;
	auto const row = view == ProjectorView::direct
	                     ? evidence.max_row_norm_bound
	                     : evidence.max_column_norm_bound;
	auto const terms = projector_terms(
			proof, ProjectorInputs{evidence.dimension,
	                           evidence.antihermitian_error_bound, idempotence,
	                           evidence.max_entry_bound, row, coefficients});
	return admit(terms.required_epsilon, proof, context);
}

namespace testing {

auto projector_proof_terms(std::size_t dimension,
                           double antihermitian,
                           double idempotence,
                           double max_entry,
                           double max_row_norm,
                           ProjectorCoefficients const& coefficients)
		-> std::expected<ProjectorProofTerms, ProofIssue> {
	if (dimension == 0U) {
		return std::unexpected(
				ProofIssue{ProofIssueCode::invalid_input, ProofField::dimension});
	}
	auto proof = ProofArithmetic{};
	auto const terms = projector_terms(
			proof, ProjectorInputs{dimension, antihermitian, idempotence, max_entry,
	                           max_row_norm, coefficients});
	if (!proof.valid()) {
		return std::unexpected(proof.issue());
	}
	return terms;
}

}  // namespace testing

}  // namespace qsvt_tools::backend::quest::detail
