module;

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <algorithm>
#include <bit>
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
#include <optional>
#include <random>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include <fmt/format.h>
#include <Eigen/Sparse>
#include <glaze/glaze.hpp>
#include <h5pp/h5pp.h>
#include <quest.h>

export module quest.test.driver.qsvt;

export import io;
export import quest.test.support;
export import qsp;
export import qsvt.cli_driver;
export import qsvt.driver;
export import qsvt.tools;

export namespace test::driver::qsvt {

using ::qsvt::driver::InitialStatePreset;
using ::qsvt::driver::PostselectionMode;
using ::qsvt::driver::QSVTMethod;
using ::qsvt::driver::WorkflowMode;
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

[[maybe_unused]] void write_dense_matrix_h5(std::filesystem::path const& path,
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

[[maybe_unused]] auto padded_dim(Eigen::Index dim) -> Eigen::Index {
	return static_cast<Eigen::Index>(std::bit_ceil(
			static_cast<std::uint64_t>(std::max<Eigen::Index>(1, dim))));
}

[[maybe_unused]] void write_block_encoding_h5(std::filesystem::path const& path,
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

[[maybe_unused]] auto embed_right_isometry_input(Eigen::VectorXcd const& small_state,
                                int total_qubits) -> Eigen::VectorXcd {
	int const total_dim = 1 << total_qubits;
	Eigen::VectorXcd full = Eigen::VectorXcd::Zero(total_dim);
	for (int i = 0; i < small_state.size(); ++i) {
		qindex const idx = (static_cast<qindex>(i) << 2) | qindex{0b10};
		full(static_cast<Eigen::Index>(idx)) = small_state(i);
	}
	return full;
}

[[maybe_unused]] auto embed_right_isometry_input(Eigen::Vector2cd const& small_state,
                                int total_qubits) -> Eigen::VectorXcd {
	Eigen::VectorXcd promoted = small_state;
	return embed_right_isometry_input(promoted, total_qubits);
}

[[maybe_unused]] auto embed_classic_input(Eigen::VectorXcd const& small_state,
                         int total_qubits) -> Eigen::VectorXcd {
	Eigen::VectorXcd full = Eigen::VectorXcd::Zero(1 << total_qubits);
	for (int i = 0; i < small_state.size(); ++i) {
		full(static_cast<Eigen::Index>(static_cast<qindex>(i) << 1U)) =
				small_state(i);
	}
	return full;
}

[[maybe_unused]] auto qureg_amps_to_eigen(Qureg const& qureg) -> Eigen::VectorXcd {
	auto const amps = getQuregAmps(qureg, 0, qureg.numAmps);
	Eigen::VectorXcd out(static_cast<Eigen::Index>(amps.size()));
	for (Eigen::Index idx = 0; idx < out.size(); ++idx) {
		out(idx) = amps[static_cast<std::size_t>(idx)];
	}
	return out;
}

[[maybe_unused]] auto align_global_phase(Eigen::Vector2cd actual, Eigen::Vector2cd const& expected)
		-> Eigen::Vector2cd {
	std::complex<double> const overlap = expected.dot(actual);
	double const mag = std::abs(overlap);
	if (mag > 1e-12) {
		actual *= std::conj(overlap / mag);
	}
	return actual;
}

[[maybe_unused]] auto align_global_phase(Eigen::VectorXcd actual, Eigen::VectorXcd const& expected)
		-> Eigen::VectorXcd {
	std::complex<double> const overlap = expected.dot(actual);
	double const mag = std::abs(overlap);
	if (mag > 1e-12) {
		actual *= std::conj(overlap / mag);
	}
	return actual;
}

[[maybe_unused]] auto align_global_phase(Eigen::MatrixXcd actual, Eigen::MatrixXcd const& expected)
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

[[maybe_unused]] auto random_orthogonal(Eigen::Index dim, std::mt19937& rng) -> Eigen::MatrixXd {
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

[[maybe_unused]] auto random_square_matrix(Eigen::Index dim, std::mt19937& rng) -> Eigen::MatrixXd {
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

[[maybe_unused]] void write_qsp_angles_json(std::filesystem::path const& path,
                           std::vector<double> const& angles) {
	utils::reader::json::QSPPhaseAngles payload{
			.angles = angles,
	};
	auto err = glz::write_file_json(payload, path.string(), std::string{});
	REQUIRE_FALSE(err);
}

[[maybe_unused]] void write_gqsp_angles_json(std::filesystem::path const& path,
                            std::vector<double> phi,
                            std::vector<double> psi) {
	utils::reader::json::GQSPPhaseAngles payload{
			.phi = std::move(phi),
			.psi = std::move(psi),
	};
	auto err = glz::write_file_json(payload, path.string(), std::string{});
	REQUIRE_FALSE(err);
}

[[maybe_unused]] void write_inverse_poly_json(std::filesystem::path const& path) {
	auto const* family = inverse_catalog::find(5, 0.01);
	REQUIRE(family != nullptr);
	auto const payload = ::qsvt::cli_driver::make_inverse_polynomial_payload(*family);
	auto err = glz::write_file_json(payload, path.string(), std::string{});
	REQUIRE_FALSE(err);
}

[[maybe_unused]] auto explicit_inverse_family() -> inverse_catalog::Family const& {
	auto const* family = inverse_catalog::find(5, 0.01);
	if (family == nullptr) {
		throw std::runtime_error("missing explicit inverse test family");
	}
	return *family;
}

[[maybe_unused]] auto select_inverse_family(Eigen::MatrixXcd const& matrix,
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

[[maybe_unused]] auto expected_inverse_operator(Eigen::MatrixXcd const& matrix,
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
	auto const poly = ::qsvt::cli_driver::make_inverse_chebyshev_polynomial(family);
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

[[maybe_unused]] auto expected_default_inverse_operator(Eigen::MatrixXcd const& matrix)
		-> Eigen::MatrixXcd {
	return expected_inverse_operator(matrix, select_inverse_family(matrix));
}

[[maybe_unused]] void write_polynomial_json(std::filesystem::path const& path,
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

[[maybe_unused]] auto run_driver_with_state(std::filesystem::path const& matrix_path,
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
	::qsvt::driver::CliConfig const cfg{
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
	return ::qsvt::driver::run_simulation(cfg);
}

[[maybe_unused]] auto run_driver_with_data_state(std::filesystem::path const& matrix_path,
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
	::qsvt::driver::CliConfig const cfg{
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
	return ::qsvt::driver::run_simulation(cfg);
}

[[maybe_unused]] auto run_driver_with_embedded_operator(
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
	::qsvt::driver::CliConfig const cfg{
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
	return ::qsvt::driver::run_simulation(cfg);
}

[[maybe_unused]] auto run_driver_solve_with_rhs(std::filesystem::path const& matrix_path,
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
	::qsvt::driver::CliConfig const cfg{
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
	return ::qsvt::driver::run_simulation(cfg);
}

struct SolveOutputs {
	Eigen::VectorXcd state;
	Eigen::VectorXcd solution;
};

[[maybe_unused]] auto solve_from_rhs(std::filesystem::path const& matrix_path,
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

[[maybe_unused]] auto reconstruct_solve_operator(std::filesystem::path const& matrix_path,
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

}  // namespace test::driver::qsvt
