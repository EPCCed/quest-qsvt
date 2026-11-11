#if defined(__clang__)
#pragma clang diagnostic ignored "-Wc2y-extensions"
#endif

#include <circuit/payloads.hpp>

#include <array>
#include <catch2/catch_test_macros.hpp>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <Eigen/Core>
#include <limits>
#include <memory>
#include <type_traits>
#include <utility>
#include <variant>

namespace {

using namespace qsvt_tools::circuit;

auto expected_error(BuildErrorCode code,
                    std::array<std::int64_t, 4> context = {},
                    std::uint8_t context_size = 0U) -> BuildError {
	return BuildError{
			.code = code, .context = context, .context_size = context_size};
}

auto valid_isometry() -> Eigen::MatrixXcd {
	auto value = Eigen::MatrixXcd{4, 2};
	value.setZero();
	value(0, 0) = 1.0;
	value(1, 1) = 1.0;
	return value;
}

template <class Payload>
void check_descriptor_copies(Payload const& admitted) {
	STATIC_REQUIRE(std::is_nothrow_copy_constructible_v<Payload>);
	STATIC_REQUIRE_FALSE(std::is_copy_assignable_v<Payload>);
	STATIC_REQUIRE_FALSE(std::is_move_assignable_v<Payload>);
	// Rvalues bind to the copy constructor and must leave the source usable.
	STATIC_REQUIRE(std::is_nothrow_move_constructible_v<Payload>);
	auto copied = admitted;
	auto from_rvalue = Payload{std::move(copied)};
	CHECK(std::addressof(copied.value()) == std::addressof(admitted.value()));
	CHECK(std::addressof(from_rvalue.value()) ==
	      std::addressof(admitted.value()));
	CHECK(copied.bytes() == admitted.bytes());
	CHECK(from_rvalue.bytes() == admitted.bytes());
}

TEST_CASE("Payload records are final, immutable, and factory-owned",
          "[circuit][payload]") {
	STATIC_REQUIRE(std::is_final_v<UnitaryPayload>);
	STATIC_REQUIRE(std::is_final_v<IsometryPayload>);
	STATIC_REQUIRE(std::is_final_v<DiagonalPayload>);
	STATIC_REQUIRE(std::is_final_v<PauliPayload>);
	STATIC_REQUIRE(std::is_final_v<DenseProjectorPayload>);
	STATIC_REQUIRE_FALSE(std::is_default_constructible_v<UnitaryPayload>);
	STATIC_REQUIRE_FALSE(std::is_default_constructible_v<IsometryPayload>);
	STATIC_REQUIRE_FALSE(std::is_default_constructible_v<DiagonalPayload>);
	STATIC_REQUIRE_FALSE(std::is_default_constructible_v<PauliPayload>);
	STATIC_REQUIRE_FALSE(std::is_default_constructible_v<DenseProjectorPayload>);

	auto const unitary = make_unitary(Eigen::Matrix2cd::Identity());
	auto const isometry = make_isometry(valid_isometry());
	auto const diagonal =
			make_diagonal((Eigen::VectorXcd{4} << 1.0, std::complex<double>{0.0, 1.0},
	                   -1.0, std::complex<double>{0.0, -1.0})
	                      .finished());
	auto const pauli = make_pauli_word("IXYZ");
	auto const projector = make_dense_projector(
			(Eigen::Matrix2cd{} << 1.0, 0.0, 0.0, 0.0).finished());

	REQUIRE(unitary);
	REQUIRE(isometry);
	REQUIRE(diagonal);
	REQUIRE(pauli);
	REQUIRE(projector);
	STATIC_REQUIRE(std::is_const_v<
								 std::remove_reference_t<decltype(unitary.value()->value())>>);
	STATIC_REQUIRE(std::is_const_v<
								 std::remove_reference_t<decltype(isometry.value()->value())>>);
	STATIC_REQUIRE(std::is_const_v<
								 std::remove_reference_t<decltype(diagonal.value()->value())>>);
	STATIC_REQUIRE(std::is_const_v<
								 std::remove_reference_t<decltype(pauli.value()->value())>>);
	STATIC_REQUIRE(
			std::is_const_v<
					std::remove_reference_t<decltype(projector.value()->value())>>);
	CHECK(unitary.value()->bytes() == 4U * sizeof(std::complex<double>));
	CHECK(isometry.value()->bytes() == 8U * sizeof(std::complex<double>));
	CHECK(diagonal.value()->bytes() == 4U * sizeof(std::complex<double>));
	CHECK(pauli.value()->bytes() == 4U * sizeof(char));
	CHECK(projector.value()->bytes() == 4U * sizeof(std::complex<double>));
	check_descriptor_copies(**unitary);
	check_descriptor_copies(**isometry);
	check_descriptor_copies(**diagonal);
	check_descriptor_copies(**pauli);
	check_descriptor_copies(**projector);
}

TEST_CASE("Equal payload values retain distinct address identity",
          "[circuit][payload]") {
	auto const first = make_unitary(Eigen::Matrix2cd::Identity());
	auto const second = make_unitary(Eigen::Matrix2cd::Identity());
	REQUIRE(first);
	REQUIRE(second);

	auto const copy = first.value();
	CHECK(first.value().get() != second.value().get());
	CHECK(first.value().get() == copy.get());
}

TEST_CASE("Unitary payload validation is finite, dimensional, and relative",
          "[circuit][payload]") {
	SECTION("empty") {
		auto const result = make_unitary(Eigen::MatrixXcd{0, 0});
		REQUIRE_FALSE(result);
		CHECK(result.error() ==
		      expected_error(BuildErrorCode::invalid_matrix_dimension, {0, 0}, 2U));
	}
	SECTION("rectangular") {
		auto const result = make_unitary(Eigen::MatrixXcd::Zero(2, 4));
		REQUIRE_FALSE(result);
		CHECK(result.error() ==
		      expected_error(BuildErrorCode::invalid_matrix_dimension, {2, 4}, 2U));
	}
	SECTION("non-power-of-two") {
		auto const result = make_unitary(Eigen::MatrixXcd::Identity(3, 3));
		REQUIRE_FALSE(result);
		CHECK(result.error() ==
		      expected_error(BuildErrorCode::invalid_matrix_dimension, {3, 3}, 2U));
	}
	SECTION("first nonfinite entry is row-major") {
		auto value = Eigen::Matrix2cd::Identity().eval();
		value(0, 1) = std::numeric_limits<double>::infinity();
		value(1, 0) = std::numeric_limits<double>::quiet_NaN();
		auto const result = make_unitary(std::move(value));
		REQUIRE_FALSE(result);
		CHECK(result.error() ==
		      expected_error(BuildErrorCode::invalid_payload, {0, 1}, 2U));
	}
	SECTION("nonunitary") {
		auto const result = make_unitary(Eigen::Matrix2cd::Ones());
		REQUIRE_FALSE(result);
		CHECK(result.error() ==
		      expected_error(BuildErrorCode::nonunitary_matrix, {2}, 1U));
	}
	SECTION("near-unitary relative tolerance") {
		auto value = Eigen::Matrix2cd::Identity().eval();
		value(0, 0) += 2.0e-11;
		CHECK(make_unitary(value));
		value(0, 0) += 1.0e-6;
		CHECK_FALSE(make_unitary(value));
	}
	SECTION("Frobenius reference preserves the legacy acceptance boundary") {
		constexpr auto perturbation = 0x1p-40;
		constexpr auto gram_error = 0x1p-39;
		auto value = Eigen::MatrixXcd::Identity(4, 4).eval();
		value(0, 0) += perturbation;

		CHECK(make_unitary(value, ValidationTolerance{0.55 * gram_error}));
		auto const rejected =
				make_unitary(value, ValidationTolerance{0.49 * gram_error});
		REQUIRE_FALSE(rejected);
		CHECK(rejected.error() ==
		      expected_error(BuildErrorCode::nonunitary_matrix, {4}, 1U));
	}
	SECTION("invalid tolerance") {
		auto const nonfinite = make_unitary(
				Eigen::Matrix2cd::Identity(),
				ValidationTolerance{std::numeric_limits<double>::quiet_NaN()});
		REQUIRE_FALSE(nonfinite);
		CHECK(nonfinite.error() ==
		      expected_error(BuildErrorCode::nonfinite_parameter, {0}, 1U));
		auto const negative =
				make_unitary(Eigen::Matrix2cd::Identity(), ValidationTolerance{-1.0});
		REQUIRE_FALSE(negative);
		CHECK(negative.error() == expected_error(BuildErrorCode::invalid_payload));
	}
}

TEST_CASE("Isometry payloads require normalized columns in a qubit row space",
          "[circuit][payload]") {
	SECTION("rows smaller than columns") {
		auto const result = make_isometry(Eigen::MatrixXcd::Zero(2, 4));
		REQUIRE_FALSE(result);
		CHECK(result.error() ==
		      expected_error(BuildErrorCode::invalid_matrix_dimension, {2, 4}, 2U));
	}
	SECTION("non-power-of-two logical rank") {
		auto value = Eigen::MatrixXcd::Zero(4, 3).eval();
		value.topRows(3) = Eigen::Matrix3cd::Identity();
		auto const result = make_isometry(std::move(value));
		REQUIRE(result.has_value());
		CHECK(result.value()->value().cols() == 3);
	}
	SECTION("nonfinite") {
		auto value = valid_isometry();
		value(2, 1) = std::numeric_limits<double>::quiet_NaN();
		auto const result = make_isometry(std::move(value));
		REQUIRE_FALSE(result);
		CHECK(result.error() ==
		      expected_error(BuildErrorCode::invalid_payload, {2, 1}, 2U));
	}
	SECTION("non-normalized") {
		auto value = valid_isometry();
		value(0, 1) = 1.0;
		auto const result = make_isometry(std::move(value));
		REQUIRE_FALSE(result);
		CHECK(result.error() ==
		      expected_error(BuildErrorCode::invalid_isometry, {4, 2}, 2U));
	}
	SECTION("Frobenius reference preserves the legacy acceptance boundary") {
		constexpr auto perturbation = 0x1p-40;
		constexpr auto gram_error = 0x1p-39;
		auto value = valid_isometry();
		value(0, 0) += perturbation;

		CHECK(make_isometry(value, ValidationTolerance{0.75 * gram_error}));
		auto const rejected =
				make_isometry(value, ValidationTolerance{0.70 * gram_error});
		REQUIRE_FALSE(rejected);
		CHECK(rejected.error() ==
		      expected_error(BuildErrorCode::invalid_isometry, {4, 2}, 2U));
	}
}

TEST_CASE("Diagonal payloads require finite unit-modulus entries",
          "[circuit][payload]") {
	SECTION("empty") {
		auto const result = make_diagonal(Eigen::VectorXcd{});
		REQUIRE_FALSE(result);
		CHECK(result.error() ==
		      expected_error(BuildErrorCode::invalid_matrix_dimension, {0}, 1U));
	}
	SECTION("non-power-of-two") {
		auto const result = make_diagonal(Eigen::VectorXcd::Ones(3));
		REQUIRE_FALSE(result);
		CHECK(result.error() ==
		      expected_error(BuildErrorCode::invalid_matrix_dimension, {3}, 1U));
	}
	SECTION("nonfinite") {
		auto value = Eigen::VectorXcd{2};
		value.setOnes();
		value(1) = std::numeric_limits<double>::infinity();
		auto const result = make_diagonal(std::move(value));
		REQUIRE_FALSE(result);
		CHECK(result.error() ==
		      expected_error(BuildErrorCode::invalid_payload, {1}, 1U));
	}
	SECTION("first non-unit entry") {
		auto value = Eigen::VectorXcd{4};
		value.setOnes();
		value(2) = 0.5;
		value(3) = 0.25;
		auto const result = make_diagonal(std::move(value));
		REQUIRE_FALSE(result);
		CHECK(result.error() ==
		      expected_error(BuildErrorCode::nonunitary_matrix, {2}, 1U));
	}
	SECTION("finite components with overflowing magnitude") {
		auto value = Eigen::VectorXcd{2};
		value.setOnes();
		auto const maximum = std::numeric_limits<double>::max();
		value(0) = std::complex<double>{maximum, maximum};
		auto const result = make_diagonal(std::move(value));
		REQUIRE_FALSE(result);
		CHECK(result.error() ==
		      expected_error(BuildErrorCode::nonunitary_matrix, {0}, 1U));
	}
	SECTION("each entry retains its magnitude-scaled legacy reference") {
		auto value = Eigen::Vector2cd::Ones().eval();
		value(0) = 2.0;

		CHECK(make_diagonal(value, ValidationTolerance{0.75}));
		auto const rejected = make_diagonal(value, ValidationTolerance{0.49});
		REQUIRE_FALSE(rejected);
		CHECK(rejected.error() ==
		      expected_error(BuildErrorCode::nonunitary_matrix, {0}, 1U));
	}
}

TEST_CASE("Pauli payloads reject empty and malformed words",
          "[circuit][payload]") {
	auto const empty = make_pauli_word("");
	REQUIRE_FALSE(empty);
	CHECK(empty.error() == expected_error(BuildErrorCode::invalid_pauli_word));

	auto const malformed = make_pauli_word("IXqZ");
	REQUIRE_FALSE(malformed);
	CHECK(malformed.error() ==
	      expected_error(BuildErrorCode::invalid_pauli_word, {2, 'q'}, 2U));
}

TEST_CASE("Dense projectors validate finite Hermitian idempotence",
          "[circuit][payload]") {
	SECTION("bad dimensions") {
		auto const result = make_dense_projector(Eigen::MatrixXcd::Zero(2, 4));
		REQUIRE_FALSE(result);
		CHECK(result.error() ==
		      expected_error(BuildErrorCode::invalid_matrix_dimension, {2, 4}, 2U));
	}
	SECTION("nonfinite reason") {
		auto value = Eigen::Matrix2cd::Identity().eval();
		value(0, 1) = std::numeric_limits<double>::quiet_NaN();
		auto const result = make_dense_projector(std::move(value));
		REQUIRE_FALSE(result);
		CHECK(result.error() ==
		      expected_error(BuildErrorCode::invalid_projector, {0, 0, 1}, 3U));
	}
	SECTION("non-Hermitian reason") {
		auto value = Eigen::Matrix2cd::Zero().eval();
		value(0, 1) = 1.0;
		auto const result = make_dense_projector(std::move(value));
		REQUIRE_FALSE(result);
		CHECK(result.error() ==
		      expected_error(BuildErrorCode::invalid_projector, {1, 2}, 2U));
	}
	SECTION("non-idempotent reason") {
		auto value = (0.5 * Eigen::Matrix2cd::Identity()).eval();
		auto const result = make_dense_projector(std::move(value));
		REQUIRE_FALSE(result);
		CHECK(result.error() ==
		      expected_error(BuildErrorCode::invalid_projector, {2, 2}, 2U));
	}
	SECTION("finite entries with overflowing reference norm") {
		auto value = Eigen::Matrix2cd::Identity().eval();
		value *= std::numeric_limits<double>::max();
		auto const result = make_dense_projector(std::move(value));
		REQUIRE_FALSE(result);
		CHECK(result.error() ==
		      expected_error(BuildErrorCode::invalid_projector, {1, 2}, 2U));
	}
	SECTION("idempotence retains the legacy P squared semantics") {
		auto value = Eigen::MatrixXcd::Zero(4, 4).eval();
		value(0, 0) = 1.0;
		value(0, 1) = 1.0;
		value(2, 2) = 1.0;
		value(3, 3) = 1.0;

		CHECK(make_dense_projector(value, ValidationTolerance{0.75}));
		auto const rejected =
				make_dense_projector(value, ValidationTolerance{0.70});
		REQUIRE_FALSE(rejected);
		CHECK(rejected.error() ==
		      expected_error(BuildErrorCode::invalid_projector, {1, 4}, 2U));
	}
}

TEST_CASE("Structured projector factories validate identity descriptors",
          "[circuit][payload]") {
	STATIC_REQUIRE(std::is_final_v<ProjectorHandle>);
	STATIC_REQUIRE(sizeof(ProjectorHandle) ==
	               sizeof(std::shared_ptr<Projector const>));
	STATIC_REQUIRE_FALSE(
			std::is_constructible_v<ProjectorHandle,
	                            std::shared_ptr<Projector const>>);
	STATIC_REQUIRE_FALSE(
			std::is_constructible_v<ProjectorHandle, Projector const*>);
	STATIC_REQUIRE(std::is_default_constructible_v<ProjectorHandle>);
	STATIC_REQUIRE(std::is_copy_constructible_v<ProjectorHandle>);
	STATIC_REQUIRE(std::is_nothrow_move_constructible_v<ProjectorHandle>);

	auto const coordinate = make_projector(
			CoordinateProjector{.dimension = 4, .basis_indices = {0, 3}});
	REQUIRE(coordinate);
	CHECK(std::holds_alternative<CoordinateProjector>(*coordinate.value()));
	auto const coordinate_identity_copy = *coordinate;
	CHECK(coordinate_identity_copy.get() == coordinate->get());

	auto const unsorted = make_projector(
			CoordinateProjector{.dimension = 4, .basis_indices = {3, 0, 2}});
	REQUIRE(unsorted);
	auto const& canonical = std::get<CoordinateProjector>(**unsorted);
	CHECK(canonical.basis_indices == std::vector<std::size_t>{0, 2, 3});

	auto const bad_dimension =
			make_projector(CoordinateProjector{.dimension = 3, .basis_indices = {0}});
	REQUIRE_FALSE(bad_dimension);
	CHECK(bad_dimension.error() ==
	      expected_error(BuildErrorCode::invalid_matrix_dimension, {3}, 1U));

	auto const out_of_range = make_projector(
			CoordinateProjector{.dimension = 4, .basis_indices = {0, 4}});
	REQUIRE_FALSE(out_of_range);
	CHECK(out_of_range.error() ==
	      expected_error(BuildErrorCode::invalid_projector, {3, 1}, 2U));

	auto const duplicate = make_projector(
			CoordinateProjector{.dimension = 4, .basis_indices = {2, 2}});
	REQUIRE_FALSE(duplicate);
	CHECK(duplicate.error() ==
	      expected_error(BuildErrorCode::invalid_projector, {4, 1}, 2U));
	auto const early_duplicate = make_projector(
			CoordinateProjector{.dimension = 4, .basis_indices = {2, 2, 1}});
	REQUIRE_FALSE(early_duplicate);
	CHECK(early_duplicate.error() ==
	      expected_error(BuildErrorCode::invalid_projector, {4, 1}, 2U));
	auto const separated_duplicate = make_projector(
			CoordinateProjector{.dimension = 4, .basis_indices = {2, 1, 2}});
	REQUIRE_FALSE(separated_duplicate);
	CHECK(separated_duplicate.error() ==
	      expected_error(BuildErrorCode::invalid_projector, {4, 2}, 2U));

	auto const null_isometry = make_projector(IsometryProjector{.isometry = {}});
	REQUIRE_FALSE(null_isometry);
	CHECK(null_isometry.error() ==
	      expected_error(BuildErrorCode::invalid_projector, {5}, 1U));

	auto const null_dense = make_projector(DenseProjector{.projector = {}});
	REQUIRE_FALSE(null_dense);
	CHECK(null_dense.error() ==
	      expected_error(BuildErrorCode::invalid_projector, {5}, 1U));

	auto const isometry = make_isometry(valid_isometry());
	auto const dense = make_dense_projector(Eigen::Matrix2cd::Identity());
	REQUIRE(isometry);
	REQUIRE(dense);
	CHECK(make_projector(IsometryProjector{isometry.value()}));
	CHECK(make_projector(DenseProjector{dense.value()}));

	auto const coordinate_copy = coordinate.value();
	auto const coordinate_again = make_projector(
			CoordinateProjector{.dimension = 4, .basis_indices = {0, 3}});
	REQUIRE(coordinate_again);
	CHECK(coordinate.value().get() == coordinate_copy.get());
	CHECK(coordinate.value().get() != coordinate_again.value().get());
}

}  // namespace
