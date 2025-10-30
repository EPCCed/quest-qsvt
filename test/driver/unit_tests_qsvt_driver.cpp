#include <catch2/catch_test_macros.hpp>

#include <Eigen/Dense>
#include <Eigen/Sparse>

#include <string>

import qsvt.driver;

using qsvt::driver::InitialStatePreset;

TEST_CASE("parse_init_state recognises presets", "[qsvt-driver][init]") {
	auto zero = qsvt::driver::parse_init_state("zero");
	REQUIRE(zero.has_value());
	CHECK(*zero == InitialStatePreset::Zero);

	auto plus = qsvt::driver::parse_init_state("plus");
	REQUIRE(plus.has_value());
	CHECK(*plus == InitialStatePreset::Plus);

	auto random = qsvt::driver::parse_init_state("random");
	REQUIRE(random.has_value());
	CHECK(*random == InitialStatePreset::Random);

	auto invalid = qsvt::driver::parse_init_state("invalid");
	CHECK_FALSE(invalid.has_value());
}

TEST_CASE("convert_to_dense handles sparse matrices", "[qsvt-driver][matrix]") {
	Eigen::SparseMatrix<double> sparse(2, 2);
	sparse.insert(0, 0) = 1.0;
	sparse.insert(1, 1) = -0.5;
	sparse.makeCompressed();

	qsvt::driver::detail::MatrixVariant variant = sparse;
	auto dense = qsvt::driver::detail::convert_to_dense(variant);

	REQUIRE(dense.rows() == 2);
	REQUIRE(dense.cols() == 2);
	CHECK(dense(0, 0) == std::complex<double>{1.0, 0.0});
	CHECK(dense(1, 1) == std::complex<double>{-0.5, 0.0});
	CHECK(dense(0, 1) == std::complex<double>{0.0, 0.0});
}

TEST_CASE("compute_required_qubits validates power of two sizes",
          "[qsvt-driver][qubits]") {
	Eigen::MatrixXcd matrix = Eigen::MatrixXcd::Zero(2, 2);
	auto ok = qsvt::driver::detail::compute_required_qubits(matrix);
	REQUIRE(ok);
	CHECK(*ok >= 0);

	Eigen::MatrixXcd bad = Eigen::MatrixXcd::Zero(3, 5);
	auto bad_res = qsvt::driver::detail::compute_required_qubits(bad);
	REQUIRE_FALSE(bad_res);
	CHECK(bad_res.error().find("power of two") != std::string::npos);
}
