#if defined(__clang__)
#pragma clang diagnostic ignored "-Wc2y-extensions"
#endif

#include "encoding/block_encoding.hpp"
#include "encoding/projected_unitary_encoding.hpp"
#include "qsp_phase_convention.hpp"
#include "standard_qsvt.hpp"

#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <complex>
#include <cstddef>
#include <Eigen/Eigen>
#include <optional>
#include <stdexcept>
#include <utility>
#include <vector>

namespace {

using qsvt_tools::circuit::Circuit;
using qsvt_tools::circuit::CircuitStorageStats;

auto scalar_block_encoding(double value)
		-> qsvt_tools::block_encoding::BlockEncoding<Eigen::MatrixXcd> {
	auto const complement = std::sqrt(1.0 - value * value);
	qsvt_tools::block_encoding::BlockEncoding<Eigen::MatrixXcd> encoding;
	encoding.U = (Eigen::Matrix2cd{} << value, complement, complement, -value)
	                     .finished();
	encoding.PiL =
			(Eigen::Matrix<std::complex<double>, 2, 1>{} << 1.0, 0.0).finished();
	encoding.PiR = encoding.PiL;
	encoding.alpha = 1.0;
	return encoding;
}

auto scalar_projected_encoding(double value)
		-> qsvt_tools::encoding::ProjectedUnitaryEncodingCircuit {
	auto encoding = qsvt_tools::encoding::from_block_encoding(
			scalar_block_encoding(value));
	if (!encoding) {
		throw std::runtime_error("failed to build scalar projected encoding");
	}
	return std::move(*encoding);
}

auto standard_circuit(std::size_t degree) -> Circuit {
	auto const phase_values = std::vector<double>(degree + 1U, 0.0);
	auto phases = qsp_tools::solvers::make_pyqsp_wx_symmetric_phases<double>(
			phase_values);
	if (!phases) {
		throw std::runtime_error("failed to build tagged phase fixture");
	}
	auto circuit = qsvt_tools::create_qsvt_circuit(
			scalar_projected_encoding(0.5), *phases);
	if (!circuit) {
		throw std::runtime_error("failed to build standard QSVT fixture");
	}
	return std::move(*circuit);
}

void check_dense_stats(CircuitStorageStats const& actual,
	                     CircuitStorageStats const& expected) {
	CHECK(actual.unique_dense_payload_count ==
	      expected.unique_dense_payload_count);
	CHECK(actual.unique_dense_payload_bytes ==
	      expected.unique_dense_payload_bytes);
}

}  // namespace

TEST_CASE("legacy contract wrappers preserve unique dense payload storage",
	          "[legacy-contract][memory]") {
	auto const circuit = standard_circuit(16);
	auto const baseline = circuit.storage_stats();
	REQUIRE(baseline.unique_dense_payload_count == 2U);
	REQUIRE(baseline.unique_dense_payload_bytes ==
	        8U * sizeof(std::complex<double>));

	Circuit const copied = circuit;
	check_dense_stats(copied.storage_stats(), baseline);
	check_dense_stats(circuit.adjoint().storage_stats(), baseline);
	check_dense_stats(circuit.shifted(3).storage_stats(), baseline);

	auto controlled = circuit.controlled({2}, {0});
	REQUIRE(controlled);
	check_dense_stats(controlled->storage_stats(), baseline);
}

TEST_CASE("legacy contract QSVT dense payload bytes are degree independent",
	          "[legacy-contract][memory]") {
	std::optional<std::size_t> baseline_bytes;
	for (auto const degree : std::array<std::size_t, 4>{1, 16, 64, 128}) {
		auto const stats = standard_circuit(degree).storage_stats();
		CAPTURE(degree);
		CHECK(stats.unique_dense_payload_count == 2U);
		CHECK(stats.unique_dense_payload_bytes ==
		      8U * sizeof(std::complex<double>));
		if (baseline_bytes) {
			CHECK(stats.unique_dense_payload_bytes == *baseline_bytes);
		} else {
			baseline_bytes = stats.unique_dense_payload_bytes;
		}
	}
}
