#ifndef QSVT_C_API_H
#define QSVT_C_API_H

#include <stdbool.h>
#include <stddef.h>

#include <quest.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum qsvt_status {
	QSVT_STATUS_OK = 0,
	QSVT_STATUS_INVALID_ARGUMENT = 1,
	QSVT_STATUS_INTERNAL_ERROR = 2
} qsvt_status;

/**
 * Apply a QSVT sequence to a QuEST register.
 *
 * - `matrix` must point to a column-major, row x col array of `double`.
 * - `phases` must contain `num_phases` entries.
 * - The caller is responsible for managing the QuEST environment and `qureg`.
 */
qsvt_status qsvt_apply_qsvt(Qureg* qureg,
                            const double* matrix,
                            size_t rows,
                            size_t cols,
                            const double* phases,
                            size_t num_phases);

/**
 * Apply a GQSVT sequence to a QuEST register.
 *
 * - `matrix` must point to a column-major, row x col array of `double`.
 * - `phi` and `psi` must each contain `num_angles` entries.
 * - The caller manages the QuEST environment and `qureg`.
 */
qsvt_status qsvt_apply_gqsvt(Qureg* qureg,
                             const double* matrix,
                             size_t rows,
                             size_t cols,
                             const double* phi,
                             const double* psi,
                             size_t num_angles,
                             double lambda);

/**
 * Solve Ax = b using a QSVT-derived Chebyshev 1/x approximation.
 *
 * Approximates A^{-1} over σ ∈ [1/cond_number, 1] using Remez+NLFT phases. The
 * input matrix and vectors must be column-major arrays of `double`. `x_out`
 * must have space for at least `cols` elements; the caller owns its allocation
 * and lifetime.
 */
qsvt_status qsvt_solve_linear_qsvt(const double* matrix,
                                   size_t rows,
                                   size_t cols,
                                   const double* b,
                                   size_t b_len,
                                   double* x_out,
                                   size_t x_len,
                                   double cond_number,
                                   int degree,
                                   double epsilon);

/**
 * Solve Ax = b using a QSVT-derived pseudoinverse approximation (rectangular).
 *
 * Approximates σ^{-1} over σ ∈ [1/cond_number, 1] via Remez+NLFT. The input
 * matrix and vectors must be column-major arrays of `double`. `x_out` must
 * have space for at least `cols` elements; the caller owns its allocation.
 */
qsvt_status qsvt_solve_linear_gqsvt(const double* matrix,
                                    size_t rows,
                                    size_t cols,
                                    const double* b,
                                    size_t b_len,
                                    double* x_out,
                                    size_t x_len,
                                    double cond_number,
                                    int degree,
                                    double epsilon);

#ifdef __cplusplus
}
#endif

#endif  // QSVT_C_API_H
