#include "hadamard_driver.hpp"

#include "compatibility.hpp"
#include "default_qsp_polynomials.hpp"
#include "hadamard.hpp"
#include "json_reader.hpp"
#include "matrix_reader.hpp"
#include "polynomial.hpp"
#include "qsp_solver.hpp"
#include "state_vector_io.hpp"

#include <cstdlib>
#include <cmath>
#include <complex>
#include <expected>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>
#include <span>
#include <utility>
#include <variant>
#include <vector>

#include <fmt/format.h>
#include <glaze/glaze.hpp>
#include <spdlog/spdlog.h>
#include <quest.h>

namespace qsvt::hadamard_driver {
namespace {

using MatrixVariant = utils::reader::MatrixFormat;
using json_basis = utils::reader::json::Basis;
using json_poly = utils::reader::json::Polynomial;

namespace qsp_poly = qsp_tools::polynomial;
namespace qsp_solvers = qsp_tools::solvers;

using ComplexScalar = std::complex<double>;

using PolyMonomial =
		qsp_poly::Polynomial<ComplexScalar, qsp_poly::Basis::Monomial>;
using PolyChebyshev =
		qsp_poly::Polynomial<ComplexScalar, qsp_poly::Basis::Chebyshev>;
using PolyHermite =
		qsp_poly::Polynomial<ComplexScalar, qsp_poly::Basis::Hermite>;
using PolyLaguerre =
		qsp_poly::Polynomial<ComplexScalar, qsp_poly::Basis::Laguerre>;
using PolyJacobi = qsp_poly::Polynomial<ComplexScalar, qsp_poly::Basis::Jacobi>;
using PolyLaurent =
		qsp_poly::Polynomial<ComplexScalar, qsp_poly::Basis::Laurent>;

using PolyVariant =
		std::variant<PolyMonomial, PolyChebyshev, PolyHermite, PolyLaguerre,
		             PolyJacobi, PolyLaurent>;

struct AnglePayload {
	std::vector<std::pair<double, double>> angles;
	double lambda = 0.0;
};

struct JsonReport {
	std::string mode;
	double p_zero = 0.0;
	double e_success = 1.0;
	double signal_2p_minus_1 = 0.0;
	double overlap_estimate = 0.0;
	std::optional<double> normalized_overlap;
	std::optional<double> w_norm;
};

auto basis_name(json_basis basis) -> std::string_view {
	using enum json_basis;
	switch (basis) {
		case Monomial:
			return "Monomial";
		case Chebyshev:
			return "Chebyshev";
		case Hermite:
			return "Hermite";
		case Laguerre:
			return "Laguerre";
		case Jacobi:
			return "Jacobi";
		case Laurent:
			return "Laurent";
	}
	return "Unknown";
}

auto make_basis_params(json_basis basis,
                       std::vector<double> const& parameters)
		-> std::expected<qsp_poly::BasisParams<double>, std::string> {
	qsp_poly::BasisParams<double> params{};
	using enum json_basis;
	switch (basis) {
		case Hermite:
			if (!parameters.empty()) {
				params.hermite_kind = static_cast<int>(std::lround(parameters[0]));
			}
			break;
		case Laguerre:
			if (!parameters.empty()) {
				params.laguerre_alpha = parameters[0];
			}
			break;
		case Jacobi:
			if (parameters.size() < 2) {
				return std::unexpected(
						"Jacobi basis requires two parameters (alpha, beta)");
			}
			params.jacobi_alpha = parameters[0];
			params.jacobi_beta = parameters[1];
			break;
		default:
			break;
	}
	return params;
}

auto make_polynomial_variant(json_poly const& poly)
		-> std::expected<PolyVariant, std::string> {
	if (poly.coefficients.empty()) {
		return std::unexpected("Polynomial coefficients must not be empty");
	}

	auto const coeff_size =
			static_cast<Eigen::Index>(poly.coefficients.size());
	Eigen::Map<const Eigen::VectorXd> real_coeffs(poly.coefficients.data(),
	                                              coeff_size);
	Eigen::VectorXcd coeffs = real_coeffs.template cast<ComplexScalar>();

	auto params_expected = make_basis_params(poly.basis, poly.parameters);
	if (!params_expected) {
		return std::unexpected(params_expected.error());
	}
	auto const params = params_expected.value();

	using enum json_basis;
	switch (poly.basis) {
		case Monomial:
			return PolyVariant{PolyMonomial(coeffs, 0, params)};
		case Chebyshev:
			return PolyVariant{PolyChebyshev(coeffs, 0, params)};
		case Hermite:
			return PolyVariant{PolyHermite(coeffs, 0, params)};
		case Laguerre:
			return PolyVariant{PolyLaguerre(coeffs, 0, params)};
		case Jacobi:
			return PolyVariant{PolyJacobi(coeffs, 0, params)};
		case Laurent:
			return PolyVariant{PolyLaurent(coeffs, poly.minimum_order, params)};
	}

	return std::unexpected(
			fmt::format("Unsupported polynomial basis {}", basis_name(poly.basis)));
}

auto qsp_error_to_string(qsp_solvers::QSPError err) -> std::string_view {
	using enum qsp_solvers::QSPError;
	switch (err) {
		case ConvergenceFailure:
			return "convergence failure";
		case InvalidPolynomial:
			return "invalid polynomial";
		case NumericalInstability:
			return "numerical instability";
		case UnknownError:
			return "unknown error";
	}
	return "unknown error";
}

auto make_gqsvt_angles(std::span<const double> theta_x,
                       std::span<const double> psi_z)
		-> std::vector<std::pair<double, double>> {
	std::vector<std::pair<double, double>> angles;
	angles.reserve(theta_x.size());
	for (std::size_t i = 0; i < theta_x.size(); ++i) {
		angles.emplace_back(theta_x[i], psi_z[i]);
	}
	return angles;
}

auto solver_phases_to_gqsvt_angles(qsp_solvers::QSPPhases<double> const& phases)
		-> std::vector<std::pair<double, double>> {
	// NLFT solver returns (theta=z-phases, psi=x-angles). Our GQSVT API expects
	// (theta_x, phi_z), so map (psi, theta).
	return make_gqsvt_angles(phases.psi, phases.theta);
}

auto gqsp_payload_to_angles(utils::reader::json::GQSPPhaseAngles const& input)
		-> std::expected<AnglePayload, std::string> {
	bool const using_legacy_phi = input.theta.empty();
	auto const& theta_x = using_legacy_phi ? input.phi : input.theta;
	auto const& psi_z = input.psi;
	if (theta_x.size() != psi_z.size() || theta_x.empty()) {
		return std::unexpected(
				"gqsp theta/phi and psi arrays must be equal and non-empty");
	}

	std::vector<std::pair<double, double>> angles;
	angles.reserve(theta_x.size());
	for (std::size_t i = 0; i < theta_x.size(); ++i) {
		angles.emplace_back(theta_x[i], psi_z[i]);
	}
	return AnglePayload{
			.angles = std::move(angles),
			.lambda = input.lambda,
	};
}

auto to_library_postselection(PostselectionMode mode)
		-> qsvt_tools::GQSVTPostselection {
	switch (mode) {
		case PostselectionMode::None:
			return qsvt_tools::GQSVTPostselection::None;
		case PostselectionMode::Even:
			return qsvt_tools::GQSVTPostselection::Even;
		case PostselectionMode::Odd:
		case PostselectionMode::Auto:
			return qsvt_tools::GQSVTPostselection::Odd;
	}
	return qsvt_tools::GQSVTPostselection::Odd;
}

auto convert_to_dense(MatrixVariant const& variant) -> Eigen::MatrixXcd {
	return std::visit(
			utils::reader::matrix_vistor{
					[](Eigen::MatrixXf const& matrix) {
						return matrix.cast<std::complex<double>>().eval();
					},
					[](Eigen::MatrixXd const& matrix) {
						return matrix.cast<std::complex<double>>().eval();
					},
					[](Eigen::MatrixXcf const& matrix) {
						return matrix.cast<std::complex<double>>().eval();
					},
					[](Eigen::MatrixXcd const& matrix) { return matrix.eval(); },
					[](Eigen::SparseMatrix<float> const& matrix) {
						return Eigen::MatrixXf(matrix)
								.cast<std::complex<double>>()
								.eval();
					},
					[](Eigen::SparseMatrix<double> const& matrix) {
						return Eigen::MatrixXd(matrix)
								.cast<std::complex<double>>()
								.eval();
					},
					[](Eigen::SparseMatrix<std::complex<float>> const& matrix) {
						return Eigen::MatrixXcf(matrix)
								.cast<std::complex<double>>()
								.eval();
					},
					[](Eigen::SparseMatrix<std::complex<double>> const& matrix) {
						return Eigen::MatrixXcd(matrix).eval();
					}},
			variant);
}

auto solve_polynomial_payload(json_poly const& poly)
		-> std::expected<AnglePayload, std::string> {
	if (utils::reader::json::defaults::is_inverse_2507_15537_kappa2_degree15(poly)) {
		return gqsp_payload_to_angles(
				utils::reader::json::defaults::inverse_2507_15537_kappa2_degree15_gqsp());
	}

	auto poly_variant_expected = make_polynomial_variant(poly);
	if (!poly_variant_expected) {
		return std::unexpected(poly_variant_expected.error());
	}

	auto has_negative_laurent_support = std::visit(
			[](auto const& poly_val) {
				auto laurent =
						poly_val.template convert_to<qsp_poly::Basis::Laurent>();
				return laurent && laurent->offset() < 0;
			},
			poly_variant_expected.value());
	if (has_negative_laurent_support) {
		return std::unexpected(
				"Polynomial maps to Laurent coefficients with negative powers; "
				"NLFT solver requires non-negative Laurent support.");
	}

	qsp_solvers::NLFTSolver<ComplexScalar> solver{};
	auto phases_expected = std::visit(
			[&solver](auto const& poly_val) { return solver.find_phases(poly_val); },
			poly_variant_expected.value());
	if (!phases_expected) {
		return std::unexpected(fmt::format("QSP phase solver failed: {}",
		                                   qsp_error_to_string(phases_expected.error())));
	}
	auto const& phases = phases_expected.value();
	if (phases.theta.size() != phases.psi.size()) {
		return std::unexpected("Computed phases have mismatched theta/psi lengths");
	}
	return AnglePayload{
			.angles = solver_phases_to_gqsvt_angles(phases),
			.lambda = phases.lambda,
	};
}

auto parse_qsp_payload(utils::reader::json::QSPToolsInput const& payload)
		-> std::expected<AnglePayload, std::string> {
	using qsp_phase = utils::reader::json::QSPPhaseAngles;
	using gqsp_phase = utils::reader::json::GQSPPhaseAngles;
	using poly = utils::reader::json::Polynomial;

	return std::visit(
			[](auto const& input) -> std::expected<AnglePayload, std::string> {
				using T = std::decay_t<decltype(input)>;
				if constexpr (std::is_same_v<T, qsp_phase>) {
					if (input.angles.empty()) {
						return std::unexpected("qsp angle list is empty");
					}
					return AnglePayload{
							.angles = qsvt_tools::qsvt_to_gqsvt_angles(input.angles),
							.lambda = 0.0,
					};
				}
				if constexpr (std::is_same_v<T, gqsp_phase>) {
					bool const using_legacy_phi = input.theta.empty();
					auto const& theta_x = using_legacy_phi ? input.phi : input.theta;
					auto const& psi_z = input.psi;
					if (theta_x.size() != psi_z.size() || theta_x.empty()) {
						return std::unexpected(
								"gqsp theta/phi and psi arrays must be equal and non-empty");
					}

					return gqsp_payload_to_angles(input);
				}
				if constexpr (std::is_same_v<T, poly>) {
					return solve_polynomial_payload(input);
				}
				return std::unexpected("unsupported qsp payload type");
			},
			payload);
}

auto parse_qsp_payload(std::filesystem::path const& path)
		-> std::expected<AnglePayload, std::string> {
	auto payload = utils::reader::json::read_json_input(path);
	if (!payload) {
		return std::unexpected(fmt::format("failed to parse '{}': {}", path.string(),
		                                   glz::format_error(payload.error())));
	}
	return parse_qsp_payload(payload.value());
}

auto parse_default_qsp_payload() -> std::expected<AnglePayload, std::string> {
	auto const poly =
			utils::reader::json::defaults::inverse_2507_15537_kappa2_degree15();
	return solve_polynomial_payload(poly);
}

void print_summary(qsvt_tools::hadamard::OverlapResult const& result) {
	fmt::print(
			"Hadamard overlap result:\n"
			"  P(0)               = {:.12f}\n"
			"  E(success)         = {:.12f}\n"
			"  2P-1               = {:.12f}\n"
			"  overlap estimate   = {:.12f}\n",
			result.p_zero, result.e_success, result.signal_2p_minus_1,
			result.overlap_estimate);
	if (result.normalized_overlap) {
		fmt::print("  normalized overlap = {:.12f}\n", *result.normalized_overlap);
	}
	if (result.w_norm) {
		fmt::print("  |w|                = {:.12f}\n", *result.w_norm);
	}
}

auto optional_number(std::optional<double> const& value) -> std::string {
	if (!value) {
		return "null";
	}
	return fmt::format("{:.17g}", *value);
}

auto json_string(JsonReport const& report) -> std::string {
	return fmt::format(
			"{{\"mode\":\"{}\",\"p_zero\":{:.17g},\"e_success\":{:.17g},"
			"\"signal_2p_minus_1\":{:.17g},\"overlap_estimate\":{:.17g},"
			"\"normalized_overlap\":{},\"w_norm\":{}}}\n",
			report.mode, report.p_zero, report.e_success, report.signal_2p_minus_1,
			report.overlap_estimate, optional_number(report.normalized_overlap),
			optional_number(report.w_norm));
}

void emit_json(JsonReport const& report) {
	fmt::print("{}", json_string(report));
}

auto save_json(std::filesystem::path const& path, JsonReport const& report)
		-> std::expected<void, std::string> {
	std::ofstream out(path);
	if (!out.is_open()) {
		return std::unexpected(
				fmt::format("failed to open json report path '{}'", path.string()));
	}
	out << json_string(report);
	if (!out.good()) {
		return std::unexpected(
				fmt::format("failed to write json report '{}'", path.string()));
	}
	return {};
}

}  // namespace

auto parse_mode(std::string_view name) -> std::optional<Mode> {
	if (name == "standard") {
		return Mode::Standard;
	}
	if (name == "matvec") {
		return Mode::MatVec;
	}
	if (name == "qsvt-inverse") {
		return Mode::QsvtInverse;
	}
	return std::nullopt;
}

auto mode_label(Mode mode) -> std::string_view {
	switch (mode) {
		case Mode::Standard:
			return "standard";
		case Mode::MatVec:
			return "matvec";
		case Mode::QsvtInverse:
			return "qsvt-inverse";
	}
	return "unknown";
}

auto parse_postselection(std::string_view name)
		-> std::optional<PostselectionMode> {
	if (name == "auto") {
		return PostselectionMode::Auto;
	}
	if (name == "none") {
		return PostselectionMode::None;
	}
	if (name == "odd") {
		return PostselectionMode::Odd;
	}
	if (name == "even") {
		return PostselectionMode::Even;
	}
	return std::nullopt;
}

auto postselection_label(PostselectionMode mode) -> std::string_view {
	switch (mode) {
		case PostselectionMode::Auto:
			return "auto";
		case PostselectionMode::None:
			return "none";
		case PostselectionMode::Odd:
			return "odd";
		case PostselectionMode::Even:
			return "even";
	}
	return "unknown";
}

auto run(CliConfig const& config) -> int {
	if (config.quiet) {
		spdlog::set_level(spdlog::level::err);
	} else if (config.verbose) {
		spdlog::set_level(spdlog::level::debug);
	} else {
		spdlog::set_level(spdlog::level::info);
	}

	struct EnvGuard {
		EnvGuard() { initQuESTEnv(); }
		~EnvGuard() { finalizeQuESTEnv(); }
	};
	EnvGuard env_guard;
	(void)env_guard;

	auto psi_result =
			utils::io::state_vector::read_state_vector(config.psi_state_path);
	if (!psi_result) {
		spdlog::error("Failed to read psi state '{}': {}",
		              config.psi_state_path.string(),
		              utils::io::state_vector::to_string(psi_result.error()));
		return EXIT_FAILURE;
	}
	auto phi_result =
			utils::io::state_vector::read_state_vector(config.phi_state_path);
	if (!phi_result) {
		spdlog::error("Failed to read phi state '{}': {}",
		              config.phi_state_path.string(),
		              utils::io::state_vector::to_string(phi_result.error()));
		return EXIT_FAILURE;
	}

	qsvt_tools::hadamard::OverlapInputs inputs{};
	inputs.psi = *psi_result;
	inputs.phi = *phi_result;
	qsvt_tools::hadamard::OverlapOptions options{
			.explicit_scale_c = config.scale_c,
			.solution_norm = config.solution_norm,
			.compute_modulus_pass = config.compute_modulus_pass,
	};

	switch (config.mode) {
		case Mode::Standard:
			inputs.mode = qsvt_tools::hadamard::HadamardMode::Standard;
			break;
		case Mode::MatVec:
			inputs.mode = qsvt_tools::hadamard::HadamardMode::MatVec;
			break;
		case Mode::QsvtInverse:
			inputs.mode = qsvt_tools::hadamard::HadamardMode::QsvtInverse;
			break;
	}

	if (config.mode == Mode::MatVec || config.mode == Mode::QsvtInverse) {
		if (!config.matrix_path) {
			spdlog::error("--matrix is required for mode '{}'",
			              mode_label(config.mode));
			return EXIT_FAILURE;
		}
		auto matrix_result = utils::reader::read_h5_matrix(*config.matrix_path);
		if (!matrix_result) {
			spdlog::error("Failed to read matrix '{}': {}",
			              config.matrix_path->string(), matrix_result.error());
			return EXIT_FAILURE;
		}
		inputs.matrix = convert_to_dense(matrix_result.value());
	}

	if (config.mode == Mode::QsvtInverse) {
		if (!config.has_scale_c) {
			spdlog::error("--scale-c is required for mode 'qsvt-inverse'");
			return EXIT_FAILURE;
		}
		auto parsed = config.qsp_input_path
				              ? parse_qsp_payload(*config.qsp_input_path)
				              : parse_default_qsp_payload();
		if (!parsed) {
			spdlog::error("{}", parsed.error());
			return EXIT_FAILURE;
		}
		if (!config.qsp_input_path) {
			spdlog::info(
					"Using built-in default polynomial '{}' (kappa={}, degree={}, scale={})",
					utils::reader::json::defaults::inverse_2507_15537_kappa2_degree15_id,
					utils::reader::json::defaults::inverse_2507_15537_kappa,
					utils::reader::json::defaults::inverse_2507_15537_degree,
					utils::reader::json::defaults::inverse_2507_15537_safety_scale);
		}
		inputs.gqsvt_angles = parsed->angles;
		inputs.lambda = parsed->lambda;
		inputs.postselection = to_library_postselection(config.postselection);
	}

	auto result = qsvt_tools::hadamard::run_overlap_test(inputs, options);
	if (!result) {
		spdlog::error("Hadamard test failed: {}",
		              qsvt_tools::hadamard::to_string(result.error()));
		return EXIT_FAILURE;
	}

	print_summary(*result);

	JsonReport report{
			.mode = std::string(mode_label(config.mode)),
			.p_zero = result->p_zero,
			.e_success = result->e_success,
			.signal_2p_minus_1 = result->signal_2p_minus_1,
			.overlap_estimate = result->overlap_estimate,
			.normalized_overlap = result->normalized_overlap,
			.w_norm = result->w_norm,
	};
	emit_json(report);

	if (config.output_json_path) {
		auto save = save_json(*config.output_json_path, report);
		if (!save) {
			spdlog::error("{}", save.error());
			return EXIT_FAILURE;
		}
	}

	return EXIT_SUCCESS;
}

}  // namespace qsvt::hadamard_driver
