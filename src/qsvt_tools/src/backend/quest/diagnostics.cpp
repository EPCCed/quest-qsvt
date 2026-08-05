#include <backend/quest_diagnostics.hpp>

#include <circuit/expression.hpp>
#include <circuit/freeze.hpp>
#include <circuit/stats.hpp>

#include "detail/native_api.hpp"
#include "detail/preparation_transaction.hpp"
#include "detail/transform_transaction.hpp"
#include "diagnostic_estimator.hpp"
#include "diagnostic_prepared_map.hpp"
#include "diagnostic_random.hpp"
#include "diagnostic_telemetry.hpp"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <Eigen/SVD>
#include <expected>
#include <iterator>
#include <limits>
#include <memory>
#include <optional>
#include <random>
#include <ranges>
#include <utility>
#include <vector>

namespace qsvt_tools::analysis {

namespace detail {

auto complex_rademacher(std::mt19937_64& engine) noexcept
		-> std::complex<double> {
	auto constexpr inverse_sqrt_two = 0.707106781186547524400844362104849;
	auto const bits = engine();
	return inverse_sqrt_two *
	       std::complex<double>{(bits & 1U) == 0U ? -1.0 : 1.0,
	                            (bits & 2U) == 0U ? -1.0 : 1.0};
}

auto estimate_randomized_operator_error(OperatorErrorAction const& error,
                                        ErrorEstimationOptions const& options,
                                        TransformRoute route)
		-> std::expected<EmpiricalTransformEvidence, GuaranteeError> {
	if (error.input_dimension <= 0 || error.output_dimension <= 0 ||
	    !error.forward || !error.adjoint || options.probes == 0U ||
	    options.power_iterations == 0U) {
		return std::unexpected(GuaranteeError::InvalidOptions);
	}
	auto engine = std::mt19937_64{options.seed};
	auto observed = 0.0;
	for (std::size_t probe = 0; probe < options.probes; ++probe) {
		auto x = Eigen::VectorXcd{error.input_dimension};
		for (Eigen::Index index = 0; index < error.input_dimension; ++index) {
			x(index) = complex_rademacher(engine);
		}
		x.normalize();
		for (std::size_t iteration = 0; iteration < options.power_iterations;
		     ++iteration) {
			auto y = error.forward(x);
			if (!y) {
				return std::unexpected(y.error());
			}
			observed = std::max(observed, y->norm());
			auto z = error.adjoint(*y);
			if (!z) {
				return std::unexpected(z.error());
			}
			auto const norm = z->norm();
			if (!std::isfinite(norm)) {
				return std::unexpected(GuaranteeError::ExecutionFailure);
			}
			if (norm <= std::numeric_limits<double>::epsilon()) {
				break;
			}
			x = *z / norm;
		}
	}
	return EmpiricalTransformEvidence{
			.observed_error = observed,
			.method = EmpiricalMethod::RandomizedPowerIteration,
			.seed = options.seed,
			.probes = options.probes,
			.iterations = options.power_iterations,
			.route = route,
			.certified_upper_bound = false};
}

}  // namespace detail

namespace {

using backend::quest::PreparedCircuit;
using backend::quest::QuESTExecutor;
namespace quest_detail = backend::quest::detail;
using NativeProjector =
		quest_detail::PreparedLogicalProjector<quest_detail::QuestNativeApi>;

class ScopedQureg final {
 public:
	explicit ScopedQureg(int qubits,
	                     detail::DiagnosticTelemetry* telemetry = nullptr)
			: value_{createQureg(qubits)}, telemetry_{telemetry} {
		if (telemetry_) {
			++telemetry_->quregs_created;
		}
	}
	~ScopedQureg() {
		destroyQureg(value_);
		if (telemetry_) {
			++telemetry_->quregs_destroyed;
		}
	}
	ScopedQureg(ScopedQureg const&) = delete;
	auto operator=(ScopedQureg const&) -> ScopedQureg& = delete;
	[[nodiscard]] auto get() noexcept -> Qureg& { return value_; }

 private:
	Qureg value_;
	detail::DiagnosticTelemetry* telemetry_{};
};

[[nodiscard]] auto physical_basis_index(LogicalSubspaceLayout const& layout,
                                        std::size_t query_basis)
		-> std::size_t {
	auto index = std::size_t{};
	for (auto const control : layout.ancillas().values()) {
		if (control.on)
			index |= std::size_t{1} << control.qubit.value;
	}
	for (std::size_t bit = 0; bit < layout.query().size(); ++bit) {
		if (((query_basis >> bit) & 1U) != 0U) {
			index |= std::size_t{1} << layout.query()[bit].value;
		}
	}
	return index;
}

[[nodiscard]] auto embed(LogicalSubspaceLayout const& layout,
                         Eigen::VectorXcd const& logical,
                         std::uint32_t total_qubits) -> Eigen::VectorXcd {
	auto const ambient = (layout.isometry()->value() * logical).eval();
	auto physical = Eigen::VectorXcd::Zero(
											static_cast<Eigen::Index>(std::size_t{1} << total_qubits))
	                    .eval();
	for (Eigen::Index row = 0; row < ambient.rows(); ++row) {
		physical(static_cast<Eigen::Index>(physical_basis_index(
				layout, static_cast<std::size_t>(row)))) = ambient(row);
	}
	return physical;
}

[[nodiscard]] auto extract(LogicalSubspaceLayout const& layout,
                           Eigen::VectorXcd const& physical)
		-> Eigen::VectorXcd {
	auto ambient =
			Eigen::VectorXcd::Zero(layout.isometry()->value().rows()).eval();
	for (Eigen::Index row = 0; row < ambient.rows(); ++row) {
		ambient(row) = physical(static_cast<Eigen::Index>(
				physical_basis_index(layout, static_cast<std::size_t>(row))));
	}
	return (layout.isometry()->value().adjoint() * ambient).eval();
}

[[nodiscard]] auto count(circuit::UnitaryCircuit const& value)
		-> std::expected<std::size_t, GuaranteeError> {
	auto const stats = circuit::storage_stats(value);
	if (!stats.complete || stats.overflow) {
		return std::unexpected(GuaranteeError::PreparationFailure);
	}
	return stats.logical_gate_count;
}

struct PreparedMapLifetime final {
	detail::DiagnosticTelemetry* telemetry{};
	~PreparedMapLifetime() {
		if (telemetry) {
			++telemetry->maps_destroyed;
		}
	}
};

struct PreparedLogicalMap final {
	explicit PreparedLogicalMap(detail::DiagnosticTelemetry* telemetry_source,
	                            detail::DiagnosticFailurePoint failure_point)
			: lifetime{telemetry_source},
				telemetry{telemetry_source},
				failure{failure_point} {}
	PreparedMapLifetime lifetime;
	quest_detail::QuestNativeApi native;
	std::optional<PreparedCircuit> program;
	std::optional<NativeProjector> bridge;
	quest_detail::PreparedInstructionRange main_forward{};
	quest_detail::PreparedInstructionRange continuation_forward{};
	quest_detail::PreparedInstructionRange continuation_adjoint{};
	quest_detail::PreparedInstructionRange main_adjoint{};
	std::shared_ptr<LogicalSubspaceLayout const> input;
	std::shared_ptr<LogicalSubspaceLayout const> output;
	std::vector<int> bridge_query;
	std::vector<int> bridge_ancillas;
	std::vector<int> bridge_states;
	std::uint32_t qubits{};
	detail::DiagnosticTelemetry* telemetry{};
	detail::DiagnosticFailurePoint failure{};
};

[[nodiscard]] auto prepare_map(
		circuit::UnitaryCircuit const& main,
		std::shared_ptr<LogicalSubspaceLayout const> input,
		std::shared_ptr<LogicalSubspaceLayout const> output,
		std::optional<PostselectionContinuation> const& continuation,
		QuESTExecutor const& executor,
		detail::DiagnosticTelemetry* telemetry = nullptr,
		detail::DiagnosticFailurePoint failure =
				detail::DiagnosticFailurePoint::None)
		-> std::expected<std::unique_ptr<PreparedLogicalMap>, GuaranteeError> {
	auto main_count = count(main);
	if (!main_count)
		return std::unexpected(main_count.error());
	auto continuation_count = std::size_t{};
	auto combined = circuit::freeze(
			circuit::sequence(main, circuit::adjoint(main)), main.shape());
	if (continuation) {
		auto counted = count(continuation->circuit());
		if (!counted)
			return std::unexpected(counted.error());
		continuation_count = *counted;
		combined = circuit::freeze(
				circuit::sequence(main, continuation->circuit(),
		                      circuit::adjoint(continuation->circuit()),
		                      circuit::adjoint(main)),
				main.shape());
	}
	if (!combined)
		return std::unexpected(GuaranteeError::PreparationFailure);
	if (failure == detail::DiagnosticFailurePoint::Preparation) {
		return std::unexpected(GuaranteeError::PreparationFailure);
	}
	auto prepared = executor.prepare(*combined);
	if (!prepared)
		return std::unexpected(GuaranteeError::PreparationFailure);
	if (telemetry) {
		++telemetry->programs_prepared;
	}

	auto result = std::make_unique<PreparedLogicalMap>(telemetry, failure);
	if (telemetry) {
		++telemetry->maps_created;
	}
	result->program.emplace(std::move(*prepared));
	result->main_forward = {.offset = 0U, .count = *main_count};
	result->continuation_forward = {.offset = *main_count,
	                                .count = continuation_count};
	result->continuation_adjoint = {.offset = *main_count + continuation_count,
	                                .count = continuation_count};
	result->main_adjoint = {.offset = *main_count + 2U * continuation_count,
	                        .count = *main_count};
	result->input = std::move(input);
	result->output = std::move(output);
	result->qubits = main.shape().qubits;
	if (continuation) {
		if (failure == detail::DiagnosticFailurePoint::BridgePreparation) {
			return std::unexpected(GuaranteeError::PreparationFailure);
		}
		auto const& layout = *continuation->layout();
		auto projector = quest_detail::prepare_postselection_projector(
				result->native, layout.projector());
		if (!projector) {
			return std::unexpected(GuaranteeError::PreparationFailure);
		}
		result->bridge.emplace(std::move(*projector));
		if (telemetry) {
			++telemetry->bridges_prepared;
		}
		std::ranges::transform(
				layout.query(), std::back_inserter(result->bridge_query),
				[](circuit::Qubit value) { return static_cast<int>(value.value); });
		for (auto const control : layout.ancillas().values()) {
			result->bridge_ancillas.push_back(static_cast<int>(control.qubit.value));
			result->bridge_states.push_back(control.on ? 1 : 0);
		}
	}
	return result;
}

auto write_state(Qureg& qureg, Eigen::VectorXcd const& state) -> void {
	auto values = std::vector<qcomp>{};
	values.reserve(static_cast<std::size_t>(state.size()));
	std::ranges::transform(state, std::back_inserter(values),
	                       [](std::complex<double> value) {
													 return qcomp{value.real(), value.imag()};
												 });
	setQuregAmps(qureg, 0, values);
}

[[nodiscard]] auto read_state(Qureg& qureg) -> Eigen::VectorXcd {
	auto const values = getQuregAmps(qureg, 0, qureg.numAmps);
	auto result = Eigen::VectorXcd{static_cast<Eigen::Index>(values.size())};
	std::ranges::transform(values, result.begin(), [](qcomp value) {
		return std::complex<double>{std::real(value), std::imag(value)};
	});
	return result;
}

[[nodiscard]] auto execute_range(PreparedLogicalMap& map,
                                 Qureg& qureg,
                                 quest_detail::PreparedInstructionRange range)
		-> std::expected<void, GuaranteeError> {
	if (range.count == 0U)
		return {};
	auto executed =
			quest_detail::PreparationTransactionAccess::execute_preflighted_range(
					*map.program, qureg, range);
	if (!executed)
		return std::unexpected(GuaranteeError::ExecutionFailure);
	return {};
}

[[nodiscard]] auto apply_bridge(PreparedLogicalMap& map, Qureg& qureg)
		-> std::expected<void, GuaranteeError> {
	if (!map.bridge)
		return {};
	auto projected = quest_detail::apply_postselection_projector(
			map.native, *map.bridge, qureg, map.bridge_ancillas, map.bridge_states,
			map.bridge_query,
			TransformExecutionErrorCode::bridge_postselection_failed,
			"diagnostic bridge");
	if (!projected)
		return std::unexpected(GuaranteeError::ProjectionFailure);
	return {};
}

[[nodiscard]] auto apply(PreparedLogicalMap& map,
                         Qureg& qureg,
                         Eigen::VectorXcd const& logical,
                         bool adjoint)
		-> std::expected<Eigen::VectorXcd, GuaranteeError> {
	auto const& source = adjoint ? *map.output : *map.input;
	auto const& destination = adjoint ? *map.input : *map.output;
	write_state(qureg, embed(source, logical, map.qubits));
	if (auto valid =
	        quest_detail::PreparationTransactionAccess::preflight_prepared(
							*map.program, qureg);
	    !valid) {
		return std::unexpected(GuaranteeError::ExecutionFailure);
	}
	if (!adjoint) {
		if (map.telemetry) {
			++map.telemetry->forward_applications;
		}
		if (map.failure == detail::DiagnosticFailurePoint::MainForward) {
			return std::unexpected(GuaranteeError::ExecutionFailure);
		}
		if (auto done = execute_range(map, qureg, map.main_forward); !done)
			return std::unexpected(done.error());
		if (map.telemetry) {
			++map.telemetry->main_forward_executions;
		}
		if (map.failure == detail::DiagnosticFailurePoint::BridgeForward) {
			return std::unexpected(GuaranteeError::ProjectionFailure);
		}
		if (auto done = apply_bridge(map, qureg); !done)
			return std::unexpected(done.error());
		if (map.telemetry && map.bridge) {
			++map.telemetry->bridge_forward_executions;
		}
		if (map.failure == detail::DiagnosticFailurePoint::ContinuationForward) {
			return std::unexpected(GuaranteeError::ExecutionFailure);
		}
		if (auto done = execute_range(map, qureg, map.continuation_forward); !done)
			return std::unexpected(done.error());
		if (map.telemetry && map.continuation_forward.count != 0U) {
			++map.telemetry->continuation_forward_executions;
		}
	} else {
		if (map.telemetry) {
			++map.telemetry->adjoint_applications;
		}
		if (map.failure == detail::DiagnosticFailurePoint::ContinuationAdjoint) {
			return std::unexpected(GuaranteeError::ExecutionFailure);
		}
		if (auto done = execute_range(map, qureg, map.continuation_adjoint); !done)
			return std::unexpected(done.error());
		if (map.telemetry && map.continuation_adjoint.count != 0U) {
			++map.telemetry->continuation_adjoint_executions;
		}
		if (map.failure == detail::DiagnosticFailurePoint::BridgeAdjoint) {
			return std::unexpected(GuaranteeError::ProjectionFailure);
		}
		if (auto done = apply_bridge(map, qureg); !done)
			return std::unexpected(done.error());
		if (map.telemetry && map.bridge) {
			++map.telemetry->bridge_adjoint_executions;
		}
		if (map.failure == detail::DiagnosticFailurePoint::MainAdjoint) {
			return std::unexpected(GuaranteeError::ExecutionFailure);
		}
		if (auto done = execute_range(map, qureg, map.main_adjoint); !done)
			return std::unexpected(done.error());
		if (map.telemetry) {
			++map.telemetry->main_adjoint_executions;
		}
	}
	return extract(destination, read_state(qureg));
}

[[nodiscard]] auto route_of(GQSVTTransform const& transform)
		-> std::expected<TransformRoute, GuaranteeError> {
	switch (transform.route()) {
		case GQSVTStrategy::DirectHermitian:
			return TransformRoute::DirectHermitian;
		case GQSVTStrategy::Hermitianized:
			return TransformRoute::Hermitianized;
		case GQSVTStrategy::Multiplication:
			return TransformRoute::Multiplication;
		case GQSVTStrategy::Auto:
			return std::unexpected(GuaranteeError::InvalidTransform);
	}
	return std::unexpected(GuaranteeError::InvalidTransform);
}

[[nodiscard]] auto validate_reference_route(TransformReference const& reference,
                                            std::optional<GQSVTParity> parity,
                                            bool svd_supported)
		-> std::expected<void, GuaranteeError> {
	if (auto const* svd = std::get_if<SVDPolynomialReference>(&reference)) {
		if (!svd_supported || !parity || svd->parity != *parity) {
			return std::unexpected(GuaranteeError::UnsupportedReference);
		}
	}
	return {};
}

struct ReferenceAction final {
	std::optional<Eigen::MatrixXcd> dense;
	Eigen::MatrixXcd left;
	Eigen::MatrixXcd right;
	Eigen::VectorXcd diagonal;
	Eigen::Index rows{};
	Eigen::Index columns{};

	[[nodiscard]] auto forward(Eigen::VectorXcd const& input) const
			-> Eigen::VectorXcd {
		return dense ? (*dense * input).eval()
		             : (left * diagonal.asDiagonal() * (right.adjoint() * input))
		                   .eval();
	}
	[[nodiscard]] auto adjoint(Eigen::VectorXcd const& input) const
			-> Eigen::VectorXcd {
		return dense ? (dense->adjoint() * input).eval()
		             : (right * diagonal.conjugate().asDiagonal() *
		                (left.adjoint() * input))
		                   .eval();
	}
	[[nodiscard]] auto matrix() const -> Eigen::MatrixXcd {
		if (dense)
			return *dense;
		return (left * diagonal.asDiagonal() * right.adjoint()).eval();
	}
};

[[nodiscard]] auto make_reference_action(TransformReference const& reference)
		-> std::expected<ReferenceAction, GuaranteeError> {
	if (auto const* dense = std::get_if<DenseReferenceOperator>(&reference)) {
		if (dense->value.rows() <= 0 || dense->value.cols() <= 0 ||
		    !dense->value.array().isFinite().all()) {
			return std::unexpected(GuaranteeError::InvalidReference);
		}
		return ReferenceAction{.dense = dense->value,
		                       .left = {},
		                       .right = {},
		                       .diagonal = {},
		                       .rows = dense->value.rows(),
		                       .columns = dense->value.cols()};
	}
	auto const& value = std::get<SVDPolynomialReference>(reference);
	if (value.normalized_source.rows() <= 0 ||
	    value.normalized_source.cols() <= 0 || !value.polynomial ||
	    !value.normalized_source.array().isFinite().all() ||
	    (value.parity != GQSVTParity::Odd && value.parity != GQSVTParity::Even)) {
		return std::unexpected(GuaranteeError::InvalidReference);
	}
	auto decomposition = Eigen::JacobiSVD<Eigen::MatrixXcd>{
			value.normalized_source, Eigen::ComputeFullU | Eigen::ComputeFullV};
	if (decomposition.info() != Eigen::Success) {
		return std::unexpected(GuaranteeError::SVDNonconvergence);
	}
	auto const& singular = decomposition.singularValues();
	auto const k = singular.size();
	if (value.parity == GQSVTParity::Odd) {
		auto const zero = value.polynomial(0.0);
		if (!std::isfinite(zero.real()) || !std::isfinite(zero.imag()) ||
		    zero != std::complex<double>{}) {
			return std::unexpected(GuaranteeError::InvalidReference);
		}
		auto diagonal = Eigen::VectorXcd{k};
		for (Eigen::Index index = 0; index < k; ++index) {
			diagonal(index) = value.polynomial(singular(index));
		}
		if (!diagonal.array().isFinite().all()) {
			return std::unexpected(GuaranteeError::InvalidReference);
		}
		return ReferenceAction{.dense = std::nullopt,
		                       .left = decomposition.matrixU().leftCols(k).eval(),
		                       .right = decomposition.matrixV().leftCols(k).eval(),
		                       .diagonal = std::move(diagonal),
		                       .rows = value.normalized_source.rows(),
		                       .columns = value.normalized_source.cols()};
	}
	auto const zero = value.polynomial(0.0);
	if (!std::isfinite(zero.real()) || !std::isfinite(zero.imag())) {
		return std::unexpected(GuaranteeError::InvalidReference);
	}
	auto diagonal =
			Eigen::VectorXcd::Constant(value.normalized_source.cols(), zero).eval();
	for (Eigen::Index index = 0; index < k; ++index) {
		diagonal(index) = value.polynomial(singular(index));
	}
	if (!diagonal.array().isFinite().all()) {
		return std::unexpected(GuaranteeError::InvalidReference);
	}
	return ReferenceAction{.dense = std::nullopt,
	                       .left = decomposition.matrixV(),
	                       .right = decomposition.matrixV(),
	                       .diagonal = std::move(diagonal),
	                       .rows = value.normalized_source.cols(),
	                       .columns = value.normalized_source.cols()};
}

[[nodiscard]] auto spectral_norm(Eigen::MatrixXcd const& matrix)
		-> std::expected<double, GuaranteeError> {
	if (matrix.size() == 0) {
		return std::unexpected(GuaranteeError::InvalidReference);
	}
	auto decomposition = Eigen::JacobiSVD<Eigen::MatrixXcd>{matrix};
	if (decomposition.info() != Eigen::Success) {
		return std::unexpected(GuaranteeError::SVDNonconvergence);
	}
	auto const result = decomposition.singularValues().maxCoeff();
	if (!std::isfinite(result)) {
		return std::unexpected(GuaranteeError::InvalidReference);
	}
	return result;
}

[[nodiscard]] auto validate_request(LogicalSubspaceLayout const& input,
                                    LogicalSubspaceLayout const& output,
                                    ReferenceAction const& reference,
                                    ErrorEstimationOptions const& options)
		-> std::expected<void, GuaranteeError> {
	auto const input_dimension = input.isometry()->value().cols();
	auto const output_dimension = output.isometry()->value().cols();
	if (reference.rows != output_dimension ||
	    reference.columns != input_dimension) {
		return std::unexpected(GuaranteeError::DimensionMismatch);
	}
	auto const logical_dimension =
			static_cast<std::size_t>(std::max(input_dimension, output_dimension));
	if (logical_dimension > options.dense_dimension_limit &&
	    (options.probes == 0U || options.power_iterations == 0U)) {
		return std::unexpected(GuaranteeError::InvalidOptions);
	}
	return {};
}

[[nodiscard]] auto estimate(std::unique_ptr<PreparedLogicalMap> map,
                            ReferenceAction reference,
                            ErrorEstimationOptions const& options,
                            TransformRoute route,
                            detail::DiagnosticTelemetry* telemetry = nullptr)
		-> std::expected<EmpiricalTransformEvidence, GuaranteeError> {
	auto const input_dimension = map->input->isometry()->value().cols();
	auto const output_dimension = map->output->isometry()->value().cols();
	auto const logical_dimension =
			static_cast<std::size_t>(std::max(input_dimension, output_dimension));
	auto owner = ScopedQureg{static_cast<int>(map->qubits), telemetry};
	if (logical_dimension <= options.dense_dimension_limit) {
		auto actual = Eigen::MatrixXcd{output_dimension, input_dimension};
		for (Eigen::Index column = 0; column < input_dimension; ++column) {
			auto basis = Eigen::VectorXcd::Zero(input_dimension).eval();
			basis(column) = 1.0;
			auto applied = apply(*map, owner.get(), basis, false);
			if (!applied)
				return std::unexpected(applied.error());
			actual.col(column) = *applied;
		}
		auto observed = spectral_norm((actual - reference.matrix()).eval());
		if (!observed)
			return std::unexpected(observed.error());
		return EmpiricalTransformEvidence{
				.observed_error = *observed,
				.method = EmpiricalMethod::DenseSpectralNorm,
				.seed = options.seed,
				.probes = 0U,
				.iterations = 0U,
				.route = route,
				.certified_upper_bound = false};
	}
	auto error = detail::OperatorErrorAction{
			.input_dimension = input_dimension,
			.output_dimension = output_dimension,
			.forward = [&](Eigen::VectorXcd const& input)
					-> std::expected<Eigen::VectorXcd, GuaranteeError> {
				auto transformed = apply(*map, owner.get(), input, false);
				if (!transformed) {
					return std::unexpected(transformed.error());
				}
				if (map->failure == detail::DiagnosticFailurePoint::ReferenceForward) {
					return std::unexpected(GuaranteeError::InvalidReference);
				}
				return (*transformed - reference.forward(input)).eval();
			},
			.adjoint = [&](Eigen::VectorXcd const& input)
					-> std::expected<Eigen::VectorXcd, GuaranteeError> {
				auto transformed = apply(*map, owner.get(), input, true);
				if (!transformed) {
					return std::unexpected(transformed.error());
				}
				if (map->failure == detail::DiagnosticFailurePoint::ReferenceAdjoint) {
					return std::unexpected(GuaranteeError::InvalidReference);
				}
				return (*transformed - reference.adjoint(input)).eval();
			},
	};
	return detail::estimate_randomized_operator_error(error, options, route);
}

[[nodiscard]] auto validate_options(ErrorEstimationOptions const& options)
		-> std::expected<void, GuaranteeError> {
	if (!options.enabled) {
		return std::unexpected(GuaranteeError::DiagnosticsDisabled);
	}
	if (options.dense_dimension_limit > 64U) {
		return std::unexpected(GuaranteeError::InvalidOptions);
	}
	return {};
}

[[nodiscard]] auto estimate_generalized_impl(
		GQSVTTransform const& transform,
		QuESTExecutor const& executor,
		TransformReference const& reference,
		ErrorEstimationOptions const& options,
		detail::DiagnosticTelemetry* telemetry = nullptr,
		detail::DiagnosticFailurePoint failure =
				detail::DiagnosticFailurePoint::None)
		-> std::expected<EmpiricalTransformEvidence, GuaranteeError> {
	if (auto valid = validate_options(options); !valid)
		return std::unexpected(valid.error());
	auto route = route_of(transform);
	if (!route)
		return std::unexpected(route.error());
	auto const svd_supported =
			transform.route() != GQSVTStrategy::DirectHermitian &&
			!(transform.route() == GQSVTStrategy::Hermitianized &&
	      transform.parity() == GQSVTParity::None);
	if (auto valid =
	        validate_reference_route(reference,
	                                 transform.parity() == GQSVTParity::None
	                                     ? std::optional<GQSVTParity>{}
	                                     : std::optional{transform.parity()},
	                                 svd_supported);
	    !valid) {
		return std::unexpected(valid.error());
	}
	auto action = make_reference_action(reference);
	if (!action)
		return std::unexpected(action.error());
	auto const& contract = transform.postselection();
	auto output = contract.output() ? *contract.output() : contract.input();
	if (auto valid =
	        validate_request(*contract.input(), *output, *action, options);
	    !valid) {
		return std::unexpected(valid.error());
	}
	auto map = prepare_map(transform.circuit(), contract.input(), output,
	                       contract.continuation(), executor, telemetry, failure);
	if (!map)
		return std::unexpected(map.error());
	return estimate(std::move(*map), std::move(*action), options, *route,
	                telemetry);
}

}  // namespace

namespace detail {

auto apply_prepared_logical_map(GQSVTTransform const& transform,
                                QuESTExecutor const& executor,
                                Eigen::VectorXcd const& input,
                                LogicalMapOrientation orientation)
		-> std::expected<Eigen::VectorXcd, GuaranteeError> {
	auto const& contract = transform.postselection();
	auto output = contract.output() ? *contract.output() : contract.input();
	auto const& source = orientation == LogicalMapOrientation::Adjoint
	                         ? *output
	                         : *contract.input();
	if (input.size() != source.isometry()->value().cols()) {
		return std::unexpected(GuaranteeError::DimensionMismatch);
	}
	auto map = prepare_map(transform.circuit(), contract.input(), output,
	                       contract.continuation(), executor);
	if (!map) {
		return std::unexpected(map.error());
	}
	auto owner = ScopedQureg{static_cast<int>((*map)->qubits)};
	return apply(**map, owner.get(), input,
	             orientation == LogicalMapOrientation::Adjoint);
}

auto estimate_empirical_transform_observed(
		GQSVTTransform const& transform,
		QuESTExecutor const& executor,
		TransformReference const& reference,
		ErrorEstimationOptions const& options,
		DiagnosticTelemetry& telemetry,
		DiagnosticFailurePoint failure)
		-> std::expected<EmpiricalTransformEvidence, GuaranteeError> {
	return estimate_generalized_impl(transform, executor, reference, options,
	                                 &telemetry, failure);
}

}  // namespace detail

auto estimate_empirical_transform(QSVTTransform const& transform,
                                  QuESTExecutor const& executor,
                                  TransformReference const& reference,
                                  ErrorEstimationOptions const& options)
		-> std::expected<EmpiricalTransformEvidence, GuaranteeError> {
	if (auto valid = validate_options(options); !valid)
		return std::unexpected(valid.error());
	auto const parity =
			(transform.degree() % 2U) == 0U ? GQSVTParity::Even : GQSVTParity::Odd;
	if (auto valid = validate_reference_route(reference, parity, true); !valid)
		return std::unexpected(valid.error());
	auto action = make_reference_action(reference);
	if (!action)
		return std::unexpected(action.error());
	if (auto valid =
	        validate_request(*transform.input_layout(),
	                         *transform.output_layout(), *action, options);
	    !valid) {
		return std::unexpected(valid.error());
	}
	auto map = prepare_map(transform.circuit(), transform.input_layout(),
	                       transform.output_layout(), std::nullopt, executor);
	if (!map)
		return std::unexpected(map.error());
	return estimate(std::move(*map), std::move(*action), options,
	                TransformRoute::Standard);
}

auto estimate_empirical_transform(GQSVTTransform const& transform,
                                  QuESTExecutor const& executor,
                                  TransformReference const& reference,
                                  ErrorEstimationOptions const& options)
		-> std::expected<EmpiricalTransformEvidence, GuaranteeError> {
	return estimate_generalized_impl(transform, executor, reference, options);
}

}  // namespace qsvt_tools::analysis
