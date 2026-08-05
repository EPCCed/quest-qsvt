#include <gqsvt.hpp>

#include <circuit/expression.hpp>
#include <circuit/freeze.hpp>
#include <gates/gates.hpp>

#include "gqsvt_factory_access.hpp"
#include "gqsvt_hermitianized.hpp"
#include "gqsvt_multiplication.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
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

GQSVTLayout::GQSVTLayout(
		std::vector<circuit::Qubit> query,
		std::shared_ptr<LogicalSubspaceLayout const> input,
		std::optional<std::shared_ptr<LogicalSubspaceLayout const>> output) noexcept
		: query_(std::move(query)),
			input_(std::move(input)),
			output_(std::move(output)) {}

auto GQSVTLayout::query() const noexcept -> std::span<circuit::Qubit const> {
	return query_;
}

auto GQSVTLayout::input() const noexcept
		-> std::shared_ptr<LogicalSubspaceLayout const> const& {
	return input_;
}

auto GQSVTLayout::output() const noexcept
		-> std::optional<std::shared_ptr<LogicalSubspaceLayout const>> const& {
	return output_;
}

GQSVTTransform::GQSVTTransform(
		circuit::UnitaryCircuit circuit,
		std::shared_ptr<GQSVTLayout const> layout,
		GQSVTStrategy route,
		GQSVTParity parity,
		double normalization,
		std::size_t degree,
		SourceQueryCounts source_queries,
		PostselectionContract postselection,
		std::shared_ptr<analysis::BlockEncodingGuarantee const> guarantee) noexcept
		: circuit_(std::move(circuit)),
			layout_(std::move(layout)),
			route_(route),
			parity_(parity),
			normalization_(normalization),
			degree_(degree),
			source_queries_(source_queries),
			postselection_(std::move(postselection)),
			guarantee_(std::move(guarantee)) {}

GQSVTTransform::GQSVTTransform(GQSVTTransform&& other) noexcept
		: circuit_(other.circuit_),
			layout_(other.layout_),
			route_(other.route_),
			parity_(other.parity_),
			normalization_(other.normalization_),
			degree_(other.degree_),
			source_queries_(other.source_queries_),
			postselection_(other.postselection_),
			guarantee_(other.guarantee_) {}

auto GQSVTTransform::operator=(GQSVTTransform&& other) noexcept
		-> GQSVTTransform& {
	circuit_ = other.circuit_;
	layout_ = other.layout_;
	route_ = other.route_;
	parity_ = other.parity_;
	normalization_ = other.normalization_;
	degree_ = other.degree_;
	source_queries_ = other.source_queries_;
	postselection_ = other.postselection_;
	guarantee_ = other.guarantee_;
	return *this;
}

auto GQSVTTransform::circuit() const noexcept
		-> circuit::UnitaryCircuit const& {
	return circuit_;
}

auto GQSVTTransform::layout() const noexcept
		-> std::shared_ptr<GQSVTLayout const> const& {
	return layout_;
}

auto GQSVTTransform::route() const noexcept -> GQSVTStrategy {
	return route_;
}

auto GQSVTTransform::parity() const noexcept -> GQSVTParity {
	return parity_;
}

auto GQSVTTransform::normalization() const noexcept -> double {
	return normalization_;
}

auto GQSVTTransform::degree() const noexcept -> std::size_t {
	return degree_;
}

auto GQSVTTransform::source_queries() const noexcept -> SourceQueryCounts {
	return source_queries_;
}

auto GQSVTTransform::postselection() const noexcept
		-> PostselectionContract const& {
	return postselection_;
}

auto GQSVTTransform::guarantee() const noexcept
		-> analysis::BlockEncodingGuarantee const& {
	return *guarantee_;
}

namespace {

using ProjectedEncoding = encoding::ProjectedUnitaryEncodingCircuit;
using TransformResult = std::expected<GQSVTTransform, TransformBuildError>;
constexpr double direct_oracle_hermiticity_tolerance = 1e-12;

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

auto projector_dimension(circuit::Projector const& projector)
		-> std::optional<std::size_t> {
	return std::visit(
			[](auto const& value) -> std::optional<std::size_t> {
				using value_type = std::remove_cvref_t<decltype(value)>;
				if constexpr (std::same_as<value_type, circuit::CoordinateProjector>) {
					return value.dimension;
				} else if constexpr (std::same_as<value_type,
		                                      circuit::IsometryProjector>) {
					return value.isometry ? std::optional{static_cast<std::size_t>(
																			value.isometry->value().rows())}
			                          : std::nullopt;
				} else {
					return value.projector ? std::optional{static_cast<std::size_t>(
																			 value.projector->value().rows())}
			                           : std::nullopt;
				}
			},
			projector);
}

auto validate_direct_subspace(encoding::ProjectedSubspace const& subspace,
                              std::uint32_t num_qubits)
		-> std::expected<void, TransformBuildError> {
	auto const& layout = subspace.layout();
	if (!layout || !layout->isometry() || !subspace.projector()) {
		return std::unexpected{
				error(TransformBuildErrorCode::invalid_encoding,
		          "direct GQSVT subspace contains an empty immutable handle")};
	}

	auto const query = layout->query();
	if (query.empty() ||
	    query.size() >= std::numeric_limits<std::size_t>::digits ||
	    std::ranges::any_of(query, [num_qubits](circuit::Qubit qubit) {
				return qubit.value >= num_qubits;
			})) {
		return std::unexpected{error(
				TransformBuildErrorCode::invalid_encoding,
				"direct GQSVT query layout is empty, out of range, or too large")};
	}
	auto sorted = std::vector<circuit::Qubit>{query.begin(), query.end()};
	std::ranges::sort(sorted, {}, &circuit::Qubit::value);
	if (std::ranges::adjacent_find(sorted) != sorted.end()) {
		return std::unexpected{
				error(TransformBuildErrorCode::invalid_encoding,
		          "direct GQSVT query layout contains duplicate qubits")};
	}

	// The direct theorem uses the full joint reflection R_Pi on the query
	// register.  A source layout with external ancilla predicates would instead
	// describe a nested, query-only reflection and is therefore not admitted.
	if (!layout->ancillas().empty()) {
		return std::unexpected{
				error(TransformBuildErrorCode::invalid_route_contract,
		          "direct GQSVT requires an unconditional projected subspace")};
	}

	auto const dimension = std::size_t{1} << query.size();
	auto const& isometry = layout->isometry()->value();
	auto const projector = projector_dimension(*subspace.projector());
	if (isometry.rows() != static_cast<Eigen::Index>(dimension) ||
	    isometry.cols() <= 0 || isometry.cols() > isometry.rows() || !projector ||
	    *projector != dimension) {
		return std::unexpected{error(
				TransformBuildErrorCode::invalid_encoding,
				"direct GQSVT projection dimensions do not match the query layout")};
	}
	return {};
}

auto validate_direct_encoding(ProjectedEncoding const& encoding)
		-> std::expected<void, TransformBuildError> {
	if (!std::isfinite(encoding.alpha()) || encoding.alpha() <= 0.0 ||
	    encoding.num_qubits() == 0U || encoding.unitary().empty() ||
	    encoding.unitary().shape().qubits != encoding.num_qubits()) {
		return std::unexpected{
				error(TransformBuildErrorCode::invalid_encoding,
		          "direct GQSVT encoding has inconsistent oracle metadata")};
	}
	if (!encoding.projected_hermitian()) {
		return std::unexpected{
				error(TransformBuildErrorCode::unsupported_route,
		          "direct GQSVT requires a projected-Hermitian encoding")};
	}
	if (!std::isfinite(encoding.observed_oracle_hermiticity_defect()) ||
	    encoding.observed_oracle_hermiticity_defect() >
	        direct_oracle_hermiticity_tolerance) {
		return std::unexpected{
				error(TransformBuildErrorCode::invalid_route_contract,
		          "direct GQSVT full-oracle Hermiticity defect exceeds the fixed "
		          "route tolerance")};
	}
	if (auto valid =
	        validate_direct_subspace(encoding.left(), encoding.num_qubits());
	    !valid) {
		return valid;
	}
	if (auto valid =
	        validate_direct_subspace(encoding.right(), encoding.num_qubits());
	    !valid) {
		return valid;
	}
	if (encoding.left().layout() != encoding.right().layout() ||
	    encoding.left().projector() != encoding.right().projector()) {
		return std::unexpected{
				error(TransformBuildErrorCode::invalid_route_contract,
		          "direct GQSVT requires one exact shared projected subspace")};
	}
	return {};
}

auto response_open_control()
		-> std::expected<circuit::Controls, TransformBuildError> {
	constexpr auto value =
			std::array{circuit::Control{circuit::Qubit{0U}, false}};
	auto controls = circuit::Controls::make(value);
	if (!controls) {
		return std::unexpected{
				error(controls.error(), "response open-control construction failed")};
	}
	return std::move(*controls);
}

/** Pure Ni-product to column-state physical execution order conversion. */
auto ni_to_suenderhauf_physical_indices(std::size_t control_count)
		-> std::vector<std::size_t> {
	auto indices = std::vector<std::size_t>{};
	if (control_count <= 1U) {
		return indices;
	}
	indices.reserve(control_count - 1U);
	for (auto index = control_count - 1U; index-- > 0U;) {
		indices.push_back(index);
	}
	return indices;
}

auto rotation(GQSVTControlFactor const& factor) {
	return circuit::gate(gates::GQSVTRotation{
			circuit::Qubit{0U}, circuit::Radians{factor.theta},
			circuit::Radians{factor.phi}, circuit::Radians{factor.lambda}});
}

auto shifted_query(encoding::ProjectedSubspace const& subspace)
		-> std::expected<std::vector<circuit::Qubit>, TransformBuildError> {
	if (std::ranges::any_of(subspace.query(), [](circuit::Qubit qubit) {
				return qubit.value == std::numeric_limits<std::uint32_t>::max();
			})) {
		return std::unexpected{
				error(TransformBuildErrorCode::invalid_layout,
		          "response-ancilla shift overflows a source query qubit")};
	}
	auto result = std::vector<circuit::Qubit>{};
	result.reserve(subspace.query().size());
	std::ranges::transform(
			subspace.query(), std::back_inserter(result),
			[](circuit::Qubit qubit) { return circuit::Qubit{qubit.value + 1U}; });
	return result;
}

auto direct_guarantee(ProjectedEncoding const& encoding)
		-> analysis::BlockEncodingGuarantee {
	auto result = encoding.source_guarantee();
	result.provenance = "direct-gqsvt(" + result.provenance + ")";
	result.validation.finite_matrices = true;
	result.validation.power_of_two_dimensions = true;
	result.validation.unitary_controls = true;
	result.validation.controls_disjoint = true;
	result.validation.normalized_isometries = true;
	result.validation.route_contract = true;
	result.validation.postselection_layout = true;
	result.validation.polynomial_has_required_parity = false;
	result.validation.qsvt_bounded = false;
	result.validation.reference_contractive = false;
	result.validation.encoding_contractive = true;
	if (!result.validation.observed_oracle_hermiticity_defect) {
		result.validation.observed_oracle_hermiticity_defect =
				encoding.observed_oracle_hermiticity_defect();
	}
	if (!result.validation.hermiticity_tolerance) {
		result.validation.hermiticity_tolerance = encoding.hermiticity_tolerance();
	}
	result.validation.assumptions.emplace_back(
			"admitted Ni control product defines the requested generalized response");
	result.validation.assumptions.emplace_back(
			"full-oracle Hermiticity defect is a conditional numerical premise "
			"bounded by min(caller tolerance, direct-route tolerance 1e-12)");
	result.validation.assumptions.emplace_back(
			"no perturbative GQET error bound is claimed for a nonzero full-oracle "
			"Hermiticity defect");
	result.validation.assumptions.emplace_back(
			"no independent target-polynomial certificate was supplied");
	result.validation.provenance.emplace_back(
			"Suenderhauf Definition 2 and Eqs. (B3), (C1), (C5)--(C8)");
	return result;
}

auto build_direct_transform(ProjectedEncoding const& encoding,
                            GQSVTControls const& controls) -> TransformResult {
	if (encoding.num_qubits() == std::numeric_limits<std::uint32_t>::max()) {
		return std::unexpected{
				error(TransformBuildErrorCode::invalid_layout,
		          "response ancilla overflows the physical register size")};
	}
	auto open = response_open_control();
	if (!open) {
		return std::unexpected(open.error());
	}
	auto query = shifted_query(encoding.right());
	if (!query) {
		return std::unexpected(query.error());
	}

	auto const factors = controls.factors();
	auto const& final = factors.back();
	if (!final.prepend_target_upper_left ||
	    std::ranges::any_of(factors.first(factors.size() - 1U),
	                        &GQSVTControlFactor::prepend_target_upper_left)) {
		return std::unexpected{
				error(TransformBuildErrorCode::invalid_phase_sequence,
		          "admitted Ni controls have inconsistent final-K metadata")};
	}

	auto const k = GQSVTControlFactor{
			.theta = std::numbers::pi / 2.0,
			.phi = std::numbers::pi,
			.lambda = 0.0,
			.prepend_target_upper_left = false,
	};
	auto oracle = circuit::share(encoding.unitary());
	auto reflection = circuit::share(circuit::gate(gates::ProjectorReflection{
			std::vector<circuit::Qubit>{encoding.right().query().begin(),
	                                encoding.right().query().end()},
			encoding.right().projector()}));
	auto indices = ni_to_suenderhauf_physical_indices(factors.size());
	auto rounds =
			indices | std::views::transform([&](std::size_t index) {
				return circuit::sequence(
						circuit::control(circuit::shift(oracle, circuit::QubitOffset{1}),
		                         *open),
						circuit::control(
								circuit::shift(reflection, circuit::QubitOffset{1}), *open),
						rotation(factors[index]));
			});
	auto expression = circuit::sequence(rotation(k), rotation(final),
	                                    circuit::sequence(rounds));
	auto frozen =
			circuit::freeze(std::move(expression),
	                    circuit::RegisterShape{encoding.num_qubits() + 1U});
	if (!frozen) {
		return std::unexpected{
				error(frozen.error(), "direct GQSVT circuit freezing failed")};
	}

	auto input = detail::GQSVTFactoryAccess::logical_layout(
			std::move(*open), *query, encoding.right().isometry(),
			encoding.right().projector());
	auto layout = detail::GQSVTFactoryAccess::layout(*query, std::move(input));
	return detail::GQSVTFactoryAccess::transform(
			std::move(*frozen), std::move(layout), GQSVTStrategy::DirectHermitian,
			GQSVTParity::None, encoding.alpha(), factors.size() - 1U,
			SourceQueryCounts{.forward = factors.size() - 1U, .adjoint = 0U},
			GQSVTPostselection::None, direct_guarantee(encoding));
}

}  // namespace

auto create_gqsvt_transform(ProjectedEncoding const& encoding,
                            GQSVTControls const& controls,
                            GQSVTPostselection postselection,
                            GQSVTStrategy strategy) -> TransformResult {
	if (postselection != GQSVTPostselection::None &&
	    postselection != GQSVTPostselection::Odd &&
	    postselection != GQSVTPostselection::Even) {
		return std::unexpected{
				error(TransformBuildErrorCode::invalid_route_contract,
		          "GQSVT postselection must be None, Odd, or Even")};
	}
	if (controls.sequence().gates.empty() || controls.factors().empty() ||
	    controls.sequence().gates.size() != controls.factors().size()) {
		return std::unexpected{
				error(TransformBuildErrorCode::invalid_phase_sequence,
		          "direct GQSVT controls have inconsistent admitted storage")};
	}
	auto const known_strategy = strategy == GQSVTStrategy::Auto ||
	                            strategy == GQSVTStrategy::DirectHermitian ||
	                            strategy == GQSVTStrategy::Hermitianized ||
	                            strategy == GQSVTStrategy::Multiplication;
	if (!known_strategy) {
		return std::unexpected{
				error(TransformBuildErrorCode::invalid_route_contract,
		          "GQSVT strategy is outside the admitted route domain")};
	}
	if (controls.kind() == GQSVTControlKind::Reduced) {
		if (strategy != GQSVTStrategy::Auto &&
		    strategy != GQSVTStrategy::Multiplication) {
			return std::unexpected{
					error(TransformBuildErrorCode::invalid_route_contract,
			          "reduced GQSVT controls require the multiplication route")};
		}
		return detail::build_multiplication_gqsvt_transform(encoding, controls,
		                                                    postselection);
	}
	if (controls.kind() != GQSVTControlKind::Direct ||
	    controls.parity() != GQSVTParity::None) {
		return std::unexpected{
				error(TransformBuildErrorCode::invalid_route_contract,
		          "GQSVT controls have an unsupported kind or parity")};
	}
	if (strategy == GQSVTStrategy::Multiplication) {
		return std::unexpected{
				error(TransformBuildErrorCode::invalid_route_contract,
		          "multiplication GQSVT requires reduced controls")};
	}
	if (strategy == GQSVTStrategy::Hermitianized) {
		return detail::build_hermitianized_gqsvt_transform(encoding, controls,
		                                                   postselection);
	}
	if (strategy == GQSVTStrategy::Auto) {
		if (postselection == GQSVTPostselection::None) {
			if (auto direct = validate_direct_encoding(encoding); direct) {
				return build_direct_transform(encoding, controls);
			}
		}
		return detail::build_hermitianized_gqsvt_transform(encoding, controls,
		                                                   postselection);
	}
	if (postselection != GQSVTPostselection::None) {
		return std::unexpected{
				error(TransformBuildErrorCode::invalid_route_contract,
		          "direct GQSVT does not admit odd/even postselection")};
	}
	if (strategy != GQSVTStrategy::Auto &&
	    strategy != GQSVTStrategy::DirectHermitian) {
		return std::unexpected{
				error(TransformBuildErrorCode::unsupported_route,
		          "GQSVT currently implements only the direct Hermitian route")};
	}
	if (auto valid = validate_direct_encoding(encoding); !valid) {
		return std::unexpected(valid.error());
	}
	return build_direct_transform(encoding, controls);
}

}  // namespace qsvt_tools
