#include "config/eigen.hpp"

#include "qsvt_driver.hpp"
#include "io_manager.hpp"
#include "compatibility.hpp"
#include "default_qsp_polynomials.hpp"
#include "polynomial.hpp"
#include "qsp_solver.hpp"
#include "qsvt.hpp"

#include <quest.h>

#include <algorithm>
#include <array>
#include <bit>
#include <complex>
#include <cmath>
#include <cstdlib>
#include <expected>
#include <filesystem>
#include <numeric>
#include <ranges>
#include <span>
#include <string>
#include <system_error>
#include <variant>
#include <vector>

#include <boost/scope/unique_resource.hpp>
#include <Eigen/Sparse>
#include <glaze/glaze.hpp>
#include <fmt/format.h>
#include <spdlog/spdlog.h>

namespace qsvt::driver {
namespace {

using MatrixVariant = detail::MatrixVariant;

using json_basis = utils::reader::json::Basis;
using json_poly = utils::reader::json::Polynomial;
using json_qsp_angles = utils::reader::json::QSPPhaseAngles;
using json_gqsp_angles = utils::reader::json::GQSPPhaseAngles;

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
using PolyJacobi =
    qsp_poly::Polynomial<ComplexScalar, qsp_poly::Basis::Jacobi>;
using PolyLaurent =
    qsp_poly::Polynomial<ComplexScalar, qsp_poly::Basis::Laurent>;

using PolyVariant =
    std::variant<PolyMonomial, PolyChebyshev, PolyHermite, PolyLaguerre,
                 PolyJacobi, PolyLaurent>;

enum class PolynomialParity : std::uint8_t { Odd, Even, Mixed };

template <typename T>
constexpr bool always_false_v = false;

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

auto padded_dimension(Eigen::Index dim) -> Eigen::Index {
	return static_cast<Eigen::Index>(
			std::bit_ceil(static_cast<std::uint64_t>(std::max<Eigen::Index>(1, dim))));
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
			if (parameters.size() > 1) {
				spdlog::warn("Ignoring {} extra parameter(s) for Hermite basis",
				             parameters.size() - 1);
			}
			break;
		case Laguerre:
			if (!parameters.empty()) {
				params.laguerre_alpha = parameters[0];
			}
			if (parameters.size() > 1) {
				spdlog::warn("Ignoring {} extra parameter(s) for Laguerre basis",
				             parameters.size() - 1);
			}
			break;
		case Jacobi:
			if (parameters.size() < 2) {
				return std::unexpected(
						"Jacobi basis requires two parameters (alpha, beta)");
			}
			params.jacobi_alpha = parameters[0];
			params.jacobi_beta = parameters[1];
			if (parameters.size() > 2) {
				spdlog::warn("Ignoring {} extra parameter(s) for Jacobi basis",
				             parameters.size() - 2);
			}
			break;
		default:
			if (!parameters.empty()) {
				spdlog::warn("Ignoring {} unused parameter(s) for {} basis",
				             parameters.size(), basis_name(basis));
			}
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
			return PolyVariant{
			    PolyLaurent(coeffs, poly.minimum_order, params)};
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
	return "unrecognised error";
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
	// qsp_tools NLFT convention (arXiv:2503.03026):
	// - phases.theta: Z phases
	// - phases.psi:   X-rotation angles
	//
	// qsvt_tools::apply_gqsvt expects R(theta_x, phi_z), so map as:
	// theta_x <- phases.psi, phi_z <- phases.theta.
	return make_gqsvt_angles(phases.psi, phases.theta);
}

struct QuestEnvGuard {};

auto setup_quest_env() {
	initQuESTEnv();
	return boost::scope::make_unique_resource_checked(
		std::make_optional(QuestEnvGuard{}),
		std::nullopt,
		[](const std::optional<QuestEnvGuard>&){finalizeQuESTEnv();}
		);
}

struct QuregGuard {
	explicit QuregGuard(int num_qubits) : qureg{createQureg(num_qubits)} {}


	QuregGuard(QuregGuard const&) = delete;
	auto operator=(QuregGuard const&) -> QuregGuard& = delete;
	QuregGuard(QuregGuard&&) = delete;
	auto operator=(QuregGuard&&) -> QuregGuard& = delete;

	~QuregGuard() { destroyQureg(qureg); }

	// Allow implicit conversion to Qureg for easy usage
	operator Qureg&() { return qureg; }
	operator const Qureg&() const { return qureg; }
	Qureg& operator*() { return qureg; }
	const Qureg& operator*() const { return qureg; }
	Qureg* operator->() { return &qureg; }
	const Qureg* operator->() const { return &qureg; }

	Qureg qureg;
};

auto eigen_to_qcomp_vector(Eigen::VectorXcd const& vec) -> std::vector<qcomp> {
	std::vector<qcomp> result(static_cast<std::size_t>(vec.size()));
	std::ranges::copy(vec, result.begin());
	return result;
}

auto qcomp_vector_to_eigen(std::vector<qcomp> const& amps) -> Eigen::VectorXcd {
	Eigen::VectorXcd vec(static_cast<Eigen::Index>(amps.size()));
	for (Eigen::Index i = 0; i < vec.size(); ++i) {
		vec(i) = amps[static_cast<std::size_t>(i)];
	}
	return vec;
}

auto to_library_postselection(PostselectionMode mode)
		-> qsvt_tools::GQSVTPostselection {
	switch (mode) {
		case PostselectionMode::None:
			return qsvt_tools::GQSVTPostselection::None;
		case PostselectionMode::Odd:
			return qsvt_tools::GQSVTPostselection::Odd;
		case PostselectionMode::Even:
			return qsvt_tools::GQSVTPostselection::Even;
		case PostselectionMode::Auto:
			break;
	}
	return qsvt_tools::GQSVTPostselection::Odd;
}

template <typename Poly>
auto classify_parity_numeric(Poly const& poly) -> PolynomialParity {
	constexpr std::array<double, 4> sample_points{0.17, 0.33, 0.58, 0.91};
	constexpr double rel_tol = 1e-8;
	bool odd_like = true;
	bool even_like = true;

	for (double const x : sample_points) {
		auto const px = poly.evaluate(x);
		auto const pneg = poly.evaluate(-x);
		double const scale =
				1.0 + std::max(std::abs(px), std::abs(pneg));

		if (std::abs(px + pneg) > rel_tol * scale) {
			odd_like = false;
		}
		if (std::abs(px - pneg) > rel_tol * scale) {
			even_like = false;
		}
	}

	if (odd_like && !even_like) {
		return PolynomialParity::Odd;
	}
	if (even_like && !odd_like) {
		return PolynomialParity::Even;
	}
	return PolynomialParity::Mixed;
}

auto classify_polynomial_parity(PolyVariant const& poly) -> PolynomialParity {
	return std::visit(
			[](auto const& p) { return classify_parity_numeric(p); }, poly);
}

auto resolve_postselection_from_angles(
		PostselectionMode mode) -> qsvt_tools::GQSVTPostselection {
	if (mode == PostselectionMode::Auto) {
		return qsvt_tools::GQSVTPostselection::Odd;
	}
	return to_library_postselection(mode);
}

auto resolve_postselection_from_polynomial(PostselectionMode mode,
                                                PolyVariant const& poly)
		-> qsvt_tools::GQSVTPostselection {
	if (mode != PostselectionMode::Auto) {
		return to_library_postselection(mode);
	}

	switch (classify_polynomial_parity(poly)) {
		case PolynomialParity::Odd:
			return qsvt_tools::GQSVTPostselection::Odd;
		case PolynomialParity::Even:
			return qsvt_tools::GQSVTPostselection::Even;
		case PolynomialParity::Mixed:
			spdlog::warn("Polynomial has mixed parity; defaulting to no postselection");
			return qsvt_tools::GQSVTPostselection::None;
	}
	return qsvt_tools::GQSVTPostselection::None;
}

auto gqsvt_postselection_label(qsvt_tools::GQSVTPostselection mode)
		-> std::string_view {
	using enum qsvt_tools::GQSVTPostselection;
	switch (mode) {
		case None:
			return "none";
		case Odd:
			return "odd";
		case Even:
			return "even";
	}
	return "unknown";
}

}  // namespace

auto parse_init_state(std::string_view name)
		-> std::optional<InitialStatePreset> {
	using enum InitialStatePreset;
	if (name == "zero") {
		return Zero;
	}
	if (name == "plus") {
		return Plus;
	}
	if (name == "random") {
		return Random;
	}
	return std::nullopt;
}

auto init_state_label(InitialStatePreset preset) -> std::string_view {
	using enum InitialStatePreset;
	switch (preset) {
		case Zero:
			return "zero";
		case Plus:
			return "plus";
		case Random:
			return "random";
	}
	return "unknown";
}

auto parse_postselection(std::string_view name)
		-> std::optional<PostselectionMode> {
	using enum PostselectionMode;
	if (name == "auto") {
		return Auto;
	}
	if (name == "none") {
		return None;
	}
	if (name == "odd") {
		return Odd;
	}
	if (name == "even") {
		return Even;
	}
	return std::nullopt;
}

auto postselection_label(PostselectionMode mode) -> std::string_view {
	using enum PostselectionMode;
	switch (mode) {
		case Auto:
			return "auto";
		case None:
			return "none";
		case Odd:
			return "odd";
		case Even:
			return "even";
	}
	return "unknown";
}

namespace detail {

auto convert_to_dense(MatrixVariant const& variant) -> Eigen::MatrixXcd {
	Eigen::MatrixXcd dense{};
	bool assigned = false;

	std::visit(utils::reader::matrix_vistor{
	                  [&](Eigen::MatrixXf const& mat) {
		                  dense = mat.cast<std::complex<double>>();
		                  assigned = true;
	                  },
	                  [&](Eigen::MatrixXd const& mat) {
		                  dense = mat.cast<std::complex<double>>();
		                  assigned = true;
	                  },
	                  [&](Eigen::MatrixXcf const& mat) {
		                  dense = mat.cast<std::complex<double>>();
		                  assigned = true;
	                  },
	                  [&](Eigen::MatrixXcd const& mat) {
		                  dense = mat;
		                  assigned = true;
	                  },
	                  [&](Eigen::SparseMatrix<float> const& mat) {
		                  dense = mat.toDense().cast<std::complex<double>>();
		                  assigned = true;
	                  },
	                  [&](Eigen::SparseMatrix<double> const& mat) {
		                  dense = mat.toDense().cast<std::complex<double>>();
		                  assigned = true;
	                  },
	                  [&](Eigen::SparseMatrix<std::complex<float>> const& mat) {
		                  dense = mat.toDense().cast<std::complex<double>>();
		                  assigned = true;
	                  },
	                  [&](Eigen::SparseMatrix<std::complex<double>> const& mat) {
		                  dense = mat.toDense();
		                  assigned = true;
	                  }},
	           variant);

	if (!assigned) {
		throw std::logic_error("Unhandled matrix format variant");
	}
	return dense;
}

auto compute_required_qubits(Eigen::MatrixXcd const& matrix)
		-> std::expected<int, std::string> {
	auto const padded_rows = padded_dimension(matrix.rows());
	auto const padded_cols = padded_dimension(matrix.cols());

	auto const block_dimension =
			static_cast<std::uint64_t>(padded_rows + padded_cols);

	if (!std::has_single_bit(block_dimension)) {
		auto const message = fmt::format(
				"Block-encoding dimension {} (rows {}, cols {}) is not a power of "
				"two after padding; cannot construct GQSVT circuit.",
				block_dimension, padded_rows, padded_cols);
		return std::unexpected(message);
	}

	int const target_qubits = std::countr_zero(block_dimension);
	constexpr int ancilla_qubits = 2;
	return target_qubits + ancilla_qubits;
}

}  // namespace detail

auto run_simulation(CliConfig const& config) -> int {
	bool const state_file_selected = config.state_file.has_value();
	bool const preset_selected = config.preset_state.has_value();
	bool const state_output_requested = config.state_output.has_value();

	if (state_file_selected == preset_selected) {
		spdlog::error(
				"Configuration must provide exactly one of state-file or init-state");
		return EXIT_FAILURE;
	}

	if (!config.quiet) {
		qsvt_tools::version();
		spdlog::info("Loading matrix from {}", config.matrix_path.string());
	}

	auto const matrix_result =
			utils::reader::read_h5_matrix(config.matrix_path);
	if (!matrix_result) {
		spdlog::error("Matrix load failed");
		return EXIT_FAILURE;
	}

	Eigen::MatrixXcd const matrix = detail::convert_to_dense(matrix_result.value());
	spdlog::info("Loaded matrix of size {} x {}", matrix.rows(), matrix.cols());

	if (!config.quiet) {
		spdlog::info("Loading QSP input from {}", config.qsp_input_path.string());
	}

	auto const qsp_result =
			utils::reader::json::read_json_input(config.qsp_input_path);
	if (!qsp_result) {
		spdlog::error("Failed to parse QSP JSON: {}",
		              glz::format_error(qsp_result.error()));
		return EXIT_FAILURE;
	}

	auto const qubits_expected = detail::compute_required_qubits(matrix);
	if (!qubits_expected) {
		spdlog::error("{}", qubits_expected.error());
		return EXIT_FAILURE;
	}

	auto env_guard = setup_quest_env();
	QuregGuard qureg_guard{qubits_expected.value()};
	auto& qureg = qureg_guard.qureg;

	if (state_file_selected) {
		if (!config.quiet) {
			spdlog::info("Preparing register from state vector {}",
			             config.state_file->string());
		}
		auto state_result = utils::io::state_vector::read_state_vector(*config.state_file);
		if (!state_result) {
			spdlog::error("Failed to load state vector '{}': {}",
			              config.state_file->string(),
			              utils::io::state_vector::to_string(state_result.error()));
			return EXIT_FAILURE;
		}
		if (state_result->size() != static_cast<Eigen::Index>(qureg.numAmps)) {
			spdlog::error(
					"State vector '{}' has {} amplitudes but register requires {} "
					"for {} qubits",
					config.state_file->string(), state_result->size(), qureg.numAmps,
					qureg.numQubits);
			return EXIT_FAILURE;
		}
		double const squared_norm = state_result->squaredNorm();
		if (!std::isfinite(squared_norm) ||
		    std::abs(squared_norm - 1.0) > 1e-9) {
			spdlog::error(
					"State vector '{}' must be normalised (squared norm {:.6f})",
					config.state_file->string(), squared_norm);
			return EXIT_FAILURE;
		}
		auto amplitudes = eigen_to_qcomp_vector(*state_result);
		initArbitraryPureState(qureg, amplitudes.data());
	} else {
		auto const preset = config.preset_state.value();
		if (!config.quiet) {
			spdlog::info("Preparing register in '{}' preset state",
			             init_state_label(preset));
		}
		switch (preset) {
			case InitialStatePreset::Zero:
				initZeroState(qureg);
				break;
			case InitialStatePreset::Plus:
				initPlusState(qureg);
				break;
			case InitialStatePreset::Random:
				setSeedsToDefault();
				initRandomPureState(qureg);
				break;
		}
	}

	auto const apply_from_input = [&](auto const& input) -> bool {
		using InputT = std::decay_t<decltype(input)>;
		if constexpr (std::is_same_v<InputT, json_qsp_angles>) {
			if (input.angles.empty()) {
				spdlog::error("QSP phase list is empty");
				return false;
			}
			if (config.postselection != PostselectionMode::Auto &&
			    config.postselection != PostselectionMode::None) {
				spdlog::warn(
						"Postselection mode '{}' ignored for plain QSP phase input",
						postselection_label(config.postselection));
			}
			spdlog::info("Applying QSVT with {} phase angles", input.angles.size());
			return qsvt_tools::apply_qsvt(qureg, matrix, input.angles);
		} else if constexpr (std::is_same_v<InputT, json_gqsp_angles>) {
			if (!input.theta.empty() && !input.phi.empty() &&
			    input.theta != input.phi) {
				spdlog::error("GQSP payload contains both theta and legacy phi with "
				              "different values");
				return false;
			}

			bool const using_legacy_phi = input.theta.empty();
			auto const& theta_x = using_legacy_phi ? input.phi : input.theta;
			auto const& psi_z = input.psi;
			if (theta_x.size() != psi_z.size()) {
				spdlog::error(
						"GQSP phase arrays theta/phi (size {}) and psi (size {}) must "
						"be equal length",
						theta_x.size(), psi_z.size());
				return false;
			}
			if (theta_x.empty()) {
				spdlog::error("GQSP phase arrays must not be empty");
				return false;
			}
			if (using_legacy_phi) {
				spdlog::warn("GQSP JSON field 'phi' is deprecated; use 'theta' to "
				             "match qsp_tools conventions");
			}

			auto postselection =
					resolve_postselection_from_angles(
							config.postselection);
			auto angles = make_gqsvt_angles(theta_x, psi_z);
			spdlog::info(
					"Applying GQSVT with {} (theta_x, psi_z) angle pairs (λ = {:.6f}, "
					"postselection = {})",
					angles.size(), input.lambda,
					gqsvt_postselection_label(postselection));
			return qsvt_tools::apply_gqsvt(qureg, matrix, angles, input.lambda,
			                               postselection);
		} else if constexpr (std::is_same_v<InputT, json_poly>) {
			if (utils::reader::json::defaults::is_inverse_2507_15537_kappa2_degree15(
					    input)) {
				auto const fallback_gqsp =
						utils::reader::json::defaults::inverse_2507_15537_kappa2_degree15_gqsp();
				auto const& theta_x = fallback_gqsp.theta;
				auto const& psi_z = fallback_gqsp.psi;
				if (theta_x.size() != psi_z.size() || theta_x.empty()) {
					spdlog::error(
							"Built-in fallback GQSP phases are inconsistent (theta={}, psi={})",
							theta_x.size(), psi_z.size());
					return false;
				}

				auto postselection =
						resolve_postselection_from_angles(config.postselection);
				auto angles = make_gqsvt_angles(theta_x, psi_z);
				spdlog::info(
						"Using precomputed GQSP phases for built-in default polynomial "
						"(kappa=2, degree=15); applying GQSVT ({} angles, λ = {:.6f}, "
						"postselection = {})",
						angles.size(), fallback_gqsp.lambda,
						gqsvt_postselection_label(postselection));
				return qsvt_tools::apply_gqsvt(qureg, matrix, angles,
				                               fallback_gqsp.lambda, postselection);
			}

			auto poly_variant_expected = make_polynomial_variant(input);
			if (!poly_variant_expected) {
				spdlog::error("Polynomial input invalid: {}",
				              poly_variant_expected.error());
				return false;
			}
			auto has_negative_laurent_support = std::visit(
					[](auto const& poly_val) {
						auto laurent =
								poly_val.template convert_to<qsp_poly::Basis::Laurent>();
						return laurent && laurent->offset() < 0;
					},
					poly_variant_expected.value());
			if (has_negative_laurent_support) {
				spdlog::error(
						"Polynomial maps to Laurent coefficients with negative powers; "
						"the current NLFT solver only supports analytic (non-negative) "
						"Laurent support. Provide monomial/laurent payload with "
						"minimum_order >= 0 or precomputed theta/psi angles.");
				return false;
			}
			qsp_solvers::NLFTSolver<ComplexScalar> solver{};
			auto phases_expected = std::visit(
					[&solver](auto const& poly_val) {
						return solver.find_phases(poly_val);
					},
					poly_variant_expected.value());

			if (!phases_expected) {
				spdlog::error("QSP phase solver failed: {}",
				              qsp_error_to_string(phases_expected.error()));
				return false;
			}

			auto const& phases = phases_expected.value();
			if (phases.theta.size() != phases.psi.size()) {
				spdlog::error(
						"Computed GQSP phases have mismatched lengths (θ={}, ψ={})",
						phases.theta.size(), phases.psi.size());
				return false;
			}

			auto angles = solver_phases_to_gqsvt_angles(phases);

			auto postselection =
					resolve_postselection_from_polynomial(
							config.postselection, poly_variant_expected.value());

			spdlog::info(
					"Derived {} GQSP (theta_x, psi_z) angle pairs from polynomial; "
					"applying GQSVT (λ = {:.6f}, postselection = {})",
					angles.size(), phases.lambda,
					gqsvt_postselection_label(postselection));

			return qsvt_tools::apply_gqsvt(qureg, matrix, angles, phases.lambda,
			                               postselection);
		} else {
			static_assert(always_false_v<InputT>, "Unhandled QSP input type");
		}
	};

	bool const applied = std::visit(apply_from_input, qsp_result.value());
	if (!applied) {
		spdlog::error("Failed to apply QSVT/GQSVT transformation");
		return EXIT_FAILURE;
	}

	spdlog::info("QSVT/GQSVT transformation applied successfully");

	if (state_output_requested) {
		auto const& output_path = *config.state_output;
		if (!config.quiet) {
			spdlog::info("Writing final state to {}", output_path.string());
		}
		if (auto parent = output_path.parent_path(); !parent.empty()) {
			std::error_code ec;
			std::filesystem::create_directories(parent, ec);
			if (ec) {
				spdlog::error("Failed to create directories for '{}': {}",
				              parent.string(), ec.message());
				return EXIT_FAILURE;
			}
		}
		auto amps = getQuregAmps(qureg, 0, qureg.numAmps);
		auto final_state = qcomp_vector_to_eigen(amps);
		auto write_result =
				utils::io::state_vector::write_state_vector(output_path, final_state);
		if (!write_result) {
			spdlog::error("Failed to write state vector '{}': {}",
			              output_path.string(),
			              utils::io::state_vector::to_string(write_result.error()));
			return EXIT_FAILURE;
		}
	}

	if (config.verbose) {
		spdlog::info("Final quantum state amplitudes:");
		reportQureg(qureg);
	}

	return EXIT_SUCCESS;
}

}  // namespace qsvt::driver
