//
// Created by Erich Essmann on 24/03/2025.
//
#include "config/eigen.hpp"

#include <complex>
#include <Eigen/Eigen>
#include <unsupported/Eigen/FFT>

#include <format>
#include <print>
#include "formatter.hpp"

int main() {
	using vector_t = Eigen::Vector<std::complex<long double>, Eigen::Dynamic>;
	constexpr std::complex<long double> im{0, 1};
	vector_t vec(5);
	vec << 1.0l + 1.0l * im, 2.0l + 2.0l * im, 3.0l + 3.0l * im, 4.0l + 4.0l * im,
			5.0l + 5.0l * im;

	Eigen::FFT<long double> fft;
	vector_t ivec = fft.fwd(vec);

	vector_t rvec = fft.inv(ivec);

	std::println("double -> {}bytes,\tlong double -> {}bytes", sizeof(double),
	             sizeof(long double));
	std::println("vec:\t{}", vec.transpose());
	std::println("ivec:\t{}", ivec.transpose());
	std::println("ovec:\t{}", rvec.transpose());
}