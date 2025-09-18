//
// Created by Erich Essmann on 26/08/2025.
//
#include "config/eigen.hpp"


#include <spdlog/spdlog.h>
#include <complex>
#include <Eigen/Eigen>

#include "formatter.hpp"
#include "polynomial.hpp"

int main() {
	using namespace qsp_tools;
	spdlog::info("Polynomial examples");
	auto poly_0 = polynomial::Laurent<std::complex<double>>(
			{
					{1.0},
					{1.0},
			},
			0);
	auto poly_1 = polynomial::Laurent<std::complex<double>>({{0.0, -1.0}}, -4);
	auto poly_2 = polynomial::Laurent<std::complex<double>>({{1.0, 2.0}}, 6);
	auto poly_3 = poly_1 + poly_2;
	auto poly_4 = poly_1 * poly_2;
	auto poly_5 = poly_3 * poly_1;
	auto poly_6 = poly_3 * poly_2;
	auto poly_7 = poly_3 * poly_0;

	fmt::println("p0: {}", poly_0);
	fmt::println("p1: {}", poly_1);
	fmt::println("p2: {}", poly_2);
	fmt::println("p3: {}", poly_3);
	fmt::println("p4: {}", poly_4.value());
	fmt::println("p5: {}", poly_5.value());
	fmt::println("p6: {}", poly_6.value());
	fmt::println("p7: {}", poly_7.value());

	fmt::println("\nMember functions\n");
	auto p7_val = poly_7.value();

	auto temp = p7_val.integral();
	fmt::println("p(x) -> integral: {}", temp);

	auto poly_8 = p7_val.schwarz_transform();
	auto test = p7_val.effective_order();
	fmt::println("p(x) -> effective order: {}", test);
	fmt::println("p(x) -> schwarz: {}", poly_8);

	auto poly_9 = p7_val.conjugate();
	fmt::println("p(x) -> conjugate: {}", poly_9);

	auto poly_10 = p7_val.sharp();
	fmt::println("p(x) -> sharp: {}", poly_10);

	fmt::println("\nConversions\n");
	fmt::println("h1: {}",
	             poly_1.convert_to<polynomial::Basis::Chebyshev>());
	fmt::println("h2: {}",
	             poly_2.convert_to<polynomial::Basis::Chebyshev>());

	fmt::println("\nMatrix\n");
	polynomial::Laguerre<std::complex<double>> poly_11(
			{-1.0, 2.0, -3.0, 4.0, -5.0, 6.0, -7.0, 8.0});
	auto mat_1 = polynomial::make_collegue_matrix(poly_11);
	fmt::println("p(x): {}", poly_11);
	fmt::println("M:\n{}", mat_1);
}