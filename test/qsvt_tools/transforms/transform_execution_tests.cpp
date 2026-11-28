#include <backend/quest/detail/isometry_projector.hpp>
#include <backend/quest/detail/prepared_transform_stages.hpp>
#include <backend/quest/detail/statevector.hpp>
#include <backend/quest/detail/transform_native.hpp>
#include <backend/quest/detail/transform_preparation.hpp>
#include <backend/quest/detail/transform_transaction.hpp>
#include <backend/quest_transforms.hpp>
#include <circuit/expression.hpp>
#include <circuit/freeze.hpp>
#include <circuit/payloads.hpp>
#include <encoding/block_encoding.hpp>
#include <gates/gates.hpp>
#include <gqsvt.hpp>
#include <qsvt.hpp>
#include <transform.hpp>

#include <transforms/projected_encoding_factory_access.hpp>

#include "backend/quest/detail/preparation_transaction.hpp"
#include "support/failing_native_api.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cfenv>
#include <cmath>
#include <complex>
#include <concepts>
#include <cstddef>
#include <Eigen/Core>
#include <expected>
#include <limits>
#include <memory>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

using qsvt_tools::PostselectionContinuation;
using qsvt_tools::PostselectionResult;
using qsvt_tools::backend::quest::PreparedTransform;
using qsvt_tools::backend::quest::PreparedTransformStats;
using qsvt_tools::backend::quest::QuESTExecutor;
using qsvt_tools::block_encoding::BlockEncoding;
using TransformExecutionError = qsvt_tools::backend::quest::QuestTransformError;

struct DenseOnlyTransformApi final {
	using CompMatrix =
			qsvt_tools::backend::quest::detail::testing::FakeCompMatrix;
	using DiagMatrix =
			qsvt_tools::backend::quest::detail::testing::FakeDiagMatrix;

	[[nodiscard]] auto environment_active() const noexcept -> bool;
	[[nodiscard]] auto create_comp_matrix(std::uint32_t)
			-> std::expected<CompMatrix,
	                     qsvt_tools::backend::quest::detail::NativeError>;
	[[nodiscard]] auto write_comp(CompMatrix&, std::size_t, std::size_t, qcomp)
			-> std::expected<void, qsvt_tools::backend::quest::detail::NativeError>;
	[[nodiscard]] auto sync_comp(CompMatrix&)
			-> std::expected<void, qsvt_tools::backend::quest::detail::NativeError>;
	[[nodiscard]] auto comp_unitary_flag_identity(CompMatrix const&)
			const noexcept -> qsvt_tools::backend::quest::detail::UnitaryFlagIdentity;
	void invalidate_comp_unitary(CompMatrix&) noexcept;
	void destroy_comp(CompMatrix&) noexcept;
	[[nodiscard]] auto apply_basis_projector(Qureg,
	                                         std::span<int>,
	                                         std::span<int>)
			-> std::expected<void, qsvt_tools::backend::quest::detail::NativeError>;
	[[nodiscard]] auto left_apply_comp(Qureg, std::span<int>, CompMatrix const&)
			-> std::expected<void, qsvt_tools::backend::quest::detail::NativeError>;
	[[nodiscard]] auto left_apply_diag(Qureg, std::span<int>, DiagMatrix const&)
			-> std::expected<void, qsvt_tools::backend::quest::detail::NativeError>;
	[[nodiscard]] auto total_probability(Qureg)
			-> std::expected<double, qsvt_tools::backend::quest::detail::NativeError>;
	[[nodiscard]] auto scale_statevector(Qureg, double)
			-> std::expected<void, qsvt_tools::backend::quest::detail::NativeError>;
};

static_assert(qsvt_tools::backend::quest::detail::NativeCompMatrApi<
							DenseOnlyTransformApi>);
static_assert(!qsvt_tools::backend::quest::detail::NativeDiagMatrApi<
							DenseOnlyTransformApi>);
static_assert(!qsvt_tools::backend::quest::detail::TransformNativeApi<
							DenseOnlyTransformApi>);

class ScopedQureg final {
 public:
	explicit ScopedQureg(int qubits, bool density = false)
			: value_{density ? createDensityQureg(qubits) : createQureg(qubits)} {}
	~ScopedQureg() { destroyQureg(value_); }
	ScopedQureg(ScopedQureg const&) = delete;
	auto operator=(ScopedQureg const&) -> ScopedQureg& = delete;
	[[nodiscard]] auto get() noexcept -> Qureg& { return value_; }

 private:
	Qureg value_;
};

class ScopedRoundingMode final {
 public:
	explicit ScopedRoundingMode(int mode) : previous_{std::fegetround()} {
		REQUIRE(std::fesetround(mode) == 0);
	}
	~ScopedRoundingMode() { static_cast<void>(std::fesetround(previous_)); }
	ScopedRoundingMode(ScopedRoundingMode const&) = delete;
	auto operator=(ScopedRoundingMode const&) -> ScopedRoundingMode& = delete;

 private:
	int previous_{};
};

auto amplitudes(Qureg& qureg) -> std::vector<qcomp> {
	return getQuregAmps(qureg, 0, qureg.numAmps);
}

auto density_amplitudes(Qureg& qureg) -> std::vector<std::vector<qcomp>> {
	auto const dimension = qindex{1} << qureg.numQubits;
	return getDensityQuregAmps(qureg, 0, 0, dimension, dimension);
}

auto set_amplitudes(Qureg& qureg, Eigen::VectorXcd const& values) -> void {
	auto native = std::vector<qcomp>{};
	native.reserve(static_cast<std::size_t>(values.size()));
	std::ranges::transform(values, std::back_inserter(native),
	                       [](std::complex<double> value) {
													 return qcomp{value.real(), value.imag()};
												 });
	setQuregAmps(qureg, 0, native);
}

auto as_eigen(Qureg& qureg) -> Eigen::VectorXcd {
	auto const native = amplitudes(qureg);
	auto result = Eigen::VectorXcd{static_cast<Eigen::Index>(native.size())};
	std::ranges::transform(native, result.begin(), [](qcomp value) {
		return std::complex<double>{std::real(value), std::imag(value)};
	});
	return result;
}

auto distinct_source() -> BlockEncoding<Eigen::MatrixXcd> {
	auto constexpr inverse_sqrt_two = 0.707106781186547524400844362104849039;
	auto left = Eigen::MatrixXcd::Zero(2, 1).eval();
	left(0, 0) = inverse_sqrt_two;
	left(1, 0) = inverse_sqrt_two;
	auto right = Eigen::MatrixXcd::Zero(2, 1).eval();
	right(0, 0) = inverse_sqrt_two;
	right(1, 0) = std::complex<double>{0.0, inverse_sqrt_two};
	return {.U = Eigen::Matrix2cd::Identity(),
	        .PiL = std::move(left),
	        .PiR = std::move(right),
	        .alpha = 1.0};
}

auto coordinate_source() -> BlockEncoding<Eigen::MatrixXcd> {
	auto isometry = Eigen::MatrixXcd::Zero(2, 1).eval();
	isometry(0, 0) = 1.0;
	return {
			.U = Eigen::Matrix2cd::Identity(),
			.PiL = isometry,
			.PiR = std::move(isometry),
			.alpha = 1.0,
	};
}

auto coordinate_oracle_encoding()
		-> qsvt_tools::encoding::ProjectedUnitaryEncodingCircuit {
	auto projector = qsvt_tools::circuit::make_projector(
			qsvt_tools::circuit::CoordinateProjector{.dimension = 2U,
	                                             .basis_indices = {0U}});
	REQUIRE(projector);
	auto oracle = qsvt_tools::circuit::freeze(
			qsvt_tools::circuit::gate(qsvt_tools::gates::ProjectorReflection{
					{qsvt_tools::circuit::Qubit{0U}}, *projector}),
			qsvt_tools::circuit::RegisterShape{1U});
	REQUIRE(oracle);

	auto isometry_value = Eigen::MatrixXcd::Zero(2, 1).eval();
	isometry_value(0, 0) = 1.0;
	auto isometry = qsvt_tools::circuit::make_isometry(isometry_value);
	REQUIRE(isometry);
	auto ancillas = qsvt_tools::circuit::Controls::make(
			std::span<qsvt_tools::circuit::Control const>{});
	REQUIRE(ancillas);
	auto layout =
			qsvt_tools::encoding::detail::ProjectedEncodingFactoryAccess::layout(
					std::move(*ancillas), std::vector{qsvt_tools::circuit::Qubit{0U}},
					*isometry, *projector);
	auto left =
			qsvt_tools::encoding::detail::ProjectedEncodingFactoryAccess::subspace(
					std::move(layout), *projector);
	auto right = left;
	auto guarantee =
			std::make_shared<qsvt_tools::analysis::BlockEncodingGuarantee const>(
					qsvt_tools::analysis::BlockEncodingGuarantee{
							.alpha = 1.0,
							.provenance = "coordinate oracle aggregation fixture",
					});
	return qsvt_tools::encoding::detail::ProjectedEncodingFactoryAccess::encoding(
			std::move(*oracle), std::move(left), std::move(right), 1.0, 1U, true, 0.0,
			0.0, std::move(guarantee));
}

auto identity_controls(qsvt_tools::GQSVTParity parity)
		-> qsvt_tools::GQSVTControls {
	auto sequence = qsp_tools::solvers::GQSPControlSequence<double>{
			.gates = {Eigen::Matrix2cd::Identity(), Eigen::Matrix2cd::Identity()},
	};
	auto result = parity == qsvt_tools::GQSVTParity::Even
	                  ? qsvt_tools::GQSVTControls::reduced_even(sequence)
	                  : qsvt_tools::GQSVTControls::reduced_odd(sequence);
	REQUIRE(result.has_value());
	return std::move(*result);
}

auto multiplication_transform(qsvt_tools::GQSVTParity parity)
		-> qsvt_tools::GQSVTTransform {
	auto encoding = qsvt_tools::encoding::from_block_encoding(distinct_source());
	REQUIRE(encoding.has_value());
	auto controls = identity_controls(parity);
	auto result = qsvt_tools::create_gqsvt_transform(
			*encoding, controls,
			parity == qsvt_tools::GQSVTParity::Even
					? qsvt_tools::GQSVTPostselection::Even
					: qsvt_tools::GQSVTPostselection::Odd,
			qsvt_tools::GQSVTStrategy::Multiplication);
	REQUIRE(result.has_value());
	return std::move(*result);
}

auto right_input() -> Eigen::VectorXcd {
	auto constexpr inverse_sqrt_two = 0.707106781186547524400844362104849039;
	auto result = Eigen::VectorXcd::Zero(8).eval();
	result(0) = inverse_sqrt_two;
	result(4) = std::complex<double>{0.0, inverse_sqrt_two};
	return result;
}

auto expected_even() -> Eigen::VectorXcd {
	return (0.5 * right_input()).eval();
}

auto expected_odd() -> Eigen::VectorXcd {
	auto constexpr inverse_sqrt_two = 0.707106781186547524400844362104849039;
	auto result = Eigen::VectorXcd::Zero(8).eval();
	auto const value = std::complex<double>{1.0, 1.0} * (inverse_sqrt_two / 4.0);
	result(0) = value;
	result(4) = value;
	return result;
}

auto direct_none_transform() -> qsvt_tools::GQSVTTransform {
	auto left = Eigen::MatrixXcd::Zero(2, 1).eval();
	left(0, 0) = 1.0;
	auto source = BlockEncoding<Eigen::MatrixXcd>{
			.U = Eigen::Matrix2cd::Identity(),
			.PiL = left,
			.PiR = std::move(left),
			.alpha = 1.0,
	};
	auto encoding = qsvt_tools::encoding::from_block_encoding(source);
	REQUIRE(encoding.has_value());
	auto controls = qsvt_tools::GQSVTControls::direct(
			qsp_tools::solvers::GQSPControlSequence<double>{
					.gates = {Eigen::Matrix2cd::Identity()},
			});
	REQUIRE(controls.has_value());
	auto transform = qsvt_tools::create_gqsvt_transform(
			*encoding, *controls, qsvt_tools::GQSVTPostselection::None,
			qsvt_tools::GQSVTStrategy::DirectHermitian);
	REQUIRE(transform.has_value());
	return std::move(*transform);
}

static_assert(std::is_final_v<PostselectionContinuation>);
static_assert(!std::default_initializable<PostselectionContinuation>);
static_assert(!std::is_aggregate_v<PostselectionContinuation>);

static_assert(std::is_final_v<PreparedTransform>);
static_assert(!std::default_initializable<PreparedTransform>);
static_assert(!std::copy_constructible<PreparedTransform>);
static_assert(!std::is_copy_assignable_v<PreparedTransform>);
static_assert(std::is_nothrow_move_constructible_v<PreparedTransform>);
static_assert(std::is_nothrow_move_assignable_v<PreparedTransform>);

static_assert(requires(qsvt_tools::PostselectionContract const& contract) {
	{
		contract.continuation()
	} -> std::same_as<std::optional<PostselectionContinuation> const&>;
});

static_assert(requires(PreparedTransform& prepared,
                       PreparedTransform const& const_prepared,
                       QuESTExecutor const& executor,
                       qsvt_tools::GQSVTTransform const& transform,
                       Qureg& qureg,
                       PostselectionResult const& result) {
	{
		qsvt_tools::backend::quest::prepare(executor, transform)
	} -> std::same_as<std::expected<PreparedTransform, TransformExecutionError>>;
	{
		qsvt_tools::backend::quest::execute(executor, transform, qureg)
	}
	-> std::same_as<std::expected<PostselectionResult, TransformExecutionError>>;
	{
		qsvt_tools::backend::quest::condition(qureg, result)
	} -> std::same_as<std::expected<void, TransformExecutionError>>;
	{
		prepared.execute(qureg)
	}
	-> std::same_as<std::expected<PostselectionResult, TransformExecutionError>>;
	{ const_prepared.valid() } noexcept -> std::same_as<bool>;
	{ const_prepared.stats() } noexcept -> std::same_as<PreparedTransformStats>;
	{
		const_prepared.required_qubits()
	} noexcept -> std::same_as<std::optional<std::uint32_t>>;
});

TEST_CASE("postselection result reports the absolute final probability",
          "[postselection][multiplication][public-contract]") {
	auto const result = PostselectionResult{
			.input_probability = 0.25,
			.output_probability = 0.03125,
	};
	CHECK(result.success_probability() == 0.03125);
}

TEST_CASE(
		"prepared transform statistics separate circuit and projector storage",
		"[postselection][multiplication][public-contract]") {
	auto const stats = PreparedTransformStats{
			.prepared_programs = 1U,
			.logical_unitary_stages = 2U,
			.main_instruction_count = 16U,
			.continuation_instruction_count = 1U,
			.unique_projectors = 2U,
			.projector_cache_hits = 1U,
			.native_projector_compilations = 2U,
			.native_projector_host_element_bytes = 160U,
			.structured_scratch_matrices = 1U,
			.resident_scratch_element_bytes = 64U,
			.transform_owner_host_bytes = 128U,
			.total_modeled_prepared_host_bytes = 352U,
			.host_model_arithmetic_complete = true,
			.overflow = false,
	};
	CHECK(stats.prepared_programs == 1U);
	CHECK(stats.logical_unitary_stages == 2U);
	CHECK(stats.main_instruction_count == 16U);
	CHECK(stats.continuation_instruction_count == 1U);
	CHECK(stats.unique_projectors == 2U);
	CHECK(stats.projector_cache_hits == 1U);
	CHECK(stats.native_projector_compilations == 2U);
	CHECK(stats.native_projector_host_element_bytes == 160U);
	CHECK(stats.structured_scratch_matrices == 1U);
	CHECK(stats.resident_scratch_element_bytes == 64U);
	CHECK(stats.transform_owner_host_bytes == 128U);
	CHECK(stats.total_modeled_prepared_host_bytes == 352U);
	CHECK(stats.host_model_arithmetic_complete);
	CHECK_FALSE(stats.overflow);
}

TEST_CASE("generalized preparation retains its QuEST cause",
          "[postselection][errors][prepare][structured]") {
	auto transform = multiplication_transform(qsvt_tools::GQSVTParity::Odd);
	auto rejected = std::optional<
			std::expected<PreparedTransform, TransformExecutionError>>{};
	{
		auto rounding = ScopedRoundingMode{FE_DOWNWARD};
		rejected.emplace(
				qsvt_tools::backend::quest::prepare(QuESTExecutor{}, transform));
	}

	REQUIRE(rejected);
	REQUIRE_FALSE(*rejected);
	CHECK(rejected->error().context.code ==
	      qsvt_tools::TransformExecutionErrorCode::resource_preparation_failed);
	auto const* cause = std::get_if<qsvt_tools::backend::quest::PrepareError>(
			&rejected->error().cause);
	REQUIRE(cause != nullptr);
	CHECK(cause->code == qsvt_tools::backend::quest::PrepareErrorCode::
	                         quest_validation_incompatible);
	CHECK(cause->detail.find("numeric environment") != std::string::npos);
}

TEST_CASE("generalized execution retains an instruction-indexed QuEST cause",
          "[postselection][errors][execute][structured][failure-injection]") {
	namespace detail = qsvt_tools::backend::quest::detail;
	auto transform = multiplication_transform(qsvt_tools::GQSVTParity::Odd);
	auto stages = detail::prepare_transform_stages(QuESTExecutor{}, transform);
	REQUIRE(stages);
	REQUIRE((*stages)->program);
	REQUIRE(detail::testing::inject_preflight_fault(
			*(*stages)->program,
			detail::testing::PreparedPreflightFault::malformed_target_slice));

	auto owner = ScopedQureg{3};
	initZeroState(owner.get());
	auto const before = amplitudes(owner.get());
	auto failed = detail::execute_transform_stages(**stages, owner.get());

	REQUIRE_FALSE(failed);
	CHECK(failed.error().context.code ==
	      qsvt_tools::TransformExecutionErrorCode::circuit_execution_failed);
	auto const* cause = std::get_if<qsvt_tools::backend::quest::ExecutionError>(
			&failed.error().cause);
	REQUIRE(cause != nullptr);
	CHECK(
			cause->code ==
			qsvt_tools::backend::quest::ExecutionErrorCode::invalid_prepared_circuit);
	CHECK(cause->instruction_index == 0U);
	CHECK(cause->detail == "prepared operand slice exceeds its backing buffer");
	CHECK(amplitudes(owner.get()) == before);
}

TEST_CASE("multiplication execution preserves the absolute staged probability",
          "[postselection][multiplication][quest][dense]") {
	for (auto const parity :
	     {qsvt_tools::GQSVTParity::Even, qsvt_tools::GQSVTParity::Odd}) {
		auto transform = multiplication_transform(parity);
		auto prepared =
				qsvt_tools::backend::quest::prepare(QuESTExecutor{}, transform);
		REQUIRE(prepared.has_value());
		CHECK(prepared->required_qubits() == 3U);
		auto const stats = prepared->stats();
		CHECK(stats.prepared_programs == 1U);
		CHECK(stats.logical_unitary_stages ==
		      (parity == qsvt_tools::GQSVTParity::Odd ? 2U : 1U));
		CHECK(stats.continuation_instruction_count ==
		      (parity == qsvt_tools::GQSVTParity::Odd ? 1U : 0U));
		CHECK(stats.shared_program.native_matrix_compilations == 2U);
		CHECK(stats.shared_program.native_matrix_cache_hits ==
		      (parity == qsvt_tools::GQSVTParity::Odd ? 1U : 0U));
		CHECK(stats.unique_projectors ==
		      (parity == qsvt_tools::GQSVTParity::Odd ? 2U : 1U));
		CHECK(stats.projector_cache_hits == 1U);
		CHECK(stats.total_modeled_prepared_host_bytes >=
		      stats.shared_program.total_modeled_prepared_host_bytes);
		CHECK(stats.total_modeled_prepared_host_bytes >=
		      stats.native_projector_host_element_bytes);
		CHECK(stats.transform_owner_host_bytes > 0U);
		CHECK(stats.host_model_arithmetic_complete);
		CHECK_FALSE(stats.overflow);

		auto register_owner = ScopedQureg{3};
		set_amplitudes(register_owner.get(), right_input());
		auto result = prepared->execute(register_owner.get());
		REQUIRE(result.has_value());
		CHECK(std::abs(result->input_probability - 1.0) < 5e-12);
		auto const expected = parity == qsvt_tools::GQSVTParity::Even
		                          ? expected_even()
		                          : expected_odd();
		auto const expected_probability =
				parity == qsvt_tools::GQSVTParity::Even ? 0.25 : 0.125;
		CHECK(std::abs(result->output_probability - expected_probability) < 5e-11);
		CHECK(as_eigen(register_owner.get()).isApprox(expected, 5e-11));
	}
}

TEST_CASE(
		"degree-zero odd stages share one source cache and structural projector",
		"[postselection][multiplication][resources][coordinate]") {
	auto encoding =
			qsvt_tools::encoding::from_block_encoding(coordinate_source());
	REQUIRE(encoding.has_value());
	auto sequence = qsp_tools::solvers::GQSPControlSequence<double>{
			.gates = {Eigen::Matrix2cd::Identity()},
	};
	auto controls = qsvt_tools::GQSVTControls::reduced_odd(sequence);
	REQUIRE(controls.has_value());
	auto transform = qsvt_tools::create_gqsvt_transform(
			*encoding, *controls, qsvt_tools::GQSVTPostselection::Odd,
			qsvt_tools::GQSVTStrategy::Multiplication);
	REQUIRE(transform.has_value());
	auto prepared =
			qsvt_tools::backend::quest::prepare(QuESTExecutor{}, *transform);
	REQUIRE(prepared.has_value());
	auto const stats = prepared->stats();
	CHECK(stats.prepared_programs == 1U);
	CHECK(stats.logical_unitary_stages == 2U);
	CHECK(stats.main_instruction_count == 2U);
	CHECK(stats.continuation_instruction_count == 1U);
	CHECK(stats.shared_program.native_matrix_compilations == 1U);
	CHECK(stats.shared_program.native_matrix_cache_hits == 0U);
	CHECK(stats.unique_projectors == 1U);
	CHECK(stats.native_projector_compilations == 1U);
	CHECK(stats.native_projector_host_element_bytes == 2U * sizeof(qcomp));
}

TEST_CASE("prepared transform aggregates coordinate calls across both stages",
          "[postselection][multiplication][coordinate][telemetry]") {
	auto controls = identity_controls(qsvt_tools::GQSVTParity::Odd);
	auto transform = qsvt_tools::create_gqsvt_transform(
			coordinate_oracle_encoding(), controls,
			qsvt_tools::GQSVTPostselection::Odd,
			qsvt_tools::GQSVTStrategy::Multiplication);
	REQUIRE(transform);
	auto prepared =
			qsvt_tools::backend::quest::prepare(QuESTExecutor{}, *transform);
	REQUIRE(prepared);
	auto const before = prepared->stats();
	REQUIRE(before.main_instruction_count > 0U);
	REQUIRE(before.continuation_instruction_count > 0U);
	CHECK(before.shared_program.coordinate_projector_compilations == 1U);
	CHECK(before.shared_program.coordinate_projector_cache_hits == 4U);
	CHECK(before.shared_program.predicted_coordinate_native_calls == 5U);
	CHECK(before.last_execution.coordinate_native_calls == 0U);

	auto const required_qubits = prepared->required_qubits();
	REQUIRE(required_qubits);
	auto owner = ScopedQureg{static_cast<int>(*required_qubits)};
	initZeroState(owner.get());
	REQUIRE(prepared->execute(owner.get()));
	auto const after = prepared->stats();
	CHECK(after.last_execution.coordinate_native_calls == 5U);
	CHECK(after.last_execution.coordinate_native_calls ==
	      after.shared_program.predicted_coordinate_native_calls);
}

TEST_CASE("conditioning is explicit and stale-safe",
          "[postselection][multiplication][conditioning]") {
	auto transform = multiplication_transform(qsvt_tools::GQSVTParity::Odd);
	auto owner = ScopedQureg{3};
	set_amplitudes(owner.get(), right_input());
	auto executed = qsvt_tools::backend::quest::execute(QuESTExecutor{},
	                                                    transform, owner.get());
	REQUIRE(executed.has_value());
	REQUIRE(std::abs(executed->output_probability - 0.125) < 5e-11);

	auto conditioned =
			qsvt_tools::backend::quest::condition(owner.get(), *executed);
	REQUIRE(conditioned.has_value());
	CHECK(std::abs(calcTotalProb(owner.get()) - 1.0) < 5e-12);
	auto const expected = (expected_odd() / std::sqrt(0.125)).eval();
	CHECK(as_eigen(owner.get()).isApprox(expected, 5e-11));

	auto const before_stale = amplitudes(owner.get());
	auto stale = qsvt_tools::backend::quest::condition(owner.get(), *executed);
	REQUIRE_FALSE(stale.has_value());
	CHECK(stale.error().context.code ==
	      qsvt_tools::TransformExecutionErrorCode::stale_postselection_result);
	CHECK(amplitudes(owner.get()) == before_stale);
}

TEST_CASE("conditioning scales by the recorded probability within tolerance",
          "[postselection][conditioning][recorded-evidence]") {
	auto owner = ScopedQureg{1};
	auto initial = Eigen::VectorXcd::Zero(2).eval();
	initial(0) = 0.5;
	set_amplitudes(owner.get(), initial);
	auto constexpr recorded = 0.2501;
	auto conditioned = qsvt_tools::backend::quest::condition(
			owner.get(),
			PostselectionResult{.input_probability = 1.0,
	                        .output_probability = recorded},
			1e-3);
	REQUIRE(conditioned.has_value());
	auto const expected = (initial / std::sqrt(recorded)).eval();
	CHECK(as_eigen(owner.get()).isApprox(expected, 5e-15));
	CHECK(std::abs(calcTotalProb(owner.get()) - 0.25 / recorded) < 5e-15);
	CHECK(std::abs(calcTotalProb(owner.get()) - 1.0) > 1e-5);
}

TEST_CASE("conditioning preserves the register on every pre-scale rejection",
          "[postselection][conditioning][rejection]") {
	auto owner = ScopedQureg{1};
	auto state = Eigen::VectorXcd::Zero(2).eval();
	state(0) = 0.5;
	set_amplitudes(owner.get(), state);
	auto const before = amplitudes(owner.get());

	auto reject_unchanged = [&](PostselectionResult result, double tolerance,
	                            qsvt_tools::TransformExecutionErrorCode code) {
		auto rejected =
				qsvt_tools::backend::quest::condition(owner.get(), result, tolerance);
		REQUIRE_FALSE(rejected.has_value());
		CHECK(rejected.error().context.code == code);
		CHECK(amplitudes(owner.get()) == before);
	};
	auto const finite = PostselectionResult{
			.input_probability = 1.0,
			.output_probability = 0.25,
	};
	reject_unchanged(
			{.input_probability = -1.0, .output_probability = 0.25}, 1e-15,
			qsvt_tools::TransformExecutionErrorCode::invalid_probability);
	reject_unchanged(
			{.input_probability = 1.0,
	     .output_probability = std::numeric_limits<double>::quiet_NaN()},
			1e-15, qsvt_tools::TransformExecutionErrorCode::invalid_probability);
	reject_unchanged(
			finite, -1.0,
			qsvt_tools::TransformExecutionErrorCode::invalid_probability);
	reject_unchanged(
			finite, std::numeric_limits<double>::quiet_NaN(),
			qsvt_tools::TransformExecutionErrorCode::invalid_probability);
	reject_unchanged(
			{.input_probability = 1.0, .output_probability = 0.125}, 1e-15,
			qsvt_tools::TransformExecutionErrorCode::stale_postselection_result);

	auto zero = Eigen::VectorXcd::Zero(2).eval();
	set_amplitudes(owner.get(), zero);
	auto const zero_before = amplitudes(owner.get());
	auto rejected_zero = qsvt_tools::backend::quest::condition(
			owner.get(),
			PostselectionResult{.input_probability = 0.0, .output_probability = 0.0});
	REQUIRE_FALSE(rejected_zero.has_value());
	CHECK(rejected_zero.error().context.code ==
	      qsvt_tools::TransformExecutionErrorCode::zero_success_probability);
	CHECK(amplitudes(owner.get()) == zero_before);

	auto density = ScopedQureg{1, true};
	initZeroState(density.get());
	auto const density_before = density_amplitudes(density.get());
	auto rejected_density =
			qsvt_tools::backend::quest::condition(density.get(), finite);
	REQUIRE_FALSE(rejected_density.has_value());
	CHECK(rejected_density.error().context.code ==
	      qsvt_tools::TransformExecutionErrorCode::invalid_register);
	CHECK(density_amplitudes(density.get()) == density_before);
}

TEST_CASE(
		"None execution is pure unitary and does not project extraction metadata",
		"[postselection][none][quest][regression]") {
	auto transform = direct_none_transform();
	auto input = Eigen::VectorXcd::Zero(4).eval();
	input(0) = 0.5;
	input(2) = std::sqrt(3.0) / 2.0;

	auto expected_owner = ScopedQureg{2};
	set_amplitudes(expected_owner.get(), input);
	auto unitary =
			QuESTExecutor{}.execute(transform.circuit(), expected_owner.get());
	REQUIRE(unitary.has_value());

	auto actual_owner = ScopedQureg{2};
	set_amplitudes(actual_owner.get(), input);
	auto actual = qsvt_tools::backend::quest::execute(QuESTExecutor{}, transform,
	                                                  actual_owner.get());
	REQUIRE(actual.has_value());
	CHECK(std::abs(actual->input_probability - 1.0) < 5e-12);
	CHECK(std::abs(actual->output_probability - 1.0) < 5e-12);
	CHECK(as_eigen(actual_owner.get())
	          .isApprox(as_eigen(expected_owner.get()), 5e-12));
}

TEST_CASE("postselection rejects incompatible registers before mutation",
          "[postselection][multiplication][preflight]") {
	auto transform = multiplication_transform(qsvt_tools::GQSVTParity::Odd);
	auto prepared =
			qsvt_tools::backend::quest::prepare(QuESTExecutor{}, transform);
	REQUIRE(prepared.has_value());

	auto density = ScopedQureg{3, true};
	initZeroState(density.get());
	auto const density_before = density_amplitudes(density.get());
	auto density_result = prepared->execute(density.get());
	REQUIRE_FALSE(density_result.has_value());
	CHECK(density_result.error().context.code ==
	      qsvt_tools::TransformExecutionErrorCode::invalid_register);
	CHECK(density_amplitudes(density.get()) == density_before);

	auto oversized = ScopedQureg{4};
	initZeroState(oversized.get());
	auto const oversized_before = amplitudes(oversized.get());
	auto oversized_result = prepared->execute(oversized.get());
	REQUIRE_FALSE(oversized_result.has_value());
	CHECK(oversized_result.error().context.code ==
	      qsvt_tools::TransformExecutionErrorCode::invalid_register);
	CHECK(amplitudes(oversized.get()) == oversized_before);

	auto owner = ScopedQureg{3};
	initZeroState(owner.get());
	auto const before = amplitudes(owner.get());
	auto reject_malformed = [&](auto mutate) {
		auto malformed = owner.get();
		mutate(malformed);
		auto result = prepared->execute(malformed);
		REQUIRE_FALSE(result.has_value());
		CHECK(result.error().context.code ==
		      qsvt_tools::TransformExecutionErrorCode::invalid_register);
		CHECK(amplitudes(owner.get()) == before);
	};
	reject_malformed([](Qureg& value) { value.isDensityMatrix = 2; });
	reject_malformed([](Qureg& value) { value.numQubits = 0; });
	reject_malformed([](Qureg& value) { value.numQubits = 2; });
	reject_malformed([](Qureg& value) { value.numAmps -= 1; });
	reject_malformed([](Qureg& value) { value.logNumAmps -= 1; });
	reject_malformed([](Qureg& value) { value.numAmpsPerNode = 0; });
	reject_malformed([](Qureg& value) { value.numAmpsPerNode /= 2; });
	reject_malformed([](Qureg& value) { value.logNumAmpsPerNode -= 1; });
	reject_malformed([](Qureg& value) { value.isDistributed = 2; });
	reject_malformed([](Qureg& value) { value.isDistributed = 1; });
	reject_malformed([](Qureg& value) { value.numNodes = 2; });
	reject_malformed([](Qureg& value) { value.rank = 1; });
	reject_malformed([](Qureg& value) { value.logNumNodes = 1; });
	reject_malformed([](Qureg& value) { value.logNumColsPerNode = 1; });
	reject_malformed([](Qureg& value) { value.isMultithreaded = 2; });
	reject_malformed([](Qureg& value) { value.isGpuAccelerated = 2; });
	reject_malformed([](Qureg& value) {
		value.isGpuAccelerated = 1 - value.isGpuAccelerated;
	});
	reject_malformed([](Qureg& value) { value.cpuAmps = nullptr; });
}

TEST_CASE("prepared transform movement transfers staged native ownership",
          "[postselection][multiplication][resources]") {
	auto transform = multiplication_transform(qsvt_tools::GQSVTParity::Odd);
	auto prepared =
			qsvt_tools::backend::quest::prepare(QuESTExecutor{}, transform);
	REQUIRE(prepared.has_value());
	auto moved = std::move(*prepared);
	CHECK_FALSE(prepared->valid());
	CHECK_FALSE(prepared->required_qubits().has_value());
	CHECK(prepared->stats().prepared_programs == 0U);
	CHECK(moved.valid());
	CHECK(moved.required_qubits() == 3U);
}

TEST_CASE("prepared instruction ranges reject overflow before mutation",
          "[postselection][resources][prepared-range]") {
	auto unitary = qsvt_tools::circuit::freeze(
			qsvt_tools::circuit::gate(
					qsvt_tools::gates::PauliX{qsvt_tools::circuit::Qubit{0U}}),
			qsvt_tools::circuit::RegisterShape{1U});
	REQUIRE(unitary.has_value());
	auto prepared = QuESTExecutor{}.prepare(*unitary);
	REQUIRE(prepared.has_value());
	auto owner = ScopedQureg{1};
	initZeroState(owner.get());
	auto const before = amplitudes(owner.get());
	REQUIRE(qsvt_tools::backend::quest::detail::PreparationTransactionAccess::
	            preflight_prepared(*prepared, owner.get()));
	auto executed = qsvt_tools::backend::quest::detail::
			PreparationTransactionAccess::execute_preflighted_range(
					*prepared, owner.get(),
					{.offset = std::numeric_limits<std::size_t>::max(), .count = 1U});
	REQUIRE_FALSE(executed.has_value());
	CHECK(
			executed.error().code ==
			qsvt_tools::backend::quest::ExecutionErrorCode::invalid_prepared_circuit);
	CHECK(amplitudes(owner.get()) == before);
}

TEST_CASE("logical projector compilation cleans every failed native resource",
          "[postselection][resources][failure-injection]") {
	using qsvt_tools::backend::quest::detail::NativeOperation;
	using qsvt_tools::backend::quest::detail::NativeResourceKind;
	using qsvt_tools::backend::quest::detail::testing::FailingNativeApi;
	auto constexpr inverse_sqrt_two = 0.707106781186547524400844362104849039;
	auto isometry = Eigen::MatrixXcd::Constant(2, 1, inverse_sqrt_two).eval();

	for (auto const failure : std::views::iota(std::size_t{0}, std::size_t{6})) {
		FailingNativeApi api{failure};
		auto compiled =
				qsvt_tools::backend::quest::detail::compile_isometry_projector(
						api, isometry);
		REQUIRE_FALSE(compiled.has_value());
		REQUIRE(compiled.error().attempt_ordinal == failure);
		CHECK(api.counts(NativeResourceKind::dense).live == 0U);
		CHECK(api.counts(NativeResourceKind::dense).successful_creates ==
		      (failure == 0U ? 0U : 1U));
		CHECK(api.counts(NativeResourceKind::dense).destroys ==
		      (failure == 0U ? 0U : 1U));
		CHECK(api.destroy_trace_overflowed() == false);
		CHECK(compiled.error().operation == (failure == 0U ? NativeOperation::create
		                                     : failure == 5U
		                                         ? NativeOperation::sync
		                                         : NativeOperation::write));
	}

	FailingNativeApi api;
	{
		auto compiled =
				qsvt_tools::backend::quest::detail::compile_isometry_projector(
						api, isometry);
		REQUIRE(compiled.has_value());
		auto const matrix = compiled->get();
		auto const values = api.comp_values(matrix);
		REQUIRE(values.size() == 4U);
		CHECK(std::ranges::all_of(values, [](qcomp value) {
			return std::abs(value - qcomp{0.5, 0.0}) < 5e-15;
		}));
		CHECK(api.comp_invalidations(matrix) == 1U);
		CHECK(api.counts(NativeResourceKind::dense).live == 1U);
	}
	CHECK(api.counts(NativeResourceKind::dense).live == 0U);
	CHECK(api.counts(NativeResourceKind::dense).destroys == 1U);
}

TEST_CASE("transform-native failures expose the exact pre-effect boundary",
          "[postselection][resources][failure-injection]") {
	using qsvt_tools::backend::quest::detail::NativeOperation;
	using qsvt_tools::backend::quest::detail::testing::FailingNativeApi;
	using qsvt_tools::backend::quest::detail::testing::FakeCompMatrix;
	auto qureg = Qureg{};
	auto ancillas = std::vector{0};
	auto states = std::vector{0};
	auto query = std::vector{1};
	auto const projector = FakeCompMatrix{.id = 17U};

	{
		FailingNativeApi api{0U};
		auto applied = qsvt_tools::backend::quest::detail::apply_logical_projector(
				api, qureg, ancillas, states, query, projector);
		REQUIRE_FALSE(applied.has_value());
		CHECK(applied.error().operation == NativeOperation::apply);
		CHECK(api.application_effects() == 0U);
	}
	{
		FailingNativeApi api{1U};
		auto applied = qsvt_tools::backend::quest::detail::apply_logical_projector(
				api, qureg, ancillas, states, query, projector);
		REQUIRE_FALSE(applied.has_value());
		CHECK(applied.error().operation == NativeOperation::apply);
		CHECK(api.application_effects() == 1U);
	}
	{
		FailingNativeApi api{0U};
		auto probability =
				qsvt_tools::backend::quest::detail::read_total_probability(api, qureg);
		REQUIRE_FALSE(probability.has_value());
		CHECK(probability.error().operation == NativeOperation::probability);
		CHECK(api.application_effects() == 0U);
	}
	{
		FailingNativeApi api{0U};
		auto scaled =
				qsvt_tools::backend::quest::detail::scale_by_recorded_probability(
						api, qureg, 2.0);
		REQUIRE_FALSE(scaled.has_value());
		CHECK(scaled.error().operation == NativeOperation::scale);
		CHECK(api.application_effects() == 0U);
	}
	{
		FailingNativeApi api;
		api.set_total_probability(0.25);
		REQUIRE(qsvt_tools::backend::quest::detail::apply_logical_projector(
				api, qureg, ancillas, states, query, projector));
		auto probability =
				qsvt_tools::backend::quest::detail::read_total_probability(api, qureg);
		REQUIRE(probability.has_value());
		CHECK(*probability == 0.25);
		REQUIRE(qsvt_tools::backend::quest::detail::scale_by_recorded_probability(
				api, qureg, 2.0));
		CHECK(api.application_effects() == 3U);
	}
}

TEST_CASE("prepared transform projector transaction cleans native failures",
          "[postselection][resources][failure-injection][transaction]") {
	using qsvt_tools::backend::quest::detail::LogicalProjectorStorage;
	using qsvt_tools::backend::quest::detail::NativeOperation;
	using qsvt_tools::backend::quest::detail::NativeResourceKind;
	using qsvt_tools::backend::quest::detail::testing::FailingNativeApi;
	auto constexpr inverse_sqrt_two = 0.707106781186547524400844362104849039;
	auto isometry = qsvt_tools::circuit::make_isometry(
			Eigen::MatrixXcd::Constant(2, 1, inverse_sqrt_two).eval());
	REQUIRE(isometry.has_value());
	auto dense_descriptor = qsvt_tools::circuit::make_projector(
			qsvt_tools::circuit::IsometryProjector{*isometry});
	REQUIRE(dense_descriptor.has_value());

	for (auto const failure : std::views::iota(std::size_t{0}, std::size_t{6})) {
		FailingNativeApi api{failure};
		auto prepared =
				qsvt_tools::backend::quest::detail::prepare_postselection_projector(
						api, *dense_descriptor);
		REQUIRE_FALSE(prepared.has_value());
		CHECK(prepared.error().context.code ==
		      qsvt_tools::TransformExecutionErrorCode::resource_preparation_failed);
		REQUIRE_FALSE(api.attempt_records().empty());
		CHECK(api.attempt_records().back().ordinal == failure);
		CHECK(api.attempt_records().back().operation ==
		      (failure == 0U   ? NativeOperation::create
		       : failure == 5U ? NativeOperation::sync
		                       : NativeOperation::write));
		CHECK(api.counts(NativeResourceKind::dense).live == 0U);
		CHECK(api.counts(NativeResourceKind::dense).destroys ==
		      (failure == 0U ? 0U : 1U));
	}

	auto coordinate_descriptor = qsvt_tools::circuit::make_projector(
			qsvt_tools::circuit::CoordinateProjector{.dimension = 2U,
	                                             .basis_indices = {0U}});
	REQUIRE(coordinate_descriptor.has_value());
	for (auto const failure : std::views::iota(std::size_t{0}, std::size_t{4})) {
		FailingNativeApi api{failure};
		auto prepared =
				qsvt_tools::backend::quest::detail::prepare_postselection_projector(
						api, *coordinate_descriptor);
		REQUIRE_FALSE(prepared.has_value());
		REQUIRE_FALSE(api.attempt_records().empty());
		CHECK(api.attempt_records().back().operation ==
		      (failure == 0U   ? NativeOperation::create
		       : failure == 3U ? NativeOperation::sync
		                       : NativeOperation::write));
		CHECK(api.counts(NativeResourceKind::diagonal).live == 0U);
		CHECK(api.counts(NativeResourceKind::diagonal).destroys ==
		      (failure == 0U ? 0U : 1U));
	}

	FailingNativeApi coordinate_api;
	{
		auto prepared =
				qsvt_tools::backend::quest::detail::prepare_postselection_projector(
						coordinate_api, *coordinate_descriptor);
		REQUIRE(prepared.has_value());
		CHECK(prepared->storage() == LogicalProjectorStorage::coordinate_diagonal);
		CHECK(prepared->host_element_bytes() == 2U * sizeof(qcomp));
		auto const values = coordinate_api.diag_values(
				qsvt_tools::backend::quest::detail::testing::FakeDiagMatrix{1U});
		REQUIRE(values.size() == 2U);
		CHECK(values[0] == qcomp{1.0, 0.0});
		CHECK(values[1] == qcomp{0.0, 0.0});
	}
	CHECK(coordinate_api.counts(NativeResourceKind::diagonal).live == 0U);
}

TEST_CASE(
		"odd multi-layout preparation rolls back the first projector when the "
		"second creation fails",
		"[postselection][multiplication][resources][failure-injection]["
		"transaction]") {
	using qsvt_tools::backend::quest::detail::NativeOperation;
	using qsvt_tools::backend::quest::detail::NativeResourceKind;
	using qsvt_tools::backend::quest::detail::testing::FailingNativeApi;

	auto transform = multiplication_transform(qsvt_tools::GQSVTParity::Odd);
	// A two-dimensional isometry projector performs create, four writes, then
	// sync. Ordinal six is therefore the second unique projector's create.
	FailingNativeApi api{6U};
	auto transaction =
			qsvt_tools::backend::quest::detail::prepare_transform_layouts(
					api, transform.postselection());

	REQUIRE_FALSE(transaction.has_value());
	CHECK(transaction.error().context.code ==
	      qsvt_tools::TransformExecutionErrorCode::resource_preparation_failed);
	REQUIRE(transaction.error().context.detail ==
	        "native logical projector compilation failed");
	REQUIRE(api.attempt_records().size() == 7U);
	CHECK(api.attempt_records().back() ==
	      qsvt_tools::backend::quest::detail::testing::NativeAttemptRecord{
						.operation = NativeOperation::create,
						.resource = NativeResourceKind::dense,
						.id = 2U,
						.ordinal = 6U,
				});
	auto const counts = api.counts(NativeResourceKind::dense);
	CHECK(counts.successful_creates == 1U);
	CHECK(counts.destroys == 1U);
	CHECK(counts.live == 0U);
	REQUIRE(api.destroy_records().size() == 1U);
	CHECK(api.destroy_records().front() ==
	      qsvt_tools::backend::quest::detail::testing::NativeDestroyRecord{
						.resource = NativeResourceKind::dense,
						.id = 1U,
				});
	CHECK(api.counts(NativeResourceKind::diagonal).live == 0U);
}

TEST_CASE(
		"prepared transform transaction maps apply probability and scale failures",
		"[postselection][resources][failure-injection][transaction]") {
	using qsvt_tools::backend::quest::detail::NativeResourceKind;
	using qsvt_tools::backend::quest::detail::testing::FailingNativeApi;
	auto constexpr inverse_sqrt_two = 0.707106781186547524400844362104849039;
	auto isometry = qsvt_tools::circuit::make_isometry(
			Eigen::MatrixXcd::Constant(2, 1, inverse_sqrt_two).eval());
	REQUIRE(isometry.has_value());
	auto descriptor = qsvt_tools::circuit::make_projector(
			qsvt_tools::circuit::IsometryProjector{*isometry});
	REQUIRE(descriptor.has_value());
	auto qureg = Qureg{};
	auto ancillas = std::vector{0};
	auto states = std::vector{0};
	auto query = std::vector{1};

	for (auto const failure : {std::size_t{6}, std::size_t{7}}) {
		FailingNativeApi api{failure};
		{
			auto prepared =
					qsvt_tools::backend::quest::detail::prepare_postselection_projector(
							api, *descriptor);
			REQUIRE(prepared.has_value());
			auto applied =
					qsvt_tools::backend::quest::detail::apply_postselection_projector(
							api, *prepared, qureg, ancillas, states, query,
							qsvt_tools::TransformExecutionErrorCode::
									input_postselection_failed,
							"input");
			REQUIRE_FALSE(applied.has_value());
			CHECK(
					applied.error().context.code ==
					qsvt_tools::TransformExecutionErrorCode::input_postselection_failed);
			CHECK(api.application_effects() == (failure == 6U ? 0U : 1U));
		}
		CHECK(api.counts(NativeResourceKind::dense).live == 0U);
	}

	auto const evidence =
			PostselectionResult{.input_probability = 1.0, .output_probability = 0.25};
	{
		FailingNativeApi api{0U};
		api.set_total_probability(0.25);
		auto conditioned =
				qsvt_tools::backend::quest::detail::condition_postselected_state(
						api, qureg, evidence, 1e-15);
		REQUIRE_FALSE(conditioned.has_value());
		CHECK(conditioned.error().context.code ==
		      qsvt_tools::TransformExecutionErrorCode::probability_read_failed);
		CHECK(api.application_effects() == 0U);
	}
	{
		FailingNativeApi api{1U};
		api.set_total_probability(0.25);
		auto conditioned =
				qsvt_tools::backend::quest::detail::condition_postselected_state(
						api, qureg, evidence, 1e-15);
		REQUIRE_FALSE(conditioned.has_value());
		CHECK(conditioned.error().context.code ==
		      qsvt_tools::TransformExecutionErrorCode::conditioning_failed);
		CHECK(api.application_effects() == 0U);
	}
	{
		FailingNativeApi api;
		api.set_total_probability(0.25);
		auto conditioned =
				qsvt_tools::backend::quest::detail::condition_postselected_state(
						api, qureg, evidence, 1e-15);
		REQUIRE(conditioned.has_value());
		CHECK(api.application_effects() == 1U);
		CHECK(api.last_scale_factor() == 2.0);
	}
	{
		FailingNativeApi api{0U};
		auto zero =
				qsvt_tools::backend::quest::detail::condition_postselected_state(
						api, qureg,
						PostselectionResult{.input_probability = 1.0,
		                            .output_probability = 0.0},
						1e-15);
		REQUIRE_FALSE(zero.has_value());
		CHECK(zero.error().context.code ==
		      qsvt_tools::TransformExecutionErrorCode::zero_success_probability);
		CHECK(api.attempt_records().empty());
	}
}

TEST_CASE("branch projector transaction is fail-before-effect at every step",
          "[postselection][resources][failure-injection][branch-transaction]") {
	namespace detail = qsvt_tools::backend::quest::detail;
	using detail::BranchTransactionStep;
	using detail::NativeOperation;
	using detail::NativeResourceKind;
	using detail::UniqueStatevector;
	using detail::testing::FailingNativeApi;

	auto descriptor = qsvt_tools::circuit::make_projector(
			qsvt_tools::circuit::CoordinateProjector{.dimension = 2U,
	                                             .basis_indices = {0U, 1U}});
	REQUIRE(descriptor);
	auto const steps = std::array{
			BranchTransactionStep::active_snapshot,
			BranchTransactionStep::inactive_snapshot,
			BranchTransactionStep::active_selection,
			BranchTransactionStep::logical_projection,
			BranchTransactionStep::inactive_selection,
			BranchTransactionStep::recombination,
			BranchTransactionStep::commit,
	};

	for (auto const active_state : {false, true}) {
		for (auto const offset : std::views::iota(std::size_t{}, steps.size())) {
			auto const step = steps[offset];
			CAPTURE(active_state, offset, step);
			FailingNativeApi api;
			{
				auto projector =
						detail::PreparedLogicalProjector<FailingNativeApi>::prepare(
								api, *descriptor);
				REQUIRE(projector);
				auto target = UniqueStatevector<FailingNativeApi>::create(api, 2U);
				auto active = UniqueStatevector<FailingNativeApi>::create(api, 2U);
				auto inactive = UniqueStatevector<FailingNativeApi>::create(api, 2U);
				REQUIRE(target);
				REQUIRE(active);
				REQUIRE(inactive);
				auto input = Eigen::Vector4cd{};
				input << 0.5, std::complex<double>{0.0, 0.5}, -0.5, 0.5;
				set_amplitudes(target->get(), input);
				auto const before = amplitudes(target->get());
				auto const failure = api.next_attempt_ordinal() + offset;
				api.set_failure_ordinal(failure);

				auto query = std::array{1};
				auto failed = detail::apply_branch_preserving_logical_projector(
						api, *projector, target->get(), active->get(), inactive->get(), 0,
						active_state, std::span<int>{}, std::span<int>{}, query);
				REQUIRE_FALSE(failed);
				CHECK(failed.error().step == step);
				CHECK(failed.error().cause.attempt_ordinal == failure);
				CHECK(amplitudes(target->get()) == before);
				CHECK(api.last_scale_factor() == std::nullopt);
				CHECK(std::ranges::none_of(
						api.attempt_records(), [](auto const& attempt) {
							return attempt.operation == NativeOperation::probability ||
					           attempt.operation == NativeOperation::scale;
						}));

				auto retried = detail::apply_branch_preserving_logical_projector(
						api, *projector, target->get(), active->get(), inactive->get(), 0,
						active_state, std::span<int>{}, std::span<int>{}, query);
				REQUIRE(retried);
				CHECK(amplitudes(target->get()) == before);
				CHECK(api.counts(NativeResourceKind::diagonal).live == 1U);
			}
			CHECK(api.statevector_counts() ==
			      detail::testing::NativeResourceCounts{
								.successful_creates = 3U, .destroys = 3U, .live = 0U});
			CHECK(api.counts(NativeResourceKind::diagonal) ==
			      detail::testing::NativeResourceCounts{
								.successful_creates = 1U, .destroys = 1U, .live = 0U});
			CHECK_FALSE(api.destroy_trace_overflowed());
		}
	}
}

TEST_CASE("branch projector errors retain layout and transaction stages",
          "[postselection][resources][failure-injection][branch-transaction]") {
	namespace detail = qsvt_tools::backend::quest::detail;
	using detail::BranchTransactionStep;
	using detail::UniqueStatevector;
	using detail::testing::FailingNativeApi;

	auto descriptor = qsvt_tools::circuit::make_projector(
			qsvt_tools::circuit::CoordinateProjector{.dimension = 2U,
	                                             .basis_indices = {0U, 1U}});
	REQUIRE(descriptor);
	auto const stages = std::array{
			std::pair{
					qsvt_tools::TransformExecutionErrorCode::input_postselection_failed,
					std::string_view{"input"}},
			std::pair{
					qsvt_tools::TransformExecutionErrorCode::bridge_postselection_failed,
					std::string_view{"bridge"}},
			std::pair{
					qsvt_tools::TransformExecutionErrorCode::output_postselection_failed,
					std::string_view{"output"}},
	};
	auto const steps = std::array{
			std::pair{std::size_t{2}, BranchTransactionStep::active_selection},
			std::pair{std::size_t{3}, BranchTransactionStep::logical_projection},
			std::pair{std::size_t{4}, BranchTransactionStep::inactive_selection},
			std::pair{std::size_t{5}, BranchTransactionStep::recombination},
			std::pair{std::size_t{6}, BranchTransactionStep::commit},
	};

	for (auto const& [code, stage] : stages) {
		for (auto const& [offset, step] : steps) {
			CAPTURE(code, stage, step);
			FailingNativeApi api;
			auto projector =
					detail::PreparedLogicalProjector<FailingNativeApi>::prepare(
							api, *descriptor);
			REQUIRE(projector);
			auto target = UniqueStatevector<FailingNativeApi>::create(api, 2U);
			auto active = UniqueStatevector<FailingNativeApi>::create(api, 2U);
			auto inactive = UniqueStatevector<FailingNativeApi>::create(api, 2U);
			REQUIRE(target);
			REQUIRE(active);
			REQUIRE(inactive);
			initPlusState(target->get());
			auto const before = amplitudes(target->get());
			api.set_failure_ordinal(api.next_attempt_ordinal() + offset);
			auto query = std::array{1};
			auto failed = detail::apply_branch_postselection_projector(
					api, *projector, target->get(), active->get(), inactive->get(), 0,
					true, std::span<int>{}, std::span<int>{}, query, code,
					std::string{stage});
			REQUIRE_FALSE(failed);
			CHECK(failed.error().context.code == code);
			CHECK(failed.error().context.detail.find(stage) != std::string::npos);
			CHECK(failed.error().context.detail.find(detail::to_string(step)) !=
			      std::string::npos);
			CHECK(amplitudes(target->get()) == before);
		}
	}
}

}  // namespace
