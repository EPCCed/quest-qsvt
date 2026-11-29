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

}  // namespace
