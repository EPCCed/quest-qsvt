#if defined(__clang__)
#pragma clang diagnostic ignored "-Wc2y-extensions"
#endif

#include "numeric_bounds.hpp"
#include "numeric_environment.hpp"

#include <circuit/payloads.hpp>

#include <array>
#include <bit>
#include <boost/multiprecision/cpp_dec_float.hpp>
#include <boost/multiprecision/cpp_int.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cfenv>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <Eigen/Core>
#include <expected>
#include <initializer_list>
#include <limits>
#include <type_traits>
#include <utility>

#if defined(__SSE__)
#include <xmmintrin.h>
#endif

namespace {

using namespace qsvt_tools::circuit;

class RoundingModeGuard final {
 public:
	explicit RoundingModeGuard(int mode) : original_{std::fegetround()} {
		REQUIRE(original_ != -1);
		REQUIRE(std::fesetround(mode) == 0);
	}

	~RoundingModeGuard() { static_cast<void>(std::fesetround(original_)); }

	RoundingModeGuard(RoundingModeGuard const&) = delete;
	auto operator=(RoundingModeGuard const&) -> RoundingModeGuard& = delete;

 private:
	int original_;
};

auto unsupported_rounding() noexcept
		-> std::expected<NumericEnvironmentFingerprint, NumericEnvironmentIssue> {
	return std::unexpected{NumericEnvironmentIssue::unsupported_rounding};
}

auto unsupported_subnormals() noexcept
		-> std::expected<NumericEnvironmentFingerprint, NumericEnvironmentIssue> {
	return std::unexpected{NumericEnvironmentIssue::unsupported_subnormals};
}

auto unsupported_control_state() noexcept
		-> std::expected<NumericEnvironmentFingerprint, NumericEnvironmentIssue> {
	return std::unexpected{NumericEnvironmentIssue::unsupported_control_state};
}

constexpr auto distinctive_fingerprint = NumericEnvironmentFingerprint{
		.proof_model_version = 0x5a17c0deU,
		.rounding_mode = 0x13579bdf,
		.gradual_underflow = false,
		.relevant_fp_control_bits = 0xfedcba9876543210ULL,
};

auto distinctive_environment() noexcept
		-> std::expected<NumericEnvironmentFingerprint, NumericEnvironmentIssue> {
	return distinctive_fingerprint;
}

#if defined(__SSE__)
auto read_fp_control_register() noexcept -> std::uint64_t {
	return _mm_getcsr();
}

constexpr auto fp_control_comparison_mask = std::uint64_t{0xffc0U};
constexpr auto fp_status_seed_mask = std::uint64_t{0x3fU};
constexpr auto fp_control_mutation_bits =
		std::array{std::uint64_t{1U << 15U}, std::uint64_t{1U << 6U},
               std::uint64_t{1U << 13U}, std::uint64_t{1U << 14U}};

void write_fp_control_register(std::uint64_t value) noexcept {
	_mm_setcsr(static_cast<unsigned int>(value));
}

auto read_fp_status_register() noexcept -> std::uint64_t {
	return _mm_getcsr();
}

void write_fp_status_register(std::uint64_t value) noexcept {
	_mm_setcsr(static_cast<unsigned int>(value));
}
#elif defined(__aarch64__) && (defined(__GNUC__) || defined(__clang__))
auto read_fp_control_register() noexcept -> std::uint64_t {
	std::uint64_t value{};
	__asm__ volatile("mrs %0, fpcr" : "=r"(value));
	return value;
}

constexpr auto fp_control_comparison_mask =
		std::numeric_limits<std::uint64_t>::max();
constexpr auto fp_status_seed_mask = std::uint64_t{0x9fU};
constexpr auto fp_control_mutation_bits =
		std::array{std::uint64_t{1U << 24U}, std::uint64_t{1U << 8U},
               std::uint64_t{1U << 9U},  std::uint64_t{1U << 10U},
               std::uint64_t{1U << 11U}, std::uint64_t{1U << 12U},
               std::uint64_t{1U << 15U}};

void write_fp_control_register(std::uint64_t value) noexcept {
	__asm__ volatile("msr fpcr, %0" : : "r"(value) : "memory");
	__asm__ volatile("isb" : : : "memory");
}

auto read_fp_status_register() noexcept -> std::uint64_t {
	std::uint64_t value{};
	__asm__ volatile("mrs %0, fpsr" : "=r"(value));
	return value;
}

void write_fp_status_register(std::uint64_t value) noexcept {
	__asm__ volatile("msr fpsr, %0" : : "r"(value) : "memory");
	__asm__ volatile("isb" : : : "memory");
}
#endif

#if defined(__SSE__) || \
		(defined(__aarch64__) && (defined(__GNUC__) || defined(__clang__)))
class FpControlRegisterGuard final {
 public:
	FpControlRegisterGuard() noexcept : original_{read_fp_control_register()} {}
	~FpControlRegisterGuard() { write_fp_control_register(original_); }

	FpControlRegisterGuard(FpControlRegisterGuard const&) = delete;
	auto operator=(FpControlRegisterGuard const&)
			-> FpControlRegisterGuard& = delete;

 private:
	std::uint64_t original_;
};

class FpStatusRegisterGuard final {
 public:
	FpStatusRegisterGuard() noexcept : original_{read_fp_status_register()} {}
	~FpStatusRegisterGuard() { write_fp_status_register(original_); }

	FpStatusRegisterGuard(FpStatusRegisterGuard const&) = delete;
	auto operator=(FpStatusRegisterGuard const&)
			-> FpStatusRegisterGuard& = delete;

 private:
	std::uint64_t original_;
};
#endif

auto exact_components(double value)
		-> std::pair<boost::multiprecision::cpp_int, int> {
	auto const bits = std::bit_cast<std::uint64_t>(value);
	auto const exponent = static_cast<int>((bits >> 52U) & 0x7ffU);
	auto const fraction = bits & ((std::uint64_t{1} << 52U) - 1U);
	if (exponent == 0) {
		return {boost::multiprecision::cpp_int{fraction}, -1074};
	}
	return {boost::multiprecision::cpp_int{(std::uint64_t{1} << 52U) | fraction},
	        exponent - 1023 - 52};
}

auto compare_exact_square(double candidate, double radicand) -> int {
	auto [candidate_significand, candidate_exponent] =
			exact_components(candidate);
	auto [radicand_significand, radicand_exponent] = exact_components(radicand);
	auto squared = boost::multiprecision::cpp_int{candidate_significand *
	                                              candidate_significand};
	auto squared_exponent = 2 * candidate_exponent;
	if (squared_exponent < radicand_exponent) {
		radicand_significand <<= radicand_exponent - squared_exponent;
	} else if (radicand_exponent < squared_exponent) {
		squared <<= squared_exponent - radicand_exponent;
	}
	return squared < radicand_significand
	           ? -1
	           : (squared > radicand_significand ? 1 : 0);
}

using HighPrecision =
		boost::multiprecision::number<boost::multiprecision::cpp_dec_float<100>>;

struct HighPrecisionComplex final {
	HighPrecision real{};
	HighPrecision imaginary{};
};

auto high_precision_gram_entry(Eigen::MatrixXcd const& value,
		                             std::size_t row,
		                             std::size_t column,
		                             bool source_adjoint_times_source)
		-> HighPrecisionComplex {
	auto result = HighPrecisionComplex{};
	for (Eigen::Index inner = 0; inner < value.rows(); ++inner) {
		auto const first = source_adjoint_times_source
		                         ? value(inner, static_cast<Eigen::Index>(row))
		                         : value(static_cast<Eigen::Index>(row), inner);
		auto const second = source_adjoint_times_source
		                          ? value(inner, static_cast<Eigen::Index>(column))
		                          : value(static_cast<Eigen::Index>(column), inner);
		auto const ar = HighPrecision{first.real()};
		auto const ai = HighPrecision{first.imag()};
		auto const br = HighPrecision{second.real()};
		auto const bi = HighPrecision{second.imag()};
		result.real += ar * br + ai * bi;
		result.imaginary += source_adjoint_times_source ? ar * bi - ai * br
		                                                : ai * br - ar * bi;
	}
	if (row == column) {
		result.real -= HighPrecision{1};
	}
	return result;
}

auto high_precision_gram_spectral_norm(Eigen::MatrixXcd const& value,
		                                     bool source_adjoint_times_source)
		-> HighPrecision {
	REQUIRE(value.rows() == 2);
	REQUIRE(value.cols() == 2);
	auto const top_left =
			high_precision_gram_entry(value, 0U, 0U, source_adjoint_times_source);
	auto const top_right =
			high_precision_gram_entry(value, 0U, 1U, source_adjoint_times_source);
	auto const bottom_right =
			high_precision_gram_entry(value, 1U, 1U, source_adjoint_times_source);
	auto const trace = top_left.real + bottom_right.real;
	auto const difference = top_left.real - bottom_right.real;
	using boost::multiprecision::sqrt;
	auto const discriminant = sqrt(
			difference * difference +
			HighPrecision{4} *
					(top_right.real * top_right.real +
					 top_right.imaginary * top_right.imaginary));
	auto const first = (trace + discriminant) / HighPrecision{2};
	auto const second = (trace - discriminant) / HighPrecision{2};
	using boost::multiprecision::abs;
	auto const first_magnitude = HighPrecision{abs(first)};
	auto const second_magnitude = HighPrecision{abs(second)};
	auto const maximum =
			first_magnitude < second_magnitude ? second_magnitude : first_magnitude;
	return maximum;
}

auto high_precision_source_norm(Eigen::MatrixXcd const& value, bool rows)
		-> HighPrecision {
	auto maximum = HighPrecision{};
	auto const outer = rows ? value.rows() : value.cols();
	auto const inner = rows ? value.cols() : value.rows();
	for (Eigen::Index first = 0; first < outer; ++first) {
		auto squared = HighPrecision{};
		for (Eigen::Index second = 0; second < inner; ++second) {
			auto const entry = rows ? value(first, second) : value(second, first);
			auto const real = HighPrecision{entry.real()};
			auto const imaginary = HighPrecision{entry.imag()};
			squared += real * real + imaginary * imaginary;
		}
		maximum = std::max(maximum, squared);
	}
	using boost::multiprecision::sqrt;
	return HighPrecision{sqrt(maximum)};
}

template <class Factory, class Value>
auto require_unsupported_first(Factory factory, Value value) -> void {
	auto const result = factory(std::move(value), ValidationTolerance{-1.0},
	                            &unsupported_rounding);
	REQUIRE_FALSE(result);
	CHECK(result.error().code == BuildErrorCode::unsupported_numeric_environment);
}

TEST_CASE("Numeric environment capture is stable and observational",
          "[circuit_numeric_environment]") {
	RoundingModeGuard const nearest{FE_TONEAREST};
	auto const before = std::fegetround();
	auto const first = capture_numeric_environment();
	auto const second = capture_numeric_environment();

	REQUIRE(first);
	REQUIRE(second);
	CHECK(*first == *second);
	CHECK(first->proof_model_version == 1U);
	CHECK(first->rounding_mode == FE_TONEAREST);
	CHECK(first->gradual_underflow);
	CHECK(first->relevant_fp_control_bits == 0U);
	CHECK(std::fegetround() == before);
}

TEST_CASE(
		"Numeric environment capture preserves every raw sticky status pattern",
		"[circuit_numeric_environment]") {
#if defined(__SSE__) || \
		(defined(__aarch64__) && (defined(__GNUC__) || defined(__clang__)))
	FpControlRegisterGuard const restore_control_on_exit;
	FpStatusRegisterGuard const restore_status_on_exit;
	auto const original_control = read_fp_control_register();
#if defined(__SSE__)
	constexpr auto exception_masks = std::uint64_t{0x3fU << 7U};
	constexpr auto unsupported_modes =
			std::uint64_t{(1U << 15U) | (1U << 6U) | (3U << 13U)};
	write_fp_control_register((original_control | exception_masks) &
	                          ~unsupported_modes);
#else
	constexpr auto unsupported_control =
			std::uint64_t{(1U << 24U) | (0x1fU << 8U) | (1U << 15U)};
	write_fp_control_register(original_control & ~unsupported_control);
#endif

	auto const status_without_flags =
			read_fp_status_register() & ~fp_status_seed_mask;
	for (auto const pattern :
	     std::array{std::uint64_t{0U}, std::uint64_t{1U}, fp_status_seed_mask}) {
		CAPTURE(pattern);
		write_fp_status_register(status_without_flags | pattern);
		auto const before = read_fp_status_register();
		REQUIRE((before & fp_status_seed_mask) == pattern);

		auto const result = capture_numeric_environment();
		REQUIRE(result);
		CHECK(read_fp_status_register() == before);
	}
#else
	SKIP("the platform has no supported FP status-register seam");
#endif
}

TEST_CASE("Numeric environment classification rejects unsupported seams",
          "[circuit_numeric_environment]") {
	auto observation = observe_numeric_environment();
	observation.rounding_mode = FE_DOWNWARD;
	auto result = classify_numeric_environment(observation);
	REQUIRE_FALSE(result);
	CHECK(result.error() == NumericEnvironmentIssue::unsupported_rounding);

	observation.rounding_mode = FE_TONEAREST;
	observation.gradual_underflow = false;
	result = classify_numeric_environment(observation);
	REQUIRE_FALSE(result);
	CHECK(result.error() == NumericEnvironmentIssue::unsupported_subnormals);

	observation.gradual_underflow = true;
	observation.relevant_fp_control_bits = numeric_environment_control_mask();
	result = classify_numeric_environment(observation);
	REQUIRE_FALSE(result);
	CHECK(result.error() == NumericEnvironmentIssue::unsupported_control_state);

	observation.relevant_fp_control_bits = 0U;
	observation.control_state_observable = false;
	result = classify_numeric_environment(observation);
	REQUIRE_FALSE(result);
	CHECK(result.error() == NumericEnvironmentIssue::unsupported_control_state);
}

TEST_CASE("Capture rejects and preserves an actual unsupported control state",
          "[circuit_numeric_environment]") {
#if defined(__SSE__) || \
		(defined(__aarch64__) && (defined(__GNUC__) || defined(__clang__)))
	auto const original = read_fp_control_register();
	{
		FpControlRegisterGuard const restore_on_exit;
		auto const mutation_mask = numeric_environment_control_mask();
		REQUIRE(mutation_mask != 0U);
		write_fp_control_register(original & ~mutation_mask);
		auto const supported = read_fp_control_register();
		auto writable_mutations = std::size_t{};
		for (auto const mutation : fp_control_mutation_bits) {
			write_fp_control_register(supported | mutation);
			auto const mutated = read_fp_control_register();
			if ((mutated & mutation) == 0U) {
				continue;
			}
			++writable_mutations;

			auto const result = capture_numeric_environment();
			REQUIRE_FALSE(result);
			CHECK(result.error() ==
			      NumericEnvironmentIssue::unsupported_control_state);
			CHECK((read_fp_control_register() & fp_control_comparison_mask) ==
			      (mutated & fp_control_comparison_mask));
			write_fp_control_register(supported);
		}
		if (writable_mutations == 0U) {
			SKIP("the platform exposes no writable unsupported FP control bits");
		}
	}
	CHECK((read_fp_control_register() & fp_control_comparison_mask) ==
	      (original & fp_control_comparison_mask));
#else
	SKIP("the platform has no supported FP control-register seam");
#endif
}

TEST_CASE("Matrix factories admit the numeric environment before all inputs",
          "[circuit_numeric_environment]") {
	require_unsupported_first(&testing::make_unitary_with_capture,
	                          Eigen::MatrixXcd{});
	require_unsupported_first(&testing::make_isometry_with_capture,
	                          Eigen::MatrixXcd{});
	require_unsupported_first(&testing::make_diagonal_with_capture,
	                          Eigen::VectorXcd{});
	require_unsupported_first(&testing::make_dense_projector_with_capture,
	                          Eigen::MatrixXcd{});

	auto const subnormal = testing::make_unitary_with_capture(
			Eigen::MatrixXcd{}, ValidationTolerance{-1.0}, &unsupported_subnormals);
	REQUIRE_FALSE(subnormal);
	CHECK(subnormal.error().code ==
	      BuildErrorCode::unsupported_numeric_environment);

	auto const control = testing::make_unitary_with_capture(
			Eigen::MatrixXcd{}, ValidationTolerance{-1.0},
			&unsupported_control_state);
	REQUIRE_FALSE(control);
	CHECK(control.error().code ==
	      BuildErrorCode::unsupported_numeric_environment);
}

TEST_CASE("Public factories retain caller FP state and exempt exact payloads",
          "[circuit_numeric_environment]") {
	auto const isometry = make_isometry(Eigen::Matrix2cd::Identity());
	auto const dense = make_dense_projector(Eigen::Matrix2cd::Identity());
	REQUIRE(isometry);
	REQUIRE(dense);

	auto const check_unsupported = [](auto const& result) {
		REQUIRE_FALSE(result);
		CHECK(result.error() ==
		      BuildError{.code = BuildErrorCode::unsupported_numeric_environment});
	};
	for (auto const mode : std::array{FE_DOWNWARD, FE_UPWARD, FE_TOWARDZERO}) {
		RoundingModeGuard const unsupported{mode};
		auto const before = std::fegetround();
		check_unsupported(make_unitary(Eigen::MatrixXcd{}));
		check_unsupported(make_isometry(Eigen::MatrixXcd{}));
		check_unsupported(make_diagonal(Eigen::VectorXcd{}));
		check_unsupported(make_dense_projector(Eigen::MatrixXcd{}));
		CHECK(std::fegetround() == before);

		CHECK(make_pauli_word("XYZ"));
		CHECK(make_projector(
				CoordinateProjector{.dimension = 2U, .basis_indices = {1U}}));
		CHECK(make_projector(IsometryProjector{*isometry}));
		CHECK(make_projector(DenseProjector{*dense}));
		CHECK(std::fegetround() == before);
	}
}

TEST_CASE("Payloads retain immutable numeric evidence and fingerprint identity",
          "[circuit_numeric_environment]") {
	auto value = Eigen::MatrixXcd::Identity(4, 4).eval();
	value.array() += std::complex<double>{1.0e-12, 0.0};
	auto const isometry =
			make_isometry(std::move(value), ValidationTolerance{1.0e-9});
	auto const unitary = make_unitary(Eigen::Matrix2cd::Identity());
	auto diagonal_value = Eigen::Vector2cd{};
	diagonal_value << std::complex<double>{1.0, 0.0},
			std::complex<double>{0.0, 1.0};
	auto const diagonal = make_diagonal(std::move(diagonal_value));
	auto const projector = make_dense_projector(Eigen::Matrix2cd::Identity());
	auto const environment = capture_numeric_environment();

	REQUIRE(environment);
	REQUIRE(unitary);
	REQUIRE(isometry);
	REQUIRE(diagonal);
	REQUIRE(projector);

	STATIC_REQUIRE(
			std::is_same_v<decltype(PayloadNumericsAccess::fingerprint(**unitary)),
	                   NumericEnvironmentFingerprint>);
	CHECK(PayloadNumericsAccess::fingerprint(**unitary) == *environment);
	CHECK(PayloadNumericsAccess::fingerprint(**isometry) == *environment);
	CHECK(PayloadNumericsAccess::fingerprint(**diagonal) == *environment);
	CHECK(PayloadNumericsAccess::fingerprint(**projector) == *environment);

	auto const unitary_evidence = PayloadNumericsAccess::numerics(**unitary);
	CHECK(unitary_evidence.dimension == 2U);
	CHECK(std::isfinite(unitary_evidence.left_gram_error_bound));
	CHECK(std::isfinite(unitary_evidence.right_gram_error_bound));
	CHECK(unitary_evidence.left_gram_error_bound >= 0.0);
	CHECK(unitary_evidence.right_gram_error_bound >= 0.0);

	auto const isometry_evidence = PayloadNumericsAccess::numerics(**isometry);
	CHECK(isometry_evidence.rows == 4U);
	CHECK(isometry_evidence.columns == 4U);
	CHECK(std::isfinite(isometry_evidence.gram_operator_norm_bound));
	auto const identity = Eigen::MatrixXcd::Identity(4, 4);
	auto const gram_error =
			(isometry.value()->value().adjoint() * isometry.value()->value() -
	     identity)
					.cwiseAbs()
					.maxCoeff();
	CHECK(isometry_evidence.gram_operator_norm_bound > gram_error);

	auto const diagonal_evidence = PayloadNumericsAccess::numerics(**diagonal);
	CHECK(diagonal_evidence.dimension == 2U);
	CHECK(std::isfinite(diagonal_evidence.max_modulus_error_bound));
	CHECK(diagonal_evidence.max_modulus_error_bound >= 0.0);

	auto const projector_evidence = PayloadNumericsAccess::numerics(**projector);
	CHECK(projector_evidence.dimension == 2U);
	CHECK(std::isfinite(projector_evidence.antihermitian_error_bound));
	CHECK(std::isfinite(projector_evidence.left_idempotence_error_bound));
	CHECK(std::isfinite(projector_evidence.right_idempotence_error_bound));
	CHECK(std::isfinite(projector_evidence.max_entry_bound));
	CHECK(std::isfinite(projector_evidence.max_row_norm_bound));
	CHECK(std::isfinite(projector_evidence.max_column_norm_bound));
}

TEST_CASE("All matrix payloads retain an injected fingerprint exactly",
          "[circuit_numeric_environment]") {
	auto diagonal_value = Eigen::Vector2cd{};
	diagonal_value << std::complex<double>{1.0, 0.0},
			std::complex<double>{0.0, 1.0};
	auto const unitary = testing::make_unitary_with_capture(
			Eigen::Matrix2cd::Identity(), {}, &distinctive_environment);
	auto const isometry = testing::make_isometry_with_capture(
			Eigen::Matrix2cd::Identity(), {}, &distinctive_environment);
	auto const diagonal = testing::make_diagonal_with_capture(
			std::move(diagonal_value), {}, &distinctive_environment);
	auto const projector = testing::make_dense_projector_with_capture(
			Eigen::Matrix2cd::Identity(), {}, &distinctive_environment);

	REQUIRE(unitary);
	REQUIRE(isometry);
	REQUIRE(diagonal);
	REQUIRE(projector);
	CHECK(PayloadNumericsAccess::fingerprint(**unitary) ==
	      distinctive_fingerprint);
	CHECK(PayloadNumericsAccess::fingerprint(**isometry) ==
	      distinctive_fingerprint);
	CHECK(PayloadNumericsAccess::fingerprint(**diagonal) ==
	      distinctive_fingerprint);
	CHECK(PayloadNumericsAccess::fingerprint(**projector) ==
	      distinctive_fingerprint);
}

TEST_CASE("Certified unitary evidence exposes call-local proof work",
	          "[circuit_numeric_environment][unitary_proof]") {
	testing::UnitaryProofWork work{};
	auto const unitary = testing::make_unitary_with_capture_and_work(
			Eigen::MatrixXcd::Identity(4, 4), ValidationTolerance{},
			&distinctive_environment, work);
	REQUIRE(unitary);
	CHECK(work.gram_centers == 1U);
	CHECK(work.source_squared_terms == 16U);
	CHECK(work.source_norm_roots == 2U);
	CHECK(work.gram_cells == 10U);
	CHECK(work.scalar_dot_terms == 40U);
	CHECK(work.sqrt_binary_search_fallbacks <= work.source_norm_roots);

	auto const evidence = PayloadNumericsAccess::numerics(**unitary);
	CHECK(evidence.left_gram_error_bound == evidence.right_gram_error_bound);
}

TEST_CASE("Numeric environment rejection precedes certified unitary proof work",
          "[circuit_numeric_environment][unitary_proof]") {
	testing::UnitaryProofWork work{};
	auto const result = testing::make_unitary_with_capture_and_work(
			Eigen::MatrixXcd{}, ValidationTolerance{-1.0}, &unsupported_rounding,
			work);
	REQUIRE_FALSE(result);
	CHECK(result.error().code == BuildErrorCode::unsupported_numeric_environment);
	CHECK(work == testing::UnitaryProofWork{});
}

TEST_CASE(
		"Certified unitary evidence encloses independent high-precision defects",
		"[circuit_numeric_environment][unitary_proof]") {
	auto const require_enclosure = [](Eigen::MatrixXcd const& value,
	                                  ValidationTolerance tolerance) {
		testing::UnitaryProofWork work{};
		auto unitary = testing::make_unitary_with_capture_and_work(
				value, tolerance, &distinctive_environment, work);
		REQUIRE(unitary);
		auto const evidence = PayloadNumericsAccess::numerics(**unitary);
		auto const right = high_precision_gram_spectral_norm(value, true);
		auto const left = high_precision_gram_spectral_norm(value, false);
		CHECK(HighPrecision{evidence.right_gram_error_bound} >= right);
		CHECK(HighPrecision{evidence.left_gram_error_bound} >= left);
		CHECK(HighPrecision{evidence.max_row_norm_bound} >=
		      high_precision_source_norm(value, true));
		CHECK(HighPrecision{evidence.max_column_norm_bound} >=
		      high_precision_source_norm(value, false));
	};

	SECTION("cancelling irrational rotation") {
		auto const inverse_root_two = 1.0 / std::sqrt(2.0);
		auto const value =
				(Eigen::Matrix2cd{} << inverse_root_two, inverse_root_two,
				 -inverse_root_two, inverse_root_two)
						.finished();
		require_enclosure(value, ValidationTolerance{1.0e-12});
	}

	SECTION("gradual-underflow residual") {
		auto value = Eigen::Matrix2cd::Identity().eval();
		value(0, 1) = std::numeric_limits<double>::denorm_min();
		require_enclosure(value, ValidationTolerance{0.0});
	}

	SECTION("loose-admitted nonnormal square matrix") {
		auto const value =
				(Eigen::Matrix2cd{} << 1.0, 0.125, 0.0, 0.75).finished();
		testing::UnitaryProofWork work{};
		auto unitary = testing::make_unitary_with_capture_and_work(
				value, ValidationTolerance{0.5}, &distinctive_environment, work);
		REQUIRE(unitary);
		auto const evidence = PayloadNumericsAccess::numerics(**unitary);
		CHECK(HighPrecision{evidence.left_gram_error_bound} >=
		      high_precision_gram_spectral_norm(value, false));
		CHECK(HighPrecision{evidence.right_gram_error_bound} >=
		      high_precision_gram_spectral_norm(value, true));
		CHECK(evidence.max_row_norm_bound > evidence.max_column_norm_bound);
	}
}

TEST_CASE("Exact identity and permutation retain zero-tolerance admission",
	          "[circuit_numeric_environment][unitary_proof]") {
	auto permutation = Eigen::MatrixXcd::Zero(4, 4).eval();
	permutation(0, 3) = 1.0;
	permutation(1, 0) = 1.0;
	permutation(2, 1) = std::complex<double>{0.0, 1.0};
	permutation(3, 2) = -1.0;
	CHECK(make_unitary(Eigen::MatrixXcd::Identity(4, 4),
	                   ValidationTolerance{0.0}));
	CHECK(make_unitary(std::move(permutation), ValidationTolerance{0.0}));
}

TEST_CASE(
		"Isometry Gram evidence bounds independent dyadic row and column sums",
		"[circuit_numeric_environment]") {
	constexpr auto source_coefficient = 0x1p-20;
	constexpr auto gram_entry = 0x1p-40;
	constexpr std::array gram_residual{
			std::array{gram_entry, gram_entry},
			std::array{gram_entry, gram_entry},
	};
	constexpr std::array row_sums{
			gram_residual[0][0] + gram_residual[0][1],
			gram_residual[1][0] + gram_residual[1][1],
	};
	constexpr std::array column_sums{
			gram_residual[0][0] + gram_residual[1][0],
			gram_residual[0][1] + gram_residual[1][1],
	};
	constexpr auto maximum_row_sum = 0x1p-39;
	constexpr auto maximum_column_sum = 0x1p-39;
	constexpr auto independent_operator_bound = 0x1p-39;
	static_assert(row_sums[0] == maximum_row_sum &&
	              row_sums[1] == maximum_row_sum);
	static_assert(column_sums[0] == maximum_column_sum &&
	              column_sums[1] == maximum_column_sum);

	auto value = Eigen::MatrixXcd::Zero(4, 2).eval();
	value(0, 0) = 1.0;
	value(1, 1) = 1.0;
	value(2, 0) = source_coefficient;
	value(2, 1) = source_coefficient;
	auto const isometry = make_isometry(std::move(value));
	REQUIRE(isometry);

	auto const evidence = PayloadNumericsAccess::numerics(**isometry);
	CHECK(evidence.rows == 4U);
	CHECK(evidence.columns == 2U);
	CHECK(evidence.gram_operator_norm_bound >= independent_operator_bound);
	CHECK(evidence.gram_operator_norm_bound > gram_entry);
}

TEST_CASE("Software directed square roots bracket exact dyadics",
          "[circuit_numeric_environment]") {
	testing::DirectedSqrtWork work{};
	for (auto const zero : {0.0, -0.0}) {
		auto const down = testing::sqrt_down_with_work(zero, work);
		auto const up = testing::sqrt_up_with_work(zero, work);
		REQUIRE(down);
		REQUIRE(up);
		CHECK(std::bit_cast<std::uint64_t>(*down) == 0U);
		CHECK(std::bit_cast<std::uint64_t>(*up) == 0U);
	}

	for (auto const [radicand, exact_root] :
	     {std::pair{1.0, 1.0}, std::pair{4.0, 2.0}, std::pair{0.25, 0.5},
	      std::pair{std::numeric_limits<double>::denorm_min(),
	                std::ldexp(1.0, -537)},
	      std::pair{std::numeric_limits<double>::min(), std::ldexp(1.0, -511)}}) {
		auto const down = testing::sqrt_down_with_work(radicand, work);
		auto const up = testing::sqrt_up_with_work(radicand, work);
		REQUIRE(down);
		REQUIRE(up);
		CHECK(*down == exact_root);
		CHECK(*up == exact_root);
		CHECK(compare_exact_square(*down, radicand) == 0);
	}

	auto const adjacent = std::nextafter(1.0, 2.0);
	auto const down = testing::sqrt_down_with_work(adjacent, work);
	auto const up = testing::sqrt_up_with_work(adjacent, work);
	REQUIRE(down);
	REQUIRE(up);
	CHECK(*down == 1.0);
	CHECK(*up == std::nextafter(1.0, 2.0));
	CHECK(compare_exact_square(*down, adjacent) < 0);
	CHECK(compare_exact_square(*up, adjacent) > 0);

	for (auto const bits : std::array{
				 std::uint64_t{0x0000000000000001},
				 std::uint64_t{0x000fffffffffffff},
				 std::uint64_t{0x0010000000000000},
				 std::uint64_t{0x0010000000000001},
				 std::uint64_t{0x3fefffffffffffff},
				 std::uint64_t{0x3ff0000000000001},
				 std::uint64_t{0x4000000000000001},
				 std::uint64_t{0x7fefffffffffffff},
		 }) {
		auto const radicand = std::bit_cast<double>(bits);
		auto const seeded_down = testing::sqrt_down_with_work(radicand, work);
		auto const seeded_up = testing::sqrt_up_with_work(radicand, work);
		INFO("radicand_bits=" << bits);
		REQUIRE(seeded_down);
		REQUIRE(seeded_up);
		CHECK(compare_exact_square(*seeded_down, radicand) <= 0);
		CHECK(compare_exact_square(*seeded_up, radicand) >= 0);
		CHECK((*seeded_down == *seeded_up ||
		       std::nextafter(*seeded_down,
		                      std::numeric_limits<double>::infinity()) ==
						 *seeded_up));
	}
	CHECK(work.calls == 32U);
	CHECK(work.binary_search_fallbacks <= work.calls);
}

TEST_CASE("Directed square roots distrust and certify an injected candidate",
          "[circuit_numeric_environment]") {
	testing::DirectedSqrtWork work{};
	auto const bracket = [&](double value, double candidate) {
		auto down = testing::sqrt_down_with_candidate(value, candidate, work);
		auto up = testing::sqrt_up_with_candidate(value, candidate, work);
		REQUIRE(down);
		REQUIRE(up);
		return std::pair{*down, *up};
	};
	auto const below_one = std::nextafter(1.0, 0.0);
	auto const above_one =
			std::nextafter(1.0, std::numeric_limits<double>::infinity());
	auto const nonexact = std::nextafter(1.0, 2.0);

	CHECK(bracket(1.0, below_one) == std::pair{1.0, 1.0});
	CHECK(bracket(1.0, above_one) == std::pair{1.0, 1.0});
	CHECK(bracket(nonexact, 1.0) == std::pair{1.0, above_one});
	CHECK(bracket(nonexact, above_one) == std::pair{1.0, above_one});
	CHECK(bracket(nonexact, 0.5) == std::pair{1.0, above_one});
	CHECK(work.calls == 10U);
	CHECK(work.binary_search_fallbacks == 2U);
}

TEST_CASE("Numeric bounds reject invalid endpoints and preserve direction",
          "[circuit_numeric_environment]") {
	for (auto const invalid : {-1.0, std::numeric_limits<double>::infinity(),
	                           std::numeric_limits<double>::quiet_NaN()}) {
		CHECK_FALSE(sqrt_down(invalid));
		CHECK_FALSE(sqrt_up(invalid));
	}

	auto const sum_down = add_down(0.1, 0.2);
	auto const sum_up = add_up(0.1, 0.2);
	auto const product_down = mul_down(0.1, 0.2);
	auto const product_up = mul_up(0.1, 0.2);
	REQUIRE(sum_down);
	REQUIRE(sum_up);
	REQUIRE(product_down);
	REQUIRE(product_up);
	CHECK(*sum_down <= 0.3);
	CHECK(*sum_up >= 0.3);
	CHECK(*sum_down <= *sum_up);
	CHECK(*product_down <= 0.02);
	CHECK(*product_up >= 0.02);
	CHECK(*product_down <= *product_up);

	auto const gamma = gamma_up(8U);
	auto const accumulation = accumulation_up(8U, 1.0);
	REQUIRE(gamma);
	REQUIRE(accumulation);
	CHECK(*gamma > 0.0);
	CHECK(*accumulation >= *gamma);
	CHECK(gamma_up((std::size_t{1} << 53U) - 1U));
	CHECK_FALSE(gamma_up(std::size_t{1} << 53U));
}

}  // namespace
