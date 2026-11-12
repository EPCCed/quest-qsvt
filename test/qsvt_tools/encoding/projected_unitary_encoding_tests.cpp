#include <circuit/expression.hpp>
#include <circuit/stats.hpp>
#include <encoding/block_encoding.hpp>
#include <encoding/projected_unitary_encoding.hpp>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <complex>
#include <concepts>
#include <cstdint>
#include <Eigen/Core>
#include <expected>
#include <limits>
#include <memory>
#include <span>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace {

using qsvt_tools::LogicalSubspaceLayout;
using qsvt_tools::TransformBuildErrorCode;
using qsvt_tools::block_encoding::BlockEncoding;
using qsvt_tools::circuit::BuildError;
using qsvt_tools::circuit::BuildErrorCode;
using qsvt_tools::circuit::Controls;
using qsvt_tools::circuit::CoordinateProjector;
using qsvt_tools::circuit::IsometryHandle;
using qsvt_tools::circuit::IsometryProjector;
using qsvt_tools::circuit::ProjectorHandle;
using qsvt_tools::circuit::Qubit;
using qsvt_tools::circuit::UnitaryCircuit;
using qsvt_tools::encoding::from_block_encoding;
using qsvt_tools::encoding::ProjectedSubspace;
using qsvt_tools::encoding::ProjectedUnitaryEncodingCircuit;

template <typename Encoding>
concept FactoryOnlyProjectedEncoding = requires(Encoding const& encoding) {
	{ encoding.unitary() } -> std::same_as<UnitaryCircuit const&>;
	{ encoding.left() } -> std::same_as<ProjectedSubspace const&>;
	{ encoding.right() } -> std::same_as<ProjectedSubspace const&>;
	{ encoding.alpha() } -> std::same_as<double>;
	{ encoding.num_qubits() } -> std::same_as<std::uint32_t>;
	{ encoding.projected_hermitian() } -> std::same_as<bool>;
	{ encoding.observed_oracle_hermiticity_defect() } -> std::same_as<double>;
	{ encoding.hermiticity_tolerance() } -> std::same_as<double>;
	{
		encoding.source_guarantee()
	} -> std::same_as<qsvt_tools::analysis::BlockEncodingGuarantee const&>;
};

template <typename Layout>
concept ReadOnlyLogicalSubspaceLayout = requires(Layout const& layout) {
	{ layout.ancillas() } -> std::same_as<Controls const&>;
	{ layout.query() } -> std::same_as<std::span<Qubit const>>;
	{ layout.isometry() } -> std::same_as<IsometryHandle const&>;
};

template <typename Subspace>
concept ReadOnlyProjectedSubspace = requires(Subspace const& subspace) {
	{
		subspace.layout()
	} -> std::same_as<std::shared_ptr<LogicalSubspaceLayout const> const&>;
	{ subspace.query() } -> std::same_as<std::span<Qubit const>>;
	{ subspace.isometry() } -> std::same_as<IsometryHandle const&>;
	{ subspace.projector() } -> std::same_as<ProjectorHandle const&>;
};

static_assert(FactoryOnlyProjectedEncoding<ProjectedUnitaryEncodingCircuit>);
static_assert(ReadOnlyLogicalSubspaceLayout<LogicalSubspaceLayout>);
static_assert(ReadOnlyProjectedSubspace<ProjectedSubspace>);
static_assert(!std::is_aggregate_v<ProjectedUnitaryEncodingCircuit>);
static_assert(!std::default_initializable<ProjectedUnitaryEncodingCircuit>);
static_assert(!std::is_constructible_v<ProjectedUnitaryEncodingCircuit,
                                       UnitaryCircuit,
                                       ProjectedSubspace,
                                       ProjectedSubspace,
                                       double,
                                       std::uint32_t,
                                       bool>);
static_assert(!std::is_aggregate_v<LogicalSubspaceLayout>);
static_assert(!std::default_initializable<LogicalSubspaceLayout>);
static_assert(!std::is_constructible_v<LogicalSubspaceLayout,
                                       Controls,
                                       std::vector<Qubit>,
                                       IsometryHandle>);
static_assert(!std::is_aggregate_v<ProjectedSubspace>);
static_assert(!std::default_initializable<ProjectedSubspace>);
static_assert(
		!std::is_constructible_v<ProjectedSubspace,
                             std::shared_ptr<LogicalSubspaceLayout const>,
                             ProjectorHandle>);
static_assert(
		std::same_as<
				decltype(qsvt_tools::circuit::adjoint(
						std::declval<ProjectedUnitaryEncodingCircuit const&>().unitary())),
				qsvt_tools::circuit::AdjointExpr<UnitaryCircuit>>);

auto identity_encoding(std::size_t dimension = 2U)
		-> BlockEncoding<Eigen::MatrixXcd> {
	auto const size = static_cast<Eigen::Index>(dimension);
	return BlockEncoding<Eigen::MatrixXcd>{
			.U = Eigen::MatrixXcd::Identity(size, size),
			.PiL = Eigen::MatrixXcd::Identity(size, size),
			.PiR = Eigen::MatrixXcd::Identity(size, size),
			.alpha = 1.0,
	};
}

auto require_build_error(
		std::expected<ProjectedUnitaryEncodingCircuit,
                  qsvt_tools::TransformBuildError> const& result,
		TransformBuildErrorCode code,
		BuildErrorCode cause) -> void {
	REQUIRE_FALSE(result.has_value());
	CHECK(result.error().code == code);
	auto const* build_error = std::get_if<BuildError>(&result.error().cause);
	REQUIRE(build_error != nullptr);
	CHECK(build_error->code == cause);
}

auto materialize(CoordinateProjector const& projector) -> Eigen::MatrixXcd {
	Eigen::MatrixXcd dense =
			Eigen::MatrixXcd::Zero(static_cast<Eigen::Index>(projector.dimension),
	                           static_cast<Eigen::Index>(projector.dimension));
	for (auto basis_index : projector.basis_indices) {
		dense(static_cast<Eigen::Index>(basis_index),
		      static_cast<Eigen::Index>(basis_index)) = 1.0;
	}
	return dense;
}

}  // namespace

TEST_CASE("canonical encoding preserves near-unit singular complements",
          "[encoding][psd_endpoint]") {
	// The two singular values are exactly 1 and 1 - 2^-44. The latter's
	// binary64 squared deficit is 2^-43, below matrix_sqrt's default tolerance.
	auto const near_unit = 1.0 - 0x1p-44;
	auto const complement = std::sqrt(0x1p-43);
	Eigen::MatrixXcd matrix(2, 2);
	matrix << 0.0, std::complex<double>{0.0, 1.0}, near_unit, 0.0;

	auto const source = qsvt_tools::block_encoding::create_block_encoding(matrix);
	REQUIRE(source.has_value());
	CHECK(source->alpha == 1.0);
	REQUIRE(source->U.allFinite());
	CHECK(std::abs(source->U(1, 3) - complement) < 1e-18);
	CHECK(std::abs(source->U(2, 0) - complement) < 1e-18);
	CHECK(source->U(0, 2) == std::complex<double>{0.0, 0.0});
	CHECK(source->U(3, 1) == std::complex<double>{0.0, 0.0});
	CHECK((source->U * source->U.adjoint() - Eigen::Matrix4cd::Identity())
	          .cwiseAbs()
	          .maxCoeff() < 1e-14);
	CHECK((source->PiL.adjoint() * source->U * source->PiR)
	          .isApprox(matrix, 1e-14));

	auto const admitted = from_block_encoding(*source);
	REQUIRE(admitted.has_value());
	CHECK(admitted->alpha() == 1.0);
	CHECK_FALSE(admitted->projected_hermitian());
	CHECK(qsvt_tools::encoding::create_projected_unitary_encoding(matrix)
	          .has_value());
}

TEST_CASE("canonical rectangular completion admits the normalized endpoint",
          "[encoding][psd_endpoint][rectangular]") {
	Eigen::MatrixXcd matrix(2, 3);
	matrix << std::complex<double>{0.23, -0.06}, std::complex<double>{0.07, 0.15},
			std::complex<double>{-0.18, 0.11}, std::complex<double>{0.09, 0.17},
			std::complex<double>{0.21, -0.13}, std::complex<double>{-0.04, 0.08};

	SECTION("wide padded matrix") {}
	SECTION("tall padded adjoint") {
		matrix = matrix.adjoint().eval();
	}

	auto const source = qsvt_tools::block_encoding::create_block_encoding(matrix);
	REQUIRE(source.has_value());
	CHECK(source->alpha == Catch::Approx(0.37731978546006584).margin(1e-15));
	CHECK((source->U * source->U.adjoint() -
	       Eigen::MatrixXcd::Identity(source->U.rows(), source->U.cols()))
	          .cwiseAbs()
	          .maxCoeff() < 1e-12);
	auto const projected =
			(source->alpha * source->PiL.adjoint() * source->U * source->PiR).eval();
	CHECK(projected.topLeftCorner(matrix.rows(), matrix.cols())
	          .isApprox(matrix, 1e-14));
	CHECK(from_block_encoding(*source).has_value());
	CHECK(qsvt_tools::encoding::create_projected_unitary_encoding(matrix)
	          .has_value());
}

TEST_CASE("projected encoding reuses shared isometry and projector handles",
          "[encoding]") {
	auto source = identity_encoding();
	auto const inverse_sqrt_two = 1.0 / std::sqrt(2.0);
	Eigen::MatrixXcd isometry(2, 1);
	isometry << inverse_sqrt_two, std::complex<double>{0.0, inverse_sqrt_two};
	source.PiL = isometry;
	source.PiR = isometry;

	auto encoding = from_block_encoding(source);
	REQUIRE(encoding.has_value());

	CHECK(encoding->alpha() == 1.0);
	CHECK(encoding->num_qubits() == 1U);
	CHECK(encoding->projected_hermitian());
	CHECK(encoding->left().query().size() == 1U);
	CHECK(encoding->left().isometry() == encoding->right().isometry());
	CHECK(encoding->left().projector() == encoding->right().projector());

	auto const* projector =
			std::get_if<IsometryProjector>(encoding->left().projector().get());
	REQUIRE(projector != nullptr);
	CHECK(projector->isometry == encoding->left().isometry());

	auto const stats = qsvt_tools::circuit::storage_stats(encoding->unitary());
	CHECK(stats.complete);
	CHECK_FALSE(stats.overflow);
	CHECK(stats.unique_unitary_payload_count == 1U);
}

TEST_CASE("projected encoding keeps coordinate projectors structural",
          "[encoding]") {
	auto source = identity_encoding(4U);
	Eigen::MatrixXcd isometry = Eigen::MatrixXcd::Zero(4, 2);
	isometry(3, 0) = std::complex<double>{0.0, 1.0};
	isometry(1, 1) = -1.0;
	source.PiL = isometry;
	source.PiR = isometry;

	auto encoding = from_block_encoding(source);
	REQUIRE(encoding.has_value());
	auto const* coordinate =
			std::get_if<CoordinateProjector>(encoding->left().projector().get());
	REQUIRE(coordinate != nullptr);
	CHECK(coordinate->dimension == 4U);
	CHECK(coordinate->basis_indices == std::vector<std::size_t>{1U, 3U});

	Eigen::Matrix4cd expected = Eigen::Matrix4cd::Zero();
	expected(1, 1) = 1.0;
	expected(3, 3) = 1.0;
	CHECK(materialize(*coordinate).isApprox(expected, 0.0));
	CHECK((isometry * isometry.adjoint()).isApprox(expected, 0.0));
	CHECK(encoding->left().projector() == encoding->right().projector());
}

TEST_CASE("projected hermiticity requires both oracle and subspace symmetry",
          "[encoding][validation]") {
	SECTION("non-Hermitian unitary retains defect independent of tolerance") {
		auto source = identity_encoding();
		source.U = (Eigen::Matrix2cd{} << std::complex<double>{0.0, 1.0}, 0.0, 0.0,
		            std::complex<double>{0.0, -1.0})
		               .finished();

		auto strict = from_block_encoding(source);
		auto loose = from_block_encoding(source, 2.0);
		REQUIRE(strict.has_value());
		REQUIRE(loose.has_value());
		CHECK_FALSE(strict->projected_hermitian());
		CHECK(loose->projected_hermitian());
		CHECK(strict->observed_oracle_hermiticity_defect() == Catch::Approx(2.0));
		CHECK(loose->observed_oracle_hermiticity_defect() == Catch::Approx(2.0));
		CHECK(strict->hermiticity_tolerance() == Catch::Approx(1e-12));
		CHECK(loose->hermiticity_tolerance() == Catch::Approx(2.0));
	}

	SECTION("distinct left and right subspaces") {
		auto source = identity_encoding();
		source.PiL = Eigen::MatrixXcd::Zero(2, 1);
		source.PiL(0, 0) = 1.0;
		source.PiR = Eigen::MatrixXcd::Zero(2, 1);
		source.PiR(1, 0) = 1.0;

		auto encoding = from_block_encoding(source);
		REQUIRE(encoding.has_value());
		CHECK_FALSE(encoding->projected_hermitian());
	}
}

TEST_CASE("projected encoding never snaps an approximate subspace",
          "[encoding][validation]") {
	auto source = identity_encoding();
	constexpr auto delta = 5e-11;
	Eigen::MatrixXcd isometry(2, 1);
	isometry << std::sqrt(1.0 - delta * delta), delta;
	source.PiL = isometry;
	source.PiR = isometry;

	auto encoding = from_block_encoding(source);
	REQUIRE(encoding.has_value());
	CHECK(
			std::holds_alternative<IsometryProjector>(*encoding->left().projector()));
}

TEST_CASE("projected encoding rejects invalid normalization and tolerance",
          "[encoding][validation]") {
	auto source = identity_encoding();

	for (auto alpha : {0.0, -1.0, std::numeric_limits<double>::infinity(),
	                   std::numeric_limits<double>::quiet_NaN()}) {
		source.alpha = alpha;
		auto result = from_block_encoding(source);
		REQUIRE_FALSE(result.has_value());
		CHECK(result.error().code == TransformBuildErrorCode::invalid_encoding);
		CHECK(std::holds_alternative<std::monostate>(result.error().cause));
	}

	source.alpha = 1.0;
	for (auto tolerance : {-1.0, std::numeric_limits<double>::infinity(),
	                       std::numeric_limits<double>::quiet_NaN()}) {
		auto result = from_block_encoding(source, tolerance);
		REQUIRE_FALSE(result.has_value());
		CHECK(result.error().code == TransformBuildErrorCode::invalid_encoding);
	}
}

TEST_CASE("projected encoding preserves strict payload validation errors",
          "[encoding][validation]") {
	SECTION("non-finite oracle") {
		auto source = identity_encoding();
		source.U(0, 0) = std::numeric_limits<double>::quiet_NaN();
		require_build_error(from_block_encoding(source),
		                    TransformBuildErrorCode::invalid_encoding,
		                    BuildErrorCode::invalid_payload);
	}

	SECTION("non-power-of-two oracle") {
		auto source = identity_encoding(3U);
		require_build_error(from_block_encoding(source),
		                    TransformBuildErrorCode::invalid_encoding,
		                    BuildErrorCode::invalid_matrix_dimension);
	}

	SECTION("empty oracle") {
		auto source = identity_encoding();
		source.U.resize(0, 0);
		source.PiL.resize(0, 0);
		source.PiR.resize(0, 0);
		require_build_error(from_block_encoding(source),
		                    TransformBuildErrorCode::invalid_encoding,
		                    BuildErrorCode::invalid_matrix_dimension);
	}

	SECTION("non-square oracle") {
		auto source = identity_encoding();
		source.U = Eigen::MatrixXcd::Zero(2, 3);
		require_build_error(from_block_encoding(source),
		                    TransformBuildErrorCode::invalid_encoding,
		                    BuildErrorCode::invalid_matrix_dimension);
	}

	SECTION("dimension-one oracle has no representable gate") {
		auto source = identity_encoding(1U);
		require_build_error(from_block_encoding(source),
		                    TransformBuildErrorCode::invalid_encoding,
		                    BuildErrorCode::invalid_matrix_dimension);
	}

	SECTION("non-unitary oracle") {
		auto source = identity_encoding();
		source.U(0, 0) = 0.5;
		require_build_error(from_block_encoding(source),
		                    TransformBuildErrorCode::invalid_encoding,
		                    BuildErrorCode::nonunitary_matrix);
	}

	SECTION("hermiticity tolerance never relaxes oracle validation") {
		auto source = identity_encoding();
		source.U(0, 0) = 0.5;
		require_build_error(from_block_encoding(source, 1.0),
		                    TransformBuildErrorCode::invalid_encoding,
		                    BuildErrorCode::nonunitary_matrix);
	}

	SECTION("non-normalized isometry") {
		auto source = identity_encoding();
		source.PiL(0, 0) = 0.5;
		require_build_error(from_block_encoding(source),
		                    TransformBuildErrorCode::invalid_layout,
		                    BuildErrorCode::invalid_isometry);
	}

	SECTION("non-finite isometry") {
		auto source = identity_encoding();
		source.PiR(1, 1) = std::numeric_limits<double>::infinity();
		require_build_error(from_block_encoding(source),
		                    TransformBuildErrorCode::invalid_layout,
		                    BuildErrorCode::invalid_payload);
	}

	SECTION("non-power-of-two logical rank in a qubit ambient space") {
		auto source = identity_encoding(4U);
		source.PiR = Eigen::MatrixXcd::Zero(4, 3);
		source.PiR.topRows(3) = Eigen::Matrix3cd::Identity();
		auto result = from_block_encoding(source);
		REQUIRE(result.has_value());
		CHECK(result->right().isometry()->value().cols() == 3);
	}

	SECTION("inconsistent ambient layout") {
		auto source = identity_encoding();
		source.PiR = Eigen::MatrixXcd::Identity(4, 2);
		auto result = from_block_encoding(source);
		REQUIRE_FALSE(result.has_value());
		CHECK(result.error().code == TransformBuildErrorCode::invalid_layout);
		CHECK(std::holds_alternative<std::monostate>(result.error().cause));
	}
}

TEST_CASE("projected encoding retains a supplied source guarantee by identity",
          "[encoding][guarantee]") {
	auto source = identity_encoding();
	auto guarantee = qsvt_tools::analysis::BlockEncodingGuarantee{
			.alpha = 1.0,
			.block_error = 0.03125,
			.full_oracle_error = 0.0078125,
			.provenance = "caller-certified projected encoding",
			.validation =
					{
							.finite_matrices = true,
							.power_of_two_dimensions = true,
							.normalized_isometries = true,
							.observed_unitarity_defect = 2.5e-13,
							.observed_oracle_hermiticity_defect = 7.5e-13,
							.assumptions = {"caller supplied the logical-block certificate"},
							.provenance = {"independent source audit"},
					},
	};

	auto admitted = from_block_encoding(source, guarantee);
	REQUIRE(admitted.has_value());
	CHECK(admitted->source_guarantee().alpha == 1.0);
	CHECK(admitted->source_guarantee().block_error == 0.03125);
	CHECK(admitted->source_guarantee().full_oracle_error == 0.0078125);
	CHECK(admitted->source_guarantee().provenance ==
	      "caller-certified projected encoding");
	CHECK(admitted->source_guarantee()
	          .validation.observed_oracle_hermiticity_defect == 7.5e-13);

	auto copied = *admitted;
	auto moved = std::move(copied);
	CHECK(std::addressof(admitted->source_guarantee()) ==
	      std::addressof(moved.source_guarantee()));
}

TEST_CASE("projected encoding rejects malformed or mismatched guarantees",
          "[encoding][guarantee][validation]") {
	auto source = identity_encoding();
	auto guarantee = qsvt_tools::analysis::BlockEncodingGuarantee{
			.alpha = 1.0,
			.block_error = 0.01,
			.provenance = "caller guarantee",
	};

	SECTION("normalization mismatch") {
		guarantee.alpha = 2.0;
		auto result = from_block_encoding(source, guarantee);
		REQUIRE_FALSE(result.has_value());
		CHECK(result.error().code == TransformBuildErrorCode::invalid_encoding);
	}

	SECTION("negative recorded block error") {
		guarantee.block_error = -1e-9;
		auto result = from_block_encoding(source, guarantee);
		REQUIRE_FALSE(result.has_value());
		CHECK(result.error().code == TransformBuildErrorCode::invalid_encoding);
	}

	SECTION("non-finite observed evidence") {
		guarantee.validation.observed_unitarity_defect =
				std::numeric_limits<double>::infinity();
		auto result = from_block_encoding(source, guarantee);
		REQUIRE_FALSE(result.has_value());
		CHECK(result.error().code == TransformBuildErrorCode::invalid_encoding);
	}
}
