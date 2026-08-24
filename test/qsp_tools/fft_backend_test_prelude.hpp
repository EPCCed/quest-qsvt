#pragma once

namespace Eigen {
template <typename Scalar>
struct default_fft_impl;

namespace internal {
template <typename Scalar>
struct fftw_impl;

template <typename Scalar>
struct pocketfft_impl;
}  // namespace internal
}  // namespace Eigen

// The dedicated header-order target removes qsvt_config's command-line
// selector after acquiring its public include graph. The included project
// header must then establish the configured selector before Eigen FFT itself.
#if defined(QUEST_QSVT_FFT_HEADER_ORDER_PROBE)
#undef EIGEN_FFTW_DEFAULT
#undef EIGEN_POCKETFFT_DEFAULT
#endif
