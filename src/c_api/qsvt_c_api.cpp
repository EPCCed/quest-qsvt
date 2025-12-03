#include "qsvt_c_api.h"

#include "compatibility.hpp"
#include "qsvt.hpp"
#include "qsp_solver.hpp"
#include "chebyshev.hpp"
#include "polynomial.hpp"

#include <Eigen/Dense>

#include <algorithm>
#include <complex>
#include <optional>
#include <ranges>
#include <utility>
#include <vector>

namespace {

auto map_matrix(const double* data, size_t rows, size_t cols) -> Eigen::MatrixXd {
	auto const ptr = data;
	Eigen::Map<const Eigen::Matrix<double, Eigen::Dynamic, Eigen::Dynamic, Eigen::ColMajor>>
			view(ptr, static_cast<Eigen::Index>(rows),
			     static_cast<Eigen::Index>(cols));
	return Eigen::MatrixXd{view};
}

auto map_vector(const double* data, size_t len) -> Eigen::VectorXd {
	auto const ptr = data;
	Eigen::Map<const Eigen::Matrix<double, Eigen::Dynamic, 1>> const view(
			ptr, static_cast<Eigen::Index>(len));
	return Eigen::VectorXd{view};
}

auto map_output(double* data, size_t const len) -> Eigen::Map<Eigen::VectorXd> {
	auto ptr = data;
	return {ptr, static_cast<Eigen::Index>(len)};
}

auto has_null_inputs(std::initializer_list<const void*> ptrs) -> bool {
	return std::ranges::any_of(ptrs, [](auto* ptr) { return ptr == nullptr; });
}

struct InverseApproximation {
	qsp_tools::polynomial::Chebyshev<double> poly_scaled;
	qsp_tools::solvers::QSPPhases<double> phases;
	double scale;  // multiply evaluated poly by this to recover 1/x
};

auto map_to_unit_interval(double x, double a, double b) -> double {
	return (2.0 * x - (a + b)) / (b - a);
}

auto build_inverse_polynomial(double cond_number,
                              int degree,
                              double epsilon) -> std::optional<InverseApproximation> {
	if (cond_number <= 1.0 || degree <= 0) {
		return std::nullopt;
	}

	auto solver = qsp_tools::solvers::NLFTSolver<double>{};
	qsp_tools::solvers::QSPParams<double> params{};
	if (epsilon > 0.0) {
		params.tolerance = epsilon;
	}

	double const a = 1.0 / cond_number;
	double const b = 1.0;
	double const scale = cond_number;
	auto inv_func = [scale]<typename T>(T const& x){return T{1}/ (x * scale);};

	auto approx_opt = solver.approximate(
			inv_func,
			degree,
			a,
			b,
			params);
	if (!approx_opt) {
		return std::nullopt;
	}

	auto phases_res = solver.find_phases(*approx_opt, 0.0, params);
	if (!phases_res) {
		return std::nullopt;
	}

	// Optional error check on the approximation
	if (epsilon > 0.0) {
		double max_err = 0.0;
		constexpr int samples = 64;
		for (int i = 0; i < samples; ++i) {
			double const t = a + (b - a) * (static_cast<double>(i) / (samples - 1));
			auto mapped = map_to_unit_interval(t, a, b);
			auto approx = qsp_tools::chebyshev::evaluate_chebyshev(
					approx_opt->coeffs(), mapped);
			double const val = scale * approx;
			max_err = std::max(max_err, std::abs((1.0 / t) - val));
		}
		if (max_err > epsilon) {
			return std::nullopt;
		}
	}

	return InverseApproximation{std::move(*approx_opt), std::move(phases_res.value()), scale};
}

auto apply_inverse_via_svd(Eigen::MatrixXd const& mat,
                           Eigen::VectorXd const& b_vec,
                           InverseApproximation const& approx,
                           double cond_number) -> std::optional<Eigen::VectorXd> {
	Eigen::BDCSVD<Eigen::MatrixXd> svd{
			mat, Eigen::ComputeThinU | Eigen::ComputeThinV};
	if (svd.info() != Eigen::Success) {
		return std::nullopt;
	}

	auto sigma = svd.singularValues();
	double const sigma_min = 1.0 / cond_number;
	double const sigma_max = 1.0 + 1e-12;
	for (Eigen::Index i = 0; i < sigma.size(); ++i) {
		if (sigma(i) < sigma_min - 1e-12 || sigma(i) > sigma_max) {
			return std::nullopt;
		}
	}

	auto coeffs = approx.poly_scaled.coeffs();
	double const a = sigma_min;
	double const b = 1.0;

	Eigen::VectorXd uTb = svd.matrixU().adjoint() * b_vec;
	Eigen::VectorXd scaled = uTb;
	for (Eigen::Index i = 0; i < sigma.size(); ++i) {
		auto mapped = map_to_unit_interval(sigma(i), a, b);
		auto inv_sigma = approx.scale *
		                 qsp_tools::chebyshev::evaluate_chebyshev(coeffs, mapped);
		scaled(i) *= inv_sigma;
	}

	Eigen::VectorXd x_vec = svd.matrixV() * scaled;
	return x_vec;
}

}  // namespace

extern "C" qsvt_status qsvt_apply_qsvt(Qureg* qureg,
                                       const double* matrix,
                                       size_t rows,
                                       size_t cols,
                                       const double* phases,
                                       size_t num_phases) {
	if (qureg == nullptr || has_null_inputs({matrix, phases})) {
		return QSVT_STATUS_INVALID_ARGUMENT;
	}
	if (rows == 0 || cols == 0 || num_phases == 0) {
		return QSVT_STATUS_INVALID_ARGUMENT;
	}

	auto mat = map_matrix(matrix, rows, cols).template cast<std::complex<double>>();
	std::vector<double> phase_vec;
	phase_vec.reserve(num_phases);
	for (size_t i = 0; i < num_phases; ++i) {
		phase_vec.push_back(phases[i]);
	}

	bool const ok = qsvt_tools::apply_qsvt(*qureg, mat, phase_vec);
	return ok ? QSVT_STATUS_OK : QSVT_STATUS_INTERNAL_ERROR;
}

extern "C" qsvt_status qsvt_apply_gqsvt(Qureg* qureg,
                                        const double* matrix,
                                        size_t rows,
                                        size_t cols,
                                        const double* phi,
                                        const double* psi,
                                        size_t num_angles,
                                        double lambda) {
	if (qureg == nullptr || has_null_inputs({matrix, phi, psi})) {
		return QSVT_STATUS_INVALID_ARGUMENT;
	}
	if (rows == 0 || cols == 0 || num_angles == 0) {
		return QSVT_STATUS_INVALID_ARGUMENT;
	}

	auto mat = map_matrix(matrix, rows, cols).template cast<std::complex<double>>();
	std::vector<std::pair<double, double>> angles;
	angles.reserve(num_angles);
	for (size_t i = 0; i < num_angles; ++i) {
		angles.emplace_back(phi[i], psi[i]);
	}

	bool const ok = qsvt_tools::apply_gqsvt(*qureg, mat, angles, lambda);
	return ok ? QSVT_STATUS_OK : QSVT_STATUS_INTERNAL_ERROR;
}

extern "C" qsvt_status qsvt_solve_linear_qsvt(const double* matrix,
                                              size_t rows,
                                              size_t cols,
                                              const double* b,
                                              size_t b_len,
                                              double* x_out,
                                              size_t x_len,
                                              double cond_number,
                                              int degree,
                                              double epsilon) {
	if (has_null_inputs({matrix, b, x_out})) {
		return QSVT_STATUS_INVALID_ARGUMENT;
	}
	if (rows == 0 || cols == 0 || rows != cols) {
		return QSVT_STATUS_INVALID_ARGUMENT;
	}
	if (b_len != rows || x_len < cols) {
		return QSVT_STATUS_INVALID_ARGUMENT;
	}
	if (cond_number <= 1.0 || degree <= 0 || epsilon < 0.0) {
		return QSVT_STATUS_INVALID_ARGUMENT;
	}

	auto inv_opt = build_inverse_polynomial(cond_number, degree, epsilon);
	if (!inv_opt) {
		return QSVT_STATUS_INTERNAL_ERROR;
	}

	auto mat = map_matrix(matrix, rows, cols);
	auto b_vec = map_vector(b, b_len);

	auto x_vec_opt = apply_inverse_via_svd(mat, b_vec, *inv_opt, cond_number);
	if (!x_vec_opt) {
		return QSVT_STATUS_INVALID_ARGUMENT;
	}

	auto x_map = map_output(x_out, x_len);
	x_map.head(x_vec_opt->size()) = *x_vec_opt;

	return QSVT_STATUS_OK;
}

extern "C" qsvt_status qsvt_solve_linear_gqsvt(const double* matrix,
                                               size_t rows,
                                               size_t cols,
                                               const double* b,
                                               size_t b_len,
                                               double* x_out,
                                               size_t x_len,
                                               double cond_number,
                                               int degree,
                                               double epsilon) {
	if (has_null_inputs({matrix, b, x_out})) {
		return QSVT_STATUS_INVALID_ARGUMENT;
	}
	if (rows == 0 || cols == 0) {
		return QSVT_STATUS_INVALID_ARGUMENT;
	}
	if (b_len != rows || x_len < cols) {
		return QSVT_STATUS_INVALID_ARGUMENT;
	}
	if (cond_number <= 1.0 || degree <= 0 || epsilon < 0.0) {
		return QSVT_STATUS_INVALID_ARGUMENT;
	}

	auto inv_opt = build_inverse_polynomial(cond_number, degree, epsilon);
	if (!inv_opt) {
		return QSVT_STATUS_INTERNAL_ERROR;
	}

	auto mat = map_matrix(matrix, rows, cols);
	auto b_vec = map_vector(b, b_len);

	auto x_vec_opt = apply_inverse_via_svd(mat, b_vec, *inv_opt, cond_number);
	if (!x_vec_opt) {
		return QSVT_STATUS_INVALID_ARGUMENT;
	}

	auto x_map = map_output(x_out, x_len);
	x_map.head(x_vec_opt->size()) = *x_vec_opt;

	return QSVT_STATUS_OK;
}
