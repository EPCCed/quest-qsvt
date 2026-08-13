#include "pauli_decomposer.hpp"

#include <atomic>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <new>

#include <omp.h>
#include <Eigen/Dense>

#ifndef _OPENMP
#error "quest_qsvt::transforms must propagate OpenMP to public-header consumers"
#endif

namespace {
std::atomic<bool> track_parallel_allocations{false};
std::atomic<std::size_t> parallel_allocations{0U};

void record_parallel_allocation() noexcept {
	if (track_parallel_allocations.load(std::memory_order_relaxed) &&
	    omp_get_level() != 0) {
		parallel_allocations.fetch_add(1U, std::memory_order_relaxed);
	}
}
}  // namespace

void* operator new(std::size_t size) {
	record_parallel_allocation();
	if (void* storage = std::malloc(size == 0U ? 1U : size)) {
		return storage;
	}
	throw std::bad_alloc{};
}

void* operator new[](std::size_t size) {
	return ::operator new(size);
}

void operator delete(void* storage) noexcept {
	std::free(storage);
}

void operator delete(void* storage, std::size_t) noexcept {
	std::free(storage);
}

void operator delete[](void* storage) noexcept {
	std::free(storage);
}

void operator delete[](void* storage, std::size_t) noexcept {
	std::free(storage);
}

int main() {
	omp_set_dynamic(0);
	omp_set_num_threads(2);

	Eigen::Matrix4cd const matrix = Eigen::Matrix4cd::Identity();
	track_parallel_allocations.store(true, std::memory_order_relaxed);
	auto const coeffs = qsvt_tools::pauli::pauli_coefficients(matrix, 2U);
	track_parallel_allocations.store(false, std::memory_order_relaxed);

	if (parallel_allocations.load(std::memory_order_relaxed) != 0U) {
		std::fprintf(stderr,
		             "pauli_coefficients allocated %zu time(s) inside its OpenMP "
		             "region\n",
		             parallel_allocations.load(std::memory_order_relaxed));
		return 1;
	}

	if (coeffs.size() != 16 ||
	    std::abs(coeffs(0) - std::complex<double>{1.0}) > 1e-12) {
		std::fputs("pauli_coefficients returned an invalid identity coefficient\n",
		           stderr);
		return 2;
	}
	for (Eigen::Index index = 1; index < coeffs.size(); ++index) {
		if (std::abs(coeffs(index)) > 1e-12) {
			std::fputs("pauli_coefficients returned an invalid identity tail\n",
			           stderr);
			return 3;
		}
	}

	return 0;
}
