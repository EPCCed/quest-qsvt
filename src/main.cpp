//
// Created by Erich Essmann on 07/02/2025.
//

#include "config/eigen.hpp"
#include "compatibility.hpp"
#include "json_reader.hpp"
#include "loader_common.hpp"
#include "matrix_loader.hpp"
#include "polynomial.hpp"
#include "qsp_solver.hpp"
#include "qsvt.hpp"

#include <CLI/CLI.hpp>
#include <quest.h>

#include <Eigen/Eigen>
#include <Eigen/Sparse>
#include <bit>
#include <algorithm>
#include <cstdlib>
#include <cmath>
#include <expected>
#include <filesystem>
#include <glaze/glaze.hpp>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <variant>
#include <vector>

#include <fmt/format.h>
#include <fmt/std.h>
#include <spdlog/spdlog.h>

namespace {

using MatrixVariant = utils::reader::MatrixFormat;
using utils::reader::matrix_vistor;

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

auto convert_to_dense(MatrixVariant const& variant) -> Eigen::MatrixXcd {
	Eigen::MatrixXcd dense{};
	bool assigned = false;

	std::visit(matrix_vistor{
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

auto padded_dimension(Eigen::Index dim) -> Eigen::Index {
	return static_cast<Eigen::Index>(
			std::bit_ceil(static_cast<std::uint64_t>(std::max<Eigen::Index>(1, dim))));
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

	auto const target_qubits =
			static_cast<int>(std::countr_zero(block_dimension));
	constexpr int ancilla_qubits = 2;  // GQSP and Hermitianisation ancillae
	return target_qubits + ancilla_qubits;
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

struct QuestEnvGuard {
	QuestEnvGuard() { initQuESTEnv(); }
	QuestEnvGuard(QuestEnvGuard const&) = delete;
	auto operator=(QuestEnvGuard const&) -> QuestEnvGuard& = delete;
	QuestEnvGuard(QuestEnvGuard&&) = delete;
	auto operator=(QuestEnvGuard&&) -> QuestEnvGuard& = delete;
	~QuestEnvGuard() { finalizeQuESTEnv(); }
};

struct QuregGuard {
	explicit QuregGuard(int num_qubits) : qureg{createQureg(num_qubits)} {}
	QuregGuard(QuregGuard const&) = delete;
	auto operator=(QuregGuard const&) -> QuregGuard& = delete;
	QuregGuard(QuregGuard&&) = delete;
	auto operator=(QuregGuard&&) -> QuregGuard& = delete;
	~QuregGuard() { destroyQureg(qureg); }

	Qureg qureg;
};

}  // namespace

/**
 * @brief Application entry point.
 */
auto main(int argc, char* argv[]) -> int {
	CLI::App app{"Quantum Singular Value Transformation (QSVT) Application"};
	app.set_version_flag("--version", "1.0.0");

	std::string matrix_path;
	std::string qsp_path;
	bool verbose = false;
	bool quiet = false;

	app.add_option("-m,--matrix", matrix_path,
	               "Input matrix file (.h5 supported by the loader)")
	    ->required()
	    ->check(CLI::ExistingFile);
	app.add_option("--qsp,--angles", qsp_path,
	               "JSON input describing QSP/GQSP angles or a polynomial")
	    ->required()
	    ->check(CLI::ExistingFile);
	app.add_flag("-v,--verbose", verbose, "Enable verbose logging");
	app.add_flag("-q,--quiet", quiet, "Suppress informational logging");

	try {
		app.parse(argc, argv);
	} catch (CLI::ParseError const& e) {
		return app.exit(e);
	}

	if (quiet) {
		spdlog::set_level(spdlog::level::err);
	} else if (verbose) {
		spdlog::set_level(spdlog::level::debug);
	} else {
		spdlog::set_level(spdlog::level::info);
	}

	if (!quiet) {
		qsvt_tools::version();
		spdlog::info("Loading matrix from {}", matrix_path);
	}

	auto const matrix_result =
			utils::reader::read_h5_matrix(std::filesystem::path{matrix_path});
	if (!matrix_result) {
		spdlog::error("Matrix load failed");
		return EXIT_FAILURE;
	}

	Eigen::MatrixXcd const matrix = convert_to_dense(matrix_result.value());
	spdlog::info("Loaded matrix of size {} x {}", matrix.rows(), matrix.cols());

	if (!quiet) {
		spdlog::info("Loading QSP input from {}", qsp_path);
	}

	auto const qsp_result =
			utils::reader::json::read_json_input(std::filesystem::path{qsp_path});
	if (!qsp_result) {
		spdlog::error("Failed to parse QSP JSON: {}", glz::format_error(qsp_result.error()));
		return EXIT_FAILURE;
	}

	auto const qubits_expected = compute_required_qubits(matrix);
	if (!qubits_expected) {
		spdlog::error("{}", qubits_expected.error());
		return EXIT_FAILURE;
	}

	QuestEnvGuard env_guard{};
	QuregGuard qureg_guard{qubits_expected.value()};
	auto& qureg = qureg_guard.qureg;
	initZeroState(qureg);

	auto const apply_from_input = [&](auto const& input) -> bool {
		using InputT = std::decay_t<decltype(input)>;
		if constexpr (std::is_same_v<InputT, json_qsp_angles>) {
			if (input.angles.empty()) {
				spdlog::error("QSP phase list is empty");
				return false;
			}
			spdlog::info("Applying QSVT with {} phase angles", input.angles.size());
			return qsvt_tools::apply_qsvt(qureg, matrix, input.angles);
		} else if constexpr (std::is_same_v<InputT, json_gqsp_angles>) {
			if (input.phi.size() != input.psi.size()) {
				spdlog::error("GQSP phase arrays phi (size {}) and psi (size {}) "
				              "must be equal length",
				              input.phi.size(), input.psi.size());
				return false;
			}
			if (input.phi.empty()) {
				spdlog::error("GQSP phase arrays must not be empty");
				return false;
			}
			std::vector<std::pair<double, double>> angles;
			angles.reserve(input.phi.size());
			for (std::size_t i = 0; i < input.phi.size(); ++i) {
				angles.emplace_back(input.phi[i], input.psi[i]);
			}
			spdlog::info("Applying GQSVT with {} angle pairs (λ = {:.6f})",
			             angles.size(), input.lambda);
			return qsvt_tools::apply_gqsvt(qureg, matrix, angles, input.lambda);
		} else if constexpr (std::is_same_v<InputT, json_poly>) {
			auto poly_variant_expected = make_polynomial_variant(input);
			if (!poly_variant_expected) {
				spdlog::error("Polynomial input invalid: {}",
				              poly_variant_expected.error());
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

			std::vector<std::pair<double, double>> angles;
			angles.reserve(phases.theta.size());
			for (std::size_t i = 0; i < phases.theta.size(); ++i) {
				angles.emplace_back(phases.theta[i], phases.psi[i]);
			}

			spdlog::info(
					"Derived {} GQSP angle pairs from polynomial; applying GQSVT "
					"(λ = {:.6f})",
					angles.size(), phases.lambda);

			return qsvt_tools::apply_gqsvt(qureg, matrix, angles, phases.lambda);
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

	if (verbose) {
		spdlog::info("Final quantum state amplitudes:");
		reportQureg(qureg);
	}

	return EXIT_SUCCESS;
}
