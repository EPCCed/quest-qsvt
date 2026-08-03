#include <circuit/payloads.hpp>

#include "numeric_bounds.hpp"
#include "numeric_environment.hpp"
#include "payload_factory_access.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cfloat>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <Eigen/Core>
#include <expected>
#include <functional>
#include <limits>
#include <memory>
#include <ranges>
#include <span>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

#if defined(__FAST_MATH__)
#error "numeric proofs require fast-math to be disabled"
#endif

#if defined(__FINITE_MATH_ONLY__) && __FINITE_MATH_ONLY__ != 0
#error "numeric proofs require finite-math-only to be disabled"
#endif

#if FLT_EVAL_METHOD != 0
#error "numeric proofs require FLT_EVAL_METHOD == 0"
#endif

#pragma STDC FP_CONTRACT OFF
#pragma STDC FENV_ACCESS ON

namespace qsvt_tools::circuit {

auto ProjectorHandle::get() const noexcept -> Projector const* {
	return owner_ == nullptr ? nullptr : std::addressof(owner_->value());
}

auto ProjectorHandle::operator*() const noexcept -> Projector const& {
	return owner_->value();
}

auto ProjectorHandle::operator->() const noexcept -> Projector const* {
	return get();
}

namespace {

auto error(BuildErrorCode code) -> BuildError {
	return BuildError{.code = code};
}

auto error(BuildErrorCode code, std::int64_t first) -> BuildError {
	return BuildError{
			.code = code, .context = {first}, .context_size = std::uint8_t{1}};
}

auto error(BuildErrorCode code, std::int64_t first, std::int64_t second)
		-> BuildError {
	return BuildError{.code = code,
	                  .context = {first, second},
	                  .context_size = std::uint8_t{2}};
}

auto error(BuildErrorCode code,
           std::int64_t first,
           std::int64_t second,
           std::int64_t third) -> BuildError {
	return BuildError{.code = code,
	                  .context = {first, second, third},
	                  .context_size = std::uint8_t{3}};
}

auto context_value(std::size_t value) -> std::int64_t {
	constexpr auto maximum =
			static_cast<std::size_t>(std::numeric_limits<std::int64_t>::max());
	return static_cast<std::int64_t>(std::min(value, maximum));
}

auto valid_tolerance(ValidationTolerance tolerance)
		-> std::expected<void, BuildError> {
	if (!std::isfinite(tolerance.relative)) {
		return std::unexpected{
				error(BuildErrorCode::nonfinite_parameter, std::int64_t{0})};
	}
	if (tolerance.relative < 0.0) {
		return std::unexpected{error(BuildErrorCode::invalid_payload)};
	}
	return {};
}

auto valid_matrix_dimension(Eigen::Index rows, Eigen::Index columns) -> bool {
	if (rows <= 0 || columns <= 0 || rows != columns) {
		return false;
	}
	return std::has_single_bit(static_cast<std::size_t>(rows));
}

auto valid_isometry_dimension(Eigen::Index rows, Eigen::Index columns) -> bool {
	if (rows <= 0 || columns <= 0 || rows < columns) {
		return false;
	}
	// The ambient row space is a qubit register and must remain a power of two.
	// A logical subspace need not itself have power-of-two rank (for example,
	// the C20 direct sum of unequal left and right projected spaces).
	return std::has_single_bit(static_cast<std::size_t>(rows));
}

auto finite(std::complex<double> value) -> bool {
	return std::isfinite(value.real()) && std::isfinite(value.imag());
}

auto first_nonfinite(Eigen::MatrixXcd const& value)
		-> std::pair<Eigen::Index, Eigen::Index> {
	for (Eigen::Index row = 0; row < value.rows(); ++row) {
		for (Eigen::Index column = 0; column < value.cols(); ++column) {
			if (!finite(value(row, column))) {
				return {row, column};
			}
		}
	}
	return {-1, -1};
}

auto first_nonfinite(Eigen::VectorXcd const& value) -> Eigen::Index {
	for (Eigen::Index index = 0; index < value.size(); ++index) {
		if (!finite(value(index))) {
			return index;
		}
	}
	return -1;
}

auto checked_bytes(std::size_t count,
                   std::size_t element_size,
                   std::int64_t field_ordinal)
		-> std::expected<std::size_t, BuildError> {
	if (count > std::numeric_limits<std::size_t>::max() / element_size) {
		return std::unexpected{
				error(BuildErrorCode::arithmetic_overflow, field_ordinal)};
	}
	return count * element_size;
}

auto matrix_bytes(Eigen::MatrixXcd const& value, std::int64_t field_ordinal)
		-> std::expected<std::size_t, BuildError> {
	auto const rows = static_cast<std::size_t>(value.rows());
	auto const columns = static_cast<std::size_t>(value.cols());
	if (rows > std::numeric_limits<std::size_t>::max() / columns) {
		return std::unexpected{
				error(BuildErrorCode::arithmetic_overflow, field_ordinal)};
	}
	return checked_bytes(rows * columns, sizeof(std::complex<double>),
	                     field_ordinal);
}

struct Interval final {
	double lower{};
	double upper{};
};

class ProofArithmetic final {
 public:
	[[nodiscard]] auto valid() const noexcept -> bool { return valid_; }
	void invalidate() noexcept { valid_ = false; }

	[[nodiscard]] auto add_upward(double left, double right) -> double {
		return take(add_up(left, right));
	}

	[[nodiscard]] auto add_downward(double left, double right) -> double {
		return take(add_down(left, right));
	}

	[[nodiscard]] auto subtract_upward(double left, double right) -> double {
		return take(sub_up(left, right));
	}

	[[nodiscard]] auto subtract_downward(double left, double right) -> double {
		return take(sub_down(left, right));
	}

	[[nodiscard]] auto multiply_upward(double left, double right) -> double {
		return take(mul_up(left, right));
	}

	[[nodiscard]] auto multiply_downward(double left, double right) -> double {
		return take(mul_down(left, right));
	}

	[[nodiscard]] auto square_upward(double value) -> double {
		return take(square_up(value));
	}

	[[nodiscard]] auto square_downward(double value) -> double {
		return take(square_down(value));
	}

	[[nodiscard]] auto root_upward(double value) -> double {
		return take(sqrt_up(value));
	}

	[[nodiscard]] auto root_upward(double value, testing::DirectedSqrtWork& work)
			-> double {
		return take(testing::sqrt_up_with_work(value, work));
	}

	[[nodiscard]] auto root_downward(double value) -> double {
		return take(sqrt_down(value));
	}

	[[nodiscard]] auto accumulation(std::size_t operations,
	                                double magnitude_bound) -> double {
		return take(accumulation_up(operations, magnitude_bound));
	}

 private:
	[[nodiscard]] auto take(NumericBound result) noexcept -> double {
		if (!result) {
			valid_ = false;
			return 0.0;
		}
		return *result;
	}

	bool valid_{true};
};

auto interval_add(ProofArithmetic& proof, Interval left, Interval right)
		-> Interval {
	return {.lower = proof.add_downward(left.lower, right.lower),
	        .upper = proof.add_upward(left.upper, right.upper)};
}

auto interval_subtract(ProofArithmetic& proof, Interval left, Interval right)
		-> Interval {
	return {.lower = proof.subtract_downward(left.lower, right.upper),
	        .upper = proof.subtract_upward(left.upper, right.lower)};
}

auto interval_multiply(ProofArithmetic& proof, double left, double right)
		-> Interval {
	auto const lower = proof.multiply_downward(left, right);
	auto const upper = proof.multiply_upward(left, right);
	return {.lower = std::min(lower, upper), .upper = std::max(lower, upper)};
}

struct ComplexInterval final {
	Interval real{};
	Interval imaginary{};
};

auto complex_dot_term(ProofArithmetic& proof,
                      std::complex<double> conjugated,
                      std::complex<double> ordinary) -> ComplexInterval {
	auto const real = interval_add(
			proof, interval_multiply(proof, conjugated.real(), ordinary.real()),
			interval_multiply(proof, conjugated.imag(), ordinary.imag()));
	auto const imaginary = interval_subtract(
			proof, interval_multiply(proof, conjugated.real(), ordinary.imag()),
			interval_multiply(proof, conjugated.imag(), ordinary.real()));
	return {.real = real, .imaginary = imaginary};
}

auto complex_add(ProofArithmetic& proof,
                 ComplexInterval left,
                 ComplexInterval right) -> ComplexInterval {
	return {.real = interval_add(proof, left.real, right.real),
	        .imaginary = interval_add(proof, left.imaginary, right.imaginary)};
}

auto complex_subtract(ProofArithmetic& proof,
                      ComplexInterval left,
                      std::complex<double> right) -> ComplexInterval {
	auto result = ComplexInterval{
			.real = interval_subtract(proof, left.real,
	                              Interval{right.real(), right.real()}),
			.imaginary = interval_subtract(proof, left.imaginary,
	                                   Interval{right.imag(), right.imag()})};
	auto const magnitude =
			std::max({std::abs(left.real.lower), std::abs(left.real.upper),
	              std::abs(left.imaginary.lower), std::abs(left.imaginary.upper),
	              std::abs(right.real()), std::abs(right.imag())});
	auto const envelope = proof.accumulation(1U, magnitude);
	result.real.lower = proof.subtract_downward(result.real.lower, envelope);
	result.real.upper = proof.add_upward(result.real.upper, envelope);
	result.imaginary.lower =
			proof.subtract_downward(result.imaginary.lower, envelope);
	result.imaginary.upper = proof.add_upward(result.imaginary.upper, envelope);
	return result;
}

auto magnitude_upper(ProofArithmetic& proof, ComplexInterval value) -> double {
	auto const maximum_real =
			std::max(std::abs(value.real.lower), std::abs(value.real.upper));
	auto const maximum_imaginary = std::max(std::abs(value.imaginary.lower),
	                                        std::abs(value.imaginary.upper));
	auto const sum = proof.add_upward(proof.square_upward(maximum_real),
	                                  proof.square_upward(maximum_imaginary));
	return proof.root_upward(sum);
}

auto source_magnitude_bounds(ProofArithmetic& proof, std::complex<double> value)
		-> Interval {
	auto const lower_sum = proof.add_downward(
			proof.square_downward(value.real()), proof.square_downward(value.imag()));
	auto const upper_sum = proof.add_upward(proof.square_upward(value.real()),
	                                        proof.square_upward(value.imag()));
	return {.lower = proof.root_downward(std::max(0.0, lower_sum)),
	        .upper = proof.root_upward(upper_sum)};
}

enum class ProductKind : std::uint8_t {
	source_adjoint_times_source,
	source_times_source_adjoint,
};

auto product_entry(ProofArithmetic& proof,
                   Eigen::MatrixXcd const& value,
                   ProductKind kind,
                   Eigen::Index row,
                   Eigen::Index column) -> ComplexInterval {
	auto sum = ComplexInterval{};
	auto magnitude_sum = 0.0;
	auto const source_adjoint_times_source =
			kind == ProductKind::source_adjoint_times_source;
	auto const inner = source_adjoint_times_source ? value.rows() : value.cols();
	for (Eigen::Index index = 0; index < inner; ++index) {
		auto const conjugated =
				source_adjoint_times_source ? value(index, row) : value(column, index);
		auto const ordinary =
				source_adjoint_times_source ? value(index, column) : value(row, index);
		auto const left_magnitude = source_magnitude_bounds(proof, conjugated);
		auto const right_magnitude = source_magnitude_bounds(proof, ordinary);
		magnitude_sum = proof.add_upward(
				magnitude_sum,
				proof.multiply_upward(left_magnitude.upper, right_magnitude.upper));
		sum =
				complex_add(proof, sum, complex_dot_term(proof, conjugated, ordinary));
	}
	if (inner < 0 || static_cast<std::size_t>(inner) >
	                     std::numeric_limits<std::size_t>::max() / 8U) {
		proof.invalidate();
		return {};
	}
	auto const envelope =
			proof.accumulation(8U * static_cast<std::size_t>(inner), magnitude_sum);
	sum.real.lower = proof.subtract_downward(sum.real.lower, envelope);
	sum.real.upper = proof.add_upward(sum.real.upper, envelope);
	sum.imaginary.lower = proof.subtract_downward(sum.imaginary.lower, envelope);
	sum.imaginary.upper = proof.add_upward(sum.imaginary.upper, envelope);
	return sum;
}

struct MatrixBound final {
	double operator_norm{};
	double max_entry{};
};

template <class Entry>
auto matrix_bound(ProofArithmetic& proof,
                  Eigen::Index rows,
                  Eigen::Index columns,
                  Entry entry) -> MatrixBound {
	auto row_sums = std::vector<double>(static_cast<std::size_t>(rows), 0.0);
	auto column_sums =
			std::vector<double>(static_cast<std::size_t>(columns), 0.0);
	auto maximum_entry = 0.0;
	for (Eigen::Index row = 0; row < rows; ++row) {
		for (Eigen::Index column = 0; column < columns; ++column) {
			auto const absolute = magnitude_upper(proof, entry(row, column));
			maximum_entry = std::max(maximum_entry, absolute);
			auto const row_index = static_cast<std::size_t>(row);
			auto const column_index = static_cast<std::size_t>(column);
			row_sums[row_index] = proof.add_upward(row_sums[row_index], absolute);
			column_sums[column_index] =
					proof.add_upward(column_sums[column_index], absolute);
		}
	}
	auto const maximum_row = *std::ranges::max_element(row_sums, std::less<>{});
	auto const maximum_column =
			*std::ranges::max_element(column_sums, std::less<>{});
	auto const norm =
			proof.root_upward(proof.multiply_upward(maximum_row, maximum_column));
	return {.operator_norm = norm, .max_entry = maximum_entry};
}

struct SourceBounds final {
	double max_entry{};
	double max_row_norm{};
	double max_column_norm{};
};

auto source_bounds(ProofArithmetic& proof, Eigen::MatrixXcd const& value)
		-> SourceBounds {
	auto row_squares =
			std::vector<double>(static_cast<std::size_t>(value.rows()), 0.0);
	auto column_squares =
			std::vector<double>(static_cast<std::size_t>(value.cols()), 0.0);
	auto maximum_entry = 0.0;
	for (Eigen::Index row = 0; row < value.rows(); ++row) {
		for (Eigen::Index column = 0; column < value.cols(); ++column) {
			auto const magnitude = source_magnitude_bounds(proof, value(row, column));
			maximum_entry = std::max(maximum_entry, magnitude.upper);
			auto const squared = proof.square_upward(magnitude.upper);
			auto const row_index = static_cast<std::size_t>(row);
			auto const column_index = static_cast<std::size_t>(column);
			row_squares[row_index] =
					proof.add_upward(row_squares[row_index], squared);
			column_squares[column_index] =
					proof.add_upward(column_squares[column_index], squared);
		}
	}
	auto const maximum_row_squared =
			*std::ranges::max_element(row_squares, std::less<>{});
	auto const maximum_column_squared =
			*std::ranges::max_element(column_squares, std::less<>{});
	return {.max_entry = maximum_entry,
	        .max_row_norm = proof.root_upward(maximum_row_squared),
	        .max_column_norm = proof.root_upward(maximum_column_squared)};
}

struct CertifiedUnitarySourceBounds final {
	double max_row_norm{};
	double max_column_norm{};
	double max_column_squared{};
};

auto certified_unitary_source_bounds(ProofArithmetic& proof,
                                     Eigen::MatrixXcd const& value,
                                     testing::UnitaryProofWork* work)
		-> CertifiedUnitarySourceBounds {
	auto row_squares =
			std::vector<double>(static_cast<std::size_t>(value.rows()), 0.0);
	auto column_squares =
			std::vector<double>(static_cast<std::size_t>(value.cols()), 0.0);
	for (Eigen::Index row = 0; row < value.rows(); ++row) {
		for (Eigen::Index column = 0; column < value.cols(); ++column) {
			auto const entry = value(row, column);
			auto const squared = proof.add_upward(proof.square_upward(entry.real()),
			                                      proof.square_upward(entry.imag()));
			auto const row_index = static_cast<std::size_t>(row);
			auto const column_index = static_cast<std::size_t>(column);
			row_squares[row_index] =
					proof.add_upward(row_squares[row_index], squared);
			column_squares[column_index] =
					proof.add_upward(column_squares[column_index], squared);
			if (work != nullptr) {
				++work->source_squared_terms;
			}
		}
	}

	auto const maximum_row_squared =
			*std::ranges::max_element(row_squares, std::less<>{});
	auto const maximum_column_squared =
			*std::ranges::max_element(column_squares, std::less<>{});
	auto sqrt_work = testing::DirectedSqrtWork{};
	auto const maximum_row = proof.root_upward(maximum_row_squared, sqrt_work);
	auto const maximum_column =
			proof.root_upward(maximum_column_squared, sqrt_work);
	if (work != nullptr) {
		work->source_norm_roots += sqrt_work.calls;
		work->sqrt_binary_search_fallbacks += sqrt_work.binary_search_fallbacks;
	}
	return {
			.max_row_norm = maximum_row,
			.max_column_norm = maximum_column,
			.max_column_squared = maximum_column_squared,
	};
}

struct ScalarGramCenter final {
	double real{};
	double imaginary{};
};

auto scalar_gram_center(ProofArithmetic& proof,
                        Eigen::MatrixXcd const& value,
                        Eigen::Index row,
                        Eigen::Index column,
                        testing::UnitaryProofWork* work) -> ScalarGramCenter {
	auto real_sum = 0.0;
	auto imaginary_sum = 0.0;
	for (Eigen::Index inner = 0; inner < value.rows(); ++inner) {
		auto const left = value(inner, row);
		auto const right = value(inner, column);
		auto const ar = left.real();
		auto const ai = left.imag();
		auto const br = right.real();
		auto const bi = right.imag();

		auto const real_left = ar * br;
		auto const real_right = ai * bi;
		auto const real_term = real_left + real_right;
		real_sum = real_sum + real_term;

		auto const imaginary_left = ar * bi;
		auto const imaginary_right = ai * br;
		auto const imaginary_term = imaginary_left - imaginary_right;
		imaginary_sum = imaginary_sum + imaginary_term;

		if (work != nullptr) {
			++work->scalar_dot_terms;
		}
	}
	if (!std::isfinite(real_sum) || !std::isfinite(imaginary_sum)) {
		proof.invalidate();
		return {};
	}
	return {.real = real_sum, .imaginary = imaginary_sum};
}

auto interval_maximum_absolute(Interval value) noexcept -> double {
	return std::max(std::abs(value.lower), std::abs(value.upper));
}

auto certified_unitary_gram_bound(ProofArithmetic& proof,
                                  Eigen::MatrixXcd const& value,
                                  CertifiedUnitarySourceBounds const& source,
                                  testing::UnitaryProofWork* work) -> double {
	auto const dimension = static_cast<std::size_t>(value.rows());
	if (dimension > std::numeric_limits<std::size_t>::max() / 8U) {
		proof.invalidate();
		return 0.0;
	}
	auto const dot_operations = 8U * dimension;
	auto const tau =
			proof.accumulation(dot_operations, source.max_column_squared);
	auto row_sums = std::vector<double>(dimension, 0.0);
	if (work != nullptr) {
		++work->gram_centers;
	}

	for (std::size_t row = 0; row < dimension; ++row) {
		for (std::size_t column = row; column < dimension; ++column) {
			auto const center =
					scalar_gram_center(proof, value, static_cast<Eigen::Index>(row),
			                       static_cast<Eigen::Index>(column), work);
			auto real = Interval{
					.lower = proof.subtract_downward(center.real, tau),
					.upper = proof.add_upward(center.real, tau),
			};
			auto const imaginary = Interval{
					.lower = proof.subtract_downward(center.imaginary, tau),
					.upper = proof.add_upward(center.imaginary, tau),
			};
			if (row == column) {
				real = interval_subtract(proof, real, Interval{1.0, 1.0});
			}

			auto const absolute =
					proof.add_upward(interval_maximum_absolute(real),
			                     interval_maximum_absolute(imaginary));
			row_sums[row] = proof.add_upward(row_sums[row], absolute);
			if (column != row) {
				row_sums[column] = proof.add_upward(row_sums[column], absolute);
			}
			if (work != nullptr) {
				++work->gram_cells;
			}
		}
	}
	return *std::ranges::max_element(row_sums, std::less<>{});
}

auto gram_bound(ProofArithmetic& proof,
                Eigen::MatrixXcd const& value,
                ProductKind kind) -> MatrixBound {
	auto const dimension = kind == ProductKind::source_adjoint_times_source
	                           ? value.cols()
	                           : value.rows();
	return matrix_bound(
			proof, dimension, dimension, [&](Eigen::Index row, Eigen::Index column) {
				auto product = product_entry(proof, value, kind, row, column);
				auto const identity = row == column ? std::complex<double>{1.0, 0.0}
		                                        : std::complex<double>{};
				return complex_subtract(proof, product, identity);
			});
}

auto unitary_numerics(Eigen::MatrixXcd const& value,
                      testing::UnitaryProofWork* work = nullptr)
		-> std::expected<UnitaryNumerics, BuildError> {
	auto proof = ProofArithmetic{};
	auto const source = certified_unitary_source_bounds(proof, value, work);
	// The square factory has already validated the shape. U^dagger U - I is
	// Hermitian, so an upper-triangle absolute envelope is symmetric. Moreover,
	// U^dagger U - I and U U^dagger - I have the same singular-spectrum defect;
	// the single Gram bound therefore certifies both QuEST orientations.
	auto const gram = certified_unitary_gram_bound(proof, value, source, work);
	if (!proof.valid()) {
		return std::unexpected{
				error(BuildErrorCode::nonunitary_matrix, value.rows())};
	}
	return UnitaryNumerics{
			.dimension = static_cast<std::size_t>(value.rows()),
			.left_gram_error_bound = gram,
			.right_gram_error_bound = gram,
			.max_row_norm_bound = source.max_row_norm,
			.max_column_norm_bound = source.max_column_norm,
	};
}

auto isometry_numerics(Eigen::MatrixXcd const& value)
		-> std::expected<IsometryNumerics, BuildError> {
	auto proof = ProofArithmetic{};
	auto const gram =
			gram_bound(proof, value, ProductKind::source_adjoint_times_source);
	auto const source = source_bounds(proof, value);
	if (!proof.valid()) {
		return std::unexpected{
				error(BuildErrorCode::invalid_isometry, value.rows(), value.cols())};
	}
	return IsometryNumerics{
			.rows = static_cast<std::size_t>(value.rows()),
			.columns = static_cast<std::size_t>(value.cols()),
			.gram_operator_norm_bound = gram.operator_norm,
			.max_row_norm_bound = source.max_row_norm,
	};
}

auto diagonal_numerics(Eigen::VectorXcd const& value)
		-> std::expected<DiagonalNumerics, BuildError> {
	auto proof = ProofArithmetic{};
	auto maximum_error = 0.0;
	for (Eigen::Index index = 0; index < value.size(); ++index) {
		auto const magnitude = source_magnitude_bounds(proof, value(index));
		if (!proof.valid()) {
			return std::unexpected{error(BuildErrorCode::nonunitary_matrix, index)};
		}
		auto const lower_error =
				std::abs(proof.subtract_downward(magnitude.lower, 1.0));
		auto const upper_error =
				std::abs(proof.subtract_upward(magnitude.upper, 1.0));
		maximum_error = std::max({maximum_error, lower_error, upper_error});
	}
	if (!proof.valid()) {
		return std::unexpected{error(BuildErrorCode::nonunitary_matrix)};
	}
	return DiagonalNumerics{
			.dimension = static_cast<std::size_t>(value.size()),
			.max_modulus_error_bound = maximum_error,
	};
}

auto projector_numerics(Eigen::MatrixXcd const& value)
		-> std::expected<ProjectorNumerics, BuildError> {
	auto proof = ProofArithmetic{};
	auto const source = source_bounds(proof, value);
	auto const antihermitian = matrix_bound(
			proof, value.rows(), value.cols(),
			[&](Eigen::Index row, Eigen::Index column) {
				auto const left = ComplexInterval{
						.real = {value(row, column).real(), value(row, column).real()},
						.imaginary = {value(row, column).imag(), value(row, column).imag()},
				};
				auto const adjoint =
						std::conj(static_cast<std::complex<double>>(value(column, row)));
				return complex_subtract(proof, left, adjoint);
			});
	auto const left =
			matrix_bound(proof, value.rows(), value.cols(),
	                 [&](Eigen::Index row, Eigen::Index column) {
										 return complex_subtract(
												 proof,
												 product_entry(proof, value,
		                                   ProductKind::source_times_source_adjoint,
		                                   row, column),
												 value(row, column));
									 });
	auto const right = matrix_bound(
			proof, value.rows(), value.cols(),
			[&](Eigen::Index row, Eigen::Index column) {
				return complex_subtract(
						proof,
						product_entry(proof, value,
		                      ProductKind::source_adjoint_times_source, row,
		                      column),
						std::conj(static_cast<std::complex<double>>(value(column, row))));
			});
	if (!proof.valid()) {
		return std::unexpected{
				error(BuildErrorCode::invalid_projector, 1, value.rows())};
	}
	return ProjectorNumerics{
			.dimension = static_cast<std::size_t>(value.rows()),
			.antihermitian_error_bound = antihermitian.operator_norm,
			.left_idempotence_error_bound = left.operator_norm,
			.right_idempotence_error_bound = right.operator_norm,
			.max_entry_bound = source.max_entry,
			.max_row_norm_bound = source.max_row_norm,
			.max_column_norm_bound = source.max_column_norm,
	};
}

auto within_relative(double residual,
                     double reference,
                     ValidationTolerance tolerance) -> bool {
	if (!std::isfinite(residual) || !std::isfinite(reference)) {
		return false;
	}
	auto const bound = tolerance.relative * std::max(1.0, reference);
	return std::isfinite(bound) && residual <= bound;
}

auto admitted_environment(testing::NumericEnvironmentCapture capture)
		-> std::expected<NumericEnvironmentFingerprint, BuildError> {
	auto const environment = capture();
	if (!environment) {
		return std::unexpected{
				error(BuildErrorCode::unsupported_numeric_environment)};
	}
	return *environment;
}

}  // namespace

UnitaryPayload::UnitaryPayload(
		std::shared_ptr<detail::PayloadContent<Eigen::MatrixXcd> const> content,
		FingerprintStorage fingerprint,
		NumericsStorage numerics)
		: content_(std::move(content)),
			fingerprint_(fingerprint),
			numerics_(numerics) {}

auto UnitaryPayload::value() const noexcept -> Eigen::MatrixXcd const& {
	return content_->value();
}

auto UnitaryPayload::bytes() const noexcept -> std::size_t {
	return content_->bytes();
}

IsometryPayload::IsometryPayload(
		std::shared_ptr<detail::PayloadContent<Eigen::MatrixXcd> const> content,
		FingerprintStorage fingerprint,
		NumericsStorage numerics)
		: content_(std::move(content)),
			fingerprint_(fingerprint),
			numerics_(numerics) {}

auto IsometryPayload::value() const noexcept -> Eigen::MatrixXcd const& {
	return content_->value();
}

auto IsometryPayload::bytes() const noexcept -> std::size_t {
	return content_->bytes();
}

DiagonalPayload::DiagonalPayload(
		std::shared_ptr<detail::PayloadContent<Eigen::VectorXcd> const> content,
		FingerprintStorage fingerprint,
		NumericsStorage numerics)
		: content_(std::move(content)),
			fingerprint_(fingerprint),
			numerics_(numerics) {}

auto DiagonalPayload::value() const noexcept -> Eigen::VectorXcd const& {
	return content_->value();
}

auto DiagonalPayload::bytes() const noexcept -> std::size_t {
	return content_->bytes();
}

PauliPayload::PauliPayload(
		std::shared_ptr<detail::PayloadContent<std::string> const> content)
		: content_(std::move(content)) {}

auto PauliPayload::value() const noexcept -> std::string const& {
	return content_->value();
}

auto PauliPayload::bytes() const noexcept -> std::size_t {
	return content_->bytes();
}

DenseProjectorPayload::DenseProjectorPayload(
		std::shared_ptr<detail::PayloadContent<Eigen::MatrixXcd> const> content,
		FingerprintStorage fingerprint,
		NumericsStorage numerics)
		: content_(std::move(content)),
			fingerprint_(fingerprint),
			numerics_(numerics) {}

auto DenseProjectorPayload::value() const noexcept -> Eigen::MatrixXcd const& {
	return content_->value();
}

auto DenseProjectorPayload::bytes() const noexcept -> std::size_t {
	return content_->bytes();
}

auto PayloadNumericsAccess::fingerprint(UnitaryPayload const& payload) noexcept
		-> NumericEnvironmentFingerprint {
	return {payload.fingerprint_.proof_model_version,
	        payload.fingerprint_.rounding_mode,
	        payload.fingerprint_.gradual_underflow,
	        payload.fingerprint_.relevant_fp_control_bits};
}

auto PayloadNumericsAccess::fingerprint(IsometryPayload const& payload) noexcept
		-> NumericEnvironmentFingerprint {
	return {payload.fingerprint_.proof_model_version,
	        payload.fingerprint_.rounding_mode,
	        payload.fingerprint_.gradual_underflow,
	        payload.fingerprint_.relevant_fp_control_bits};
}

auto PayloadNumericsAccess::fingerprint(DiagonalPayload const& payload) noexcept
		-> NumericEnvironmentFingerprint {
	return {payload.fingerprint_.proof_model_version,
	        payload.fingerprint_.rounding_mode,
	        payload.fingerprint_.gradual_underflow,
	        payload.fingerprint_.relevant_fp_control_bits};
}

auto PayloadNumericsAccess::fingerprint(
		DenseProjectorPayload const& payload) noexcept
		-> NumericEnvironmentFingerprint {
	return {payload.fingerprint_.proof_model_version,
	        payload.fingerprint_.rounding_mode,
	        payload.fingerprint_.gradual_underflow,
	        payload.fingerprint_.relevant_fp_control_bits};
}

auto PayloadNumericsAccess::numerics(UnitaryPayload const& payload) noexcept
		-> UnitaryNumerics {
	return {payload.numerics_.dimension, payload.numerics_.left_gram_error_bound,
	        payload.numerics_.right_gram_error_bound,
	        payload.numerics_.max_row_norm_bound,
	        payload.numerics_.max_column_norm_bound};
}

auto PayloadNumericsAccess::numerics(IsometryPayload const& payload) noexcept
		-> IsometryNumerics {
	return {payload.numerics_.rows, payload.numerics_.columns,
	        payload.numerics_.gram_operator_norm_bound,
	        payload.numerics_.max_row_norm_bound};
}

auto PayloadNumericsAccess::numerics(DiagonalPayload const& payload) noexcept
		-> DiagonalNumerics {
	return {payload.numerics_.dimension,
	        payload.numerics_.max_modulus_error_bound};
}

auto PayloadNumericsAccess::numerics(
		DenseProjectorPayload const& payload) noexcept -> ProjectorNumerics {
	return {payload.numerics_.dimension,
	        payload.numerics_.antihermitian_error_bound,
	        payload.numerics_.left_idempotence_error_bound,
	        payload.numerics_.right_idempotence_error_bound,
	        payload.numerics_.max_entry_bound,
	        payload.numerics_.max_row_norm_bound,
	        payload.numerics_.max_column_norm_bound};
}

namespace testing {

namespace {

auto make_unitary_with_capture_impl(Eigen::MatrixXcd value,
                                    ValidationTolerance tolerance,
                                    NumericEnvironmentCapture capture,
                                    UnitaryProofWork* work)
		-> std::expected<UnitaryHandle, BuildError> {
	auto const environment = admitted_environment(capture);
	if (!environment) {
		return std::unexpected{environment.error()};
	}
	if (auto const result = valid_tolerance(tolerance); !result) {
		return std::unexpected{result.error()};
	}
	if (!valid_matrix_dimension(value.rows(), value.cols())) {
		return std::unexpected{error(BuildErrorCode::invalid_matrix_dimension,
		                             value.rows(), value.cols())};
	}
	if (auto const [row, column] = first_nonfinite(value); row >= 0) {
		return std::unexpected{error(BuildErrorCode::invalid_payload, row, column)};
	}
	{
		auto const identity =
				Eigen::MatrixXcd::Identity(value.rows(), value.cols());
		auto const gram = (value.adjoint() * value).eval();
		if (!within_relative((gram - identity).norm(), identity.norm(),
		                     tolerance)) {
			return std::unexpected{
					error(BuildErrorCode::nonunitary_matrix, value.rows())};
		}
	}
	auto const numerics = unitary_numerics(value, work);
	if (!numerics) {
		return std::unexpected{numerics.error()};
	}
	auto const bytes = matrix_bytes(value, 0);
	if (!bytes) {
		return std::unexpected{bytes.error()};
	}
	return PayloadFactoryAccess::unitary(std::move(value), *bytes, *environment,
	                                     *numerics);
}

}  // namespace

auto make_unitary_with_capture(Eigen::MatrixXcd value,
                               ValidationTolerance tolerance,
                               NumericEnvironmentCapture capture)
		-> std::expected<UnitaryHandle, BuildError> {
	return make_unitary_with_capture_impl(std::move(value), tolerance, capture,
	                                      nullptr);
}

auto make_unitary_with_capture_and_work(Eigen::MatrixXcd value,
                                        ValidationTolerance tolerance,
                                        NumericEnvironmentCapture capture,
                                        UnitaryProofWork& work)
		-> std::expected<UnitaryHandle, BuildError> {
	return make_unitary_with_capture_impl(std::move(value), tolerance, capture,
	                                      &work);
}

auto make_isometry_with_capture(Eigen::MatrixXcd value,
                                ValidationTolerance tolerance,
                                NumericEnvironmentCapture capture)
		-> std::expected<IsometryHandle, BuildError> {
	auto const environment = admitted_environment(capture);
	if (!environment) {
		return std::unexpected{environment.error()};
	}
	if (auto const result = valid_tolerance(tolerance); !result) {
		return std::unexpected{result.error()};
	}
	if (!valid_isometry_dimension(value.rows(), value.cols())) {
		return std::unexpected{error(BuildErrorCode::invalid_matrix_dimension,
		                             value.rows(), value.cols())};
	}
	if (auto const [row, column] = first_nonfinite(value); row >= 0) {
		return std::unexpected{error(BuildErrorCode::invalid_payload, row, column)};
	}
	auto const identity = Eigen::MatrixXcd::Identity(value.cols(), value.cols());
	auto const gram = (value.adjoint() * value).eval();
	if (!within_relative((gram - identity).norm(), identity.norm(), tolerance)) {
		return std::unexpected{
				error(BuildErrorCode::invalid_isometry, value.rows(), value.cols())};
	}
	auto const numerics = isometry_numerics(value);
	if (!numerics) {
		return std::unexpected{numerics.error()};
	}
	auto const bytes = matrix_bytes(value, 1);
	if (!bytes) {
		return std::unexpected{bytes.error()};
	}
	return PayloadFactoryAccess::isometry(std::move(value), *bytes, *environment,
	                                      *numerics);
}

auto make_diagonal_with_capture(Eigen::VectorXcd value,
                                ValidationTolerance tolerance,
                                NumericEnvironmentCapture capture)
		-> std::expected<DiagonalHandle, BuildError> {
	auto const environment = admitted_environment(capture);
	if (!environment) {
		return std::unexpected{environment.error()};
	}
	if (auto const result = valid_tolerance(tolerance); !result) {
		return std::unexpected{result.error()};
	}
	if (value.size() <= 0 ||
	    !std::has_single_bit(static_cast<std::size_t>(value.size()))) {
		return std::unexpected{
				error(BuildErrorCode::invalid_matrix_dimension, value.size())};
	}
	if (auto const index = first_nonfinite(value); index >= 0) {
		return std::unexpected{error(BuildErrorCode::invalid_payload, index)};
	}
	for (Eigen::Index index = 0; index < value.size(); ++index) {
		auto const magnitude = std::abs(value(index));
		if (!within_relative(std::abs(magnitude - 1.0), magnitude, tolerance)) {
			return std::unexpected{error(BuildErrorCode::nonunitary_matrix, index)};
		}
	}
	auto const numerics = diagonal_numerics(value);
	if (!numerics) {
		return std::unexpected{numerics.error()};
	}
	auto const bytes = checked_bytes(static_cast<std::size_t>(value.size()),
	                                 sizeof(std::complex<double>), 2);
	if (!bytes) {
		return std::unexpected{bytes.error()};
	}
	return PayloadFactoryAccess::diagonal(std::move(value), *bytes, *environment,
	                                      *numerics);
}

auto make_dense_projector_with_capture(Eigen::MatrixXcd value,
                                       ValidationTolerance tolerance,
                                       NumericEnvironmentCapture capture)
		-> std::expected<DenseProjectorHandle, BuildError> {
	auto const environment = admitted_environment(capture);
	if (!environment) {
		return std::unexpected{environment.error()};
	}
	if (auto const result = valid_tolerance(tolerance); !result) {
		return std::unexpected{result.error()};
	}
	if (!valid_matrix_dimension(value.rows(), value.cols())) {
		return std::unexpected{error(BuildErrorCode::invalid_matrix_dimension,
		                             value.rows(), value.cols())};
	}
	if (auto const [row, column] = first_nonfinite(value); row >= 0) {
		return std::unexpected{
				error(BuildErrorCode::invalid_projector, 0, row, column)};
	}
	if (!within_relative((value - value.adjoint()).norm(), value.norm(),
	                     tolerance)) {
		return std::unexpected{
				error(BuildErrorCode::invalid_projector, 1, value.rows())};
	}
	auto const squared = (value * value).eval();
	if (!within_relative((squared - value).norm(), value.norm(), tolerance)) {
		return std::unexpected{
				error(BuildErrorCode::invalid_projector, 2, value.rows())};
	}
	auto const numerics = projector_numerics(value);
	if (!numerics) {
		return std::unexpected{numerics.error()};
	}
	auto const bytes = matrix_bytes(value, 4);
	if (!bytes) {
		return std::unexpected{bytes.error()};
	}
	return PayloadFactoryAccess::projector(std::move(value), *bytes, *environment,
	                                       *numerics);
}

}  // namespace testing

auto make_unitary(Eigen::MatrixXcd value, ValidationTolerance tolerance)
		-> std::expected<UnitaryHandle, BuildError> {
	return testing::make_unitary_with_capture(std::move(value), tolerance,
	                                          &capture_numeric_environment);
}

auto make_isometry(Eigen::MatrixXcd value, ValidationTolerance tolerance)
		-> std::expected<IsometryHandle, BuildError> {
	return testing::make_isometry_with_capture(std::move(value), tolerance,
	                                           &capture_numeric_environment);
}

auto make_diagonal(Eigen::VectorXcd value, ValidationTolerance tolerance)
		-> std::expected<DiagonalHandle, BuildError> {
	return testing::make_diagonal_with_capture(std::move(value), tolerance,
	                                           &capture_numeric_environment);
}

auto make_pauli_word(std::string value)
		-> std::expected<PauliHandle, BuildError> {
	if (value.empty()) {
		return std::unexpected{error(BuildErrorCode::invalid_pauli_word)};
	}
	for (std::size_t index = 0; index < value.size(); ++index) {
		auto const symbol = value[index];
		if (symbol != 'I' && symbol != 'X' && symbol != 'Y' && symbol != 'Z') {
			return std::unexpected{
					error(BuildErrorCode::invalid_pauli_word, context_value(index),
			          static_cast<std::int64_t>(static_cast<unsigned char>(symbol)))};
		}
	}
	auto const bytes = checked_bytes(value.size(), sizeof(char), 3);
	if (!bytes) {
		return std::unexpected{bytes.error()};
	}
	auto content = detail::make_payload_content(detail::ContentKind::pauli,
	                                            std::move(value), *bytes);
	return PauliHandle{new PauliPayload{std::move(content)}};
}

auto make_dense_projector(Eigen::MatrixXcd value, ValidationTolerance tolerance)
		-> std::expected<DenseProjectorHandle, BuildError> {
	return testing::make_dense_projector_with_capture(
			std::move(value), tolerance, &capture_numeric_environment);
}

auto make_projector(CoordinateProjector projector)
		-> std::expected<ProjectorHandle, BuildError> {
	if (projector.dimension == 0U || !std::has_single_bit(projector.dimension)) {
		return std::unexpected{error(BuildErrorCode::invalid_matrix_dimension,
		                             context_value(projector.dimension))};
	}
	auto seen = std::unordered_set<std::size_t>{};
	seen.reserve(projector.basis_indices.size());
	for (std::size_t position = 0; position < projector.basis_indices.size();
	     ++position) {
		auto const index = projector.basis_indices[position];
		if (index >= projector.dimension) {
			return std::unexpected{
					error(BuildErrorCode::invalid_projector, 3, context_value(position))};
		}
		if (!seen.insert(index).second) {
			return std::unexpected{
					error(BuildErrorCode::invalid_projector, 4, context_value(position))};
		}
	}
	std::ranges::sort(projector.basis_indices);
	return PayloadFactoryAccess::projector_handle(std::move(projector));
}

auto make_projector(IsometryProjector projector)
		-> std::expected<ProjectorHandle, BuildError> {
	if (!projector.isometry) {
		return std::unexpected{error(BuildErrorCode::invalid_projector, 5)};
	}
	return PayloadFactoryAccess::projector_handle(std::move(projector));
}

auto make_projector(DenseProjector projector)
		-> std::expected<ProjectorHandle, BuildError> {
	if (!projector.projector) {
		return std::unexpected{error(BuildErrorCode::invalid_projector, 5)};
	}
	return PayloadFactoryAccess::projector_handle(std::move(projector));
}

}  // namespace qsvt_tools::circuit
