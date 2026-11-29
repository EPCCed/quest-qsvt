#include <encoding/projected_unitary_encoding.hpp>

#include "projected_encoding_factory_access.hpp"

#include <circuit/expression.hpp>
#include <circuit/freeze.hpp>
#include <encoding/block_encoding.hpp>
#include <gates/gates.hpp>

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
#include <optional>
#include <ranges>
#include <string>
#include <utility>
#include <vector>

namespace qsvt_tools::encoding {
namespace {

auto error(TransformBuildErrorCode code, std::string detail)
		-> TransformBuildError {
	return {.code = code, .cause = std::monostate{}, .detail = std::move(detail)};
}

auto error(TransformBuildErrorCode code,
           circuit::BuildError cause,
           std::string detail) -> TransformBuildError {
	return {.code = code, .cause = cause, .detail = std::move(detail)};
}

auto error(TransformBuildErrorCode code,
           circuit::FreezeError cause,
           std::string detail) -> TransformBuildError {
	return {.code = code, .cause = std::move(cause), .detail = std::move(detail)};
}

auto exact_equal(Eigen::MatrixXcd const& left, Eigen::MatrixXcd const& right)
		-> bool {
	return left.rows() == right.rows() && left.cols() == right.cols() &&
	       (left.array() == right.array()).all();
}

auto coordinate_projector(Eigen::MatrixXcd const& isometry)
		-> std::optional<circuit::CoordinateProjector> {
	auto indices = std::vector<std::size_t>{};
	indices.reserve(static_cast<std::size_t>(isometry.cols()));
	for (Eigen::Index column = 0; column < isometry.cols(); ++column) {
		Eigen::Index row = 0;
		isometry.col(column).cwiseAbs().maxCoeff(&row);
		if (std::norm(isometry(row, column)) != 1.0) {
			return std::nullopt;
		}
		for (Eigen::Index candidate = 0; candidate < isometry.rows(); ++candidate) {
			if (candidate != row &&
			    isometry(candidate, column) != std::complex<double>{0.0, 0.0}) {
				return std::nullopt;
			}
		}
		indices.push_back(static_cast<std::size_t>(row));
	}
	std::ranges::sort(indices);
	if (std::ranges::adjacent_find(indices) != indices.end()) {
		return std::nullopt;
	}
	return circuit::CoordinateProjector{
			.dimension = static_cast<std::size_t>(isometry.rows()),
			.basis_indices = std::move(indices),
	};
}

auto relative_difference(Eigen::MatrixXcd const& left,
                         Eigen::MatrixXcd const& right) -> double {
	auto const scale = std::max(
			{1.0, left.lpNorm<Eigen::Infinity>(), right.lpNorm<Eigen::Infinity>()});
	return (left - right).lpNorm<Eigen::Infinity>() / scale;
}

auto projected_hermitian(
		block_encoding::BlockEncoding<Eigen::MatrixXcd> const& source,
		double tolerance,
		double observed_oracle_hermiticity_defect) -> bool {
	return source.PiL.cols() == source.PiR.cols() &&
	       observed_oracle_hermiticity_defect <= tolerance &&
	       relative_difference(source.PiL, source.PiR) <= tolerance;
}

auto valid_error(double value) -> bool {
	return std::isfinite(value) && value >= 0.0;
}

auto valid_guarantee(analysis::BlockEncodingGuarantee const& guarantee)
		-> bool {
	auto const& evidence = guarantee.validation;
	return std::isfinite(guarantee.alpha) && guarantee.alpha > 0.0 &&
	       valid_error(guarantee.block_error) &&
	       (!guarantee.full_oracle_error ||
	        valid_error(*guarantee.full_oracle_error)) &&
	       (!evidence.observed_unitarity_defect ||
	        valid_error(*evidence.observed_unitarity_defect)) &&
	       (!evidence.observed_isometry_defect ||
	        valid_error(*evidence.observed_isometry_defect)) &&
	       (!evidence.observed_oracle_hermiticity_defect ||
	        valid_error(*evidence.observed_oracle_hermiticity_defect)) &&
	       (!evidence.hermiticity_tolerance ||
	        valid_error(*evidence.hermiticity_tolerance));
}

auto admitted_relative_guarantee(double alpha)
		-> analysis::BlockEncodingGuarantee {
	return {
			.alpha = alpha,
			.block_error = 0.0,
			.provenance = "exact relative to the admitted logical block",
			.validation =
					{
							.normalization_semantics = true,
							.absolute_block_error_semantics = true,
							.finite_matrices = true,
							.power_of_two_dimensions = true,
							.normalized_isometries = true,
							.encoding_contractive = true,
							.projected_unitary_subspaces = true,
							.finite_certificate_data = true,
							.assumptions =
									{"block_error is zero only relative to the caller-supplied "
	                 "admitted logical block"},
							.provenance = {"projected-unitary encoding admission"},
					},
	};
}

}  // namespace

ProjectedSubspace::ProjectedSubspace(
		std::shared_ptr<LogicalSubspaceLayout const> layout,
		circuit::ProjectorHandle projector) noexcept
		: layout_(std::move(layout)), projector_(std::move(projector)) {}

ProjectedSubspace::ProjectedSubspace(ProjectedSubspace&& other) noexcept
		: layout_(other.layout_), projector_(other.projector_) {}

auto ProjectedSubspace::operator=(ProjectedSubspace&& other) noexcept
		-> ProjectedSubspace& {
	layout_ = other.layout_;
	projector_ = other.projector_;
	return *this;
}

auto ProjectedSubspace::layout() const noexcept
		-> std::shared_ptr<LogicalSubspaceLayout const> const& {
	return layout_;
}

auto ProjectedSubspace::query() const noexcept
		-> std::span<circuit::Qubit const> {
	return layout_->query();
}

auto ProjectedSubspace::isometry() const noexcept
		-> circuit::IsometryHandle const& {
	return layout_->isometry();
}

auto ProjectedSubspace::projector() const noexcept
		-> circuit::ProjectorHandle const& {
	return projector_;
}

ProjectedUnitaryEncodingCircuit::ProjectedUnitaryEncodingCircuit(
		circuit::UnitaryCircuit unitary,
		ProjectedSubspace left,
		ProjectedSubspace right,
		double alpha,
		std::uint32_t num_qubits,
		bool is_projected_hermitian,
		double observed_oracle_hermiticity_defect,
		double hermiticity_tolerance,
		std::shared_ptr<analysis::BlockEncodingGuarantee const>
				source_guarantee) noexcept
		: unitary_(std::move(unitary)),
			left_(std::move(left)),
			right_(std::move(right)),
			alpha_(alpha),
			num_qubits_(num_qubits),
			projected_hermitian_(is_projected_hermitian),
			observed_oracle_hermiticity_defect_(observed_oracle_hermiticity_defect),
			hermiticity_tolerance_(hermiticity_tolerance),
			source_guarantee_(std::move(source_guarantee)) {}

ProjectedUnitaryEncodingCircuit::ProjectedUnitaryEncodingCircuit(
		ProjectedUnitaryEncodingCircuit&& other) noexcept
		: unitary_(other.unitary_),
			left_(other.left_),
			right_(other.right_),
			alpha_(other.alpha_),
			num_qubits_(other.num_qubits_),
			projected_hermitian_(other.projected_hermitian_),
			observed_oracle_hermiticity_defect_(
					other.observed_oracle_hermiticity_defect_),
			hermiticity_tolerance_(other.hermiticity_tolerance_),
			source_guarantee_(other.source_guarantee_) {}

auto ProjectedUnitaryEncodingCircuit::operator=(
		ProjectedUnitaryEncodingCircuit&& other) noexcept
		-> ProjectedUnitaryEncodingCircuit& {
	unitary_ = other.unitary_;
	left_ = other.left_;
	right_ = other.right_;
	alpha_ = other.alpha_;
	num_qubits_ = other.num_qubits_;
	projected_hermitian_ = other.projected_hermitian_;
	observed_oracle_hermiticity_defect_ =
			other.observed_oracle_hermiticity_defect_;
	hermiticity_tolerance_ = other.hermiticity_tolerance_;
	source_guarantee_ = other.source_guarantee_;
	return *this;
}

auto ProjectedUnitaryEncodingCircuit::unitary() const noexcept
		-> circuit::UnitaryCircuit const& {
	return unitary_;
}

auto ProjectedUnitaryEncodingCircuit::left() const noexcept
		-> ProjectedSubspace const& {
	return left_;
}

auto ProjectedUnitaryEncodingCircuit::right() const noexcept
		-> ProjectedSubspace const& {
	return right_;
}

auto ProjectedUnitaryEncodingCircuit::alpha() const noexcept -> double {
	return alpha_;
}

auto ProjectedUnitaryEncodingCircuit::num_qubits() const noexcept
		-> std::uint32_t {
	return num_qubits_;
}

auto ProjectedUnitaryEncodingCircuit::projected_hermitian() const noexcept
		-> bool {
	return projected_hermitian_;
}

auto ProjectedUnitaryEncodingCircuit::observed_oracle_hermiticity_defect()
		const noexcept -> double {
	return observed_oracle_hermiticity_defect_;
}

auto ProjectedUnitaryEncodingCircuit::hermiticity_tolerance() const noexcept
		-> double {
	return hermiticity_tolerance_;
}

auto ProjectedUnitaryEncodingCircuit::source_guarantee() const noexcept
		-> analysis::BlockEncodingGuarantee const& {
	return *source_guarantee_;
}

namespace {

struct BuiltSubspace final {
	ProjectedSubspace value;
	circuit::IsometryHandle isometry;
	circuit::ProjectorHandle projector;
};

auto build_subspace(Eigen::MatrixXcd const& source,
                    std::span<circuit::Qubit const> query,
                    Eigen::Index ambient_dimension,
                    circuit::ValidationTolerance tolerance)
		-> std::expected<BuiltSubspace, TransformBuildError> {
	if (source.rows() != ambient_dimension) {
		return std::unexpected{error(
				TransformBuildErrorCode::invalid_layout,
				"projected isometry row count does not match the oracle dimension")};
	}
	auto isometry = circuit::make_isometry(source, tolerance);
	if (!isometry) {
		return std::unexpected{error(TransformBuildErrorCode::invalid_layout,
		                             isometry.error(),
		                             "projected isometry validation failed")};
	}

	auto projector =
			[&]() -> std::expected<circuit::ProjectorHandle, circuit::BuildError> {
		if (auto coordinate = coordinate_projector(source)) {
			return circuit::make_projector(std::move(*coordinate));
		}
		return circuit::make_projector(circuit::IsometryProjector{*isometry});
	}();
	if (!projector) {
		return std::unexpected{error(TransformBuildErrorCode::invalid_layout,
		                             projector.error(),
		                             "projector descriptor validation failed")};
	}

	auto controls = circuit::Controls::make(std::span<circuit::Control const>{});
	if (!controls) {
		return std::unexpected{error(TransformBuildErrorCode::invalid_layout,
		                             controls.error(),
		                             "empty ancilla-control layout was rejected")};
	}
	auto query_copy = std::vector<circuit::Qubit>{query.begin(), query.end()};
	auto layout = detail::ProjectedEncodingFactoryAccess::layout(
			std::move(*controls), std::move(query_copy), *isometry, *projector);
	return BuiltSubspace{
			.value =
					detail::ProjectedEncodingFactoryAccess::subspace(layout, *projector),
			.isometry = std::move(*isometry),
			.projector = std::move(*projector),
	};
}

}  // namespace

auto from_block_encoding(
		block_encoding::BlockEncoding<Eigen::MatrixXcd> const& source,
		double hermiticity_tolerance)
		-> std::expected<ProjectedUnitaryEncodingCircuit, TransformBuildError> {
	return from_block_encoding(source, admitted_relative_guarantee(source.alpha),
	                           hermiticity_tolerance);
}

auto from_block_encoding(
		block_encoding::BlockEncoding<Eigen::MatrixXcd> const& source,
		analysis::BlockEncodingGuarantee source_guarantee,
		double hermiticity_tolerance)
		-> std::expected<ProjectedUnitaryEncodingCircuit, TransformBuildError> {
	if (!std::isfinite(hermiticity_tolerance) || hermiticity_tolerance < 0.0) {
		return std::unexpected{
				error(TransformBuildErrorCode::invalid_encoding,
		          "hermiticity tolerance must be finite and non-negative")};
	}
	if (!std::isfinite(source.alpha) || source.alpha <= 0.0) {
		return std::unexpected{
				error(TransformBuildErrorCode::invalid_encoding,
		          "block-encoding normalization must be finite and positive")};
	}
	if (!valid_guarantee(source_guarantee) ||
	    source_guarantee.alpha != source.alpha) {
		return std::unexpected{error(
				TransformBuildErrorCode::invalid_encoding,
				"source guarantee is malformed or its normalization mismatches the "
				"block encoding")};
	}

	auto const tolerance = circuit::ValidationTolerance{};
	auto const rows = source.U.rows();
	auto const columns = source.U.cols();
	auto const dimension = rows > 0 ? static_cast<std::size_t>(rows) : 0U;
	if (rows < 2 || rows != columns || !std::has_single_bit(dimension)) {
		return std::unexpected{error(
				TransformBuildErrorCode::invalid_encoding,
				circuit::BuildError{
						.code = circuit::BuildErrorCode::invalid_matrix_dimension,
						.context = {rows, columns},
						.context_size = 2,
				},
				"oracle dimension must be a square power of two of at least two")};
	}
	auto oracle = circuit::make_unitary(source.U, tolerance);
	if (!oracle) {
		return std::unexpected{error(TransformBuildErrorCode::invalid_encoding,
		                             oracle.error(),
		                             "oracle unitary validation failed")};
	}

	auto const num_qubits =
			static_cast<std::uint32_t>(std::countr_zero(dimension));
	auto query = std::vector<circuit::Qubit>{};
	query.reserve(num_qubits);
	for (std::uint32_t index = 0; index < num_qubits; ++index) {
		query.push_back(circuit::Qubit{index});
	}

	auto frozen =
			circuit::freeze(circuit::gate(gates::DenseUnitary{query, *oracle}),
	                    circuit::RegisterShape{num_qubits});
	if (!frozen) {
		return std::unexpected{error(TransformBuildErrorCode::circuit_freeze_failed,
		                             frozen.error(),
		                             "oracle circuit freezing failed")};
	}

	auto left = build_subspace(source.PiL, query, source.U.rows(), tolerance);
	if (!left) {
		return std::unexpected(left.error());
	}

	auto right = [&]() -> std::expected<BuiltSubspace, TransformBuildError> {
		if (exact_equal(source.PiL, source.PiR)) {
			return BuiltSubspace{.value = left->value,
			                     .isometry = left->isometry,
			                     .projector = left->projector};
		}
		return build_subspace(source.PiR, query, source.U.rows(), tolerance);
	}();
	if (!right) {
		return std::unexpected(right.error());
	}

	auto const observed_oracle_hermiticity_defect =
			relative_difference(source.U, source.U.adjoint());
	return detail::ProjectedEncodingFactoryAccess::encoding(
			std::move(*frozen), std::move(left->value), std::move(right->value),
			source.alpha, num_qubits,
			projected_hermitian(source, hermiticity_tolerance,
	                        observed_oracle_hermiticity_defect),
			observed_oracle_hermiticity_defect, hermiticity_tolerance,
			std::make_shared<analysis::BlockEncodingGuarantee const>(
					std::move(source_guarantee)));
}

auto detail::replace_source_guarantee(
		ProjectedUnitaryEncodingCircuit const& admitted,
		analysis::BlockEncodingGuarantee source_guarantee)
		-> std::expected<ProjectedUnitaryEncodingCircuit, TransformBuildError> {
	if (!valid_guarantee(source_guarantee) ||
	    source_guarantee.alpha != admitted.alpha()) {
		return std::unexpected{error(
				TransformBuildErrorCode::invalid_encoding,
				"source guarantee is malformed or its normalization mismatches the "
				"block encoding")};
	}
	return ProjectedEncodingFactoryAccess::with_source_guarantee(
			admitted, std::make_shared<analysis::BlockEncodingGuarantee const>(
										std::move(source_guarantee)));
}

auto create_projected_unitary_encoding(Eigen::MatrixXcd const& matrix,
                                       double hermiticity_tolerance)
		-> std::expected<ProjectedUnitaryEncodingCircuit, TransformBuildError> {
	if (matrix.rows() <= 0 || matrix.cols() <= 0 ||
	    !matrix.array().isFinite().all()) {
		return std::unexpected{error(TransformBuildErrorCode::invalid_encoding,
		                             "source matrix must be non-empty and finite")};
	}
	auto encoded = block_encoding::create_block_encoding(matrix);
	if (!encoded) {
		return std::unexpected{
				error(TransformBuildErrorCode::invalid_encoding,
		          "canonical block-encoding construction failed")};
	}
	auto guarantee = admitted_relative_guarantee(encoded->alpha);
	guarantee.provenance = "canonical block encoding of source matrix";
	guarantee.validation.assumptions = {
			"canonical construction exactly encodes the admitted padded matrix"};
	return from_block_encoding(*encoded, std::move(guarantee),
	                           hermiticity_tolerance);
}

}  // namespace qsvt_tools::encoding
