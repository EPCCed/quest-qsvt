#include "config/eigen.hpp"

#include <catch2/catch_test_macros.hpp>
#include <Eigen/Dense>
#include <Eigen/Sparse>

#include <complex>
#include <string_view>

import quest;
import quest.test.driver.qsvt;

using namespace quest;
using namespace test::driver::qsvt;

TEST_CASE("driver tests start with a live QuEST environment",
          "[qsvt-driver][quest-env]") {
	REQUIRE(isQuESTEnvInit() != 0);
}

TEST_CASE("parse_init_state recognises presets", "[qsvt-driver][init]") {
	auto zero = qsvt::driver::parse_init_state("zero");
	REQUIRE(zero);
	CHECK(*zero == InitialStatePreset::Zero);

	auto plus = qsvt::driver::parse_init_state("plus");
	REQUIRE(plus);
	CHECK(*plus == InitialStatePreset::Plus);

	auto random = qsvt::driver::parse_init_state("random");
	REQUIRE(random);
	CHECK(*random == InitialStatePreset::Random);

	auto invalid = qsvt::driver::parse_init_state("invalid");
	CHECK_FALSE(invalid);
}

TEST_CASE("parse_postselection recognises all modes",
          "[qsvt-driver][postselection]") {
	auto auto_mode = qsvt::driver::parse_postselection("auto");
	REQUIRE(auto_mode);
	CHECK(*auto_mode == PostselectionMode::Auto);
	CHECK(qsvt::driver::postselection_label(*auto_mode) == "auto");

	auto odd_mode = qsvt::driver::parse_postselection("odd");
	REQUIRE(odd_mode);
	CHECK(*odd_mode == PostselectionMode::Odd);

	auto even_mode = qsvt::driver::parse_postselection("even");
	REQUIRE(even_mode);
	CHECK(*even_mode == PostselectionMode::Even);

	auto none_mode = qsvt::driver::parse_postselection("none");
	REQUIRE(none_mode);
	CHECK(*none_mode == PostselectionMode::None);

	auto invalid = qsvt::driver::parse_postselection("invalid");
	CHECK_FALSE(invalid);
}

TEST_CASE("parse_method recognises supported methods",
          "[qsvt-driver][method]") {
	auto generalized = qsvt::driver::parse_method("generalized");
	REQUIRE(generalized);
	CHECK(*generalized == QSVTMethod::Generalized);
	CHECK(qsvt::driver::method_label(*generalized) == "generalized");

	auto classic = qsvt::driver::parse_method("classic");
	REQUIRE(classic);
	CHECK(*classic == QSVTMethod::Classic);

	auto invalid = qsvt::driver::parse_method("invalid");
	CHECK_FALSE(invalid);
}

TEST_CASE("parse_generalized_strategy recognises supported routes",
          "[qsvt-driver][strategy]") {
	auto auto_route = qsvt::driver::parse_generalized_strategy("auto");
	REQUIRE(auto_route.has_value());
	CHECK(*auto_route == qsvt_tools::GQSVTStrategy::Auto);
	CHECK(qsvt::driver::generalized_strategy_label(*auto_route) == "auto");

	auto direct = qsvt::driver::parse_generalized_strategy("direct-hermitian");
	REQUIRE(direct.has_value());
	CHECK(*direct == qsvt_tools::GQSVTStrategy::DirectHermitian);

	auto hermitianized =
			qsvt::driver::parse_generalized_strategy("hermitianized");
	REQUIRE(hermitianized.has_value());
	CHECK(*hermitianized == qsvt_tools::GQSVTStrategy::Hermitianized);

	auto multiplication =
			qsvt::driver::parse_generalized_strategy("multiplication");
	REQUIRE(multiplication.has_value());
	CHECK(*multiplication == qsvt_tools::GQSVTStrategy::Multiplication);

	auto invalid = qsvt::driver::parse_generalized_strategy("invalid");
	CHECK_FALSE(invalid.has_value());
}

TEST_CASE("qsp_error_to_string describes typed invalid polynomial reasons",
          "[qsvt-driver][errors]") {
	auto const non_contractive = qsvt::cli_driver::qsp_error_to_string(
			qsvt::cli_driver::qsp_solvers::QSPError::
					InvalidPolynomialNonContractive);
	CHECK(non_contractive.find("||B||_inf < 1") != std::string_view::npos);

	auto const basis = qsvt::cli_driver::qsp_error_to_string(
			qsvt::cli_driver::qsp_solvers::QSPError::
					InvalidPolynomialBasisConversion);
	CHECK(basis.find("basis conversion") != std::string_view::npos);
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
	auto classic =
			qsvt::driver::detail::compute_required_qubits(matrix, QSVTMethod::Classic);
	REQUIRE(classic);
	CHECK(*classic < *ok);

	Eigen::MatrixXcd rectangular = Eigen::MatrixXcd::Zero(3, 5);
	auto rectangular_gqsvt =
			qsvt::driver::detail::compute_required_qubits(rectangular);
	auto rectangular_classic = qsvt::driver::detail::compute_required_qubits(
			rectangular, QSVTMethod::Classic);
	REQUIRE(rectangular_gqsvt);
	REQUIRE(rectangular_classic);
	CHECK(*rectangular_gqsvt == 6);
	CHECK(*rectangular_classic == 5);
}
