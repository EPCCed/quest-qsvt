#pragma once

#include <concepts>

#if (defined(EIGEN_FFTW_DEFAULT) && defined(EIGEN_POCKETFFT_DEFAULT)) || \
		defined(EIGEN_MKL_DEFAULT) || defined(EIGEN_DUCCFFT_DEFAULT)
#error "FFT backend route tests require exactly one supported Eigen backend"
#elif !defined(EIGEN_FFTW_DEFAULT) && !defined(EIGEN_POCKETFFT_DEFAULT)
#error "FFT backend route tests require the qsvt_config backend definition"
#endif

namespace test::support::fft_backend {

#if defined(EIGEN_FFTW_DEFAULT)
template <typename Real>
using selected_implementation = Eigen::internal::fftw_impl<Real>;
#else
template <typename Real>
using selected_implementation = Eigen::internal::pocketfft_impl<Real>;
#endif

template <typename Real>
concept selected_by_eigen = std::derived_from<Eigen::default_fft_impl<Real>,
                                              selected_implementation<Real>>;

template <typename... Reals>
inline constexpr bool selected_for_all_v = (selected_by_eigen<Reals> && ...);

}  // namespace test::support::fft_backend
