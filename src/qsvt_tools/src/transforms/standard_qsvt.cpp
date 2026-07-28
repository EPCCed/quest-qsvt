#include <standard_qsvt.hpp>

#include <circuit/expression.hpp>
#include <circuit/freeze.hpp>
#include <gates/gates.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <Eigen/Core>
#include <Eigen/SVD>
#include <expected>
#include <iterator>
#include <limits>
#include <memory>
#include <numbers>
#include <ranges>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace qsvt_tools {

namespace detail {

class StandardQSVTFactoryAccess final {
 public:
	[[nodiscard]] static auto layout(circuit::Controls ancillas,
	                                 std::vector<circuit::Qubit> query,
	                                 circuit::IsometryHandle isometry,
	                                 circuit::ProjectorHandle projector)
			-> std::shared_ptr<LogicalSubspaceLayout const> {
		return std::shared_ptr<LogicalSubspaceLayout const>(
				new LogicalSubspaceLayout{std::move(ancillas), std::move(query),
		                              std::move(isometry), std::move(projector)});
	}

	[[nodiscard]] static auto transform(
			circuit::UnitaryCircuit circuit,
			std::shared_ptr<LogicalSubspaceLayout const> input_layout,
			std::shared_ptr<LogicalSubspaceLayout const> output_layout,
			std::size_t degree,
			double normalization,
			analysis::BlockEncodingGuarantee guarantee) -> QSVTTransform {
		return QSVTTransform{
				std::move(circuit),
				std::move(input_layout),
				std::move(output_layout),
				degree,
				normalization,
				std::make_shared<analysis::BlockEncodingGuarantee const>(
						std::move(guarantee))};
	}
};

}  // namespace detail

QSVTTransform::QSVTTransform(
		circuit::UnitaryCircuit circuit,
		std::shared_ptr<LogicalSubspaceLayout const> input_layout,
		std::shared_ptr<LogicalSubspaceLayout const> output_layout,
		std::size_t degree,
		double normalization,
		std::shared_ptr<analysis::BlockEncodingGuarantee const>
				source_guarantee) noexcept
		: circuit_(std::move(circuit)),
			input_layout_(std::move(input_layout)),
			output_layout_(std::move(output_layout)),
			degree_(degree),
			normalization_(normalization),
			source_guarantee_(std::move(source_guarantee)) {}

QSVTTransform::QSVTTransform(QSVTTransform&& other) noexcept
		: circuit_(other.circuit_),
			input_layout_(other.input_layout_),
			output_layout_(other.output_layout_),
			degree_(other.degree_),
			normalization_(other.normalization_),
			source_guarantee_(other.source_guarantee_) {}

auto QSVTTransform::operator=(QSVTTransform&& other) noexcept
		-> QSVTTransform& {
	circuit_ = other.circuit_;
	input_layout_ = other.input_layout_;
	output_layout_ = other.output_layout_;
	degree_ = other.degree_;
	normalization_ = other.normalization_;
	source_guarantee_ = other.source_guarantee_;
	return *this;
}

auto QSVTTransform::circuit() const noexcept -> circuit::UnitaryCircuit const& {
	return circuit_;
}

auto QSVTTransform::input_layout() const noexcept
		-> std::shared_ptr<LogicalSubspaceLayout const> const& {
	return input_layout_;
}

auto QSVTTransform::output_layout() const noexcept
		-> std::shared_ptr<LogicalSubspaceLayout const> const& {
	return output_layout_;
}

auto QSVTTransform::degree() const noexcept -> std::size_t {
	return degree_;
}

auto QSVTTransform::normalization() const noexcept -> double {
	return normalization_;
}

auto QSVTTransform::source_guarantee() const noexcept
		-> analysis::BlockEncodingGuarantee const& {
	return *source_guarantee_;
}

namespace {

using CanonicalPhases = qsp_tools::solvers::CanonicalWxImagU00Phases<double>;
using ProjectedEncoding = encoding::ProjectedUnitaryEncodingCircuit;
using TransformResult = std::expected<QSVTTransform, TransformBuildError>;

auto error(TransformBuildErrorCode code, std::string detail)
		-> TransformBuildError {
	return {.code = code, .cause = std::monostate{}, .detail = std::move(detail)};
}

auto error(circuit::BuildError cause, std::string detail)
		-> TransformBuildError {
	return {.code = TransformBuildErrorCode::circuit_build_failed,
	        .cause = cause,
	        .detail = std::move(detail)};
}

auto error(circuit::FreezeError cause, std::string detail)
		-> TransformBuildError {
	return {.code = TransformBuildErrorCode::circuit_freeze_failed,
	        .cause = std::move(cause),
	        .detail = std::move(detail)};
}

auto validate_phase_values(std::span<double const> values)
		-> std::expected<void, TransformBuildError> {
	if (values.empty()) {
		return std::unexpected{
				error(TransformBuildErrorCode::invalid_phase_sequence,
		          "standard-QSVT phase sequence must not be empty")};
	}
	if (!std::ranges::all_of(values,
	                         [](double phase) { return std::isfinite(phase); })) {
		return std::unexpected{
				error(TransformBuildErrorCode::invalid_phase_sequence,
		          "standard-QSVT phase sequence must contain only finite values")};
	}
	return {};
}

template <qsp_tools::solvers::QSPPhaseConvention Phases>
auto validate_public_phases(Phases const& phases)
		-> std::expected<void, TransformBuildError> {
	return validate_phase_values(phases.values());
}

auto projector_dimension(circuit::Projector const& projector)
		-> std::optional<std::size_t> {
	return std::visit(
			[](auto const& value) -> std::optional<std::size_t> {
				using value_type = std::remove_cvref_t<decltype(value)>;
				if constexpr (std::same_as<value_type, circuit::CoordinateProjector>) {
					return value.dimension;
				} else if constexpr (std::same_as<value_type,
		                                      circuit::IsometryProjector>) {
					if (!value.isometry) {
						return std::nullopt;
					}
					return static_cast<std::size_t>(value.isometry->value().rows());
				} else {
					if (!value.projector) {
						return std::nullopt;
					}
					return static_cast<std::size_t>(value.projector->value().rows());
				}
			},
			projector);
}

auto validate_subspace(encoding::ProjectedSubspace const& subspace,
                       std::uint32_t num_qubits)
		-> std::expected<void, TransformBuildError> {
	auto const& layout = subspace.layout();
	if (!layout || !layout->isometry() || !subspace.projector()) {
		return std::unexpected{
				error(TransformBuildErrorCode::invalid_encoding,
		          "projected subspace contains an empty immutable handle")};
	}

	auto const query = layout->query();
	if (query.empty() ||
	    query.size() >= std::numeric_limits<std::size_t>::digits ||
	    std::ranges::any_of(query, [num_qubits](circuit::Qubit qubit) {
				return qubit.value >= num_qubits;
			})) {
		return std::unexpected{
				error(TransformBuildErrorCode::invalid_encoding,
		          "projected query layout is empty, out of range, or too large")};
	}
	auto sorted_query = std::vector<circuit::Qubit>{query.begin(), query.end()};
	std::ranges::sort(sorted_query, {}, &circuit::Qubit::value);
	if (std::ranges::adjacent_find(sorted_query) != sorted_query.end()) {
		return std::unexpected{
				error(TransformBuildErrorCode::invalid_encoding,
		          "projected query layout contains duplicate qubits")};
	}

	auto const controls = layout->ancillas().values();
	if (std::ranges::any_of(controls, [&](circuit::Control control) {
				return control.qubit.value >= num_qubits ||
		           std::ranges::find(query, control.qubit) != query.end();
			})) {
		return std::unexpected{error(
				TransformBuildErrorCode::invalid_encoding,
				"projected controls must be in range and disjoint from query qubits")};
	}

	auto const dimension = std::size_t{1} << query.size();
	auto const& isometry = layout->isometry()->value();
	auto const projector = projector_dimension(*subspace.projector());
	if (isometry.rows() != static_cast<Eigen::Index>(dimension) ||
	    isometry.cols() <= 0 || isometry.cols() > isometry.rows() || !projector ||
	    *projector != dimension) {
		return std::unexpected{
				error(TransformBuildErrorCode::invalid_encoding,
		          "projected payload dimensions do not match the query layout")};
	}
	return {};
}

auto validate_projected_encoding(ProjectedEncoding const& encoding)
		-> std::expected<void, TransformBuildError> {
	if (!std::isfinite(encoding.alpha()) || encoding.alpha() <= 0.0 ||
	    encoding.num_qubits() == 0U || encoding.unitary().empty() ||
	    encoding.unitary().shape().qubits != encoding.num_qubits()) {
		return std::unexpected{
				error(TransformBuildErrorCode::invalid_encoding,
		          "projected encoding has inconsistent oracle metadata")};
	}
	if (auto valid = validate_subspace(encoding.left(), encoding.num_qubits());
	    !valid) {
		return valid;
	}
	if (auto valid = validate_subspace(encoding.right(), encoding.num_qubits());
	    !valid) {
		return valid;
	}
	if (!std::ranges::equal(encoding.left().query(), encoding.right().query())) {
		return std::unexpected{
				error(TransformBuildErrorCode::invalid_encoding,
		          "left and right projected subspaces must share a query layout")};
	}
	return {};
}

auto shifted_layout(encoding::ProjectedSubspace const& subspace)
		-> std::expected<std::shared_ptr<LogicalSubspaceLayout const>,
                     TransformBuildError> {
	auto const cannot_shift = [](circuit::Qubit qubit) {
		return qubit.value == std::numeric_limits<std::uint32_t>::max();
	};
	if (std::ranges::any_of(subspace.layout()->ancillas().values(),
	                        [&](circuit::Control control) {
														return cannot_shift(control.qubit);
													}) ||
	    std::ranges::any_of(subspace.query(), cannot_shift)) {
		return std::unexpected{
				error(TransformBuildErrorCode::invalid_layout,
		          "response-ancilla shift overflows a source layout qubit")};
	}

	auto shifted_controls = std::vector<circuit::Control>{};
	shifted_controls.reserve(subspace.layout()->ancillas().size() + 1U);
	shifted_controls.push_back({circuit::Qubit{0U}, false});
	std::ranges::transform(
			subspace.layout()->ancillas().values(),
			std::back_inserter(shifted_controls), [](circuit::Control control) {
				return circuit::Control{
						.qubit = circuit::Qubit{control.qubit.value + 1U},
						.on = control.on};
			});
	auto controls = circuit::Controls::make(shifted_controls);
	if (!controls) {
		return std::unexpected{
				error(controls.error(),
		          "response-ancilla layout controls could not be constructed")};
	}

	auto query = std::vector<circuit::Qubit>{};
	query.reserve(subspace.query().size());
	std::ranges::transform(
			subspace.query(), std::back_inserter(query),
			[](circuit::Qubit qubit) { return circuit::Qubit{qubit.value + 1U}; });
	return detail::StandardQSVTFactoryAccess::layout(
			std::move(*controls), std::move(query), subspace.isometry(),
			subspace.projector());
}

auto source_guarantee(ProjectedEncoding const& encoding,
                      std::optional<double> block_error,
                      std::optional<std::string> provenance)
		-> analysis::BlockEncodingGuarantee {
	auto result = encoding.source_guarantee();
	if (block_error) {
		result.block_error = *block_error;
	}
	if (provenance) {
		result.provenance = std::move(*provenance);
	}
	result.validation.unitary_controls = true;
	result.validation.controls_disjoint = true;
	result.validation.route_contract = true;
	result.validation.postselection_layout = true;
	result.validation.polynomial_has_required_parity = true;
	result.validation.qsvt_bounded = true;
	result.validation.encoding_contractive = true;
	result.validation.projected_unitary_subspaces = true;
	result.validation.standard_route_and_extraction = true;
	result.validation.degree_matches_phase_sequence = true;
	result.validation.phase_response_linked = true;
	result.validation.qsp_completion = true;
	result.validation.finite_certificate_data = true;
	result.validation.assumptions.push_back(
			"phase sequence defines the admitted QSP response");
	result.validation.provenance.push_back(
			"Tang--Tian Definition 7, Theorem 10, and Remark 11");
	return result;
}

auto conjugate_projector_phases(std::span<double const> phases)
		-> std::vector<double> {
	auto conjugate = std::vector<double>{};
	conjugate.reserve(phases.size());
	// wx_to_projector_phases(canonical_wx_conjugate_response(phi)) = -E(phi).
	std::ranges::transform(phases, std::back_inserter(conjugate),
	                       std::negate<>{});
	return conjugate;
}

auto projector_phase(encoding::ProjectedSubspace const& subspace,
                     double phase) {
	auto targets = std::vector<circuit::Qubit>{subspace.query().begin(),
	                                           subspace.query().end()};
	return circuit::control(
			circuit::gate(gates::ProjectorPhase{
					std::move(targets), subspace.projector(), circuit::Radians{phase}}),
			subspace.layout()->ancillas());
}

template <typename SharedOracle, typename SharedAdjoint>
auto qsvt_rounds(ProjectedEncoding const& encoding,
                 std::span<double const> phases,
                 std::size_t degree,
                 SharedOracle const& oracle,
                 SharedAdjoint const& oracle_adjoint) {
	auto const round_count = degree / 2U;
	auto rounds =
			std::views::iota(std::size_t{0}, round_count) |
			std::views::transform([&](std::size_t round) {
				auto const k = degree - 2U * round;
				return circuit::sequence(
						projector_phase(encoding.right(), phases[k]), oracle,
						projector_phase(encoding.left(), phases[k - 1U]), oracle_adjoint);
			});
	return circuit::sequence(rounds);
}

auto qsvt_even_tail(ProjectedEncoding const& encoding,
                    std::span<double const> phases,
                    std::size_t degree) {
	auto const tail_count = (degree % 2U) == 0U ? std::size_t{1} : std::size_t{0};
	auto tail = std::views::iota(std::size_t{0}, tail_count) |
	            std::views::transform([&](std::size_t) {
								return projector_phase(encoding.right(), phases.front());
							});
	return circuit::sequence(tail);
}

template <typename SharedOracle>
auto qsvt_odd_tail(ProjectedEncoding const& encoding,
                   std::span<double const> phases,
                   std::size_t degree,
                   SharedOracle const& oracle) {
	auto const tail_count = degree % 2U;
	auto const first_index = std::min(std::size_t{1}, phases.size() - 1U);
	auto tail = std::views::iota(std::size_t{0}, tail_count) |
	            std::views::transform([&](std::size_t) {
								return circuit::sequence(
										projector_phase(encoding.right(), phases[first_index]),
										oracle, projector_phase(encoding.left(), phases.front()));
							});
	return circuit::sequence(tail);
}

auto response_control()
		-> std::expected<circuit::Controls, TransformBuildError> {
	constexpr auto raw = std::array{circuit::Control{circuit::Qubit{0U}, true}};
	auto controls = circuit::Controls::make(raw);
	if (!controls) {
		return std::unexpected{
				error(controls.error(), "response control could not be constructed")};
	}
	return std::move(*controls);
}

auto readout_angle(std::size_t degree) noexcept -> double {
	auto const reduced = degree == 0U ? 0U : (degree - 1U) % 4U;
	return -static_cast<double>(reduced) * std::numbers::pi;
}

template <typename PositiveBranch, typename ConjugateBranch>
auto freeze_transform(ProjectedEncoding const& encoding,
                      PositiveBranch positive,
                      ConjugateBranch conjugate,
                      std::size_t degree,
                      std::optional<double> block_error,
                      std::optional<std::string> provenance)
		-> TransformResult {
	auto controls = response_control();
	if (!controls) {
		return std::unexpected(controls.error());
	}
	if (encoding.num_qubits() == std::numeric_limits<std::uint32_t>::max()) {
		return std::unexpected{error(TransformBuildErrorCode::invalid_layout,
		                             "response ancilla overflows register size")};
	}

	auto expression = circuit::sequence(
			circuit::gate(gates::Hadamard{circuit::Qubit{0U}}),
			circuit::gate(gates::PauliX{circuit::Qubit{0U}}),
			circuit::control(
					circuit::shift(std::move(positive), circuit::QubitOffset{1}),
					*controls),
			circuit::gate(gates::PauliX{circuit::Qubit{0U}}),
			circuit::control(
					circuit::shift(std::move(conjugate), circuit::QubitOffset{1}),
					*controls),
			circuit::gate(gates::RotateZ{circuit::Qubit{0U},
	                                 circuit::Radians{readout_angle(degree)}}),
			circuit::gate(gates::Hadamard{circuit::Qubit{0U}}));
	auto frozen =
			circuit::freeze(std::move(expression),
	                    circuit::RegisterShape{encoding.num_qubits() + 1U});
	if (!frozen) {
		return std::unexpected{
				error(frozen.error(), "standard-QSVT circuit freezing failed")};
	}

	auto input = shifted_layout(encoding.right());
	if (!input) {
		return std::unexpected(input.error());
	}
	auto input_layout = *input;
	auto output_layout = input_layout;
	if ((degree % 2U) != 0U &&
	    encoding.left().layout() != encoding.right().layout()) {
		auto shifted_left = shifted_layout(encoding.left());
		if (!shifted_left) {
			return std::unexpected(shifted_left.error());
		}
		output_layout = std::move(*shifted_left);
	}
	return detail::StandardQSVTFactoryAccess::transform(
			std::move(*frozen), std::move(input_layout), std::move(output_layout),
			degree, encoding.alpha(),
			source_guarantee(encoding, block_error, std::move(provenance)));
}

auto create_canonical_transform(ProjectedEncoding const& encoding,
                                CanonicalPhases const& canonical,
                                std::optional<double> block_error,
                                std::optional<std::string> provenance)
		-> TransformResult {
	if (auto valid = validate_projected_encoding(encoding); !valid) {
		return std::unexpected(valid.error());
	}
	if (auto valid = validate_phase_values(canonical.values()); !valid) {
		return std::unexpected(valid.error());
	}
	auto const phases = qsp_tools::solvers::wx_to_projector_phases(canonical);
	auto const conjugate = conjugate_projector_phases(phases);
	auto const degree = phases.size() - 1U;

	// The two shared imports are reused by every round in both response branches.
	auto oracle = circuit::share(encoding.unitary());
	auto oracle_adjoint = circuit::share(circuit::adjoint(oracle));
	auto positive_rounds =
			qsvt_rounds(encoding, phases, degree, oracle, oracle_adjoint);
	auto conjugate_rounds =
			qsvt_rounds(encoding, conjugate, degree, oracle, oracle_adjoint);
	auto positive = circuit::sequence(
			std::move(positive_rounds), qsvt_even_tail(encoding, phases, degree),
			qsvt_odd_tail(encoding, phases, degree, oracle));
	auto conjugate_branch = circuit::sequence(
			std::move(conjugate_rounds), qsvt_even_tail(encoding, conjugate, degree),
			qsvt_odd_tail(encoding, conjugate, degree, oracle));
	return freeze_transform(encoding, std::move(positive),
	                        std::move(conjugate_branch), degree, block_error,
	                        std::move(provenance));
}

auto spectral_norm(Eigen::MatrixXcd const& matrix)
		-> std::expected<double, TransformBuildError> {
	if (matrix.size() == 0) {
		return 0.0;
	}
	if (!matrix.array().isFinite().all()) {
		return std::unexpected{
				error(TransformBuildErrorCode::invalid_encoding,
		          "spectral-norm input contains a non-finite value")};
	}
	auto decomposition = matrix.bdcSvd();
	if (decomposition.info() != Eigen::Success) {
		return std::unexpected{
				error(TransformBuildErrorCode::invalid_encoding,
		          "spectral-norm decomposition did not converge")};
	}
	auto const singular_values = decomposition.singularValues();
	auto const norm = singular_values.maxCoeff();
	if (!std::isfinite(norm)) {
		return std::unexpected{
				error(TransformBuildErrorCode::invalid_encoding,
		          "spectral-norm decomposition produced a non-finite value")};
	}
	return norm;
}

auto validate_source_block(
		Eigen::MatrixXcd const& matrix,
		block_encoding::BlockEncoding<Eigen::MatrixXcd> const& source)
		-> std::expected<double, TransformBuildError> {
	auto const padded = block_encoding::pad_matrix_to_power_of_2(matrix).eval();
	auto const logical = (source.PiL.adjoint() * source.U * source.PiR).eval();
	if (logical.rows() != padded.rows() || logical.cols() != padded.cols()) {
		return std::unexpected{error(
				TransformBuildErrorCode::invalid_encoding,
				"factory block dimensions do not match the padded source matrix")};
	}
	auto const residual = (source.alpha * logical - padded).eval();
	auto const defect = spectral_norm(residual);
	if (!defect) {
		return std::unexpected(defect.error());
	}
	auto const padded_norm = spectral_norm(padded);
	if (!padded_norm) {
		return std::unexpected(padded_norm.error());
	}
	auto const scale = std::max(1.0, *padded_norm);
	if (*defect > 1e-10 * scale) {
		return std::unexpected{
				error(TransformBuildErrorCode::invalid_encoding,
		          "factory block does not encode the supplied source matrix")};
	}
	return *defect;
}

auto create_matrix_transform(Eigen::MatrixXcd const& matrix,
                             CanonicalPhases const& canonical,
                             double hermiticity_tolerance,
                             BlockEncodingFactory const& factory)
		-> TransformResult {
	if (matrix.rows() <= 0 || matrix.cols() <= 0 ||
	    !matrix.array().isFinite().all()) {
		return std::unexpected{error(TransformBuildErrorCode::invalid_encoding,
		                             "source matrix must be non-empty and finite")};
	}
	if (!std::isfinite(hermiticity_tolerance) || hermiticity_tolerance < 0.0) {
		return std::unexpected{
				error(TransformBuildErrorCode::invalid_encoding,
		          "hermiticity tolerance must be finite and non-negative")};
	}

	auto source =
			factory ? factory(matrix) : block_encoding::create_block_encoding(matrix);
	if (!source) {
		return std::unexpected{
				error(TransformBuildErrorCode::invalid_encoding,
		          "block-encoding factory did not produce an encoding")};
	}
	// Preserve admission error taxonomy before performing matrix-level residual
	// checks; the factory itself is still invoked exactly once.
	auto structurally_admitted =
			encoding::from_block_encoding(*source, hermiticity_tolerance);
	if (!structurally_admitted) {
		return std::unexpected(structurally_admitted.error());
	}
	auto defect = validate_source_block(matrix, *source);
	if (!defect) {
		return std::unexpected(defect.error());
	}
	auto padded = block_encoding::pad_matrix_to_power_of_2(matrix).eval();
	auto norm = spectral_norm(padded);
	if (!norm) {
		return std::unexpected(norm.error());
	}
	auto guarantee = analysis::BlockEncodingGuarantee{
			.alpha = source->alpha,
			.block_error = *defect,
			.provenance = factory ? "validated custom source block encoding"
	                          : "canonical source block encoding",
			.validation =
					{
							.normalization_semantics = true,
							.absolute_block_error_semantics = true,
							.finite_matrices = true,
							.power_of_two_dimensions = true,
							.normalized_isometries = true,
							.reference_contractive = *norm <= source->alpha * (1.0 + 1e-10),
							.encoding_contractive = true,
							.finite_certificate_data = true,
							.provenance = {"matrix factory independent residual check"},
					},
	};
	auto admitted = encoding::from_block_encoding(*source, std::move(guarantee),
	                                              hermiticity_tolerance);
	if (!admitted) {
		return std::unexpected(admitted.error());
	}
	return create_canonical_transform(
			*admitted, canonical, *defect,
			factory ? "validated custom source block encoding"
							: "canonical source block encoding");
}

}  // namespace

auto create_qsvt_transform(
		ProjectedEncoding const& encoding,
		qsp_tools::solvers::WxSymmetricPhases<double> const& phases)
		-> TransformResult {
	if (auto valid = validate_public_phases(phases); !valid) {
		return std::unexpected(valid.error());
	}
	auto canonical = qsp_tools::solvers::lower_to_canonical(phases);
	return create_canonical_transform(encoding, canonical, std::nullopt,
	                                  std::nullopt);
}

auto create_qsvt_transform(
		ProjectedEncoding const& encoding,
		qsp_tools::solvers::WxLaurentPhases<double> const& phases)
		-> TransformResult {
	if (auto valid = validate_public_phases(phases); !valid) {
		return std::unexpected(valid.error());
	}
	auto canonical = qsp_tools::solvers::lower_to_canonical(phases);
	return create_canonical_transform(encoding, canonical, std::nullopt,
	                                  std::nullopt);
}

auto create_qsvt_transform(
		Eigen::MatrixXcd const& matrix,
		qsp_tools::solvers::WxSymmetricPhases<double> const& phases,
		double hermiticity_tolerance,
		BlockEncodingFactory block_encoding_factory) -> TransformResult {
	if (auto valid = validate_public_phases(phases); !valid) {
		return std::unexpected(valid.error());
	}
	auto canonical = qsp_tools::solvers::lower_to_canonical(phases);
	return create_matrix_transform(matrix, canonical, hermiticity_tolerance,
	                               block_encoding_factory);
}

auto create_qsvt_transform(
		Eigen::MatrixXcd const& matrix,
		qsp_tools::solvers::WxLaurentPhases<double> const& phases,
		double hermiticity_tolerance,
		BlockEncodingFactory block_encoding_factory) -> TransformResult {
	if (auto valid = validate_public_phases(phases); !valid) {
		return std::unexpected(valid.error());
	}
	auto canonical = qsp_tools::solvers::lower_to_canonical(phases);
	return create_matrix_transform(matrix, canonical, hermiticity_tolerance,
	                               block_encoding_factory);
}

}  // namespace qsvt_tools
