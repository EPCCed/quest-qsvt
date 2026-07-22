#if defined(__clang__)
#pragma clang diagnostic ignored "-Wc2y-extensions"
#endif

#include "numeric_bounds.hpp"
#include "numeric_environment.hpp"

#include <circuit/payloads.hpp>

#include <array>
#include <bit>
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

TEST_CASE("Software directed square roots bracket exact dyadics",
          "[circuit_numeric_environment]") {
	for (auto const zero : {0.0, -0.0}) {
		auto const down = sqrt_down(zero);
		auto const up = sqrt_up(zero);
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
		auto const down = sqrt_down(radicand);
		auto const up = sqrt_up(radicand);
		REQUIRE(down);
		REQUIRE(up);
		CHECK(*down == exact_root);
		CHECK(*up == exact_root);
		CHECK(compare_exact_square(*down, radicand) == 0);
	}

	auto const adjacent = std::nextafter(1.0, 2.0);
	auto const down = sqrt_down(adjacent);
	auto const up = sqrt_up(adjacent);
	REQUIRE(down);
	REQUIRE(up);
	CHECK(*down == 1.0);
	CHECK(*up == std::nextafter(1.0, 2.0));
	CHECK(compare_exact_square(*down, adjacent) < 0);
	CHECK(compare_exact_square(*up, adjacent) > 0);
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
