#include <unsupported/Eigen/FFT>

#include <dct.hpp>
#include <qsp_utils.hpp>

#include <algorithm>
#include <cmath>
#include <complex>
#include <concepts>
#include <cstddef>
#include <limits>
#include <numbers>
#include <vector>

#if defined(QUEST_QSVT_CONSUMER_EXPECT_POCKETFFT)
#if !defined(EIGEN_POCKETFFT_DEFAULT) || defined(EIGEN_FFTW_DEFAULT)
#error "installed PocketFFT selector disagrees with the package contract"
#endif
#elif defined(QUEST_QSVT_CONSUMER_EXPECT_FFTW)
#if !defined(EIGEN_FFTW_DEFAULT) || defined(EIGEN_POCKETFFT_DEFAULT)
#error "installed FFTW selector disagrees with the package contract"
#endif
#else
#error "installed package did not provide an expected FFT backend"
#endif

namespace {

#if defined(QUEST_QSVT_CONSUMER_EXPECT_POCKETFFT)
template <std::floating_point Real>
inline constexpr bool selected_backend =
		std::derived_from<Eigen::default_fft_impl<Real>,
                      Eigen::internal::pocketfft_impl<Real>>;
#else
template <std::floating_point Real>
inline constexpr bool selected_backend =
		std::derived_from<Eigen::default_fft_impl<Real>,
                      Eigen::internal::fftw_impl<Real>>;
#endif

static_assert(selected_backend<float>);
static_assert(selected_backend<double>);
static_assert(selected_backend<long double>);

template <std::floating_point Real>
[[nodiscard]] auto direct_dft(std::vector<std::complex<Real>> const& input)
		-> std::vector<std::complex<Real>> {
	using Complex = std::complex<Real>;
	auto const size = input.size();
	auto result = std::vector<Complex>(size);
	for (std::size_t frequency = 0; frequency < size; ++frequency) {
		auto sum = Complex{};
		for (std::size_t sample = 0; sample < size; ++sample) {
			auto const angle = -Real{2} * std::numbers::pi_v<Real> *
			                   static_cast<Real>(frequency * sample) /
			                   static_cast<Real>(size);
			sum += input[sample] * std::polar(Real{1}, angle);
		}
		result[frequency] = sum;
	}
	return result;
}

template <std::floating_point Real>
[[nodiscard]] auto close(std::complex<Real> actual,
                         std::complex<Real> expected,
                         Real scale) -> bool {
	auto const tolerance = Real{512} * std::numeric_limits<Real>::epsilon() *
	                       std::max(Real{1}, scale);
	return std::isfinite(actual.real()) && std::isfinite(actual.imag()) &&
	       std::abs(actual - expected) <= tolerance;
}

template <std::floating_point Real>
[[nodiscard]] auto verify_fft() -> bool {
	using Complex = std::complex<Real>;
	auto const input = std::vector<Complex>{
			{Real{1}, Real{0}},          {Real{0.25}, Real{-0.5}},
			{Real{-0.75}, Real{0.125}},  {Real{0.5}, Real{0.75}},
			{Real{-0.125}, Real{-0.25}},
	};
	auto const expected = direct_dft(input);

	auto transform = Eigen::FFT<Real>{};
	auto spectrum = std::vector<Complex>{};
	transform.fwd(spectrum, input);
	if (spectrum.size() != expected.size()) {
		return false;
	}
	for (std::size_t index = 0; index < spectrum.size(); ++index) {
		if (!close(spectrum[index], expected[index], std::abs(expected[index]))) {
			return false;
		}
	}

	auto recovered = std::vector<Complex>{};
	transform.inv(recovered, spectrum);
	if (recovered.size() != input.size()) {
		return false;
	}
	for (std::size_t index = 0; index < recovered.size(); ++index) {
		if (!close(recovered[index], input[index], std::abs(input[index]))) {
			return false;
		}
	}
	return true;
}

template <std::floating_point Real>
[[nodiscard]] auto verify_project_dct_roundtrip() -> bool {
	auto input = Eigen::VectorX<Real>(4);
	input << Real{0x1p-1}, Real{-0x1.8p-1}, Real{0x1p+0}, Real{-0x1p-3};
	auto const transformed = utils::transform::dct2(input);
	auto const recovered = utils::transform::dct3(transformed);
	if (recovered.size() != input.size() || !recovered.allFinite()) {
		return false;
	}
	auto const tolerance = Real{4096} * std::numeric_limits<Real>::epsilon();
	return (recovered - input).cwiseAbs().maxCoeff() <= tolerance;
}

}  // namespace

auto verify_installed_interpolation() -> bool;
auto verify_installed_domain_map() -> bool;
auto verify_barycentric() -> bool;

auto main() -> int {
	return verify_installed_domain_map() && verify_installed_interpolation() &&
	               verify_barycentric() &&
	               verify_fft<float>() && verify_fft<double>() &&
	               verify_fft<long double>() &&
	               verify_project_dct_roundtrip<float>() &&
	               verify_project_dct_roundtrip<double>() &&
	               verify_project_dct_roundtrip<long double>()
	           ? 0
	           : 1;
}
