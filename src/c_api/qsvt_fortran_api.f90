module qsvt_fortran_api
  use, intrinsic :: iso_c_binding, only : c_double, c_int, c_ptr, c_size_t
  implicit none
  private

  integer(c_int), parameter, public :: QSVT_STATUS_OK = 0_c_int
  integer(c_int), parameter, public :: QSVT_STATUS_INVALID_ARGUMENT = 1_c_int
  integer(c_int), parameter, public :: QSVT_STATUS_INTERNAL_ERROR = 2_c_int

  public :: qsvt_apply_qsvt
  public :: qsvt_apply_gqsvt
  public :: qsvt_solve_linear_qsvt
  public :: qsvt_solve_linear_gqsvt

  interface
     function qsvt_apply_qsvt_c(qureg, matrix, rows, cols, phases, num_phases) &
        bind(C, name="qsvt_apply_qsvt") result(status)
       import :: c_ptr, c_double, c_size_t, c_int
       type(c_ptr), value :: qureg
       real(c_double), intent(in) :: matrix(*)
       integer(c_size_t), value :: rows
       integer(c_size_t), value :: cols
       real(c_double), intent(in) :: phases(*)
       integer(c_size_t), value :: num_phases
       integer(c_int) :: status
     end function qsvt_apply_qsvt_c

     function qsvt_apply_gqsvt_c(qureg, matrix, rows, cols, phi, psi, &
        num_angles, lambda) bind(C, name="qsvt_apply_gqsvt") result(status)
       import :: c_ptr, c_double, c_size_t, c_int
       type(c_ptr), value :: qureg
       real(c_double), intent(in) :: matrix(*)
       integer(c_size_t), value :: rows
       integer(c_size_t), value :: cols
       real(c_double), intent(in) :: phi(*)
       real(c_double), intent(in) :: psi(*)
       integer(c_size_t), value :: num_angles
       real(c_double), value :: lambda
       integer(c_int) :: status
     end function qsvt_apply_gqsvt_c

     function qsvt_solve_linear_qsvt_c(matrix, rows, cols, b, b_len, x_out, &
        x_len, cond_number, degree, epsilon) &
        bind(C, name="qsvt_solve_linear_qsvt") result(status)
       import :: c_double, c_int, c_size_t
       real(c_double), intent(in) :: matrix(*)
       integer(c_size_t), value :: rows
       integer(c_size_t), value :: cols
       real(c_double), intent(in) :: b(*)
       integer(c_size_t), value :: b_len
       real(c_double), intent(out) :: x_out(*)
       integer(c_size_t), value :: x_len
       real(c_double), value :: cond_number
       integer(c_int), value :: degree
       real(c_double), value :: epsilon
       integer(c_int) :: status
     end function qsvt_solve_linear_qsvt_c

     function qsvt_solve_linear_gqsvt_c(matrix, rows, cols, b, b_len, x_out, &
        x_len, cond_number, degree, epsilon) &
        bind(C, name="qsvt_solve_linear_gqsvt") result(status)
       import :: c_double, c_int, c_size_t
       real(c_double), intent(in) :: matrix(*)
       integer(c_size_t), value :: rows
       integer(c_size_t), value :: cols
       real(c_double), intent(in) :: b(*)
       integer(c_size_t), value :: b_len
       real(c_double), intent(out) :: x_out(*)
       integer(c_size_t), value :: x_len
       real(c_double), value :: cond_number
       integer(c_int), value :: degree
       real(c_double), value :: epsilon
       integer(c_int) :: status
     end function qsvt_solve_linear_gqsvt_c
  end interface

contains

  function qsvt_apply_qsvt(qureg, matrix, phases) result(status)
    type(c_ptr), value :: qureg
    real(c_double), intent(in), contiguous :: matrix(:, :)
    real(c_double), intent(in), contiguous :: phases(:)
    integer(c_int) :: status

    status = qsvt_apply_qsvt_c(qureg, matrix, size(matrix, 1, kind=c_size_t), &
       size(matrix, 2, kind=c_size_t), phases, size(phases, kind=c_size_t))
  end function qsvt_apply_qsvt

  function qsvt_apply_gqsvt(qureg, matrix, phi, psi, lambda) result(status)
    type(c_ptr), value :: qureg
    real(c_double), intent(in), contiguous :: matrix(:, :)
    real(c_double), intent(in), contiguous :: phi(:)
    real(c_double), intent(in), contiguous :: psi(:)
    real(c_double), intent(in) :: lambda
    integer(c_int) :: status
    integer(c_size_t) :: num_angles

    if(size(phi) /= size(psi)) then
      status = QSVT_STATUS_INVALID_ARGUMENT
      return
    end if

    num_angles = size(phi, kind=c_size_t)
    status = qsvt_apply_gqsvt_c(qureg, matrix, &
       size(matrix, 1, kind=c_size_t), size(matrix, 2, kind=c_size_t), &
       phi, psi, num_angles, lambda)
  end function qsvt_apply_gqsvt

  function qsvt_solve_linear_qsvt(matrix, b, x_out, cond_number, degree, epsilon) &
     result(status)
    real(c_double), intent(in), contiguous :: matrix(:, :)
    real(c_double), intent(in), contiguous :: b(:)
    real(c_double), intent(out), contiguous :: x_out(:)
    real(c_double), intent(in) :: cond_number
    integer(c_int), intent(in) :: degree
    real(c_double), intent(in) :: epsilon
    integer(c_int) :: status

    status = qsvt_solve_linear_qsvt_c(matrix, size(matrix, 1, kind=c_size_t), &
       size(matrix, 2, kind=c_size_t), b, size(b, kind=c_size_t), x_out, &
       size(x_out, kind=c_size_t), cond_number, degree, epsilon)
  end function qsvt_solve_linear_qsvt

  function qsvt_solve_linear_gqsvt(matrix, b, x_out, cond_number, degree, epsilon) &
     result(status)
    real(c_double), intent(in), contiguous :: matrix(:, :)
    real(c_double), intent(in), contiguous :: b(:)
    real(c_double), intent(out), contiguous :: x_out(:)
    real(c_double), intent(in) :: cond_number
    integer(c_int), intent(in) :: degree
    real(c_double), intent(in) :: epsilon
    integer(c_int) :: status

    status = qsvt_solve_linear_gqsvt_c(matrix, size(matrix, 1, kind=c_size_t), &
       size(matrix, 2, kind=c_size_t), b, size(b, kind=c_size_t), x_out, &
       size(x_out, kind=c_size_t), cond_number, degree, epsilon)
  end function qsvt_solve_linear_gqsvt

end module qsvt_fortran_api
