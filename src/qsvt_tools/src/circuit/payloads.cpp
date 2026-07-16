#include <circuit/payloads.hpp>

#include <algorithm>
#include <bit>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <Eigen/Core>
#include <expected>
#include <limits>
#include <memory>
#include <span>
#include <string>
#include <utility>

namespace qsvt_tools::circuit {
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
	return std::has_single_bit(static_cast<std::size_t>(rows)) &&
	       std::has_single_bit(static_cast<std::size_t>(columns));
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

auto within_relative(double residual,
                     double reference,
                     ValidationTolerance tolerance) -> bool {
	if (!std::isfinite(residual) || !std::isfinite(reference)) {
		return false;
	}
	auto const bound = tolerance.relative * std::max(1.0, reference);
	return std::isfinite(bound) && residual <= bound;
}

}  // namespace

UnitaryPayload::UnitaryPayload(Eigen::MatrixXcd value, std::size_t bytes)
		: value_(std::move(value)), bytes_(bytes) {}

auto UnitaryPayload::value() const noexcept -> Eigen::MatrixXcd const& {
	return value_;
}

auto UnitaryPayload::bytes() const noexcept -> std::size_t {
	return bytes_;
}

IsometryPayload::IsometryPayload(Eigen::MatrixXcd value, std::size_t bytes)
		: value_(std::move(value)), bytes_(bytes) {}

auto IsometryPayload::value() const noexcept -> Eigen::MatrixXcd const& {
	return value_;
}

auto IsometryPayload::bytes() const noexcept -> std::size_t {
	return bytes_;
}

DiagonalPayload::DiagonalPayload(Eigen::VectorXcd value, std::size_t bytes)
		: value_(std::move(value)), bytes_(bytes) {}

auto DiagonalPayload::value() const noexcept -> Eigen::VectorXcd const& {
	return value_;
}

auto DiagonalPayload::bytes() const noexcept -> std::size_t {
	return bytes_;
}

PauliPayload::PauliPayload(std::string value, std::size_t bytes)
		: value_(std::move(value)), bytes_(bytes) {}

auto PauliPayload::value() const noexcept -> std::string const& {
	return value_;
}

auto PauliPayload::bytes() const noexcept -> std::size_t {
	return bytes_;
}

DenseProjectorPayload::DenseProjectorPayload(Eigen::MatrixXcd value,
                                             std::size_t bytes)
		: value_(std::move(value)), bytes_(bytes) {}

auto DenseProjectorPayload::value() const noexcept -> Eigen::MatrixXcd const& {
	return value_;
}

auto DenseProjectorPayload::bytes() const noexcept -> std::size_t {
	return bytes_;
}

auto make_unitary(Eigen::MatrixXcd value, ValidationTolerance tolerance)
		-> std::expected<UnitaryHandle, BuildError> {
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

	auto const identity = Eigen::MatrixXcd::Identity(value.rows(), value.cols());
	auto const gram = (value.adjoint() * value).eval();
	if (!within_relative((gram - identity).norm(), identity.norm(), tolerance)) {
		return std::unexpected{
				error(BuildErrorCode::nonunitary_matrix, value.rows())};
	}
	auto const bytes = matrix_bytes(value, 0);
	if (!bytes) {
		return std::unexpected{bytes.error()};
	}
	return UnitaryHandle{new UnitaryPayload{std::move(value), bytes.value()}};
}

auto make_isometry(Eigen::MatrixXcd value, ValidationTolerance tolerance)
		-> std::expected<IsometryHandle, BuildError> {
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
	auto const bytes = matrix_bytes(value, 1);
	if (!bytes) {
		return std::unexpected{bytes.error()};
	}
	return IsometryHandle{new IsometryPayload{std::move(value), bytes.value()}};
}

auto make_diagonal(Eigen::VectorXcd value, ValidationTolerance tolerance)
		-> std::expected<DiagonalHandle, BuildError> {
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
	auto const bytes = checked_bytes(static_cast<std::size_t>(value.size()),
	                                 sizeof(std::complex<double>), 2);
	if (!bytes) {
		return std::unexpected{bytes.error()};
	}
	return DiagonalHandle{new DiagonalPayload{std::move(value), bytes.value()}};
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
	return PauliHandle{new PauliPayload{std::move(value), bytes.value()}};
}

auto make_dense_projector(Eigen::MatrixXcd value, ValidationTolerance tolerance)
		-> std::expected<DenseProjectorHandle, BuildError> {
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
	auto const bytes = matrix_bytes(value, 4);
	if (!bytes) {
		return std::unexpected{bytes.error()};
	}
	return DenseProjectorHandle{
			new DenseProjectorPayload{std::move(value), bytes.value()}};
}

auto make_projector(CoordinateProjector projector)
		-> std::expected<ProjectorHandle, BuildError> {
	if (projector.dimension == 0U || !std::has_single_bit(projector.dimension)) {
		return std::unexpected{error(BuildErrorCode::invalid_matrix_dimension,
		                             context_value(projector.dimension))};
	}
	for (std::size_t position = 0; position < projector.basis_indices.size();
	     ++position) {
		auto const index = projector.basis_indices[position];
		if (index >= projector.dimension) {
			return std::unexpected{
					error(BuildErrorCode::invalid_projector, 3, context_value(position))};
		}
		auto const preceding = std::span{projector.basis_indices.data(), position};
		if (std::ranges::find(preceding, index) != preceding.end()) {
			return std::unexpected{
					error(BuildErrorCode::invalid_projector, 4, context_value(position))};
		}
	}
	return std::make_shared<Projector const>(std::move(projector));
}

auto make_projector(IsometryProjector projector)
		-> std::expected<ProjectorHandle, BuildError> {
	if (!projector.isometry) {
		return std::unexpected{error(BuildErrorCode::invalid_projector, 5)};
	}
	return std::make_shared<Projector const>(std::move(projector));
}

auto make_projector(DenseProjector projector)
		-> std::expected<ProjectorHandle, BuildError> {
	if (!projector.projector) {
		return std::unexpected{error(BuildErrorCode::invalid_projector, 5)};
	}
	return std::make_shared<Projector const>(std::move(projector));
}

}  // namespace qsvt_tools::circuit
