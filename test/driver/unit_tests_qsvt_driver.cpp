#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <chrono>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstdlib>
#include <array>
#include <numbers>
#include <Eigen/Dense>
#include <filesystem>
#include <string_view>
#include <vector>

#include <fmt/format.h>
#include <glaze/glaze.hpp>
#include <h5pp/h5pp.h>
#include <quest.h>

#include <default_qsp_polynomials.hpp>
#include <cli_driver.hpp>
#include <json_reader.hpp>
#include <gates.hpp>
#include <qsvt_driver.hpp>
#include <state_vector_io.hpp>

using qsvt::driver::InitialStatePreset;
using qsvt::driver::PostselectionMode;

namespace {

class TempPath {
 public:
	explicit TempPath(std::string_view prefix, std::string_view ext) {
		auto const stamp =
				std::chrono::steady_clock::now().time_since_epoch().count();
		path = std::filesystem::temp_directory_path() /
		       fmt::format("quest-qsvt-driver-{}-{}{}", prefix, stamp, ext);
	}

	TempPath(TempPath const&) = delete;
	auto operator=(TempPath const&) -> TempPath& = delete;
	TempPath(TempPath&&) = delete;
	auto operator=(TempPath&&) -> TempPath& = delete;

	~TempPath() {
		std::error_code ec;
		std::filesystem::remove(path, ec);
	}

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

auto embed_right_isometry_input(Eigen::Vector2cd const& small_state,
                                int total_qubits) -> Eigen::VectorXcd {
	int const total_dim = 1 << total_qubits;
	Eigen::VectorXcd full = Eigen::VectorXcd::Zero(total_dim);
	for (int i = 0; i < small_state.size(); ++i) {
		qindex const idx = (static_cast<qindex>(i) << 2) | qindex{0b10};
		full(static_cast<Eigen::Index>(idx)) = small_state(i);
	}
	return full;
}

auto extract_left_data_block(Eigen::VectorXcd const& state) -> Eigen::VectorXcd {
	int const total_dim = static_cast<int>(state.size());
	int const total_qubits = static_cast<int>(std::log2(total_dim));
	int const data_dim = 1 << (total_qubits - 2);
	Eigen::VectorXcd out = Eigen::VectorXcd::Zero(data_dim);
	for (int i = 0; i < data_dim; ++i) {
		qindex const idx = (static_cast<qindex>(i) << 2) | qindex{0b00};
		out(i) = state(static_cast<Eigen::Index>(idx));
	}
	return out;
}

auto align_global_phase(Eigen::Vector2cd actual, Eigen::Vector2cd const& expected)
		-> Eigen::Vector2cd {
	std::complex<double> const overlap = expected.dot(actual);
	double const mag = std::abs(overlap);
	if (mag > 1e-12) {
		actual *= std::conj(overlap / mag);
	}
	return actual;
}

auto align_global_phase(Eigen::VectorXcd actual, Eigen::VectorXcd const& expected)
		-> Eigen::VectorXcd {
	std::complex<double> const overlap = expected.dot(actual);
	double const mag = std::abs(overlap);
	if (mag > 1e-12) {
		actual *= std::conj(overlap / mag);
	}
	return actual;
}

void write_qsp_angles_json(std::filesystem::path const& path,
                           std::vector<double> const& angles) {
	utils::reader::json::QSPPhaseAngles payload{
			.angles = angles,
	};
	auto err = glz::write_file_json(payload, path.string(), std::string{});
	REQUIRE_FALSE(err);
}

void write_inverse_poly_json(std::filesystem::path const& path) {
	// Shared default polynomial from arXiv:2507.15537 (kappa=2, degree 15),
	// scaled to satisfy the strict QSP boundedness requirement.
	auto const payload =
			utils::reader::json::defaults::inverse_2507_15537_kappa2_degree15();
	auto err = glz::write_file_json(payload, path.string(), std::string{});
	REQUIRE_FALSE(err);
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
	auto err = glz::write_file_json(payload, path.string(), std::string{});
	REQUIRE_FALSE(err);
}

auto run_driver_with_state(std::filesystem::path const& matrix_path,
                           std::filesystem::path const& qsp_path,
                           std::filesystem::path const& input_state_path,
                           std::filesystem::path const& output_state_path,
                           PostselectionMode postselection = PostselectionMode::Auto)
		-> int {
	qsvt::driver::CliConfig const cfg{
			.matrix_path = matrix_path,
			.qsp_input_path = qsp_path,
			.verbose = false,
			.quiet = true,
			.state_file = input_state_path,
			.preset_state = std::nullopt,
			.state_output = output_state_path,
			.postselection = postselection,
	};
	return qsvt::driver::run_simulation(cfg);
}

}  // namespace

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

TEST_CASE("parse_postselection recognises all modes",
          "[qsvt-driver][postselection]") {
	auto auto_mode = qsvt::driver::parse_postselection("auto");
	REQUIRE(auto_mode.has_value());
	CHECK(*auto_mode == PostselectionMode::Auto);
	CHECK(qsvt::driver::postselection_label(*auto_mode) == "auto");

	auto odd_mode = qsvt::driver::parse_postselection("odd");
	REQUIRE(odd_mode.has_value());
	CHECK(*odd_mode == PostselectionMode::Odd);

	auto even_mode = qsvt::driver::parse_postselection("even");
	REQUIRE(even_mode.has_value());
	CHECK(*even_mode == PostselectionMode::Even);

	auto none_mode = qsvt::driver::parse_postselection("none");
	REQUIRE(none_mode.has_value());
	CHECK(*none_mode == PostselectionMode::None);

	auto invalid = qsvt::driver::parse_postselection("invalid");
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

	Eigen::MatrixXcd bad = Eigen::MatrixXcd::Zero(3, 5);
	auto bad_res = qsvt::driver::detail::compute_required_qubits(bad);
	REQUIRE_FALSE(bad_res);
	CHECK(bad_res.error().find("power of two") != std::string::npos);
}

TEST_CASE("run_simulation applies inverse polynomial end-to-end",
          "[qsvt-driver][integration][inverse]") {
	// Nontrivial conditioned case: kappa = 2.
	Eigen::Matrix2cd matrix = Eigen::Matrix2cd::Zero();
	matrix(0, 0) = 1.0;
	matrix(1, 1) = 0.5;
	Eigen::MatrixXcd matrix_dynamic = matrix;
	auto qubits_expected = qsvt::driver::detail::compute_required_qubits(matrix_dynamic);
	REQUIRE(qubits_expected.has_value());
	int const total_qubits = qubits_expected.value();

	TempPath matrix_file{"matrix", ".h5"};
	TempPath qsp_file{"gqsp", ".json"};
	write_dense_matrix_h5(matrix_file.path, matrix.real());
	write_inverse_poly_json(qsp_file.path);

	auto const inverse = matrix.inverse();
	TempPath input_state_file{"state-in", ".h5"};
	TempPath output_state_file{"state-out", ".h5"};

	Eigen::Vector2cd input;
	input << std::complex<double>{0.63, 0.12}, std::complex<double>{-0.21, 0.74};
	input.normalize();
	auto full_input = embed_right_isometry_input(input, total_qubits);
	REQUIRE(utils::io::state_vector::write_state_vector(input_state_file.path,
	                                                    full_input));

	int const rc = run_driver_with_state(matrix_file.path, qsp_file.path,
	                                     input_state_file.path,
	                                     output_state_file.path,
	                                     PostselectionMode::Odd);
	REQUIRE(rc == EXIT_SUCCESS);

	auto output_state =
			utils::io::state_vector::read_state_vector(output_state_file.path);
	REQUIRE(output_state.has_value());
	auto block = extract_left_data_block(*output_state);
	REQUIRE(block.tail(block.size() - 2).norm() < 1e-2);
	Eigen::Vector2cd actual = block.head(2).normalized();
	Eigen::Vector2cd expected = (inverse * input).normalized();
	actual = align_global_phase(actual, expected);
	REQUIRE((actual - expected).norm() < 1e-3);
}

TEST_CASE("run_simulation applies QSP angle JSON with QSVT convention",
          "[qsvt-driver][integration][qsp]") {
	Eigen::Matrix2d const identity = Eigen::Matrix2d::Identity();
	Eigen::MatrixXcd matrix_dynamic = identity.cast<std::complex<double>>();
	auto qubits_expected = qsvt::driver::detail::compute_required_qubits(matrix_dynamic);
	REQUIRE(qubits_expected.has_value());
	int const total_qubits = qubits_expected.value();
	int const total_dim = 1 << total_qubits;

	std::vector<double> const qsp_angles{
			0.23, -0.41, 0.17, 0.29, -0.11,
	};

	TempPath matrix_file{"matrix", ".h5"};
	TempPath qsp_file{"qsp", ".json"};
	TempPath input_state_file{"state-in", ".h5"};
	TempPath output_state_file{"state-out", ".h5"};

	write_dense_matrix_h5(matrix_file.path, identity);
	write_qsp_angles_json(qsp_file.path, qsp_angles);

	// Input state: |+> on the QSVT ancilla (qubit 0), all other qubits in |0>.
	Eigen::VectorXcd full_input = Eigen::VectorXcd::Zero(total_dim);
	full_input(0) = 1.0 / std::sqrt(2.0);
	full_input(1) = 1.0 / std::sqrt(2.0);
	REQUIRE(utils::io::state_vector::write_state_vector(input_state_file.path,
	                                                    full_input));

	int const rc = run_driver_with_state(matrix_file.path, qsp_file.path,
	                                     input_state_file.path,
	                                     output_state_file.path,
	                                     PostselectionMode::None);
	REQUIRE(rc == EXIT_SUCCESS);

	auto output_state =
			utils::io::state_vector::read_state_vector(output_state_file.path);
	REQUIRE(output_state.has_value());

	Eigen::Matrix2cd z = Eigen::Matrix2cd::Identity();
	z(0, 0) = -1.0;
	Eigen::Matrix2cd total =
			qsvt_tools::gates::qubit_r_gate_matrix(std::numbers::pi / 2.0,
			                                       qsp_angles[0]);
	for (std::size_t i = 1; i < qsp_angles.size(); ++i) {
		total =
				qsvt_tools::gates::qubit_r_gate_matrix(std::numbers::pi / 2.0,
				                                       qsp_angles[i]) *
				z * total;
	}
	Eigen::Vector2cd init_vec;
	init_vec << 1.0 / std::sqrt(2.0), 1.0 / std::sqrt(2.0);
	Eigen::Vector2cd const expected_ancilla = total * init_vec;

	Eigen::VectorXcd expected = Eigen::VectorXcd::Zero(total_dim);
	expected(0) = expected_ancilla(0);
	expected(1) = expected_ancilla(1);

	auto aligned_output = align_global_phase(*output_state, expected);
	REQUIRE((aligned_output - expected).norm() < 1e-10);
}

TEST_CASE("run_simulation rejects non-contractive polynomial payload",
          "[qsvt-driver][integration][poly][invalid]") {
	Eigen::Matrix2d const identity = Eigen::Matrix2d::Identity();
	Eigen::MatrixXcd matrix_dynamic = identity.cast<std::complex<double>>();
	auto qubits_expected = qsvt::driver::detail::compute_required_qubits(matrix_dynamic);
	REQUIRE(qubits_expected.has_value());
	int const total_qubits = qubits_expected.value();

	TempPath matrix_file{"matrix", ".h5"};
	TempPath poly_file{"poly-invalid", ".json"};
	TempPath input_state_file{"state-in", ".h5"};
	TempPath output_state_file{"state-out", ".h5"};

	write_dense_matrix_h5(matrix_file.path, identity);
	write_polynomial_json(poly_file.path, {-0.5, 0.0, 1.0},
	                      utils::reader::json::Basis::Monomial, 0);

	Eigen::Vector2cd input;
	input << std::complex<double>{1.0, 0.0}, std::complex<double>{0.0, 0.0};
	auto full_input = embed_right_isometry_input(input, total_qubits);
	REQUIRE(utils::io::state_vector::write_state_vector(input_state_file.path,
	                                                    full_input));

	int const rc = run_driver_with_state(matrix_file.path, poly_file.path,
	                                     input_state_file.path,
	                                     output_state_file.path,
	                                     PostselectionMode::None);
	REQUIRE(rc == EXIT_FAILURE);
}

TEST_CASE("run_simulation accepts Laurent payload with negative minimum order",
          "[qsvt-driver][integration][poly][laurent]") {
	Eigen::Matrix2d const identity = Eigen::Matrix2d::Identity();
	Eigen::MatrixXcd matrix_dynamic = identity.cast<std::complex<double>>();
	auto qubits_expected = qsvt::driver::detail::compute_required_qubits(matrix_dynamic);
	REQUIRE(qubits_expected.has_value());
	int const total_qubits = qubits_expected.value();

	TempPath matrix_file{"matrix", ".h5"};
	TempPath laurent_poly_file{"poly-laurent", ".json"};
	TempPath input_state_file{"state-in", ".h5"};
	TempPath laurent_output_file{"state-out-laurent", ".h5"};

	write_dense_matrix_h5(matrix_file.path, identity);
	write_polynomial_json(laurent_poly_file.path, {0.3, 0.4},
	                      utils::reader::json::Basis::Laurent, -1);

	Eigen::Vector2cd input;
	input << std::complex<double>{0.31, -0.21}, std::complex<double>{0.49, 0.77};
	input.normalize();
	auto full_input = embed_right_isometry_input(input, total_qubits);
	REQUIRE(utils::io::state_vector::write_state_vector(input_state_file.path,
	                                                    full_input));

	int const rc_laurent =
			run_driver_with_state(matrix_file.path, laurent_poly_file.path,
	                              input_state_file.path, laurent_output_file.path,
	                              PostselectionMode::None);
	REQUIRE(rc_laurent == EXIT_SUCCESS);

	auto laurent_state =
			utils::io::state_vector::read_state_vector(laurent_output_file.path);
	REQUIRE(laurent_state.has_value());
	REQUIRE(laurent_state->size() == (1 << total_qubits));
}
