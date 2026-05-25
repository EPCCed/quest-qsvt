#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstdlib>
#include <array>
#include <numbers>
#include <numeric>
#include <Eigen/Dense>
#include <filesystem>
#include <stdexcept>
#include <string_view>
#include <vector>

#include <fmt/format.h>
#include <glaze/glaze.hpp>
#include <h5pp/h5pp.h>
#include <quest.h>

#include <test_helpers.hpp>

#include <pennylane_inverse_catalog.hpp>
#include <block_encoding_io.hpp>
#include <cli_driver.hpp>
#include <standard_qsvt.hpp>
#include <encoding/block_encoding.hpp>
#include <json_reader.hpp>
#include <gates.hpp>
#include <qsvt_driver.hpp>
#include <state_vector_io.hpp>

using qsvt::driver::InitialStatePreset;
using qsvt::driver::PostselectionMode;
using qsvt::driver::QSVTMethod;
using qsvt::driver::WorkflowMode;

TEST_CASE("driver tests start with a live QuEST environment",
          "[qsvt-driver][quest-env]") {
	REQUIRE(isQuESTEnvInit() != 0);
}

namespace {

using inverse_catalog = utils::reader::inverse::PennylaneInverseCatalog;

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

auto padded_dim(Eigen::Index dim) -> Eigen::Index {
	return static_cast<Eigen::Index>(std::bit_ceil(
			static_cast<std::uint64_t>(std::max<Eigen::Index>(1, dim))));
}

void write_block_encoding_h5(std::filesystem::path const& path,
                             Eigen::MatrixXcd const& matrix) {
	auto const encoding = qsvt_tools::block_encoding::create_block_encoding(matrix);
	REQUIRE(encoding);

	utils::io::block_encoding::StoredBlockEncoding stored{
			.U = encoding->U,
			.PiL = encoding->PiL,
			.PiR = encoding->PiR,
			.alpha = encoding->alpha,
			.original_rows = matrix.rows(),
			.original_cols = matrix.cols(),
			.padded_rows = padded_dim(matrix.rows()),
			.padded_cols = padded_dim(matrix.cols()),
	};
	auto write_res = utils::io::block_encoding::write_block_encoding(path, stored);
	REQUIRE(write_res);
}

auto embed_right_isometry_input(Eigen::VectorXcd const& small_state,
                                int total_qubits) -> Eigen::VectorXcd {
	int const total_dim = 1 << total_qubits;
	Eigen::VectorXcd full = Eigen::VectorXcd::Zero(total_dim);
	for (int i = 0; i < small_state.size(); ++i) {
		qindex const idx = (static_cast<qindex>(i) << 2) | qindex{0b10};
		full(static_cast<Eigen::Index>(idx)) = small_state(i);
	}
	return full;
}

auto embed_right_isometry_input(Eigen::Vector2cd const& small_state,
                                int total_qubits) -> Eigen::VectorXcd {
	Eigen::VectorXcd promoted = small_state;
	return embed_right_isometry_input(promoted, total_qubits);
}

auto embed_classic_input(Eigen::VectorXcd const& small_state,
                         int total_qubits) -> Eigen::VectorXcd {
	Eigen::VectorXcd full = Eigen::VectorXcd::Zero(1 << total_qubits);
	for (int i = 0; i < small_state.size(); ++i) {
		full(static_cast<Eigen::Index>(static_cast<qindex>(i) << 1U)) =
				small_state(i);
	}
	return full;
}

auto qureg_amps_to_eigen(Qureg const& qureg) -> Eigen::VectorXcd {
	auto const amps = getQuregAmps(qureg, 0, qureg.numAmps);
	Eigen::VectorXcd out(static_cast<Eigen::Index>(amps.size()));
	for (Eigen::Index idx = 0; idx < out.size(); ++idx) {
		out(idx) = amps[static_cast<std::size_t>(idx)];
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

auto align_global_phase(Eigen::MatrixXcd actual, Eigen::MatrixXcd const& expected)
		-> Eigen::MatrixXcd {
	std::complex<double> overlap{0.0, 0.0};
	for (Eigen::Index row = 0; row < actual.rows(); ++row) {
		overlap += expected.row(row).dot(actual.row(row));
	}
	double const mag = std::abs(overlap);
	if (mag > 1e-12) {
		actual *= std::conj(overlap / mag);
	}
	return actual;
}

auto random_orthogonal(Eigen::Index dim, std::mt19937& rng) -> Eigen::MatrixXd {
	std::normal_distribution<double> dist(0.0, 1.0);
	Eigen::MatrixXd dense(dim, dim);
	for (Eigen::Index row = 0; row < dim; ++row) {
		for (Eigen::Index col = 0; col < dim; ++col) {
			dense(row, col) = dist(rng);
		}
	}

	Eigen::HouseholderQR<Eigen::MatrixXd> qr(dense);
	return (qr.householderQ() * Eigen::MatrixXd::Identity(dim, dim)).eval();
}

auto random_square_matrix(Eigen::Index dim, std::mt19937& rng) -> Eigen::MatrixXd {
	auto const left = random_orthogonal(dim, rng);
	auto const right = random_orthogonal(dim, rng);

	Eigen::VectorXd singular_values(dim);
	std::uniform_real_distribution<double> dist(0.5, 1.0);
	for (Eigen::Index idx = 0; idx < dim; ++idx) {
		singular_values(idx) = dist(rng);
	}
	std::sort(singular_values.data(),
	          singular_values.data() + singular_values.size(),
	          std::greater<>{});

	return (left * singular_values.asDiagonal() * right.transpose()).eval();
}

void write_qsp_angles_json(std::filesystem::path const& path,
                           std::vector<double> const& angles) {
	utils::reader::json::QSPPhaseAngles payload{
			.angles = angles,
	};
	auto err = glz::write_file_json(payload, path.string(), std::string{});
	REQUIRE_FALSE(err);
}

void write_gqsp_angles_json(std::filesystem::path const& path,
                            std::vector<double> phi,
                            std::vector<double> psi) {
	utils::reader::json::GQSPPhaseAngles payload{
			.phi = std::move(phi),
			.psi = std::move(psi),
	};
	auto err = glz::write_file_json(payload, path.string(), std::string{});
	REQUIRE_FALSE(err);
}

void write_inverse_poly_json(std::filesystem::path const& path) {
	auto const* family = inverse_catalog::find(5, 0.01);
	REQUIRE(family != nullptr);
	auto const payload = qsvt::cli_driver::make_inverse_polynomial_payload(*family);
	auto err = glz::write_file_json(payload, path.string(), std::string{});
	REQUIRE_FALSE(err);
}

auto explicit_inverse_family() -> inverse_catalog::Family const& {
	auto const* family = inverse_catalog::find(5, 0.01);
	if (family == nullptr) {
		throw std::runtime_error("missing explicit inverse test family");
	}
	return *family;
}

auto select_inverse_family(Eigen::MatrixXcd const& matrix,
                           double max_error = 0.01)
		-> inverse_catalog::Family const& {
	Eigen::JacobiSVD<Eigen::MatrixXcd> svd(
			matrix, Eigen::ComputeThinU | Eigen::ComputeThinV);
	if (svd.singularValues().size() == 0 || !std::isfinite(svd.singularValues()(0)) ||
	    svd.singularValues()(0) <= 1e-15) {
		throw std::runtime_error(
				"failed to compute singular values for inverse family selection");
	}
	double const sigma_max = svd.singularValues()(0);
	double const sigma_min =
			svd.singularValues()(svd.singularValues().size() - 1);
	if (!std::isfinite(sigma_min) || sigma_min <= 1e-15) {
		throw std::runtime_error("inverse family selection requires full rank");
	}

	auto selection =
			inverse_catalog::select_for_condition_number(sigma_max / sigma_min,
			                                             max_error);
	if (!selection) {
		throw std::runtime_error(selection.error());
	}
	return selection->families.front().get();
}

auto expected_inverse_operator(Eigen::MatrixXcd const& matrix,
                               inverse_catalog::Family const& family)
		-> Eigen::MatrixXcd {
	Eigen::JacobiSVD<Eigen::MatrixXcd> svd(
			matrix, Eigen::ComputeFullU | Eigen::ComputeFullV);
	if (svd.singularValues().size() == 0 || !std::isfinite(svd.singularValues()(0)) ||
	    svd.singularValues()(0) <= 1e-15) {
		throw std::runtime_error(
				"failed to compute singular values for expected inverse operator");
	}

	double const alpha = svd.singularValues()(0);
	double const physical_scale = alpha * family.reciprocal_scale;
	auto const poly = qsvt::cli_driver::make_inverse_chebyshev_polynomial(family);
	Eigen::VectorXcd transformed(svd.singularValues().size());
	for (Eigen::Index idx = 0; idx < transformed.size(); ++idx) {
		transformed(idx) = std::complex<double>{
				std::real(poly.evaluate(svd.singularValues()(idx) / alpha)) /
						physical_scale,
				0.0};
	}

	return (svd.matrixV() * transformed.asDiagonal() *
	        svd.matrixU().adjoint())
			.eval();
}

auto expected_default_inverse_operator(Eigen::MatrixXcd const& matrix)
		-> Eigen::MatrixXcd {
	return expected_inverse_operator(matrix, select_inverse_family(matrix));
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
                           PostselectionMode postselection = PostselectionMode::Auto,
                           bool allow_precomputed_fallback = false,
                           QSVTMethod method = QSVTMethod::Generalized,
                           qsvt_tools::GQSVTStrategy generalized_strategy =
                                   qsvt_tools::GQSVTStrategy::Auto)
		-> int {
	(void)allow_precomputed_fallback;
	qsvt::driver::CliConfig const cfg{
			.matrix_path = matrix_path,
			.embedded_operator_file = std::nullopt,
			.qsp_input_path = qsp_path,
			.verbose = false,
			.quiet = true,
			.workflow = WorkflowMode::Embedded,
			.method = method,
			.rhs_state_file = std::nullopt,
			.state_file = input_state_path,
			.data_state_file = std::nullopt,
			.preset_state = std::nullopt,
			.state_output = output_state_path,
			.solution_output = std::nullopt,
			.postselection = postselection,
			.generalized_strategy = generalized_strategy,
			.transform_scale = 1.0,
			.has_transform_scale = false,
			.inverse_max_error = 0.01,
			.has_inverse_max_error = false,
		};
	return qsvt::driver::run_simulation(cfg);
}

auto run_driver_with_data_state(std::filesystem::path const& matrix_path,
                                std::filesystem::path const& qsp_path,
                                std::filesystem::path const& input_data_state_path,
                                std::filesystem::path const& output_state_path,
                                PostselectionMode postselection = PostselectionMode::Auto,
                                bool allow_precomputed_fallback = false,
                                QSVTMethod method = QSVTMethod::Generalized,
                                qsvt_tools::GQSVTStrategy generalized_strategy =
                                        qsvt_tools::GQSVTStrategy::Auto)
		-> int {
	(void)allow_precomputed_fallback;
	qsvt::driver::CliConfig const cfg{
			.matrix_path = matrix_path,
			.embedded_operator_file = std::nullopt,
			.qsp_input_path = qsp_path,
			.verbose = false,
			.quiet = true,
			.workflow = WorkflowMode::Embedded,
			.method = method,
			.rhs_state_file = std::nullopt,
			.state_file = std::nullopt,
			.data_state_file = input_data_state_path,
			.preset_state = std::nullopt,
			.state_output = output_state_path,
			.solution_output = std::nullopt,
			.postselection = postselection,
			.generalized_strategy = generalized_strategy,
			.transform_scale = 1.0,
			.has_transform_scale = false,
			.inverse_max_error = 0.01,
			.has_inverse_max_error = false,
		};
	return qsvt::driver::run_simulation(cfg);
}

auto run_driver_with_embedded_operator(
		std::filesystem::path const& operator_path,
		std::filesystem::path const& qsp_path,
		std::filesystem::path const& input_data_state_path,
		std::filesystem::path const& output_state_path,
		PostselectionMode postselection = PostselectionMode::Auto,
		bool allow_precomputed_fallback = false,
		QSVTMethod method = QSVTMethod::Generalized,
		qsvt_tools::GQSVTStrategy generalized_strategy =
				qsvt_tools::GQSVTStrategy::Auto) -> int {
	(void)allow_precomputed_fallback;
	qsvt::driver::CliConfig const cfg{
			.matrix_path = std::nullopt,
			.embedded_operator_file = operator_path,
			.qsp_input_path = qsp_path,
			.verbose = false,
			.quiet = true,
			.workflow = WorkflowMode::Embedded,
			.method = method,
			.rhs_state_file = std::nullopt,
			.state_file = std::nullopt,
			.data_state_file = input_data_state_path,
			.preset_state = std::nullopt,
			.state_output = output_state_path,
			.solution_output = std::nullopt,
			.postselection = postselection,
			.generalized_strategy = generalized_strategy,
			.transform_scale = 1.0,
			.has_transform_scale = false,
			.inverse_max_error = 0.01,
			.has_inverse_max_error = false,
	};
	return qsvt::driver::run_simulation(cfg);
}

auto run_driver_solve_with_rhs(std::filesystem::path const& matrix_path,
                               std::optional<std::filesystem::path> qsp_path,
                               std::filesystem::path const& rhs_state_path,
                               std::optional<std::filesystem::path> state_output_path,
                               std::optional<std::filesystem::path> solution_output_path,
                               QSVTMethod method,
                               double transform_scale = 1.0,
                               bool has_transform_scale = false,
                               double inverse_max_error = 0.01,
                               bool has_inverse_max_error = false,
                               qsvt_tools::GQSVTStrategy generalized_strategy =
                                       qsvt_tools::GQSVTStrategy::Auto)
		-> int {
	qsvt::driver::CliConfig const cfg{
			.matrix_path = matrix_path,
			.embedded_operator_file = std::nullopt,
			.qsp_input_path = qsp_path,
			.verbose = false,
			.quiet = true,
			.workflow = WorkflowMode::Solve,
			.method = method,
			.rhs_state_file = rhs_state_path,
			.state_file = std::nullopt,
			.data_state_file = std::nullopt,
			.preset_state = std::nullopt,
			.state_output = std::move(state_output_path),
			.solution_output = std::move(solution_output_path),
			.postselection = PostselectionMode::Auto,
			.generalized_strategy = generalized_strategy,
			.transform_scale = transform_scale,
			.has_transform_scale = has_transform_scale,
			.inverse_max_error = inverse_max_error,
			.has_inverse_max_error = has_inverse_max_error,
	};
	return qsvt::driver::run_simulation(cfg);
}

struct SolveOutputs {
	Eigen::VectorXcd state;
	Eigen::VectorXcd solution;
};

auto solve_from_rhs(std::filesystem::path const& matrix_path,
                    std::optional<std::filesystem::path> qsp_path,
                    Eigen::VectorXcd const& rhs,
                    QSVTMethod method) -> SolveOutputs {
	TempPath rhs_file{"rhs", ".h5"};
	TempPath state_output{"solve-state", ".h5"};
	TempPath solution_output{"solve-solution", ".h5"};

	REQUIRE(utils::io::state_vector::write_state_vector(rhs_file.path, rhs));
	REQUIRE(run_driver_solve_with_rhs(matrix_path, qsp_path, rhs_file.path,
	                                  state_output.path, solution_output.path,
	                                  method) == EXIT_SUCCESS);

	auto state = utils::io::state_vector::read_state_vector(state_output.path);
	auto solution =
			utils::io::state_vector::read_state_vector(solution_output.path);
	REQUIRE(state);
	REQUIRE(solution);
	return SolveOutputs{
			.state = std::move(*state),
			.solution = std::move(*solution),
	};
}

auto reconstruct_solve_operator(std::filesystem::path const& matrix_path,
                                std::optional<std::filesystem::path> qsp_path,
                                Eigen::Index dim,
                                QSVTMethod method) -> Eigen::MatrixXcd {
	Eigen::MatrixXcd inverse(dim, dim);
	for (Eigen::Index col = 0; col < dim; ++col) {
		auto const outputs = solve_from_rhs(matrix_path, qsp_path,
		                                    test::support::basis_state(dim, col),
		                                    method);
		inverse.col(col) = outputs.solution;
	}
	return inverse;
}

}  // namespace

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

TEST_CASE("solve workflow applies inverse polynomial end-to-end for both methods",
          "[qsvt-driver][integration][solve][inverse]") {
	// Nontrivial conditioned case: kappa = 2.
	Eigen::Matrix2cd matrix = Eigen::Matrix2cd::Zero();
	matrix(0, 0) = 1.0;
	matrix(1, 1) = 0.5;

	TempPath matrix_file{"matrix", ".h5"};
	TempPath qsp_file{"gqsp", ".json"};
	write_dense_matrix_h5(matrix_file.path, matrix.real());
	write_inverse_poly_json(qsp_file.path);
	auto const& family = explicit_inverse_family();

	TempPath input_state_file{"state-in", ".h5"};

	Eigen::Vector2cd input;
	input << std::complex<double>{0.63, 0.12}, std::complex<double>{-0.21, 0.74};
	input.normalize();
	REQUIRE(
			utils::io::state_vector::write_state_vector(input_state_file.path, input));
	Eigen::Vector2cd expected =
			(expected_inverse_operator(matrix, family) * input).normalized();

	for (auto method : {QSVTMethod::Generalized, QSVTMethod::Classic}) {
		TempPath output_state_file{
				method == QSVTMethod::Generalized ? "state-out-gqsvt"
				                                  : "state-out-qsvt",
				".h5"};
		int const rc = run_driver_solve_with_rhs(matrix_file.path, qsp_file.path,
		                                         input_state_file.path,
		                                         output_state_file.path, std::nullopt,
		                                         method,
		                                         family.reciprocal_scale, true);
		REQUIRE(rc == EXIT_SUCCESS);

		auto output_state =
				utils::io::state_vector::read_state_vector(output_state_file.path);
		REQUIRE(output_state);
		REQUIRE(output_state->size() == 2);
		Eigen::Vector2cd actual = *output_state;
		actual = align_global_phase(actual, expected);
		REQUIRE((actual - expected).norm() < 1e-3);
	}
}

TEST_CASE("solve workflow default inverse uses the shared reflection solve in generalized mode",
          "[qsvt-driver][integration][solve][reflection]") {
	Eigen::Matrix2cd matrix = Eigen::Matrix2cd::Zero();
	matrix(0, 0) = 1.0;
	matrix(1, 1) = 0.5;

	TempPath matrix_file{"matrix", ".h5"};
	TempPath input_state_file{"rhs", ".h5"};
	TempPath output_state_file{"state-out", ".h5"};

	write_dense_matrix_h5(matrix_file.path, matrix.real());

	Eigen::Vector2cd rhs;
	rhs << std::complex<double>{1.0, 0.0}, std::complex<double>{0.0, 0.0};
	REQUIRE(utils::io::state_vector::write_state_vector(input_state_file.path, rhs));

	int const rc_without_fallback = run_driver_solve_with_rhs(
			matrix_file.path, std::nullopt, input_state_file.path,
			output_state_file.path, std::nullopt, QSVTMethod::Generalized);
	REQUIRE(rc_without_fallback == EXIT_SUCCESS);
}

TEST_CASE("Pennylane inverse catalog selection uses ceiling kappa buckets and ordered relaxation",
          "[qsvt-driver][inverse-catalog][selection]") {
	auto plan = utils::reader::inverse::PennylaneInverseCatalog::
			select_for_condition_number(37.0, 0.001);
	REQUIRE(plan);
	CHECK(plan->kappa_bucket == 50);
	CHECK_THAT(plan->requested_max_error,
	           Catch::Matchers::WithinAbs(0.001, 1e-12));
	REQUIRE(plan->families.size() == 3);
	CHECK(plan->families[0].get().kappa == 50);
	CHECK_THAT(plan->families[0].get().epsilon,
	           Catch::Matchers::WithinAbs(0.001, 1e-12));
	CHECK_THAT(plan->families[1].get().epsilon,
	           Catch::Matchers::WithinAbs(0.01, 1e-12));
	CHECK_THAT(plan->families[2].get().epsilon,
	           Catch::Matchers::WithinAbs(0.1, 1e-12));
}

TEST_CASE("Pennylane inverse catalog selection preserves exact buckets and floors to kappa five",
          "[qsvt-driver][inverse-catalog][selection]") {
	auto exact = utils::reader::inverse::PennylaneInverseCatalog::
			select_for_condition_number(50.0, 0.01);
	REQUIRE(exact);
	CHECK(exact->kappa_bucket == 50);
	REQUIRE(exact->families.size() == 2);
	CHECK_THAT(exact->families.front().get().epsilon,
	           Catch::Matchers::WithinAbs(0.01, 1e-12));

	auto floored = utils::reader::inverse::PennylaneInverseCatalog::
			select_for_condition_number(1.5, 0.01);
	REQUIRE(floored);
	CHECK(floored->kappa_bucket == 5);
	CHECK(floored->families.front().get().kappa == 5);
}

TEST_CASE("Pennylane inverse catalog rejects condition numbers above the supported range",
          "[qsvt-driver][inverse-catalog][selection]") {
	auto plan = utils::reader::inverse::PennylaneInverseCatalog::
			select_for_condition_number(2000.0, 0.01);
	REQUIRE_FALSE(plan);
	CHECK(plan.error().find("1500") != std::string::npos);
}

TEST_CASE("solve workflow default inverse uses the selected family reciprocal scale when qsp is omitted",
          "[qsvt-driver][integration][solve][inverse-catalog]") {
	Eigen::Matrix2d matrix = Eigen::Matrix2d::Zero();
	matrix(0, 0) = 1.0;
	matrix(1, 1) = 0.2;

	TempPath matrix_file{"matrix", ".h5"};
	TempPath rhs_file{"rhs", ".h5"};
	TempPath solution_output{"solve-solution", ".h5"};
	write_dense_matrix_h5(matrix_file.path, matrix);

	Eigen::Vector2cd rhs = Eigen::Vector2cd::Zero();
	rhs(1) = std::complex<double>{1.0, 0.0};
	REQUIRE(utils::io::state_vector::write_state_vector(rhs_file.path, rhs));

	REQUIRE(run_driver_solve_with_rhs(matrix_file.path, std::nullopt, rhs_file.path,
	                                  std::nullopt, solution_output.path,
	                                  QSVTMethod::Generalized, 0.73, true,
	                                  0.01, false) == EXIT_SUCCESS);

	auto solution =
			utils::io::state_vector::read_state_vector(solution_output.path);
	REQUIRE(solution);
	REQUIRE(solution->size() == 2);

	Eigen::VectorXcd const expected =
			expected_default_inverse_operator(matrix.cast<std::complex<double>>()) * rhs;
	auto aligned = align_global_phase(*solution, expected);
	CHECK((aligned - expected).norm() < 1e-3);
}

TEST_CASE("solve workflow matches between generalized and classic methods on contractive polynomial",
          "[qsvt-driver][integration][solve][agreement]") {
	Eigen::Matrix2cd matrix = Eigen::Matrix2cd::Zero();
	matrix(0, 0) = 0.9;
	matrix(1, 1) = -0.4;

	TempPath matrix_file{"matrix", ".h5"};
	TempPath qsp_file{"poly", ".json"};
	TempPath input_state_file{"rhs", ".h5"};
	TempPath generalized_output{"solve-gqsvt", ".h5"};
	TempPath classic_output{"solve-qsvt", ".h5"};

	write_dense_matrix_h5(matrix_file.path, matrix.real());
	write_polynomial_json(qsp_file.path, {0.0, 0.0, 0.0, 0.5},
	                      utils::reader::json::Basis::Monomial);

	Eigen::Vector2cd rhs;
	rhs << std::complex<double>{0.54, -0.11}, std::complex<double>{-0.28, 0.79};
	rhs.normalize();
	REQUIRE(utils::io::state_vector::write_state_vector(input_state_file.path, rhs));

	double const alpha = matrix.jacobiSvd().singularValues()(0);
	Eigen::Vector2cd const expected =
			(0.5 * (matrix / alpha) * (matrix / alpha) * (matrix / alpha) * rhs)
					.normalized();

	REQUIRE(run_driver_solve_with_rhs(matrix_file.path, qsp_file.path,
	                                  input_state_file.path,
	                                  generalized_output.path, std::nullopt,
	                                  QSVTMethod::Generalized) == EXIT_SUCCESS);
	REQUIRE(run_driver_solve_with_rhs(matrix_file.path, qsp_file.path,
	                                  input_state_file.path, classic_output.path,
	                                  std::nullopt,
	                                  QSVTMethod::Classic) == EXIT_SUCCESS);

	auto generalized_state =
			utils::io::state_vector::read_state_vector(generalized_output.path);
	auto classic_state =
			utils::io::state_vector::read_state_vector(classic_output.path);
	REQUIRE(generalized_state);
	REQUIRE(classic_state);

	Eigen::Vector2cd generalized = *generalized_state;
	Eigen::Vector2cd classic = *classic_state;
	generalized = align_global_phase(generalized, expected);
	classic = align_global_phase(classic, expected);
	INFO("expected=" << expected.transpose());
	INFO("generalized=" << generalized.transpose());
	INFO("classic=" << classic.transpose());

	CHECK((generalized - expected).norm() < 1e-3);
	CHECK((classic - expected).norm() < 1e-3);

	classic = align_global_phase(classic, generalized);
	CHECK((classic - generalized).norm() < 1e-3);
}

TEST_CASE("solve workflow reconstructs inverse solutions for full-rank general square matrices",
          "[qsvt-driver][integration][solve][general-square]") {
	std::array<Eigen::MatrixXd, 3> const matrices{
			(Eigen::Matrix2d{} << 0.82, 0.18, -0.14, 0.63).finished(),
			(Eigen::Matrix3d{}
					 << 0.80, 0.10, -0.18, 0.12, 0.67, 0.36, 0.44, -0.15, 0.72)
					.finished(),
			(Eigen::Matrix4d{}
					 << 0.85, -0.25, 0.10, 0.00, 0.05, 0.62, -0.18, 0.35, -0.11,
					    0.09, 0.74, 0.21, 0.08, -0.17, 0.12, 0.68)
					.finished(),
	};

	for (auto const& matrix_real : matrices) {
		Eigen::MatrixXcd const matrix = matrix_real.cast<std::complex<double>>();
		Eigen::VectorXcd rhs(matrix.rows());
		for (Eigen::Index idx = 0; idx < rhs.size(); ++idx) {
			rhs(idx) = std::complex<double>{
					0.23 * static_cast<double>(idx + 1),
					(idx & 1) == 0 ? -0.11 : 0.07};
		}

		Eigen::VectorXcd const expected_solution =
				expected_default_inverse_operator(matrix) * rhs;
		Eigen::VectorXcd const expected_state = expected_solution.normalized();

		TempPath matrix_file{"matrix", ".h5"};
		TempPath rhs_file{"rhs", ".h5"};
		write_dense_matrix_h5(matrix_file.path, matrix_real);
		REQUIRE(utils::io::state_vector::write_state_vector(rhs_file.path, rhs));

		for (auto method : {QSVTMethod::Generalized, QSVTMethod::Classic}) {
			TempPath state_output{
					method == QSVTMethod::Generalized ? "solve-state-gqsvt"
					                                  : "solve-state-qsvt",
					".h5"};
			TempPath solution_output{
					method == QSVTMethod::Generalized ? "solve-vector-gqsvt"
					                                  : "solve-vector-qsvt",
					".h5"};

			REQUIRE(run_driver_solve_with_rhs(matrix_file.path, std::nullopt,
			                                  rhs_file.path, state_output.path,
			                                  solution_output.path, method) ==
			        EXIT_SUCCESS);

			auto actual_state =
					utils::io::state_vector::read_state_vector(state_output.path);
			auto actual_solution =
					utils::io::state_vector::read_state_vector(solution_output.path);
			REQUIRE(actual_state);
			REQUIRE(actual_solution);
			REQUIRE(actual_state->size() == matrix.cols());
			REQUIRE(actual_solution->size() == matrix.cols());

			Eigen::VectorXcd aligned_solution =
					align_global_phase(*actual_solution, expected_solution);
			Eigen::VectorXcd aligned_state =
					align_global_phase(*actual_state, expected_state);

			double const solution_rel_error =
					(aligned_solution - expected_solution).norm() /
					expected_solution.norm();

			INFO("shape=" << matrix.rows() << "x" << matrix.cols());
			INFO("method="
			     << (method == QSVTMethod::Generalized ? "generalized"
			                                           : "classic"));
			INFO("solution_rel_error=" << solution_rel_error);

			REQUIRE(solution_rel_error < 5e-2);
			REQUIRE((aligned_state - expected_state).norm() < 5e-2);
		}
	}
}

TEST_CASE("solve workflow reconstructs inverse operators on seeded general square matrices",
          "[qsvt-driver][integration][solve][seeded][general-square]") {
	std::array<Eigen::Index, 3> const sizes{2, 3, 4};
	std::array<std::uint32_t, 3> const seeds{20260411U, 20260412U, 20260413U};
	constexpr double kOperatorTol = 1e-3;
	constexpr double kSolutionTol = 1e-3;
	constexpr double kStateTol = 1e-3;

	for (auto const seed : seeds) {
		auto rng = test::support::make_rng(seed);
		for (auto const size : sizes) {
			Eigen::MatrixXd const matrix_real = random_square_matrix(size, rng);
			Eigen::MatrixXcd const matrix = matrix_real.cast<std::complex<double>>();
			Eigen::MatrixXcd const expected_inverse =
					expected_default_inverse_operator(matrix);
			Eigen::VectorXcd const rhs =
					test::support::random_complex_vector(size, rng);
			Eigen::VectorXcd const expected_solution = expected_inverse * rhs;
			Eigen::VectorXcd const expected_state = expected_solution.normalized();

			TempPath matrix_file{"matrix", ".h5"};
			write_dense_matrix_h5(matrix_file.path, matrix_real);

			for (auto const method : {QSVTMethod::Generalized, QSVTMethod::Classic}) {
				Eigen::MatrixXcd actual_inverse = reconstruct_solve_operator(
						matrix_file.path, std::nullopt, size, method);
				actual_inverse = align_global_phase(actual_inverse, expected_inverse);
				double const operator_rel_error =
						(actual_inverse - expected_inverse).norm() /
						expected_inverse.norm();

				auto const outputs =
						solve_from_rhs(matrix_file.path, std::nullopt, rhs, method);
				Eigen::VectorXcd actual_solution =
						align_global_phase(outputs.solution, expected_solution);
				Eigen::VectorXcd actual_state =
						align_global_phase(outputs.state, expected_state);

				double const solution_rel_error =
						(actual_solution - expected_solution).norm() /
						expected_solution.norm();

				INFO("seed=" << seed);
				INFO("shape=" << size << "x" << size);
				INFO("method="
				     << (method == QSVTMethod::Generalized ? "generalized"
				                                           : "classic"));
				INFO("operator_rel_error=" << operator_rel_error);
				INFO("solution_rel_error=" << solution_rel_error);

				REQUIRE(operator_rel_error < kOperatorTol);
				REQUIRE(solution_rel_error < kSolutionTol);
				REQUIRE((actual_state - expected_state).norm() < kStateTol);
			}
		}
	}
}

TEST_CASE("solve workflow rejects rank-deficient matrices",
          "[qsvt-driver][integration][solve][rank]") {
	Eigen::Matrix3d const matrix =
			(Eigen::Matrix3d{} << 1.0, 2.0, -1.0, 2.0, 4.0, -2.0, -1.0, -2.0, 1.0)
					.finished();
	Eigen::Vector3cd rhs;
	rhs << std::complex<double>{1.0, 0.0}, std::complex<double>{0.0, 1.0},
	        std::complex<double>{0.5, -0.25};

	TempPath matrix_file{"rank-deficient", ".h5"};
	TempPath rhs_file{"rhs", ".h5"};
	write_dense_matrix_h5(matrix_file.path, matrix);
	REQUIRE(utils::io::state_vector::write_state_vector(rhs_file.path, rhs));

	REQUIRE(run_driver_solve_with_rhs(matrix_file.path, std::nullopt, rhs_file.path,
	                                  std::nullopt, std::nullopt,
	                                  QSVTMethod::Generalized) == EXIT_FAILURE);
	REQUIRE(run_driver_solve_with_rhs(matrix_file.path, std::nullopt, rhs_file.path,
	                                  std::nullopt, std::nullopt,
	                                  QSVTMethod::Classic) == EXIT_FAILURE);
}

TEST_CASE("solve workflow rejects non-square matrices",
          "[qsvt-driver][integration][solve][square-only]") {
	Eigen::Matrix<double, 3, 2> const matrix =
			(Eigen::Matrix<double, 3, 2>{} << 1.0, 2.0, 2.0, 4.0, -1.0, -2.0)
					.finished();
	Eigen::Vector3cd rhs;
	rhs << std::complex<double>{1.0, 0.0}, std::complex<double>{0.0, 1.0},
	        std::complex<double>{0.5, -0.25};

	TempPath matrix_file{"non-square", ".h5"};
	TempPath rhs_file{"rhs", ".h5"};
	write_dense_matrix_h5(matrix_file.path, matrix);
	REQUIRE(utils::io::state_vector::write_state_vector(rhs_file.path, rhs));

	REQUIRE(run_driver_solve_with_rhs(matrix_file.path, std::nullopt, rhs_file.path,
	                                  std::nullopt, std::nullopt,
	                                  QSVTMethod::Generalized) == EXIT_FAILURE);
	REQUIRE(run_driver_solve_with_rhs(matrix_file.path, std::nullopt, rhs_file.path,
	                                  std::nullopt, std::nullopt,
	                                  QSVTMethod::Classic) == EXIT_FAILURE);
}

TEST_CASE("embedded workflow accepts serialized block encodings",
          "[qsvt-driver][integration][embedded][block-encoding]") {
	Eigen::Matrix<double, 3, 2> const matrix =
			(Eigen::Matrix<double, 3, 2>{} << 0.75, -0.10, 0.20, 0.61, -0.42, 0.08)
					.finished();

	TempPath matrix_file{"matrix", ".h5"};
	TempPath operator_file{"embedded-op", ".h5"};
	TempPath qsp_file{"poly", ".json"};
	TempPath data_file{"data", ".h5"};

	write_dense_matrix_h5(matrix_file.path, matrix);
	write_block_encoding_h5(operator_file.path,
	                        matrix.cast<std::complex<double>>());
	write_polynomial_json(qsp_file.path, {0.0, 0.5},
	                      utils::reader::json::Basis::Monomial);

	Eigen::Vector2cd data_state;
	data_state << std::complex<double>{0.81, -0.12}, std::complex<double>{0.41, 0.39};
	data_state.normalize();
	REQUIRE(utils::io::state_vector::write_state_vector(data_file.path, data_state));

	for (auto method : {QSVTMethod::Generalized, QSVTMethod::Classic}) {
		TempPath matrix_output{
				method == QSVTMethod::Generalized ? "embedded-matrix-gqsvt"
				                                  : "embedded-matrix-qsvt",
				".h5"};
		TempPath operator_output{
				method == QSVTMethod::Generalized ? "embedded-operator-gqsvt"
				                                  : "embedded-operator-qsvt",
				".h5"};

		REQUIRE(run_driver_with_data_state(matrix_file.path, qsp_file.path,
		                                   data_file.path, matrix_output.path,
		                                   PostselectionMode::None, false, method) ==
			        EXIT_SUCCESS);
		REQUIRE(run_driver_with_embedded_operator(operator_file.path, qsp_file.path,
		                                          data_file.path,
		                                          operator_output.path,
		                                          PostselectionMode::None, false,
		                                          method) == EXIT_SUCCESS);

		auto matrix_state =
				utils::io::state_vector::read_state_vector(matrix_output.path);
		auto operator_state =
				utils::io::state_vector::read_state_vector(operator_output.path);
		REQUIRE(matrix_state);
		REQUIRE(operator_state);

		Eigen::VectorXcd aligned_operator =
				align_global_phase(*operator_state, *matrix_state);
		REQUIRE((aligned_operator - *matrix_state).norm() < 1e-10);
	}
}

TEST_CASE("embedded classic QSP angle JSON applies the native QSVT convention",
          "[qsvt-driver][integration][qsp]") {
	Eigen::Matrix2d const identity = Eigen::Matrix2d::Identity();
	Eigen::MatrixXcd matrix_dynamic = identity.cast<std::complex<double>>();
	auto qubits_expected =
			qsvt::driver::detail::compute_required_qubits(matrix_dynamic,
			                                              QSVTMethod::Classic);
	REQUIRE(qubits_expected);
	int const total_qubits = qubits_expected.value_or(0);
	REQUIRE(total_qubits > 0);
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

	Eigen::VectorXcd full_input = Eigen::VectorXcd::Zero(total_dim);
	full_input(0) = 1.0;
	REQUIRE(utils::io::state_vector::write_state_vector(input_state_file.path,
	                                                    full_input));

	int const rc = run_driver_with_state(matrix_file.path, qsp_file.path,
	                                     input_state_file.path,
	                                     output_state_file.path,
	                                     PostselectionMode::None,
	                                     false,
	                                     QSVTMethod::Classic);
	REQUIRE(rc == EXIT_SUCCESS);

	auto output_state =
			utils::io::state_vector::read_state_vector(output_state_file.path);
	REQUIRE(output_state);

	auto circuit =
			qsvt_tools::create_qsvt_circuit(matrix_dynamic, qsp_angles, 0.0);
	REQUIRE(circuit);
	Qureg qureg = createQureg(total_qubits);
	initZeroState(qureg);
	circuit->apply(qureg);
	Eigen::VectorXcd expected = qureg_amps_to_eigen(qureg);
	destroyQureg(qureg);

	auto aligned_output = align_global_phase(*output_state, expected);
	REQUIRE((aligned_output - expected).norm() < 1e-10);
}

TEST_CASE("run_simulation data-state-file embedding matches full state-file embedding",
          "[qsvt-driver][integration][state][data-state-file]") {
	Eigen::Matrix4d const identity = Eigen::Matrix4d::Identity();
	Eigen::MatrixXcd matrix_dynamic = identity.cast<std::complex<double>>();
	auto qubits_expected = qsvt::driver::detail::compute_required_qubits(
			matrix_dynamic, QSVTMethod::Classic);
	REQUIRE(qubits_expected);
	int const total_qubits = qubits_expected.value_or(0);
	REQUIRE(total_qubits > 0);

	std::vector<double> const qsp_angles{
			0.23, -0.41, 0.17, 0.29, -0.11,
	};

	TempPath matrix_file{"matrix", ".h5"};
	TempPath qsp_file{"qsp", ".json"};
	TempPath full_input_state_file{"state-in-full", ".h5"};
	TempPath data_input_state_file{"state-in-data", ".h5"};
	TempPath output_from_full_state{"state-out-full", ".h5"};
	TempPath output_from_data_state{"state-out-data", ".h5"};

	write_dense_matrix_h5(matrix_file.path, identity);
	write_qsp_angles_json(qsp_file.path, qsp_angles);

	Eigen::VectorXcd data_state(4);
	data_state << std::complex<double>{0.18257419, 0.0},
	        std::complex<double>{0.36514837, 0.0},
	        std::complex<double>{0.54772256, 0.0},
	        std::complex<double>{0.73029674, 0.0};
	data_state.normalize();
	REQUIRE(utils::io::state_vector::write_state_vector(data_input_state_file.path,
	                                                    data_state));

	auto full_input = embed_classic_input(data_state, total_qubits);
	REQUIRE(utils::io::state_vector::write_state_vector(full_input_state_file.path,
	                                                    full_input));

	int const rc_full = run_driver_with_state(matrix_file.path, qsp_file.path,
	                                          full_input_state_file.path,
	                                          output_from_full_state.path,
	                                          PostselectionMode::None, false,
	                                          QSVTMethod::Classic);
	REQUIRE(rc_full == EXIT_SUCCESS);

	int const rc_data = run_driver_with_data_state(matrix_file.path, qsp_file.path,
	                                               data_input_state_file.path,
	                                               output_from_data_state.path,
	                                               PostselectionMode::None, false,
	                                               QSVTMethod::Classic);
	REQUIRE(rc_data == EXIT_SUCCESS);

	auto out_full =
			utils::io::state_vector::read_state_vector(output_from_full_state.path);
	auto out_data =
			utils::io::state_vector::read_state_vector(output_from_data_state.path);
	REQUIRE(out_full);
	REQUIRE(out_data);
	auto aligned_data = align_global_phase(*out_data, *out_full);
	REQUIRE((aligned_data - *out_full).norm() < 1e-10);
}

TEST_CASE("run_simulation honors explicit postselection rejection for classic QSP angle input",
          "[qsvt-driver][integration][qsp][postselection]") {
	Eigen::Matrix2d const identity = Eigen::Matrix2d::Identity();
	Eigen::MatrixXcd matrix_dynamic = identity.cast<std::complex<double>>();
	auto qubits_expected = qsvt::driver::detail::compute_required_qubits(
			matrix_dynamic, QSVTMethod::Classic);
	REQUIRE(qubits_expected);
	int const total_qubits = qubits_expected.value_or(0);
	REQUIRE(total_qubits > 0);

	TempPath matrix_file{"matrix", ".h5"};
	TempPath qsp_file{"qsp", ".json"};
	TempPath input_state_file{"state-in", ".h5"};
	TempPath output_none{"state-out-none", ".h5"};
	TempPath output_odd{"state-out-odd", ".h5"};
	write_dense_matrix_h5(matrix_file.path, identity);
	write_qsp_angles_json(qsp_file.path, {0.3, -0.2, 0.1});
	Eigen::VectorXcd input_state = Eigen::VectorXcd::Zero(1 << total_qubits);
	input_state(0) = std::complex<double>{1.0, 0.0};
	REQUIRE(
			utils::io::state_vector::write_state_vector(input_state_file.path, input_state));

	int const rc_none = run_driver_with_state(matrix_file.path, qsp_file.path,
	                                          input_state_file.path,
	                                          output_none.path,
	                                          PostselectionMode::None, false,
	                                          QSVTMethod::Classic);
	REQUIRE(rc_none == EXIT_SUCCESS);

	int const rc_odd = run_driver_with_state(matrix_file.path, qsp_file.path,
	                                         input_state_file.path,
	                                         output_odd.path,
	                                         PostselectionMode::Odd, false,
	                                         QSVTMethod::Classic);
	REQUIRE(rc_odd == EXIT_FAILURE);
}

TEST_CASE("run_simulation generalized auto routes Hermitian polynomial inputs through the direct path",
          "[qsvt-driver][integration][poly][route][direct]") {
	Eigen::Matrix2d const matrix = (Eigen::Vector2d(-0.5, 1.0)).asDiagonal();
	TempPath matrix_file{"matrix", ".h5"};
	TempPath poly_file{"poly-odd", ".json"};
	TempPath data_file{"data", ".h5"};
	TempPath auto_output{"state-auto", ".h5"};
	TempPath direct_output{"state-direct", ".h5"};
	TempPath hermitianized_output{"state-hermitianized", ".h5"};
	write_dense_matrix_h5(matrix_file.path, matrix);
	write_polynomial_json(poly_file.path, {0.0, 0.5},
	                      utils::reader::json::Basis::Monomial);
	REQUIRE(utils::io::state_vector::write_state_vector(
			data_file.path, test::support::basis_state(2, 0)));

	REQUIRE(run_driver_with_data_state(
			        matrix_file.path, poly_file.path, data_file.path, auto_output.path,
			        PostselectionMode::Auto, false, QSVTMethod::Generalized,
			        qsvt_tools::GQSVTStrategy::Auto) == EXIT_SUCCESS);
	REQUIRE(run_driver_with_data_state(
			        matrix_file.path, poly_file.path, data_file.path, direct_output.path,
			        PostselectionMode::Auto, false, QSVTMethod::Generalized,
			        qsvt_tools::GQSVTStrategy::DirectHermitian) == EXIT_SUCCESS);
	REQUIRE(run_driver_with_data_state(
			        matrix_file.path, poly_file.path, data_file.path,
			        hermitianized_output.path, PostselectionMode::Auto, false,
			        QSVTMethod::Generalized,
			        qsvt_tools::GQSVTStrategy::Hermitianized) == EXIT_SUCCESS);

	auto auto_state = utils::io::state_vector::read_state_vector(auto_output.path);
	auto direct_state =
			utils::io::state_vector::read_state_vector(direct_output.path);
	auto hermitianized_state =
			utils::io::state_vector::read_state_vector(
					hermitianized_output.path);
	REQUIRE(auto_state.has_value());
	REQUIRE(direct_state.has_value());
	REQUIRE(hermitianized_state.has_value());
	REQUIRE(auto_state->size() == 8);
	REQUIRE(direct_state->size() == 8);
	REQUIRE(hermitianized_state->size() == 16);
	auto aligned_direct = align_global_phase(*direct_state, *auto_state);
	REQUIRE((aligned_direct - *auto_state).norm() < 1e-10);
}

TEST_CASE("run_simulation generalized auto routes non-Hermitian odd polynomials through multiplication",
          "[qsvt-driver][integration][poly][route][multiplication]") {
	Eigen::Matrix2d matrix = Eigen::Matrix2d::Zero();
	matrix(0, 1) = 1.0;
	TempPath matrix_file{"matrix", ".h5"};
	TempPath poly_file{"poly-odd", ".json"};
	TempPath data_file{"data", ".h5"};
	TempPath auto_output{"state-auto", ".h5"};
	TempPath multiplication_output{"state-multiplication", ".h5"};
	TempPath hermitianized_output{"state-hermitianized", ".h5"};
	write_dense_matrix_h5(matrix_file.path, matrix);
	write_polynomial_json(poly_file.path, {0.0, 0.5},
	                      utils::reader::json::Basis::Monomial);
	REQUIRE(utils::io::state_vector::write_state_vector(
			data_file.path, test::support::basis_state(2, 1)));

	REQUIRE(run_driver_with_data_state(
			        matrix_file.path, poly_file.path, data_file.path, auto_output.path,
			        PostselectionMode::Auto, false, QSVTMethod::Generalized,
			        qsvt_tools::GQSVTStrategy::Auto) == EXIT_SUCCESS);
	REQUIRE(run_driver_with_data_state(
			        matrix_file.path, poly_file.path, data_file.path,
			        multiplication_output.path, PostselectionMode::Auto, false,
			        QSVTMethod::Generalized,
			        qsvt_tools::GQSVTStrategy::Multiplication) == EXIT_SUCCESS);
	REQUIRE(run_driver_with_data_state(
			        matrix_file.path, poly_file.path, data_file.path,
			        hermitianized_output.path, PostselectionMode::Auto, false,
			        QSVTMethod::Generalized,
			        qsvt_tools::GQSVTStrategy::Hermitianized) == EXIT_SUCCESS);

	auto auto_state = utils::io::state_vector::read_state_vector(auto_output.path);
	auto multiplication_state =
			utils::io::state_vector::read_state_vector(
					multiplication_output.path);
	auto hermitianized_state =
			utils::io::state_vector::read_state_vector(
					hermitianized_output.path);
	REQUIRE(auto_state.has_value());
	REQUIRE(multiplication_state.has_value());
	REQUIRE(hermitianized_state.has_value());
	REQUIRE(auto_state->size() == multiplication_state->size());
	REQUIRE(auto_state->size() == hermitianized_state->size());
	auto aligned_multiplication =
			align_global_phase(*multiplication_state, *auto_state);
	REQUIRE((aligned_multiplication - *auto_state).norm() < 1e-10);
}

TEST_CASE("run_simulation keeps nonnegative Laurent payloads eligible for multiplication routing",
          "[qsvt-driver][integration][poly][laurent][route][multiplication]") {
	Eigen::Matrix2d matrix = Eigen::Matrix2d::Zero();
	matrix(0, 1) = 1.0;
	TempPath matrix_file{"matrix", ".h5"};
	TempPath poly_file{"poly-laurent-odd", ".json"};
	TempPath data_file{"data", ".h5"};
	TempPath auto_output{"state-auto", ".h5"};
	TempPath multiplication_output{"state-multiplication", ".h5"};
	TempPath monomial_output{"state-monomial", ".h5"};
	write_dense_matrix_h5(matrix_file.path, matrix);
	write_polynomial_json(poly_file.path, {0.5},
	                      utils::reader::json::Basis::Laurent, 1);
	REQUIRE(utils::io::state_vector::write_state_vector(
			data_file.path, test::support::basis_state(2, 1)));

	REQUIRE(run_driver_with_data_state(
			        matrix_file.path, poly_file.path, data_file.path, auto_output.path,
			        PostselectionMode::Auto, false, QSVTMethod::Generalized,
			        qsvt_tools::GQSVTStrategy::Auto) == EXIT_SUCCESS);
	REQUIRE(run_driver_with_data_state(
			        matrix_file.path, poly_file.path, data_file.path,
			        multiplication_output.path, PostselectionMode::Auto, false,
			        QSVTMethod::Generalized,
			        qsvt_tools::GQSVTStrategy::Multiplication) == EXIT_SUCCESS);

	write_polynomial_json(poly_file.path, {0.0, 0.5},
	                      utils::reader::json::Basis::Monomial);
	REQUIRE(run_driver_with_data_state(
			        matrix_file.path, poly_file.path, data_file.path,
			        monomial_output.path, PostselectionMode::Auto, false,
			        QSVTMethod::Generalized,
			        qsvt_tools::GQSVTStrategy::Multiplication) == EXIT_SUCCESS);

	auto auto_state = utils::io::state_vector::read_state_vector(auto_output.path);
	auto multiplication_state =
			utils::io::state_vector::read_state_vector(
					multiplication_output.path);
	auto monomial_state =
			utils::io::state_vector::read_state_vector(monomial_output.path);
	REQUIRE(auto_state.has_value());
	REQUIRE(multiplication_state.has_value());
	REQUIRE(monomial_state.has_value());
	REQUIRE(auto_state->size() == multiplication_state->size());
	REQUIRE(auto_state->size() == monomial_state->size());
	auto aligned_multiplication =
			align_global_phase(*multiplication_state, *auto_state);
	REQUIRE((aligned_multiplication - *auto_state).norm() < 1e-10);
	auto aligned_monomial = align_global_phase(*monomial_state, *auto_state);
	REQUIRE((aligned_monomial - *auto_state).norm() < 1e-10);
}

TEST_CASE("run_simulation generalized auto routes non-Hermitian even polynomials through multiplication",
          "[qsvt-driver][integration][poly][route][even]") {
	Eigen::Matrix2d matrix = Eigen::Matrix2d::Zero();
	matrix(0, 1) = 1.0;
	TempPath matrix_file{"matrix", ".h5"};
	TempPath poly_file{"poly-even", ".json"};
	TempPath data_file{"data", ".h5"};
	TempPath auto_output{"state-auto", ".h5"};
	TempPath multiplication_output{"state-multiplication", ".h5"};
	write_dense_matrix_h5(matrix_file.path, matrix);
	write_polynomial_json(poly_file.path, {0.0, 0.0, 0.5},
	                      utils::reader::json::Basis::Monomial);
	REQUIRE(utils::io::state_vector::write_state_vector(
			data_file.path, test::support::basis_state(2, 1)));

	REQUIRE(run_driver_with_data_state(
			        matrix_file.path, poly_file.path, data_file.path, auto_output.path,
			        PostselectionMode::Auto, false, QSVTMethod::Generalized,
			        qsvt_tools::GQSVTStrategy::Auto) == EXIT_SUCCESS);
	REQUIRE(run_driver_with_data_state(
			        matrix_file.path, poly_file.path, data_file.path,
			        multiplication_output.path, PostselectionMode::Auto, false,
			        QSVTMethod::Generalized,
			        qsvt_tools::GQSVTStrategy::Multiplication) == EXIT_SUCCESS);

	auto auto_state = utils::io::state_vector::read_state_vector(auto_output.path);
	auto multiplication_state =
			utils::io::state_vector::read_state_vector(
					multiplication_output.path);
	REQUIRE(auto_state.has_value());
	REQUIRE(multiplication_state.has_value());
	REQUIRE(auto_state->size() == multiplication_state->size());
	auto aligned_multiplication =
			align_global_phase(*multiplication_state, *auto_state);
	REQUIRE((aligned_multiplication - *auto_state).norm() < 1e-10);
}

TEST_CASE("run_simulation generalized auto keeps explicit GQSP inputs on the hermitianized non-Hermitian path",
          "[qsvt-driver][integration][gqsp][route][fallback]") {
	Eigen::Matrix2d matrix = Eigen::Matrix2d::Zero();
	matrix(0, 1) = 1.0;
	TempPath matrix_file{"matrix", ".h5"};
	TempPath gqsp_file{"gqsp", ".json"};
	TempPath data_file{"data", ".h5"};
	TempPath auto_output{"state-auto", ".h5"};
	TempPath hermitianized_output{"state-hermitianized", ".h5"};
	write_dense_matrix_h5(matrix_file.path, matrix);
	write_gqsp_angles_json(gqsp_file.path, {0.2, -0.1, 0.3}, {0.0, 0.1, -0.2});
	REQUIRE(utils::io::state_vector::write_state_vector(
			data_file.path, test::support::basis_state(2, 1)));

	REQUIRE(run_driver_with_data_state(
			        matrix_file.path, gqsp_file.path, data_file.path, auto_output.path,
			        PostselectionMode::Auto, false, QSVTMethod::Generalized,
			        qsvt_tools::GQSVTStrategy::Auto) == EXIT_SUCCESS);
	REQUIRE(run_driver_with_data_state(
			        matrix_file.path, gqsp_file.path, data_file.path,
			        hermitianized_output.path, PostselectionMode::Auto, false,
			        QSVTMethod::Generalized,
			        qsvt_tools::GQSVTStrategy::Hermitianized) == EXIT_SUCCESS);

	auto auto_state = utils::io::state_vector::read_state_vector(auto_output.path);
	auto hermitianized_state =
			utils::io::state_vector::read_state_vector(
					hermitianized_output.path);
	REQUIRE(auto_state.has_value());
	REQUIRE(hermitianized_state.has_value());
	REQUIRE(auto_state->size() == 16);
	REQUIRE(hermitianized_state->size() == 16);
	auto aligned_hermitianized =
			align_global_phase(*hermitianized_state, *auto_state);
	REQUIRE((aligned_hermitianized - *auto_state).norm() < 1e-10);
}

TEST_CASE("run_simulation polynomial auto path is stable for simple 0.5x^n monomials",
          "[qsvt-driver][integration][poly][monomial]") {
	Eigen::Matrix4d const matrix = (Eigen::Vector4d(-1.0, -0.5, 0.5, 1.0)).asDiagonal();
	TempPath matrix_file{"matrix", ".h5"};
	write_dense_matrix_h5(matrix_file.path, matrix);

	for (int degree = 1; degree <= 5; ++degree) {
		std::vector<double> coeffs(static_cast<std::size_t>(degree + 1), 0.0);
		coeffs[static_cast<std::size_t>(degree)] = 0.5;
		TempPath poly_file{"poly-monomial", ".json"};
		write_polynomial_json(poly_file.path, coeffs,
		                      utils::reader::json::Basis::Monomial);

		qsvt::driver::CliConfig const cfg{
				.matrix_path = matrix_file.path,
				.qsp_input_path = poly_file.path,
				.verbose = false,
				.quiet = true,
				.workflow = WorkflowMode::Embedded,
				.state_file = std::nullopt,
				.data_state_file = std::nullopt,
				.preset_state = InitialStatePreset::Plus,
				.state_output = std::nullopt,
				.postselection = PostselectionMode::Auto,
		};
		REQUIRE(qsvt::driver::run_simulation(cfg) == EXIT_SUCCESS);
	}
}

TEST_CASE("run_simulation rejects non-contractive polynomial payload",
          "[qsvt-driver][integration][poly][invalid]") {
	Eigen::Matrix2d const identity = Eigen::Matrix2d::Identity();
	Eigen::MatrixXcd matrix_dynamic = identity.cast<std::complex<double>>();
	auto qubits_expected = qsvt::driver::detail::compute_required_qubits(matrix_dynamic);
	REQUIRE(qubits_expected);
	int const total_qubits = qubits_expected.value_or(0);
	REQUIRE(total_qubits > 0);

	TempPath matrix_file{"matrix", ".h5"};
	TempPath poly_file{"poly-invalid", ".json"};
	TempPath input_state_file{"state-in", ".h5"};
	TempPath output_state_file{"state-out", ".h5"};

	write_dense_matrix_h5(matrix_file.path, identity);
	write_polynomial_json(poly_file.path, {1.1},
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
	TempPath matrix_file{"matrix", ".h5"};
	TempPath laurent_poly_file{"poly-laurent", ".json"};
	TempPath data_file{"data-in", ".h5"};
	TempPath laurent_auto_output{"state-out-laurent-auto", ".h5"};
	TempPath laurent_direct_output{"state-out-laurent-direct", ".h5"};

	write_dense_matrix_h5(matrix_file.path, identity);
	write_polynomial_json(laurent_poly_file.path, {0.3, 0.4},
	                      utils::reader::json::Basis::Laurent, -1);

	Eigen::Vector2cd input;
	input << std::complex<double>{0.31, -0.21}, std::complex<double>{0.49, 0.77};
	input.normalize();
	REQUIRE(
			utils::io::state_vector::write_state_vector(data_file.path, input));

	int const rc_laurent_auto =
			run_driver_with_data_state(matrix_file.path, laurent_poly_file.path,
			                           data_file.path, laurent_auto_output.path,
			                           PostselectionMode::None);
	REQUIRE(rc_laurent_auto == EXIT_SUCCESS);
	REQUIRE(run_driver_with_data_state(
			        matrix_file.path, laurent_poly_file.path, data_file.path,
			        laurent_direct_output.path, PostselectionMode::None, false,
			        QSVTMethod::Generalized,
			        qsvt_tools::GQSVTStrategy::DirectHermitian) == EXIT_SUCCESS);

	auto laurent_auto_state =
			utils::io::state_vector::read_state_vector(laurent_auto_output.path);
	auto laurent_direct_state =
			utils::io::state_vector::read_state_vector(laurent_direct_output.path);
	REQUIRE(laurent_auto_state);
	REQUIRE(laurent_direct_state);
	REQUIRE(laurent_auto_state->size() == laurent_direct_state->size());
	auto aligned_direct =
			align_global_phase(*laurent_direct_state, *laurent_auto_state);
	REQUIRE((aligned_direct - *laurent_auto_state).norm() < 1e-10);
}

TEST_CASE("run_simulation preserves positive-offset Laurent payloads",
          "[qsvt-driver][integration][poly][laurent]") {
	Eigen::Matrix2d const matrix = (Eigen::Vector2d(0.25, -0.75)).asDiagonal();
	TempPath matrix_file{"matrix", ".h5"};
	TempPath positive_laurent_file{"poly-laurent-positive", ".json"};
	TempPath constant_laurent_file{"poly-laurent-constant", ".json"};
	TempPath data_file{"data-in", ".h5"};
	TempPath positive_output{"state-out-positive-laurent", ".h5"};
	TempPath constant_output{"state-out-constant-laurent", ".h5"};

	write_dense_matrix_h5(matrix_file.path, matrix);
	write_polynomial_json(positive_laurent_file.path, {0.5},
	                      utils::reader::json::Basis::Laurent, 2);
	write_polynomial_json(constant_laurent_file.path, {0.5},
	                      utils::reader::json::Basis::Laurent, 0);

	Eigen::Vector2cd input;
	input << std::complex<double>{0.38, -0.17},
			std::complex<double>{0.44, 0.79};
	input.normalize();
	REQUIRE(utils::io::state_vector::write_state_vector(data_file.path, input));

	REQUIRE(run_driver_with_data_state(
			        matrix_file.path, positive_laurent_file.path, data_file.path,
			        positive_output.path, PostselectionMode::None, false,
			        QSVTMethod::Generalized,
			        qsvt_tools::GQSVTStrategy::DirectHermitian) == EXIT_SUCCESS);
	REQUIRE(run_driver_with_data_state(
			        matrix_file.path, constant_laurent_file.path, data_file.path,
			        constant_output.path, PostselectionMode::None, false,
			        QSVTMethod::Generalized,
			        qsvt_tools::GQSVTStrategy::DirectHermitian) == EXIT_SUCCESS);

	auto positive_state =
			utils::io::state_vector::read_state_vector(positive_output.path);
	auto constant_state =
			utils::io::state_vector::read_state_vector(constant_output.path);
	REQUIRE(positive_state);
	REQUIRE(constant_state);
	REQUIRE(positive_state->size() == constant_state->size());

	auto aligned_constant =
			align_global_phase(*constant_state, *positive_state);
	REQUIRE((aligned_constant - *positive_state).norm() > 1e-3);
}
