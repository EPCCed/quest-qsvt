#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <chrono>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <filesystem>
#include <format>
#include <string_view>
#include <vector>

#include <Eigen/Dense>
#include <glaze/glaze.hpp>
#include <h5pp/h5pp.h>

#include <default_qsp_polynomials.hpp>
#include <hadamard_driver.hpp>
#include <json_reader.hpp>
#include <state_vector_io.hpp>
#include "test_helpers.hpp"

namespace {

class TempPath {
 public:
	explicit TempPath(std::string_view prefix, std::string_view ext) {
		auto const stamp =
				std::chrono::steady_clock::now().time_since_epoch().count();
		path = std::filesystem::temp_directory_path() /
		       std::format("quest-qsvt-hadamard-{}-{}{}", prefix, stamp, ext);
	}

	~TempPath() {
		std::error_code ec;
		std::filesystem::remove(path, ec);
	}

	TempPath(TempPath const&) = delete;
	auto operator=(TempPath const&) -> TempPath& = delete;
	TempPath(TempPath&&) = delete;
	auto operator=(TempPath&&) -> TempPath& = delete;

	std::filesystem::path path;
};

void write_dense_matrix_h5(std::filesystem::path const& path,
                           Eigen::MatrixXd const& matrix) {
	h5pp::File file(path.string(), h5pp::FileAccess::REPLACE);
	file.writeDataset(matrix, "/matrix/dense");
	file.writeAttribute<std::array<std::int64_t, 2>>(
			{static_cast<std::int64_t>(matrix.rows()),
			 static_cast<std::int64_t>(matrix.cols())},
			"/matrix", "shape");
	file.writeAttribute(std::string{"float64"}, "/matrix", "dtype");
	file.writeAttribute(std::string{"dense"}, "/matrix", "format");
}

template <typename Payload>
void write_json(std::filesystem::path const& path, Payload const& payload) {
	auto err = glz::write_file_json(payload, path.string(), std::string{});
	REQUIRE_FALSE(err);
}

void write_qsp_angles_json(std::filesystem::path const& path,
                           std::vector<double> const& angles) {
	utils::reader::json::QSPPhaseAngles payload{};
	payload.angles = angles;
	write_json(path, payload);
}

void write_default_inverse_poly_json(std::filesystem::path const& path) {
	auto payload =
			utils::reader::json::defaults::inverse_2507_15537_kappa2_degree15();
	write_json(path, payload);
}

void write_polynomial_json(std::filesystem::path const& path,
                           std::vector<double> coeffs,
                           utils::reader::json::Basis basis,
                           int minimum_order = 0) {
	utils::reader::json::Polynomial payload{
			.coefficients = std::move(coeffs),
			.basis = basis,
			.parameters = {},
			.minimum_order = minimum_order,
	};
	write_json(path, payload);
}

auto read_text(std::filesystem::path const& path) -> std::string {
	std::ifstream in(path);
	if (!in.good()) {
		return {};
	}
	return std::string(std::istreambuf_iterator<char>(in),
	                   std::istreambuf_iterator<char>());
}

auto make_cli_config(qsvt::hadamard_driver::Mode mode,
                     std::filesystem::path const& psi,
                     std::filesystem::path const& phi)
		-> qsvt::hadamard_driver::CliConfig {
	qsvt::hadamard_driver::CliConfig cfg{};
	cfg.mode = mode;
	cfg.psi_state_path = psi;
	cfg.phi_state_path = phi;
	cfg.quiet = true;
	return cfg;
}

auto repository_root() -> std::filesystem::path {
	return std::filesystem::path{__FILE__}.parent_path().parent_path().parent_path();
}

auto default_poly_json_path() -> std::filesystem::path {
	return repository_root() /
	       "src/polynomials/default_inverse_2507.15537_kappa2_degree15_monomial_scaled.json";
}

}  // namespace

TEST_CASE("hadamard driver standard mode emits json report",
          "[hadamard-driver][standard]") {
	TempPath psi_file{"psi", ".h5"};
	TempPath phi_file{"phi", ".h5"};
	TempPath out_json{"report", ".json"};

	Eigen::VectorXcd const state = test::support::normalize(
			Eigen::VectorXcd::Constant(4, std::complex<double>{1.0, 0.0}));
	REQUIRE(utils::io::state_vector::write_state_vector(psi_file.path, state));
	REQUIRE(utils::io::state_vector::write_state_vector(phi_file.path, state));

	auto cfg = make_cli_config(qsvt::hadamard_driver::Mode::Standard,
	                           psi_file.path, phi_file.path);
	cfg.output_json_path = out_json.path;

	int const rc = qsvt::hadamard_driver::run(cfg);
	REQUIRE(rc == EXIT_SUCCESS);

	auto const text = read_text(out_json.path);
	REQUIRE_FALSE(text.empty());
	CHECK(text.find("\"mode\":\"standard\"") != std::string::npos);
	CHECK(text.find("\"overlap_estimate\"") != std::string::npos);
}

TEST_CASE("hadamard driver matvec mode runs end-to-end",
          "[hadamard-driver][matvec]") {
	TempPath psi_file{"psi", ".h5"};
	TempPath phi_file{"phi", ".h5"};
	TempPath matrix_file{"matrix", ".h5"};
	TempPath out_json{"report", ".json"};

	REQUIRE(utils::io::state_vector::write_state_vector(
			psi_file.path, test::support::basis_state(2, 0)));
	REQUIRE(utils::io::state_vector::write_state_vector(
			phi_file.path, test::support::basis_state(2, 0)));

	Eigen::Matrix2d matrix = Eigen::Matrix2d::Zero();
	matrix(0, 0) = 2.0;
	matrix(1, 1) = 3.0;
	write_dense_matrix_h5(matrix_file.path, matrix);

	auto cfg = make_cli_config(qsvt::hadamard_driver::Mode::MatVec,
	                           psi_file.path, phi_file.path);
	cfg.matrix_path = matrix_file.path;
	cfg.output_json_path = out_json.path;

	int const rc = qsvt::hadamard_driver::run(cfg);
	REQUIRE(rc == EXIT_SUCCESS);

	auto const text = read_text(out_json.path);
	REQUIRE_FALSE(text.empty());
	CHECK(text.find("\"mode\":\"matvec\"") != std::string::npos);
}

TEST_CASE("hadamard driver qsvt-inverse mode accepts qsp payload",
          "[hadamard-driver][qsvt]") {
	TempPath psi_file{"psi", ".h5"};
	TempPath phi_file{"phi", ".h5"};
	TempPath matrix_file{"matrix", ".h5"};
	TempPath qsp_file{"qsp", ".json"};
	TempPath out_json{"report", ".json"};

	REQUIRE(utils::io::state_vector::write_state_vector(
			psi_file.path, test::support::basis_state(2, 0)));
	REQUIRE(utils::io::state_vector::write_state_vector(
			phi_file.path, test::support::basis_state(2, 0)));

	Eigen::Matrix2d const matrix = Eigen::Matrix2d::Identity();
	write_dense_matrix_h5(matrix_file.path, matrix);
	write_qsp_angles_json(qsp_file.path, {0.3, -0.2, 0.1});

	auto cfg = make_cli_config(qsvt::hadamard_driver::Mode::QsvtInverse,
	                           psi_file.path, phi_file.path);
	cfg.matrix_path = matrix_file.path;
	cfg.qsp_input_path = qsp_file.path;
	cfg.postselection = qsvt::hadamard_driver::PostselectionMode::Auto;
	cfg.scale_c = 2.0;
	cfg.has_scale_c = true;
	cfg.compute_modulus_pass = true;
	cfg.output_json_path = out_json.path;

	int const rc = qsvt::hadamard_driver::run(cfg);
	REQUIRE(rc == EXIT_SUCCESS);

	auto const text = read_text(out_json.path);
	REQUIRE_FALSE(text.empty());
	CHECK(text.find("\"mode\":\"qsvt-inverse\"") != std::string::npos);
	CHECK(text.find("\"w_norm\"") != std::string::npos);
}

TEST_CASE("hadamard driver qsvt-inverse polynomial payload respects fallback gate",
          "[hadamard-driver][qsvt][poly][fallback]") {
	TempPath psi_file{"psi", ".h5"};
	TempPath phi_file{"phi", ".h5"};
	TempPath matrix_file{"matrix", ".h5"};
	TempPath poly_file{"poly", ".json"};
	TempPath out_json{"report", ".json"};

	REQUIRE(utils::io::state_vector::write_state_vector(
			psi_file.path, test::support::basis_state(2, 0)));
	REQUIRE(utils::io::state_vector::write_state_vector(
			phi_file.path, test::support::basis_state(2, 0)));

	Eigen::Matrix2d const matrix = Eigen::Matrix2d::Identity();
	write_dense_matrix_h5(matrix_file.path, matrix);
	write_default_inverse_poly_json(poly_file.path);

	auto cfg = make_cli_config(qsvt::hadamard_driver::Mode::QsvtInverse,
	                           psi_file.path, phi_file.path);
	cfg.matrix_path = matrix_file.path;
	cfg.qsp_input_path = poly_file.path;
	cfg.postselection = qsvt::hadamard_driver::PostselectionMode::Auto;
	cfg.scale_c = 2.0;
	cfg.has_scale_c = true;
	cfg.compute_modulus_pass = true;
	cfg.output_json_path = out_json.path;

	int const rc_without_fallback = qsvt::hadamard_driver::run(cfg);
	REQUIRE(rc_without_fallback == EXIT_FAILURE);

	cfg.allow_precomputed_fallback = true;
	int const rc_with_fallback = qsvt::hadamard_driver::run(cfg);
	REQUIRE(rc_with_fallback == EXIT_SUCCESS);

	auto const text = read_text(out_json.path);
	REQUIRE_FALSE(text.empty());
	CHECK(text.find("\"mode\":\"qsvt-inverse\"") != std::string::npos);
}

TEST_CASE("hadamard driver qsvt-inverse accepts Laurent payload with negative minimum_order",
          "[hadamard-driver][qsvt][poly][wlog-shift]") {
	TempPath psi_file{"psi", ".h5"};
	TempPath phi_file{"phi", ".h5"};
	TempPath matrix_file{"matrix", ".h5"};
	TempPath poly_file{"poly-laurent", ".json"};
	TempPath out_json{"report", ".json"};

	REQUIRE(utils::io::state_vector::write_state_vector(
			psi_file.path, test::support::basis_state(2, 0)));
	REQUIRE(utils::io::state_vector::write_state_vector(
			phi_file.path, test::support::basis_state(2, 0)));

	write_dense_matrix_h5(matrix_file.path, Eigen::Matrix2d::Identity());
	write_polynomial_json(poly_file.path, {0.3, 0.4},
	                      utils::reader::json::Basis::Laurent, -1);

	auto cfg = make_cli_config(qsvt::hadamard_driver::Mode::QsvtInverse,
	                           psi_file.path, phi_file.path);
	cfg.matrix_path = matrix_file.path;
	cfg.qsp_input_path = poly_file.path;
	cfg.postselection = qsvt::hadamard_driver::PostselectionMode::Auto;
	cfg.scale_c = 2.0;
	cfg.has_scale_c = true;
	cfg.compute_modulus_pass = true;
	cfg.output_json_path = out_json.path;

	int const rc = qsvt::hadamard_driver::run(cfg);
	REQUIRE(rc == EXIT_SUCCESS);

	auto const text = read_text(out_json.path);
	REQUIRE_FALSE(text.empty());
	CHECK(text.find("\"mode\":\"qsvt-inverse\"") != std::string::npos);
}

TEST_CASE("hadamard driver qsvt-inverse built-in default polynomial respects fallback gate",
          "[hadamard-driver][qsvt][default-poly][fallback]") {
	TempPath psi_file{"psi", ".h5"};
	TempPath phi_file{"phi", ".h5"};
	TempPath matrix_file{"matrix", ".h5"};
	TempPath out_json{"report", ".json"};

	REQUIRE(utils::io::state_vector::write_state_vector(
			psi_file.path, test::support::basis_state(2, 0)));
	REQUIRE(utils::io::state_vector::write_state_vector(
			phi_file.path, test::support::basis_state(2, 0)));
	write_dense_matrix_h5(matrix_file.path, Eigen::Matrix2d::Identity());

	auto cfg = make_cli_config(qsvt::hadamard_driver::Mode::QsvtInverse,
	                           psi_file.path, phi_file.path);
	cfg.matrix_path = matrix_file.path;
	cfg.scale_c = 2.0;
	cfg.has_scale_c = true;
	cfg.compute_modulus_pass = true;
	cfg.output_json_path = out_json.path;

	int const rc_without_fallback = qsvt::hadamard_driver::run(cfg);
	REQUIRE(rc_without_fallback == EXIT_FAILURE);

	cfg.allow_precomputed_fallback = true;
	int const rc_with_fallback = qsvt::hadamard_driver::run(cfg);
	REQUIRE(rc_with_fallback == EXIT_SUCCESS);

	auto const text = read_text(out_json.path);
	REQUIRE_FALSE(text.empty());
	CHECK(text.find("\"mode\":\"qsvt-inverse\"") != std::string::npos);
}

TEST_CASE("default inverse polynomial json fixture matches source constants",
          "[hadamard-driver][qsvt][default-poly][fixture]") {
	auto fixture_path = default_poly_json_path();
	REQUIRE(std::filesystem::exists(fixture_path));

	auto parsed = utils::reader::json::read_json_input(fixture_path);
	REQUIRE(parsed.has_value());

	auto const* poly =
			std::get_if<utils::reader::json::Polynomial>(&parsed.value());
	REQUIRE(poly != nullptr);
	REQUIRE(poly->basis == utils::reader::json::Basis::Monomial);
	CHECK(poly->minimum_order == 0);

	auto const expected =
			utils::reader::json::defaults::inverse_2507_15537_scaled_monomial_coefficients_vec();
	REQUIRE(poly->coefficients.size() == expected.size());
	auto const diffs =
			test::support::range_abs_diffs(poly->coefficients, expected);
	for (double const diff : diffs) {
		CHECK_THAT(diff, Catch::Matchers::WithinAbs(0.0, 1e-15));
	}
}

TEST_CASE("hadamard driver rejects qsvt-inverse run without explicit scale-c",
          "[hadamard-driver][qsvt][scale-c]") {
	TempPath psi_file{"psi", ".h5"};
	TempPath phi_file{"phi", ".h5"};
	TempPath matrix_file{"matrix", ".h5"};

	REQUIRE(utils::io::state_vector::write_state_vector(
			psi_file.path, test::support::basis_state(2, 0)));
	REQUIRE(utils::io::state_vector::write_state_vector(
			phi_file.path, test::support::basis_state(2, 0)));
	write_dense_matrix_h5(matrix_file.path, Eigen::Matrix2d::Identity());

	auto cfg = make_cli_config(qsvt::hadamard_driver::Mode::QsvtInverse,
	                           psi_file.path, phi_file.path);
	cfg.matrix_path = matrix_file.path;
	cfg.has_scale_c = false;

	int const rc = qsvt::hadamard_driver::run(cfg);
	CHECK(rc == EXIT_FAILURE);
}
