#if defined(__clang__)
#pragma clang diagnostic ignored "-Wc2y-extensions"
#endif

#include "numeric_environment.hpp"

#include <backend/quest_executor.hpp>
#include <circuit/expression.hpp>
#include <circuit/freeze.hpp>
#include <circuit/stats.hpp>
#include <encoding/block_encoding.hpp>
#include <encoding/projected_unitary_encoding.hpp>
#include <gates/gates.hpp>

#include <catch2/benchmark/catch_benchmark_all.hpp>
#include <catch2/catch_test_macros.hpp>

#include <fmt/format.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <Eigen/Core>
#include <expected>
#include <iterator>
#include <limits>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace {

using qsvt_tools::circuit::Control;
using qsvt_tools::circuit::Controls;
using qsvt_tools::circuit::Qubit;
using qsvt_tools::circuit::QubitOffset;
using qsvt_tools::circuit::Radians;
using qsvt_tools::circuit::RegisterShape;
using qsvt_tools::circuit::UnitaryCircuit;
using qsvt_tools::circuit::ValidationTolerance;
using qsvt_tools::encoding::ProjectedUnitaryEncodingCircuit;

class ScopedQureg final {
 public:
	explicit ScopedQureg(std::uint32_t qubits)
			: value_{createQureg(static_cast<int>(qubits))} {
		initZeroState(value_);
	}
	~ScopedQureg() { destroyQureg(value_); }
	ScopedQureg(ScopedQureg const&) = delete;
	auto operator=(ScopedQureg const&) -> ScopedQureg& = delete;

	[[nodiscard]] auto get() noexcept -> Qureg& { return value_; }

 private:
	Qureg value_;
};

auto admitted_encoding() -> ProjectedUnitaryEncodingCircuit {
	auto oracle = Eigen::Matrix4cd::Zero().eval();
	oracle(1, 0) = 1.0;
	oracle(2, 1) = 1.0;
	oracle(3, 2) = 1.0;
	oracle(0, 3) = 1.0;

	auto const inverse_sqrt_two = 1.0 / std::sqrt(2.0);
	auto isometry = Eigen::MatrixXcd::Zero(4, 2).eval();
	isometry(0, 0) = inverse_sqrt_two;
	isometry(1, 0) = inverse_sqrt_two;
	isometry(2, 1) = inverse_sqrt_two;
	isometry(3, 1) = std::complex<double>{0.0, inverse_sqrt_two};

	auto source = qsvt_tools::block_encoding::BlockEncoding<Eigen::MatrixXcd>{
			.U = std::move(oracle),
			.PiL = isometry,
			.PiR = std::move(isometry),
			.alpha = 1.0,
	};
	auto admitted = qsvt_tools::encoding::from_block_encoding(source);
	REQUIRE(admitted);
	REQUIRE(std::holds_alternative<qsvt_tools::circuit::IsometryProjector>(
			*admitted->left().projector()));
	return std::move(*admitted);
}

auto adjoint_oracle(ProjectedUnitaryEncodingCircuit const& encoding)
		-> UnitaryCircuit {
	auto frozen = qsvt_tools::circuit::freeze(
			qsvt_tools::circuit::adjoint(encoding.unitary()),
			encoding.unitary().shape());
	REQUIRE(frozen);
	return *frozen;
}

auto phase(std::size_t index) -> double {
	return 0.01 + static_cast<double>(index % 17U) * 0.007;
}

auto schedule(ProjectedUnitaryEncodingCircuit const& encoding,
              UnitaryCircuit const& reversed,
              std::size_t degree) {
	auto const targets = std::vector<Qubit>{encoding.left().query().begin(),
	                                        encoding.left().query().end()};
	auto make_round = [&](std::size_t index) {
		auto oracle = index % 2U == 0U ? encoding.unitary() : reversed;
		return qsvt_tools::circuit::sequence(
				qsvt_tools::circuit::gate(qsvt_tools::gates::ProjectorPhase{
						targets, encoding.left().projector(), Radians{phase(index)}}),
				std::move(oracle));
	};

	using Round = decltype(make_round(0U));
	auto rounds = std::vector<Round>{};
	rounds.reserve(degree);
	for (std::size_t index = 0U; index < degree; ++index) {
		rounds.push_back(make_round(index));
	}
	return qsvt_tools::circuit::sequence(
			qsvt_tools::circuit::sequence(std::move(rounds)),
			qsvt_tools::circuit::gate(qsvt_tools::gates::ProjectorPhase{
					targets, encoding.left().projector(), Radians{phase(degree)}}));
}

auto require_payload_stability(UnitaryCircuit const& source,
                               std::size_t expected_payload_bytes) -> void {
	auto const shape = source.shape();
	auto adjointed =
			qsvt_tools::circuit::freeze(qsvt_tools::circuit::adjoint(source), shape);
	REQUIRE(adjointed);

	constexpr auto raw_control = std::array{Control{Qubit{2U}, true}};
	auto controls = Controls::make(raw_control);
	REQUIRE(controls);
	auto controlled = qsvt_tools::circuit::freeze(
			qsvt_tools::circuit::control(source, *controls), RegisterShape{3U});
	REQUIRE(controlled);

	auto shifted = qsvt_tools::circuit::freeze(
			qsvt_tools::circuit::shift(source, QubitOffset{1}), RegisterShape{3U});
	REQUIRE(shifted);

	for (auto const& wrapped : {source, *adjointed, *controlled, *shifted}) {
		auto const stats = qsvt_tools::circuit::storage_stats(wrapped);
		CHECK(stats.complete);
		CHECK_FALSE(stats.overflow);
		CHECK(stats.total_unique_payload_bytes == expected_payload_bytes);
	}
}

auto coordinate_halfspace_schedule(std::size_t degree) {
	auto basis = std::vector<std::size_t>{};
	basis.reserve(256U);
	for (std::size_t index = 0U; index < 256U; ++index) {
		basis.push_back(index);
	}
	auto projector = qsvt_tools::circuit::make_projector(
			qsvt_tools::circuit::CoordinateProjector{
					.dimension = 512U,
					.basis_indices = std::move(basis),
			});
	REQUIRE(projector);
	auto targets = std::vector<Qubit>{};
	targets.reserve(9U);
	for (auto const index :
	     std::views::iota(std::uint32_t{0U}, std::uint32_t{9U})) {
		targets.push_back(Qubit{index});
	}
	auto make_reflection = [&] {
		return qsvt_tools::circuit::gate(
				qsvt_tools::gates::ProjectorReflection{targets, *projector});
	};
	using Reflection = decltype(make_reflection());
	auto reflections = std::vector<Reflection>{};
	reflections.reserve(degree);
	std::ranges::transform(std::views::iota(std::size_t{}, degree),
	                       std::back_inserter(reflections),
	                       [&](std::size_t) { return make_reflection(); });
	return qsvt_tools::circuit::sequence(std::move(reflections));
}

enum class BenchmarkTelemetryError : std::uint8_t {
	incomplete_circuit_storage,
	circuit_storage_overflow,
	incomplete_prepared_host_model,
	prepared_storage_overflow,
	common_core_overflow,
};

struct BenchmarkStorageTelemetry final {
	std::string_view benchmark;
	std::size_t degree{};
	std::size_t graph_capacity_bytes{};
	std::size_t physically_retained_payload_content_bytes{};
	std::size_t physically_retained_numerical_content_bytes{};
	std::size_t payload_descriptor_evidence_bytes{};
	std::size_t total_unique_payload_bytes{};
	std::size_t total_unique_persistent_host_bytes{};
	std::size_t common_core_persistent_host_bytes{};
	std::size_t total_modeled_prepared_host_bytes{};
};

[[nodiscard]] auto make_benchmark_storage_telemetry(
		std::string_view benchmark,
		std::size_t degree,
		qsvt_tools::circuit::CircuitStorageStats const& storage,
		qsvt_tools::backend::quest::PreparedCircuitStats const& prepared) noexcept
		-> std::expected<BenchmarkStorageTelemetry, BenchmarkTelemetryError> {
	if (!storage.complete) {
		return std::unexpected{BenchmarkTelemetryError::incomplete_circuit_storage};
	}
	if (storage.overflow) {
		return std::unexpected{BenchmarkTelemetryError::circuit_storage_overflow};
	}
	if (!prepared.host_model_arithmetic_complete) {
		return std::unexpected{
				BenchmarkTelemetryError::incomplete_prepared_host_model};
	}
	if (prepared.overflow) {
		return std::unexpected{BenchmarkTelemetryError::prepared_storage_overflow};
	}
	if (storage.physically_retained_payload_content_bytes >
	    std::numeric_limits<std::size_t>::max() - storage.graph_capacity_bytes) {
		return std::unexpected{BenchmarkTelemetryError::common_core_overflow};
	}

	return BenchmarkStorageTelemetry{
			.benchmark = benchmark,
			.degree = degree,
			.graph_capacity_bytes = storage.graph_capacity_bytes,
			.physically_retained_payload_content_bytes =
					storage.physically_retained_payload_content_bytes,
			.physically_retained_numerical_content_bytes =
					storage.physically_retained_numerical_content_bytes,
			.payload_descriptor_evidence_bytes =
					storage.payload_descriptor_evidence_bytes,
			.total_unique_payload_bytes = storage.total_unique_payload_bytes,
			.total_unique_persistent_host_bytes =
					storage.total_unique_persistent_host_bytes,
			.common_core_persistent_host_bytes =
					storage.graph_capacity_bytes +
					storage.physically_retained_payload_content_bytes,
			.total_modeled_prepared_host_bytes =
					prepared.total_modeled_prepared_host_bytes,
	};
}

[[nodiscard]] auto format_benchmark_storage_telemetry(
		BenchmarkStorageTelemetry const& telemetry) -> std::string {
	return fmt::format(
			"QSVT_BENCHMARK_STORAGE_V1 benchmark={} degree={} "
			"graph_capacity_bytes={} "
			"physically_retained_payload_content_bytes={} "
			"physically_retained_numerical_content_bytes={} "
			"payload_descriptor_evidence_bytes={} "
			"total_unique_payload_bytes={} "
			"total_unique_persistent_host_bytes={} "
			"common_core_persistent_host_bytes={} "
			"total_modeled_prepared_host_bytes={}",
			telemetry.benchmark, telemetry.degree, telemetry.graph_capacity_bytes,
			telemetry.physically_retained_payload_content_bytes,
			telemetry.physically_retained_numerical_content_bytes,
			telemetry.payload_descriptor_evidence_bytes,
			telemetry.total_unique_payload_bytes,
			telemetry.total_unique_persistent_host_bytes,
			telemetry.common_core_persistent_host_bytes,
			telemetry.total_modeled_prepared_host_bytes);
}

auto print_benchmark_storage_telemetry(
		BenchmarkStorageTelemetry const& telemetry) -> void {
	fmt::print("\n{}\n", format_benchmark_storage_telemetry(telemetry));
}

}  // namespace

TEST_CASE("benchmark storage telemetry has a stable machine format",
          "[circuit][benchmark_telemetry]") {
	auto const storage = qsvt_tools::circuit::CircuitStorageStats{
			.graph_capacity_bytes = 11U,
			.physically_retained_numerical_content_bytes = 12U,
			.physically_retained_payload_content_bytes = 13U,
			.payload_descriptor_evidence_bytes = 17U,
			.total_unique_payload_bytes = 19U,
			.total_unique_persistent_host_bytes = 41U,
	};
	auto const prepared = qsvt_tools::backend::quest::PreparedCircuitStats{
			.total_modeled_prepared_host_bytes = 23U,
	};
	auto const telemetry =
			make_benchmark_storage_telemetry("dag_scaling", 7U, storage, prepared);
	REQUIRE(telemetry);
	CHECK(format_benchmark_storage_telemetry(*telemetry) ==
	      "QSVT_BENCHMARK_STORAGE_V1 benchmark=dag_scaling degree=7 "
	      "graph_capacity_bytes=11 "
	      "physically_retained_payload_content_bytes=13 "
	      "physically_retained_numerical_content_bytes=12 "
	      "payload_descriptor_evidence_bytes=17 "
	      "total_unique_payload_bytes=19 "
	      "total_unique_persistent_host_bytes=41 "
	      "common_core_persistent_host_bytes=24 "
	      "total_modeled_prepared_host_bytes=23");
}

TEST_CASE("benchmark storage telemetry rejects common-core overflow",
          "[circuit][benchmark_telemetry]") {
	auto const storage = qsvt_tools::circuit::CircuitStorageStats{
			.graph_capacity_bytes = std::numeric_limits<std::size_t>::max(),
			.physically_retained_payload_content_bytes = 1U,
	};
	auto const prepared = qsvt_tools::backend::quest::PreparedCircuitStats{};
	auto const telemetry =
			make_benchmark_storage_telemetry("dag_scaling", 7U, storage, prepared);
	REQUIRE_FALSE(telemetry);
	CHECK(telemetry.error() == BenchmarkTelemetryError::common_core_overflow);
}

TEST_CASE("certified unitary admission exposes cubic scalar work",
          "[.][circuit][unitary_proof][slow]") {
	for (auto const dimension : std::array<Eigen::Index, 4U>{64, 128, 256, 512}) {
		CAPTURE(dimension);
		auto const value = Eigen::MatrixXcd::Identity(dimension, dimension).eval();
		auto work = qsvt_tools::circuit::testing::UnitaryProofWork{};
		auto admitted =
				qsvt_tools::circuit::testing::make_unitary_with_capture_and_work(
						value, ValidationTolerance{0.0},
						&qsvt_tools::circuit::capture_numeric_environment, work);
		REQUIRE(admitted);

		auto const n = static_cast<std::size_t>(dimension);
		auto const cells = n * (n + 1U) / 2U;
		CHECK(work.gram_centers == 1U);
		CHECK(work.source_squared_terms == n * n);
		CHECK(work.source_norm_roots == 2U);
		CHECK(work.gram_cells == cells);
		CHECK(work.scalar_dot_terms == n * cells);
		CHECK(work.sqrt_binary_search_fallbacks <= work.source_norm_roots);

		BENCHMARK(fmt::format("{}x{} certified unitary admission", n, n)) {
			auto measured_work = qsvt_tools::circuit::testing::UnitaryProofWork{};
			auto result =
					qsvt_tools::circuit::testing::make_unitary_with_capture_and_work(
							value, ValidationTolerance{0.0},
							&qsvt_tools::circuit::capture_numeric_environment, measured_work);
			return std::pair{result.has_value(), measured_work.scalar_dot_terms};
		};
	}
}

TEST_CASE("degree 8105 coordinate preparation fixed-sample benchmark",
          "[.][!benchmark][circuit][task23_benchmark][degree8105]"
          "[coordinate][preparation]") {
	using Clock = std::chrono::steady_clock;
	constexpr auto degree = std::size_t{8105U};
	constexpr auto sample_count = std::size_t{3U};
	auto frozen = qsvt_tools::circuit::freeze(
			coordinate_halfspace_schedule(degree), RegisterShape{9U});
	REQUIRE(frozen);
	auto const storage = qsvt_tools::circuit::storage_stats(*frozen);
	REQUIRE(storage.complete);
	REQUIRE_FALSE(storage.overflow);
	auto const executor = qsvt_tools::backend::quest::QuESTExecutor{};

	auto samples = std::array<std::chrono::nanoseconds, sample_count>{};
	auto prepared_stats =
			std::optional<qsvt_tools::backend::quest::PreparedCircuitStats>{};
	for (auto const sample : std::views::iota(std::size_t{}, sample_count)) {
		auto const started = Clock::now();
		auto prepared = executor.prepare(*frozen);
		samples[sample] = std::chrono::duration_cast<std::chrono::nanoseconds>(
				Clock::now() - started);
		REQUIRE(prepared);
		REQUIRE(prepared->stats().predicted_coordinate_native_calls == degree);
		if (sample + 1U == sample_count) {
			prepared_stats = prepared->stats();
		}
	}

	fmt::print("degree 8105 coordinate preparation samples (ns): {}, {}, {}\n",
	           samples[0U].count(), samples[1U].count(), samples[2U].count());
	REQUIRE(prepared_stats);
	auto const telemetry = make_benchmark_storage_telemetry(
			"degree8105", degree, storage, *prepared_stats);
	REQUIRE(telemetry);
	print_benchmark_storage_telemetry(*telemetry);
}

TEST_CASE("circuit construction and QuEST execution scale by degree",
          "[.][!benchmark][circuit][task23_benchmark][dag_scaling]") {
	constexpr auto kibibyte = std::uint64_t{1024U};
	constexpr auto mebibyte = kibibyte * kibibyte;
	constexpr auto gibibyte = mebibyte * kibibyte;
	constexpr auto expanded_occurrences = std::uint64_t{201U};
	constexpr auto block_encoding_dimension = std::uint64_t{2048U};
	constexpr auto complex_bytes =
			static_cast<std::uint64_t>(sizeof(std::complex<double>));
	constexpr auto uint64_max = std::numeric_limits<std::uint64_t>::max();
	static_assert(block_encoding_dimension <=
	              uint64_max / block_encoding_dimension);
	constexpr auto block_encoding_entries =
			block_encoding_dimension * block_encoding_dimension;
	static_assert(complex_bytes <= uint64_max / block_encoding_entries);
	constexpr auto unique_model_bytes = block_encoding_entries * complex_bytes;
	static_assert(expanded_occurrences <= uint64_max / unique_model_bytes);
	static_assert(unique_model_bytes == 64U * mebibyte);
	static_assert(expanded_occurrences * unique_model_bytes ==
	              12U * gibibyte + 576U * mebibyte);

	auto const encoding = admitted_encoding();
	auto const reversed = adjoint_oracle(encoding);
	auto oracle_bytes = std::optional<std::size_t>{};
	auto const executor = qsvt_tools::backend::quest::QuESTExecutor{};

	for (auto const degree : std::array<std::size_t, 4U>{1U, 16U, 64U, 128U}) {
		CAPTURE(degree);
		auto expression = schedule(encoding, reversed, degree);
		auto frozen = qsvt_tools::circuit::freeze(expression, RegisterShape{2U});
		REQUIRE(frozen);

		auto const storage = qsvt_tools::circuit::storage_stats(*frozen);
		REQUIRE(storage.complete);
		REQUIRE_FALSE(storage.overflow);
		REQUIRE(storage.unique_unitary_payload_count == 1U);
		REQUIRE(storage.unique_isometry_payload_count == 1U);
		REQUIRE(storage.unique_dense_projector_payload_count == 0U);
		REQUIRE(storage.logical_gate_count == 2U * degree + 1U);
		REQUIRE(storage.scalar_count == degree + 1U);
		REQUIRE(storage.unique_unitary_payload_bytes > 0U);
		if (!oracle_bytes) {
			oracle_bytes = storage.unique_unitary_payload_bytes;
		}
		REQUIRE(storage.unique_unitary_payload_bytes == *oracle_bytes);
		require_payload_stability(*frozen, storage.total_unique_payload_bytes);

		ScopedQureg qureg{2U};
		auto warm_prepared = executor.prepare(*frozen);
		REQUIRE(warm_prepared);
		auto const prepared_stats = warm_prepared->stats();
		REQUIRE(prepared_stats.host_model_arithmetic_complete);
		REQUIRE_FALSE(prepared_stats.overflow);
		REQUIRE(prepared_stats.native_matrix_compilations ==
		        std::min<std::size_t>(degree, 2U));
		REQUIRE(prepared_stats.native_matrix_compilations +
		            prepared_stats.native_matrix_cache_hits ==
		        degree);
		REQUIRE(prepared_stats.structured_scratch_matrices == 1U);
		REQUIRE(prepared_stats.resident_scratch_element_bytes > 0U);
		REQUIRE(prepared_stats.largest_scratch_element_bytes > 0U);
		REQUIRE(prepared_stats.resident_scratch_element_bytes >=
		        prepared_stats.largest_scratch_element_bytes);

		auto prewarmed = warm_prepared->execute(qureg.get());
		REQUIRE(prewarmed);
		REQUIRE(prewarmed->native_matrix_compilations == 0U);
		REQUIRE(prewarmed->application_storage_blocks == 0U);

		BENCHMARK(
				fmt::format("degree {}: dynamic expression construction", degree)) {
			return schedule(encoding, reversed, degree);
		};
		BENCHMARK(
				fmt::format("degree {}: freeze preconstructed expression", degree)) {
			return qsvt_tools::circuit::freeze(expression, RegisterShape{2U});
		};
		BENCHMARK_ADVANCED(
				fmt::format("degree {}: cold execute including preparation", degree))
		(Catch::Benchmark::Chronometer meter) {
			initZeroState(qureg.get());
			meter.measure([&] {
				auto result = executor.execute(*frozen, qureg.get());
				return result ? result->instructions_applied : std::size_t{};
			});
		};
		BENCHMARK(fmt::format("degree {}: prepare", degree)) {
			auto result = executor.prepare(*frozen);
			return result.has_value();
		};
		BENCHMARK_ADVANCED(fmt::format("degree {}: warm prepared execute", degree))
		(Catch::Benchmark::Chronometer meter) {
			initZeroState(qureg.get());
			meter.measure([&] {
				auto result = warm_prepared->execute(qureg.get());
				return result ? result->instructions_applied : std::size_t{};
			});
		};

		auto const telemetry = make_benchmark_storage_telemetry(
				"dag_scaling", degree, storage, prepared_stats);
		REQUIRE(telemetry);
		print_benchmark_storage_telemetry(*telemetry);
	}
}
