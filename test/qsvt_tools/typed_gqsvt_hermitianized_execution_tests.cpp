#include "support/gqsvt_direct_reference.hpp"
#include "support/gqsvt_hermitianized_reference.hpp"

#include <backend/quest_executor.hpp>
#include <circuit/expression.hpp>
#include <circuit/freeze.hpp>
#include <gates/gates.hpp>
#include <qsvt.hpp>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <Eigen/Core>
#include <Eigen/Eigenvalues>
#include <filesystem>
#include <fstream>
#include <memory>
#include <ranges>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

#ifndef QSVT_TEST_GQSVT_HERMITIANIZED_LEGACY_REFERENCE_PATH
#error "Hermitianized legacy reference path is required"
#endif

namespace direct = test::gqsvt_direct_reference;
namespace reference = test::gqsvt_hermitianized_reference;
using qsp_tools::solvers::GQSPControlSequence;
using qsvt_tools::GQSVTControls;
using qsvt_tools::GQSVTPostselection;
using qsvt_tools::GQSVTStrategy;
using qsvt_tools::GQSVTTransform;
using qsvt_tools::backend::quest::QuESTExecutor;
using qsvt_tools::block_encoding::BlockEncoding;

class ScopedQureg final {
 public:
	explicit ScopedQureg(int qubits) : value_{createQureg(qubits)} {}
	~ScopedQureg() { destroyQureg(value_); }
	ScopedQureg(ScopedQureg const&) = delete;
	auto operator=(ScopedQureg const&) -> ScopedQureg& = delete;
	[[nodiscard]] auto get() noexcept -> Qureg& { return value_; }

 private:
	Qureg value_;
};

auto sqrt_positive(Eigen::MatrixXcd const& matrix) -> Eigen::MatrixXcd {
	Eigen::SelfAdjointEigenSolver<Eigen::MatrixXcd> solver(matrix);
	REQUIRE(solver.info() == Eigen::Success);
	auto roots = solver.eigenvalues().unaryExpr(
			[](double value) { return std::sqrt(std::max(0.0, value)); });
	return (solver.eigenvectors() * roots.asDiagonal() *
	        solver.eigenvectors().adjoint())
	    .eval();
}

auto block_encoding(Eigen::MatrixXcd normalized,
                    double alpha = 1.0,
                    Eigen::MatrixXcd basis = Eigen::MatrixXcd{})
		-> BlockEncoding<Eigen::MatrixXcd> {
	auto const left_dimension = normalized.rows();
	auto const right_dimension = normalized.cols();
	auto const ambient = left_dimension + right_dimension;
	REQUIRE(ambient == 4);
	auto oracle = Eigen::MatrixXcd::Zero(ambient, ambient).eval();
	oracle.topLeftCorner(left_dimension, right_dimension) = normalized;
	oracle.topRightCorner(left_dimension, left_dimension) =
			sqrt_positive(Eigen::MatrixXcd::Identity(left_dimension, left_dimension) -
	                  normalized * normalized.adjoint());
	oracle.bottomLeftCorner(right_dimension, right_dimension) = sqrt_positive(
			Eigen::MatrixXcd::Identity(right_dimension, right_dimension) -
			normalized.adjoint() * normalized);
	oracle.bottomRightCorner(right_dimension, left_dimension) =
			-normalized.adjoint();
	auto left = Eigen::MatrixXcd::Zero(ambient, left_dimension).eval();
	left.topRows(left_dimension).setIdentity();
	auto right = Eigen::MatrixXcd::Zero(ambient, right_dimension).eval();
	right.topRows(right_dimension).setIdentity();
	if (basis.size() != 0) {
		REQUIRE(basis.rows() == ambient);
		oracle = (basis * oracle * basis.adjoint()).eval();
		left = (basis * left).eval();
		right = (basis * right).eval();
	}
	return {.U = std::move(oracle),
	        .PiL = std::move(left),
	        .PiR = std::move(right),
	        .alpha = alpha};
}

auto identity_extended_block_encoding(Eigen::MatrixXcd const& normalized,
                                      double alpha = 1.0)
		-> BlockEncoding<Eigen::MatrixXcd> {
	constexpr auto ambient = Eigen::Index{8};
	auto const left_dimension = normalized.rows();
	auto const right_dimension = normalized.cols();
	auto const canonical_dimension = left_dimension + right_dimension;
	REQUIRE(canonical_dimension < ambient);

	auto canonical =
			Eigen::MatrixXcd::Zero(canonical_dimension, canonical_dimension).eval();
	canonical.topLeftCorner(left_dimension, right_dimension) = normalized;
	canonical.topRightCorner(left_dimension, left_dimension) =
			sqrt_positive(Eigen::MatrixXcd::Identity(left_dimension, left_dimension) -
	                  normalized * normalized.adjoint());
	canonical.bottomLeftCorner(right_dimension, right_dimension) = sqrt_positive(
			Eigen::MatrixXcd::Identity(right_dimension, right_dimension) -
			normalized.adjoint() * normalized);
	canonical.bottomRightCorner(right_dimension, left_dimension) =
			-normalized.adjoint();

	auto oracle = Eigen::MatrixXcd::Identity(ambient, ambient).eval();
	oracle.topLeftCorner(canonical_dimension, canonical_dimension) = canonical;
	auto left = Eigen::MatrixXcd::Zero(ambient, left_dimension).eval();
	left.topRows(left_dimension).setIdentity();
	auto right = Eigen::MatrixXcd::Zero(ambient, right_dimension).eval();
	right.topRows(right_dimension).setIdentity();
	return {.U = std::move(oracle),
	        .PiL = std::move(left),
	        .PiR = std::move(right),
	        .alpha = alpha};
}

auto noncoordinate_basis() -> Eigen::Matrix4cd {
	return ((Eigen::Matrix4cd{} << 1.0, 1.0, 1.0, 1.0, 1.0, -1.0, 1.0, -1.0, 1.0,
	         1.0, -1.0, -1.0, 1.0, -1.0, -1.0, 1.0)
	            .finished() *
	        0.5)
	    .eval();
}

auto admitted_controls(std::span<double const> psi, std::span<double const> phi)
		-> GQSVTControls {
	auto values = direct::ni_controls(psi, phi);
	auto admitted = GQSVTControls::direct(
			GQSPControlSequence<double>{.gates = std::move(values)});
	REQUIRE(admitted.has_value());
	return std::move(*admitted);
}

auto transform(BlockEncoding<Eigen::MatrixXcd> const& source,
               GQSVTControls const& controls,
               GQSVTPostselection request) -> GQSVTTransform {
	auto encoding = qsvt_tools::encoding::from_block_encoding(source);
	REQUIRE(encoding.has_value());
	auto result = qsvt_tools::create_gqsvt_transform(
			*encoding, controls, request, GQSVTStrategy::Hermitianized);
	REQUIRE(result.has_value());
	return std::move(*result);
}

auto execute_state(qsvt_tools::circuit::UnitaryCircuit const& circuit,
                   Eigen::VectorXcd const& input) -> Eigen::VectorXcd {
	auto owner = ScopedQureg{static_cast<int>(circuit.shape().qubits)};
	auto values = std::vector<qcomp>{};
	values.reserve(static_cast<std::size_t>(input.size()));
	std::ranges::transform(input, std::back_inserter(values),
	                       [](std::complex<double> value) {
													 return qcomp{value.real(), value.imag()};
												 });
	setQuregAmps(owner.get(), 0, values);
	auto executed = QuESTExecutor{}.execute(circuit, owner.get());
	REQUIRE(executed.has_value());
	auto const amplitudes = getQuregAmps(owner.get(), 0, owner.get().numAmps);
	auto result = Eigen::VectorXcd{static_cast<Eigen::Index>(amplitudes.size())};
	std::ranges::transform(amplitudes, result.begin(), [](qcomp value) {
		return std::complex<double>{std::real(value), std::imag(value)};
	});
	return result;
}

auto execute_full_unitary(qsvt_tools::circuit::UnitaryCircuit const& circuit)
		-> Eigen::MatrixXcd {
	auto const dimension =
			static_cast<Eigen::Index>(std::size_t{1} << circuit.shape().qubits);
	auto result = Eigen::MatrixXcd{dimension, dimension};
	for (Eigen::Index column = 0; column < dimension; ++column) {
		auto input = Eigen::VectorXcd::Zero(dimension).eval();
		input(column) = 1.0;
		result.col(column) = execute_state(circuit, input);
	}
	return result;
}

auto execute_block(GQSVTTransform const& transform,
                   Eigen::MatrixXcd const& output,
                   Eigen::MatrixXcd const& input) -> Eigen::MatrixXcd {
	auto result = Eigen::MatrixXcd{output.cols(), input.cols()};
	for (Eigen::Index column = 0; column < input.cols(); ++column) {
		result.col(column) = (output.adjoint() *
		                      execute_state(transform.circuit(), input.col(column)))
		                         .eval();
	}
	return result;
}

auto mixed_coefficients() -> std::array<std::complex<double>, 3> {
	return {
			std::complex<double>{0.19212372158445937, 0.074517714082836514},
			std::complex<double>{-0.36199021278139093, 0.12406578859787783},
			std::complex<double>{0.12382809133408047, 0.086545788713196389},
	};
}

template <class Value>
auto read_value(std::istream& input) -> Value {
	auto value = Value{};
	input.read(reinterpret_cast<char*>(std::addressof(value)),
	           static_cast<std::streamsize>(sizeof(value)));
	if (!input)
		throw std::runtime_error{"truncated legacy artifact"};
	return value;
}

auto read_matrix(std::istream& input) -> Eigen::MatrixXcd {
	auto const rows = read_value<std::uint32_t>(input);
	auto const columns = read_value<std::uint32_t>(input);
	auto result = Eigen::MatrixXcd{rows, columns};
	for (Eigen::Index column = 0; column < result.cols(); ++column) {
		for (Eigen::Index row = 0; row < result.rows(); ++row) {
			result(row, column) = {read_value<double>(input),
			                       read_value<double>(input)};
		}
	}
	return result;
}

auto load_legacy_blocks() -> std::pair<Eigen::MatrixXcd, Eigen::MatrixXcd> {
	constexpr auto magic =
			std::array<char, 8>{'G', 'Q', 'H', '1', '8', 'L', 'E', '\0'};
	auto input =
			std::ifstream{std::filesystem::path{
												QSVT_TEST_GQSVT_HERMITIANIZED_LEGACY_REFERENCE_PATH},
	                  std::ios::binary};
	if (!input)
		throw std::runtime_error{"failed to open legacy artifact"};
	auto observed = std::array<char, magic.size()>{};
	input.read(observed.data(), static_cast<std::streamsize>(observed.size()));
	if (!input || observed != magic || read_value<std::uint32_t>(input) != 1U) {
		throw std::runtime_error{"invalid legacy artifact header"};
	}
	return {read_matrix(input), read_matrix(input)};
}

}  // namespace

TEST_CASE(
		"hermitianized QuEST execution matches the independent B18 B19 unitary",
		"[qsvt_transforms][typed][gqsvt][hermitianized][quest][dense]") {
	constexpr auto psi = std::array{0.23, -0.41, 0.17};
	constexpr auto phi = std::array{0.37, -0.29, 0.61};
	auto controls = admitted_controls(psi, phi);
	auto logical =
			(Eigen::Matrix2cd{} << std::complex<double>{0.21, 0.08},
	     std::complex<double>{0.31, 0.19}, std::complex<double>{-0.17, 0.11},
	     std::complex<double>{-0.23, -0.06})
					.finished();
	auto source = block_encoding(logical, 1.25, noncoordinate_basis());
	auto compiled = transform(source, controls, GQSVTPostselection::None);
	auto const actual = execute_full_unitary(compiled.circuit());
	auto const expected = reference::full_transform(
			source.U, source.PiL, source.PiR, controls.sequence().gates);
	CAPTURE(direct::max_error(actual, expected));
	CHECK(actual.isApprox(expected, 7e-11));
	CHECK(direct::max_error(actual, -expected) > 0.5);
}

TEST_CASE(
		"hermitianized odd even and C20 blocks match dense and SVD references",
		"[qsvt_transforms][typed][gqsvt][hermitianized][quest][svd]") {
	constexpr auto psi = std::array{0.23, -0.41, 0.17};
	constexpr auto phi = std::array{0.37, -0.29, 0.61};
	auto controls = admitted_controls(psi, phi);
	auto const coefficients = mixed_coefficients();
	struct Case final {
		std::string name;
		Eigen::MatrixXcd normalized;
		double alpha;
	};
	auto const cases = std::array{
			Case{"zero rectangular", Eigen::MatrixXcd::Zero(1, 3), 1.0},
			Case{"rank deficient padded",
	         (Eigen::Matrix2cd{} << 0.72, 0.0, 0.0, 0.0).finished(), 1.0},
			Case{"clustered",
	         (Eigen::Matrix2cd{} << 0.44, 0.0, 0.0, 0.440000001).finished(), 1.0},
			Case{"near unit rectangular",
	         (Eigen::Matrix<std::complex<double>, 1, 3>{} << 0.999999, 0.0, 0.0)
	             .finished(),
	         1.0},
			Case{"complex non-Hermitian scaled",
	         (Eigen::Matrix2cd{} << std::complex<double>{0.2, 0.1},
	          std::complex<double>{0.3, 0.2}, std::complex<double>{-0.1, 0.15},
	          -0.25)
	             .finished(),
	         1.4},
	};
	for (auto const& sample : cases) {
		CAPTURE(sample.name, sample.alpha);
		auto source = block_encoding(sample.normalized, sample.alpha);
		auto odd = transform(source, controls, GQSVTPostselection::Odd);
		auto even = transform(source, controls, GQSVTPostselection::Even);
		auto full = transform(source, controls, GQSVTPostselection::None);
		auto const dense = reference::full_transform(
				source.U, source.PiL, source.PiR, controls.sequence().gates);
		auto const jl = reference::j_left(source.PiL);
		auto const jr = reference::j_right(source.PiR);
		auto const jbar = reference::j_bar(source.PiL, source.PiR);

		auto const dense_odd = reference::extract(dense, jl, jr);
		auto const svd_odd =
				reference::odd_singular_transform(sample.normalized, coefficients);
		CHECK(dense_odd.isApprox(svd_odd, 8e-10));
		CHECK(execute_block(odd, jl, jr).isApprox(svd_odd, 8e-10));

		auto const dense_even = reference::extract(dense, jr, jr);
		auto const svd_even = reference::even_right_singular_transform(
				sample.normalized, coefficients);
		CHECK(dense_even.isApprox(svd_even, 8e-10));
		CHECK(execute_block(even, jr, jr).isApprox(svd_even, 8e-10));

		auto hermitian = Eigen::MatrixXcd::Zero(
												 sample.normalized.rows() + sample.normalized.cols(),
												 sample.normalized.rows() + sample.normalized.cols())
		                     .eval();
		hermitian.topRightCorner(sample.normalized.rows(),
		                         sample.normalized.cols()) = sample.normalized;
		hermitian.bottomLeftCorner(sample.normalized.cols(),
		                           sample.normalized.rows()) =
				sample.normalized.adjoint();
		auto const analytic_full =
				reference::chebyshev_matrix_transform(hermitian, coefficients);
		auto const dense_full = reference::extract(dense, jbar, jbar);
		CHECK(dense_full.isApprox(analytic_full, 8e-10));
		CHECK(execute_block(full, jbar, jbar).isApprox(analytic_full, 8e-10));
	}
}

TEST_CASE(
		"hermitianized canonical identity extension preserves padded right space",
		"[qsvt_transforms][typed][gqsvt][hermitianized][quest][padding]") {
	constexpr auto psi = std::array{0.23, -0.41, 0.17};
	constexpr auto phi = std::array{0.37, -0.29, 0.61};
	auto controls = admitted_controls(psi, phi);
	auto const coefficients = mixed_coefficients();
	// The fourth right-space coordinate is the canonical power-of-two padding
	// of an original 1-by-3 logical matrix.  The resulting 5-by-5 canonical
	// dilation is then identity-extended to the 8-dimensional oracle ambient.
	auto normalized = Eigen::MatrixXcd::Zero(1, 4).eval();
	normalized(0, 0) = std::complex<double>{0.54, 0.12};
	auto source = identity_extended_block_encoding(normalized, 1.3);
	REQUIRE(source.U.rows() == 8);
	REQUIRE(source.PiR.cols() == 4);
	REQUIRE(source.PiL.cols() + source.PiR.cols() == 5);
	REQUIRE(source.U.rows() > source.PiL.cols() + source.PiR.cols());
	REQUIRE(source.U.isUnitary(2e-12));

	auto even = transform(source, controls, GQSVTPostselection::Even);
	auto full = transform(source, controls, GQSVTPostselection::None);
	auto const dense = reference::full_transform(source.U, source.PiL, source.PiR,
	                                             controls.sequence().gates);
	auto const jr = reference::j_right(source.PiR);
	auto const dense_even = reference::extract(dense, jr, jr);
	auto const svd_even =
			reference::even_right_singular_transform(normalized, coefficients);
	auto const quest_even = execute_block(even, jr, jr);
	CHECK(dense_even.isApprox(svd_even, 8e-10));
	CHECK(quest_even.isApprox(svd_even, 8e-10));

	auto const p_zero = reference::chebyshev_value(0.0, coefficients, false);
	REQUIRE(std::abs(p_zero) > 0.05);
	auto const padded_response = (p_zero * Eigen::Matrix3cd::Identity()).eval();
	CHECK(svd_even.bottomRightCorner(3, 3).isApprox(padded_response, 2e-12));
	CHECK(dense_even.bottomRightCorner(3, 3).isApprox(padded_response, 8e-10));
	CHECK(quest_even.bottomRightCorner(3, 3).isApprox(padded_response, 8e-10));

	auto hermitian = Eigen::MatrixXcd::Zero(5, 5).eval();
	hermitian.topRightCorner(1, 4) = normalized;
	hermitian.bottomLeftCorner(4, 1) = normalized.adjoint();
	auto const analytic_full =
			reference::chebyshev_matrix_transform(hermitian, coefficients);
	auto const jbar = reference::j_bar(source.PiL, source.PiR);
	auto const dense_full = reference::extract(dense, jbar, jbar);
	CHECK(dense_full.isApprox(analytic_full, 8e-10));
	CHECK(execute_block(full, jbar, jbar).isApprox(analytic_full, 8e-10));
}

TEST_CASE("hermitianized odd and even blocks match the isolated legacy route",
          "[qsvt_transforms][typed][gqsvt][hermitianized][quest][legacy]") {
	constexpr auto psi = std::array{0.23, -0.41, 0.17};
	constexpr auto phi = std::array{0.37, -0.29, 0.61};
	auto controls = admitted_controls(psi, phi);
	auto logical =
			(Eigen::Matrix2cd{} << std::complex<double>{0.21, 0.08},
	     std::complex<double>{0.31, 0.19}, std::complex<double>{-0.17, 0.11},
	     std::complex<double>{-0.23, -0.06})
					.finished();
	auto source = block_encoding(logical, 1.25);
	auto odd = transform(source, controls, GQSVTPostselection::Odd);
	auto even = transform(source, controls, GQSVTPostselection::Even);
	auto const jl = reference::j_left(source.PiL);
	auto const jr = reference::j_right(source.PiR);
	auto const [legacy_odd, legacy_even] = load_legacy_blocks();
	CHECK(execute_block(odd, jl, jr).isApprox(legacy_odd, 8e-10));
	CHECK(execute_block(even, jr, jr).isApprox(legacy_even, 8e-10));
}

TEST_CASE(
		"hermitianized degree zero and postselection probability are exact",
		"[qsvt_transforms][typed][gqsvt][hermitianized][quest][probability]") {
	SECTION("degree zero") {
		constexpr auto psi = std::array{0.37};
		constexpr auto phi = std::array{-0.48};
		auto controls = admitted_controls(psi, phi);
		auto source = block_encoding((Eigen::Matrix2cd{} << 0.2,
		                              std::complex<double>{0.1, 0.3},
		                              std::complex<double>{-0.2, 0.1}, -0.1)
		                                 .finished());
		auto compiled = transform(source, controls, GQSVTPostselection::None);
		auto const actual = execute_full_unitary(compiled.circuit());
		auto const expected = reference::full_transform(
				source.U, source.PiL, source.PiR, controls.sequence().gates);
		CHECK(actual.isApprox(expected, 5e-11));
	}

	SECTION("unnormalized odd output") {
		constexpr auto psi = std::array{0.23, -0.41, 0.17};
		constexpr auto phi = std::array{0.37, -0.29, 0.61};
		auto controls = admitted_controls(psi, phi);
		auto const coefficients = mixed_coefficients();
		auto matrix = (Eigen::Matrix2cd{} << 0.3, std::complex<double>{0.2, 0.1},
		               std::complex<double>{-0.1, 0.2}, -0.25)
		                  .finished();
		auto source = block_encoding(matrix);
		auto compiled = transform(source, controls, GQSVTPostselection::Odd);
		auto const jl = reference::j_left(source.PiL);
		auto const jr = reference::j_right(source.PiR);
		auto logical_input = Eigen::Vector2cd{};
		logical_input << std::complex<double>{0.6, 0.2},
				std::complex<double>{-0.3, 0.6782329983125268};
		logical_input.normalize();
		auto const output = execute_state(compiled.circuit(), jr * logical_input);
		auto const selected = (jl.adjoint() * output).eval();
		auto const expected =
				(reference::odd_singular_transform(matrix, coefficients) *
		     logical_input)
						.eval();
		CHECK(selected.isApprox(expected, 8e-10));
		CHECK(std::abs(selected.squaredNorm() - expected.squaredNorm()) < 1e-11);
	}
}

TEST_CASE(
		"an outer control detects hermitianized absolute phase",
		"[qsvt_transforms][typed][gqsvt][hermitianized][quest][controlled_phase]") {
	constexpr auto psi = std::array{0.23, -0.41, 0.17};
	constexpr auto phi = std::array{0.37, -0.29, 0.61};
	auto controls = admitted_controls(psi, phi);
	auto source = block_encoding((Eigen::Matrix2cd{} << 0.28,
	                              std::complex<double>{0.17, 0.08},
	                              std::complex<double>{-0.12, 0.03}, -0.36)
	                                 .finished());
	auto compiled = transform(source, controls, GQSVTPostselection::None);
	constexpr auto outer_value = std::array{
			qsvt_tools::circuit::Control{qsvt_tools::circuit::Qubit{0U}, true}};
	auto outer = qsvt_tools::circuit::Controls::make(outer_value);
	REQUIRE(outer.has_value());
	auto expression = qsvt_tools::circuit::sequence(
			qsvt_tools::circuit::gate(
					qsvt_tools::gates::Hadamard{qsvt_tools::circuit::Qubit{0U}}),
			qsvt_tools::circuit::control(
					qsvt_tools::circuit::shift(compiled.circuit(),
	                                   qsvt_tools::circuit::QubitOffset{1}),
					*outer),
			qsvt_tools::circuit::gate(
					qsvt_tools::gates::Hadamard{qsvt_tools::circuit::Qubit{0U}}));
	auto interferometer = qsvt_tools::circuit::freeze(
			std::move(expression), qsvt_tools::circuit::RegisterShape{
																 compiled.circuit().shape().qubits + 1U});
	REQUIRE(interferometer.has_value());
	auto const actual = execute_full_unitary(*interferometer);
	auto const dense = reference::full_transform(source.U, source.PiL, source.PiR,
	                                             controls.sequence().gates);
	auto const scale = 1.0 / std::sqrt(2.0);
	auto const hadamard =
			((Eigen::Matrix2cd{} << scale, scale, scale, -scale).finished()).eval();
	auto expected = direct::response_gate(hadamard, dense.rows());
	expected = (direct::closed_controlled_source(dense) * expected).eval();
	expected = (direct::response_gate(hadamard, dense.rows()) * expected).eval();
	CAPTURE(direct::max_error(actual, expected));
	CHECK(actual.isApprox(expected, 9e-11));
}
