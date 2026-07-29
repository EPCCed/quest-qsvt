#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <array>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <h5pp/h5pp.h>
#include <Eigen/Dense>
#include <glaze/glaze.hpp>

#include <cli_driver.hpp>
#include <hadamard.hpp>
#include <hadamard_driver.hpp>
#include <json_reader.hpp>
#include <pennylane_inverse_catalog.hpp>
#include <state_vector_io.hpp>
#include "hadamard_test_access.hpp"
#include "test_helpers.hpp"

namespace qsvt::hadamard_driver::testing {
struct DriverReport final {
	std::string mode;
	double p_zero{};
	double e_success{};
	double signal_2p_minus_1{};
	double overlap_estimate{};
	std::optional<double> normalized_overlap;
	std::optional<double> w_norm;
};
}  // namespace qsvt::hadamard_driver::testing

namespace {

using DriverReport = qsvt::hadamard_driver::testing::DriverReport;
using test::support::TempPath;

auto direct_identity_transform() -> qsvt_tools::GQSVTTransform {
	auto encoding = qsvt_tools::encoding::create_projected_unitary_encoding(
			Eigen::Matrix2cd::Identity());
	REQUIRE(encoding);
	auto controls = qsvt_tools::GQSVTControls::direct(
			qsp_tools::solvers::GQSPControlSequence<double>{
					.gates = {Eigen::Matrix2cd::Identity()},
			});
	REQUIRE(controls);
	auto transform = qsvt_tools::create_gqsvt_transform(
			*encoding, *controls, qsvt_tools::GQSVTPostselection::None,
			qsvt_tools::GQSVTStrategy::DirectHermitian);
	REQUIRE(transform);
	return std::move(*transform);
}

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
                           std::string convention,
                           std::vector<double> const& angles) {
	test::support::ClassicPhaseJson payload{
			.convention = std::move(convention),
			.angles = angles,
	};
	write_json(path, payload);
}

void write_default_inverse_poly_json(std::filesystem::path const& path) {
	auto const* family =
			utils::reader::inverse::PennylaneInverseCatalog::find(5, 0.01);
	REQUIRE(family != nullptr);
	auto payload = qsvt::cli_driver::make_inverse_polynomial_payload(*family);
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

void check_inverse_report(DriverReport const& report,
                          std::string const& serialized,
                          double scale) {
	CHECK(report.mode == "qsvt-inverse");
	CHECK(report.p_zero >= 0.0);
	CHECK(report.p_zero <= 1.0);
	CHECK(report.e_success >= 0.0);
	CHECK(report.e_success <= 1.0);
	CHECK_THAT(report.overlap_estimate,
	           Catch::Matchers::WithinAbs(
								 report.signal_2p_minus_1 * scale * report.e_success, 2e-10));
	CHECK_FALSE(report.normalized_overlap);
	REQUIRE(report.w_norm);
	CHECK(*report.w_norm >= 0.0);
	CHECK(serialized.find("\"normalized_overlap\"") == std::string::npos);
	CHECK(serialized.find("\"w_norm\"") != std::string::npos);
}

}  // namespace

TEST_CASE("hadamard driver standard mode emits json report",
          "[hadamard-driver][standard]") {
	TempPath psi_file{"psi", ".h5"};
	TempPath phi_file{"phi", ".h5"};
	TempPath out_json{"report", ".json"};

	auto psi = Eigen::Vector2cd{1.0, 0.0}.eval();
	auto phi =
			Eigen::Vector2cd{std::complex<double>{0.3, -0.4}, std::sqrt(3.0) / 2.0}
					.eval();
	REQUIRE(utils::io::state_vector::write_state_vector(psi_file.path, psi));
	REQUIRE(utils::io::state_vector::write_state_vector(phi_file.path, phi));

	auto cfg = make_cli_config(qsvt::hadamard_driver::Mode::Standard,
	                           psi_file.path, phi_file.path);
	cfg.output_json_path = out_json.path;

	int const rc = qsvt::hadamard_driver::run(cfg);
	REQUIRE(rc == EXIT_SUCCESS);

	auto const text = read_text(out_json.path);
	REQUIRE_FALSE(text.empty());
	auto report = glz::read_json<DriverReport>(text);
	REQUIRE(report);
	CHECK(report->mode == "standard");
	CHECK_THAT(report->p_zero, Catch::Matchers::WithinAbs(0.65, 2e-10));
	CHECK_THAT(report->e_success, Catch::Matchers::WithinAbs(1.0, 2e-10));
	CHECK_THAT(report->signal_2p_minus_1, Catch::Matchers::WithinAbs(0.3, 2e-10));
	CHECK_THAT(report->overlap_estimate, Catch::Matchers::WithinAbs(0.3, 2e-10));
	CHECK_FALSE(report->normalized_overlap);
	CHECK_FALSE(report->w_norm);
	CHECK(text.find("\"normalized_overlap\"") == std::string::npos);
	CHECK(text.find("\"w_norm\"") == std::string::npos);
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

	auto cfg = make_cli_config(qsvt::hadamard_driver::Mode::MatVec, psi_file.path,
	                           phi_file.path);
	cfg.matrix_path = matrix_file.path;
	cfg.output_json_path = out_json.path;

	int const rc = qsvt::hadamard_driver::run(cfg);
	REQUIRE(rc == EXIT_SUCCESS);

	auto const text = read_text(out_json.path);
	REQUIRE_FALSE(text.empty());
	auto report = glz::read_json<DriverReport>(text);
	REQUIRE(report);
	CHECK(report->mode == "matvec");
	CHECK_THAT(report->p_zero, Catch::Matchers::WithinAbs(25.0 / 26.0, 2e-10));
	CHECK_THAT(report->e_success, Catch::Matchers::WithinAbs(13.0 / 18.0, 2e-10));
	CHECK_THAT(report->signal_2p_minus_1,
	           Catch::Matchers::WithinAbs(12.0 / 13.0, 2e-10));
	CHECK_THAT(report->overlap_estimate, Catch::Matchers::WithinAbs(2.0, 2e-10));
	CHECK_FALSE(report->normalized_overlap);
	CHECK_FALSE(report->w_norm);
	CHECK(text.find("\"normalized_overlap\"") == std::string::npos);
	CHECK(text.find("\"w_norm\"") == std::string::npos);
}

TEST_CASE("hadamard driver formats nested typed execution failures",
          "[hadamard-driver][errors][typed]") {
	using namespace qsvt_tools::backend::quest;
	auto const nested = PrepareError{
			.code = PrepareErrorCode::lowering_failed,
			.instruction_index = 3U,
			.detail = "lowering detail",
	};
	auto const cause = ExecutionError{
			.code = ExecutionErrorCode::preparation_failed,
			.instruction_index = 7U,
			.qureg_invariant = QuregScalarInvariant::amplitude_count_mismatch,
			.preparation_cause = nested,
			.detail = "execution detail",
	};
	auto const error = qsvt_tools::hadamard::HadamardError{
			.code = qsvt_tools::hadamard::HadamardErrorCode::execution_failed,
			.detail = "overlap detail",
			.cause =
					qsvt_tools::backend::quest::QuestTransformError{
							.context =
									{
											.code = qsvt_tools::TransformExecutionErrorCode::
													circuit_execution_failed,
											.detail = "main stage execution failed",
									},
							.cause = cause,
					},
	};
	auto const formatted =
			qsvt::hadamard_driver::detail::format_hadamard_error(error);
	for (auto const evidence : {
					 "execution-failed",
					 "overlap detail",
					 "circuit-execution-failed",
					 "main stage execution failed",
					 "preparation-failed",
					 "instruction 7",
					 "amplitude-count-mismatch",
					 "lowering-failed",
					 "instruction 3",
					 "lowering detail",
			 }) {
		INFO(evidence);
		CHECK(formatted.find(evidence) != std::string::npos);
	}
}

TEST_CASE("hadamard driver preserves a real generalized staged failure",
          "[hadamard-driver][errors][typed][generalized]") {
	auto transform = direct_identity_transform();
	auto states = qsvt_tools::hadamard::OverlapStates{
			.psi = test::support::basis_state(2, 0),
			.phi = test::support::basis_state(2, 0),
	};
	auto prepared = qsvt_tools::hadamard::prepare_overlap(
			qsvt_tools::backend::quest::QuESTExecutor{}, transform, states);
	REQUIRE(prepared);
	REQUIRE(qsvt_tools::hadamard::testing::PreparedOverlapTestAccess::
	            inject_malformed_staged_target_slice(*prepared));
	auto rejected = prepared->observe();
	REQUIRE_FALSE(rejected);
	CHECK(rejected.error().code ==
	      qsvt_tools::hadamard::HadamardErrorCode::execution_failed);
	auto const* staged =
			std::get_if<qsvt_tools::backend::quest::QuestTransformError>(
					&rejected.error().cause);
	REQUIRE(staged != nullptr);
	CHECK(staged->context.code ==
	      qsvt_tools::TransformExecutionErrorCode::circuit_execution_failed);
	auto const* cause =
			std::get_if<qsvt_tools::backend::quest::ExecutionError>(&staged->cause);
	REQUIRE(cause != nullptr);
	CHECK(
			cause->code ==
			qsvt_tools::backend::quest::ExecutionErrorCode::invalid_prepared_circuit);
	CHECK(cause->instruction_index == 0U);
	auto const formatted =
			qsvt::hadamard_driver::detail::format_hadamard_error(rejected.error());
	for (auto const evidence : {
					 "execution-failed",
					 "generalized staged transform execution failed",
					 "circuit-execution-failed",
					 "invalid-prepared-circuit",
					 "instruction 0",
					 "prepared operand slice exceeds its backing buffer",
			 }) {
		INFO(evidence);
		CHECK(formatted.find(evidence) != std::string::npos);
	}
}

TEST_CASE("hadamard driver qsvt-inverse rejects both classic phase conventions",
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
	for (auto const convention : {"pyqsp-wx-symmetric", "pyqsp-wx-laurent"}) {
		DYNAMIC_SECTION(convention) {
			write_qsp_angles_json(qsp_file.path, convention, {0.3, -0.2, 0.3});

			auto cfg = make_cli_config(qsvt::hadamard_driver::Mode::QsvtInverse,
			                           psi_file.path, phi_file.path);
			cfg.matrix_path = matrix_file.path;
			cfg.qsp_input_path = qsp_file.path;
			cfg.postselection = qsvt::hadamard_driver::PostselectionMode::Auto;
			cfg.scale_c = 2.0;
			cfg.has_scale_c = true;
			cfg.compute_modulus_pass = true;
			cfg.output_json_path = out_json.path;

			CHECK(qsvt::hadamard_driver::run(cfg) == EXIT_FAILURE);
			CHECK(read_text(out_json.path).empty());
		}
	}
}

TEST_CASE(
		"hadamard driver qsvt-inverse polynomial payload solves with NLFT controls",
		"[hadamard-driver][qsvt][poly]") {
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

	int const rc = qsvt::hadamard_driver::run(cfg);
	REQUIRE(rc == EXIT_SUCCESS);

	auto const text = read_text(out_json.path);
	REQUIRE_FALSE(text.empty());
	auto report = glz::read_json<DriverReport>(text);
	REQUIRE(report);
	check_inverse_report(*report, text, cfg.scale_c);
}

TEST_CASE(
		"hadamard driver inverse report matches an independent diagonal oracle",
		"[hadamard-driver][qsvt][dense-oracle][schema]") {
	TempPath psi_file{"psi", ".h5"};
	TempPath phi_file{"phi", ".h5"};
	TempPath matrix_file{"matrix", ".h5"};
	TempPath poly_file{"poly-linear", ".json"};
	TempPath out_json{"report", ".json"};
	REQUIRE(utils::io::state_vector::write_state_vector(
			psi_file.path, test::support::basis_state(2, 0)));
	REQUIRE(utils::io::state_vector::write_state_vector(
			phi_file.path, test::support::basis_state(2, 0)));
	Eigen::Matrix2d matrix = Eigen::Matrix2d::Zero();
	matrix.diagonal() << 1.0, 0.5;
	write_dense_matrix_h5(matrix_file.path, matrix);
	write_polynomial_json(poly_file.path, {0.0, 0.5},
	                      utils::reader::json::Basis::Monomial);

	auto cfg = make_cli_config(qsvt::hadamard_driver::Mode::QsvtInverse,
	                           psi_file.path, phi_file.path);
	cfg.matrix_path = matrix_file.path;
	cfg.qsp_input_path = poly_file.path;
	cfg.postselection = qsvt::hadamard_driver::PostselectionMode::Auto;
	cfg.scale_c = 2.0;
	cfg.has_scale_c = true;
	cfg.solution_norm = 2.0;
	cfg.compute_modulus_pass = false;
	cfg.output_json_path = out_json.path;
	REQUIRE(qsvt::hadamard_driver::run(cfg) == EXIT_SUCCESS);

	auto const text = read_text(out_json.path);
	auto report = glz::read_json<DriverReport>(text);
	REQUIRE(report);
	// The dense oracle is T = 0.5 A on |0>: ||T|0>||^2 = 1/4 and
	// <0|T|0> = 1/2. The inactive Hadamard branch contributes probability 1/2.
	CHECK_THAT(report->e_success, Catch::Matchers::WithinAbs(5.0 / 8.0, 2e-10));
	CHECK_THAT(report->p_zero, Catch::Matchers::WithinAbs(9.0 / 10.0, 2e-10));
	CHECK_THAT(report->signal_2p_minus_1,
	           Catch::Matchers::WithinAbs(4.0 / 5.0, 2e-10));
	CHECK_THAT(report->overlap_estimate, Catch::Matchers::WithinAbs(1.0, 2e-10));
	REQUIRE(report->normalized_overlap);
	CHECK_THAT(*report->normalized_overlap,
	           Catch::Matchers::WithinAbs(0.5, 2e-10));
	CHECK_FALSE(report->w_norm);
	CHECK(text.find("\"normalized_overlap\"") != std::string::npos);
	CHECK(text.find("\"w_norm\"") == std::string::npos);
}

TEST_CASE(
		"hadamard driver qsvt-inverse accepts Laurent payload with negative "
		"minimum_order",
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
	auto report = glz::read_json<DriverReport>(text);
	REQUIRE(report);
	check_inverse_report(*report, text, cfg.scale_c);
}

TEST_CASE(
		"hadamard driver qsvt-inverse omitted qsp selects the Pennylane catalog",
		"[hadamard-driver][qsvt][catalog-default]") {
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

	int const rc = qsvt::hadamard_driver::run(cfg);
	REQUIRE(rc == EXIT_SUCCESS);

	auto const text = read_text(out_json.path);
	REQUIRE_FALSE(text.empty());
	auto report = glz::read_json<DriverReport>(text);
	REQUIRE(report);
	check_inverse_report(*report, text, cfg.scale_c);
}

TEST_CASE(
		"hadamard driver qsvt-inverse omitted qsp matches the explicit Pennylane "
		"family",
		"[hadamard-driver][qsvt][catalog-default][selection]") {
	TempPath psi_file{"psi", ".h5"};
	TempPath phi_file{"phi", ".h5"};
	TempPath matrix_file{"matrix", ".h5"};
	TempPath poly_file{"poly", ".json"};
	TempPath auto_json{"report-auto", ".json"};
	TempPath explicit_json{"report-explicit", ".json"};

	REQUIRE(utils::io::state_vector::write_state_vector(
			psi_file.path, test::support::basis_state(2, 0)));
	REQUIRE(utils::io::state_vector::write_state_vector(
			phi_file.path, test::support::basis_state(2, 0)));
	Eigen::Matrix2d matrix = Eigen::Matrix2d::Zero();
	matrix(0, 0) = 1.0;
	matrix(1, 1) = 0.2;
	write_dense_matrix_h5(matrix_file.path, matrix);
	write_default_inverse_poly_json(poly_file.path);

	auto auto_cfg = make_cli_config(qsvt::hadamard_driver::Mode::QsvtInverse,
	                                psi_file.path, phi_file.path);
	auto_cfg.matrix_path = matrix_file.path;
	auto_cfg.scale_c = 2.0;
	auto_cfg.has_scale_c = true;
	auto_cfg.compute_modulus_pass = true;
	auto_cfg.output_json_path = auto_json.path;
	REQUIRE(qsvt::hadamard_driver::run(auto_cfg) == EXIT_SUCCESS);

	auto explicit_cfg = auto_cfg;
	explicit_cfg.qsp_input_path = poly_file.path;
	explicit_cfg.output_json_path = explicit_json.path;
	REQUIRE(qsvt::hadamard_driver::run(explicit_cfg) == EXIT_SUCCESS);

	CHECK(read_text(auto_json.path) == read_text(explicit_json.path));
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
