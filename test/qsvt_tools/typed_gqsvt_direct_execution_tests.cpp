#include "support/gqsvt_direct_reference.hpp"

#include <backend/quest_executor.hpp>
#include <circuit/expression.hpp>
#include <circuit/freeze.hpp>
#include <circuit/recording.hpp>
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
#include <variant>
#include <vector>

#ifndef QSVT_TEST_GQSVT_LEGACY_REFERENCE_PATH
#error \
		"QSVT_TEST_GQSVT_LEGACY_REFERENCE_PATH must name the isolated legacy artifact"
#endif

namespace {

namespace reference = test::gqsvt_direct_reference;
using qsp_tools::solvers::GQSPControlSequence;
using qsvt_tools::GQSVTControls;
using qsvt_tools::GQSVTTransform;
using qsvt_tools::backend::quest::QuESTExecutor;
using qsvt_tools::block_encoding::BlockEncoding;

constexpr auto legacy_reference_magic =
		std::array<char, 8>{'G', 'Q', 'S', 'V', 'T', '1', '7', '\0'};
constexpr std::uint32_t legacy_reference_version = 1U;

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

struct HermitianEncoding final {
	BlockEncoding<Eigen::MatrixXcd> source;
	Eigen::MatrixXcd logical;
};

auto hermitian_encoding(Eigen::MatrixXcd logical,
                        double alpha = 1.0,
                        Eigen::MatrixXcd basis = Eigen::MatrixXcd{})
		-> HermitianEncoding {
	auto const normalized = (logical / alpha).eval();
	Eigen::SelfAdjointEigenSolver<Eigen::MatrixXcd> solver(normalized);
	REQUIRE(solver.info() == Eigen::Success);
	auto roots = solver.eigenvalues().unaryExpr([](double eigenvalue) {
		return std::sqrt(std::max(0.0, 1.0 - eigenvalue * eigenvalue));
	});
	auto const complement = (solver.eigenvectors() * roots.asDiagonal() *
	                         solver.eigenvectors().adjoint())
	                            .eval();
	auto const logical_dimension = logical.rows();
	auto oracle =
			Eigen::MatrixXcd::Zero(2 * logical_dimension, 2 * logical_dimension)
					.eval();
	oracle.topLeftCorner(logical_dimension, logical_dimension) = normalized;
	oracle.topRightCorner(logical_dimension, logical_dimension) = complement;
	oracle.bottomLeftCorner(logical_dimension, logical_dimension) = complement;
	oracle.bottomRightCorner(logical_dimension, logical_dimension) = -normalized;
	auto isometry =
			Eigen::MatrixXcd::Zero(2 * logical_dimension, logical_dimension).eval();
	isometry.topRows(logical_dimension).setIdentity();

	if (basis.size() != 0) {
		REQUIRE(basis.rows() == oracle.rows());
		oracle = (basis * oracle * basis.adjoint()).eval();
		isometry = (basis * isometry).eval();
	}
	return {
			.source = {.U = std::move(oracle),
	               .PiL = isometry,
	               .PiR = std::move(isometry),
	               .alpha = alpha},
			.logical = std::move(logical),
	};
}

auto admitted_controls(std::span<double const> psi, std::span<double const> phi)
		-> GQSVTControls {
	auto matrices = reference::ni_controls(psi, phi);
	auto admitted = GQSVTControls::direct(
			GQSPControlSequence<double>{.gates = std::move(matrices)});
	if (!admitted) {
		CAPTURE(static_cast<int>(admitted.error().code),
		        admitted.error().control_index, admitted.error().observed_defect);
	}
	REQUIRE(admitted.has_value());
	return std::move(*admitted);
}

auto create_transform(HermitianEncoding const& fixture,
                      GQSVTControls const& controls) -> GQSVTTransform {
	auto encoding = qsvt_tools::encoding::from_block_encoding(fixture.source);
	REQUIRE(encoding.has_value());
	auto transform = qsvt_tools::create_gqsvt_transform(*encoding, controls);
	REQUIRE(transform.has_value());
	return std::move(*transform);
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
	auto output = Eigen::VectorXcd{static_cast<Eigen::Index>(amplitudes.size())};
	std::ranges::transform(amplitudes, output.begin(), [](qcomp value) {
		return std::complex<double>{std::real(value), std::imag(value)};
	});
	return output;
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

template <class Value>
auto read_value(std::istream& input) -> Value {
	auto value = Value{};
	input.read(reinterpret_cast<char*>(std::addressof(value)),
	           static_cast<std::streamsize>(sizeof(value)));
	if (!input) {
		throw std::runtime_error{"truncated legacy GQSVT reference"};
	}
	return value;
}

auto load_legacy_full_unitary() -> Eigen::MatrixXcd {
	auto input = std::ifstream{
			std::filesystem::path{QSVT_TEST_GQSVT_LEGACY_REFERENCE_PATH},
			std::ios::binary};
	if (!input) {
		throw std::runtime_error{"failed to open legacy GQSVT reference"};
	}
	auto magic = std::array<char, legacy_reference_magic.size()>{};
	input.read(magic.data(), static_cast<std::streamsize>(magic.size()));
	if (!input || magic != legacy_reference_magic) {
		throw std::runtime_error{"invalid legacy GQSVT reference magic"};
	}
	auto const version = read_value<std::uint32_t>(input);
	if (version != legacy_reference_version) {
		throw std::runtime_error{"unsupported legacy GQSVT reference version"};
	}
	auto const dimension = read_value<std::uint32_t>(input);
	if (dimension != 8U) {
		throw std::runtime_error{"unexpected legacy GQSVT reference dimension"};
	}
	auto result = Eigen::MatrixXcd{dimension, dimension};
	for (Eigen::Index column = 0; column < result.cols(); ++column) {
		for (Eigen::Index row = 0; row < result.rows(); ++row) {
			auto const real = read_value<double>(input);
			auto const imaginary = read_value<double>(input);
			result(row, column) = {real, imaginary};
		}
	}
	return result;
}

auto logical_block(GQSVTTransform const& transform) -> Eigen::MatrixXcd {
	auto const full = execute_full_unitary(transform.circuit());
	return reference::effective_block(
			full, transform.layout()->input()->isometry()->value());
}

auto mixed_coefficients() -> std::array<std::complex<double>, 3> {
	// Independent expansion of Ni's G0 D(z) G1 D(z) G2 upper-right entry.
	return {
			std::complex<double>{0.19212372158445937, 0.074517714082836514},
			std::complex<double>{-0.36199021278139093, 0.12406578859787783},
			std::complex<double>{0.12382809133408047, 0.086545788713196389},
	};
}

auto noncoordinate_basis() -> Eigen::Matrix4cd {
	auto const scale = 0.5;
	return (Eigen::Matrix4cd{} << 1.0, 1.0, 1.0, 1.0, 1.0, -1.0, 1.0, -1.0, 1.0,
	        1.0, -1.0, -1.0, 1.0, -1.0, -1.0, 1.0)
	           .finished() *
	       scale;
}

}  // namespace

TEST_CASE("direct GQSVT QuEST execution matches an independent dense circuit",
          "[qsvt_transforms][typed][gqsvt][direct][quest][dense]") {
	constexpr auto psi = std::array{0.23, -0.41, 0.17};
	constexpr auto phi = std::array{0.37, -0.29, 0.61};
	auto controls = admitted_controls(psi, phi);
	auto logical = (Eigen::Matrix2cd{} << 0.21, std::complex<double>{0.31, 0.19},
	                std::complex<double>{0.31, -0.19}, -0.43)
	                   .finished();
	auto fixture = hermitian_encoding(logical, 1.25);
	auto transform = create_transform(fixture, controls);

	auto const actual = execute_full_unitary(transform.circuit());
	auto const expected = reference::full_transform(
			fixture.source.U, fixture.source.PiR, controls.sequence().gates);
	CAPTURE(reference::max_error(actual, expected));
	CHECK(actual.isApprox(expected, 3e-11));
	auto const legacy = load_legacy_full_unitary();
	CAPTURE(reference::max_error(actual, legacy));
	CHECK(actual.isApprox(legacy, 3e-11));

	// The mixed-parity complex example is a hard ordering witness: the known
	// forward physical traversal differs by much more than roundoff.
	auto const forward = reference::forward_physical_transform(
			fixture.source.U, fixture.source.PiR, controls.sequence().gates);
	CHECK(reference::max_error(actual, forward) > 0.1);
}

TEST_CASE("direct GQSVT effective blocks satisfy the C8 Chebyshev contract",
          "[qsvt_transforms][typed][gqsvt][direct][quest][chebyshev]") {
	constexpr auto psi = std::array{0.23, -0.41, 0.17};
	constexpr auto phi = std::array{0.37, -0.29, 0.61};
	auto controls = admitted_controls(psi, phi);
	auto const coefficients = mixed_coefficients();

	auto zero = Eigen::Matrix2cd::Zero().eval();
	auto rank_deficient = (Eigen::Matrix2cd{} << 0.72, 0.0, 0.0, 0.0).finished();
	auto clustered =
			(Eigen::Matrix2cd{} << 0.44, 0.0, 0.0, 0.440000001).finished();
	auto near_unit =
			(Eigen::Matrix2cd{} << 0.999999, 0.0, 0.0, -0.999998).finished();
	auto complex_hermitian =
			(Eigen::Matrix2cd{} << 0.2, std::complex<double>{0.3, 0.2},
	     std::complex<double>{0.3, -0.2}, -0.4)
					.finished();
	struct Case final {
		std::string name;
		Eigen::MatrixXcd matrix;
		double alpha;
	};
	auto const cases = std::array{
			Case{"zero", zero, 1.0},
			Case{"rank deficient", rank_deficient, 1.0},
			Case{"clustered", clustered, 1.0},
			Case{"near unit", near_unit, 1.0},
			Case{"complex Hermitian and scaled", complex_hermitian, 1.4},
	};
	for (auto const& sample : cases) {
		CAPTURE(sample.name, sample.alpha);
		auto fixture = hermitian_encoding(sample.matrix, sample.alpha);
		auto transform = create_transform(fixture, controls);
		auto const actual = logical_block(transform);
		auto const expected = reference::chebyshev_transform(
				(sample.matrix / sample.alpha).eval(), coefficients);
		CAPTURE(reference::max_error(actual, expected));
		CHECK(actual.isApprox(expected, 7e-10));
	}
}

TEST_CASE("direct GQSVT degree zero retains the complex response phase",
          "[qsvt_transforms][typed][gqsvt][direct][quest][degree_zero]") {
	constexpr auto psi = std::array{0.37};
	constexpr auto phi = std::array{-0.48};
	auto controls = admitted_controls(psi, phi);
	auto logical = (Eigen::Matrix2cd{} << 0.3, std::complex<double>{0.2, -0.1},
	                std::complex<double>{0.2, 0.1}, -0.22)
	                   .finished();
	auto fixture = hermitian_encoding(logical);
	auto transform = create_transform(fixture, controls);

	auto const actual_full = execute_full_unitary(transform.circuit());
	auto const expected_full = reference::full_transform(
			fixture.source.U, fixture.source.PiR, controls.sequence().gates);
	CHECK(actual_full.isApprox(expected_full, 3e-11));
	auto const expected_constant =
			reference::ni_gate(psi.front(), phi.front())(0, 1);
	auto const actual_block = reference::effective_block(
			actual_full, transform.layout()->input()->isometry()->value());
	CHECK(actual_block.isApprox(expected_constant * Eigen::Matrix2cd::Identity(),
	                            3e-11));
}

TEST_CASE("direct GQSVT executes a non-coordinate projector inside the walk",
          "[qsvt_transforms][typed][gqsvt][direct][quest][projector]") {
	constexpr auto psi = std::array{0.37, -0.22};
	constexpr auto phi = std::array{-0.48, 0.61};
	auto controls = admitted_controls(psi, phi);
	auto logical = (Eigen::Matrix2cd{} << 0.3, std::complex<double>{0.2, -0.1},
	                std::complex<double>{0.2, 0.1}, -0.22)
	                   .finished();
	auto fixture = hermitian_encoding(logical, 1.0, noncoordinate_basis());
	auto encoding = qsvt_tools::encoding::from_block_encoding(fixture.source);
	REQUIRE(encoding.has_value());
	CHECK(std::holds_alternative<qsvt_tools::circuit::IsometryProjector>(
			*encoding->right().projector()));
	auto transform = qsvt_tools::create_gqsvt_transform(*encoding, controls);
	REQUIRE(transform.has_value());

	auto recording = qsvt_tools::circuit::record(transform->circuit());
	REQUIRE(recording.has_value());
	CHECK(std::ranges::count_if(recording->instructions(), [](auto const& step) {
					return step.gate == "projector_reflection";
				}) == 1);

	auto const actual_full = execute_full_unitary(transform->circuit());
	auto const expected_full = reference::full_transform(
			fixture.source.U, fixture.source.PiR, controls.sequence().gates);
	CAPTURE(reference::max_error(actual_full, expected_full));
	CHECK(actual_full.isApprox(expected_full, 3e-11));

	auto wrong_coordinate_isometry = Eigen::MatrixXcd::Zero(4, 2).eval();
	wrong_coordinate_isometry.topRows(2).setIdentity();
	auto const wrong_coordinate = reference::full_transform(
			fixture.source.U, wrong_coordinate_isometry, controls.sequence().gates);
	CAPTURE(reference::max_error(expected_full, wrong_coordinate));
	CHECK(reference::max_error(expected_full, wrong_coordinate) > 0.1);
}

TEST_CASE("an outer control detects the direct GQSVT absolute phase",
          "[qsvt_transforms][typed][gqsvt][direct][quest][controlled_phase]") {
	constexpr auto psi = std::array{0.23, -0.41, 0.17};
	constexpr auto phi = std::array{0.37, -0.29, 0.61};
	auto controls = admitted_controls(psi, phi);
	auto fixture = hermitian_encoding(
			(Eigen::Matrix2cd{} << 0.28, 0.17, 0.17, -0.36).finished());
	auto transform = create_transform(fixture, controls);

	constexpr auto raw_outer = std::array{
			qsvt_tools::circuit::Control{qsvt_tools::circuit::Qubit{0U}, true}};
	auto outer = qsvt_tools::circuit::Controls::make(raw_outer);
	REQUIRE(outer.has_value());
	auto expression = qsvt_tools::circuit::sequence(
			qsvt_tools::circuit::gate(
					qsvt_tools::gates::Hadamard{qsvt_tools::circuit::Qubit{0U}}),
			qsvt_tools::circuit::control(
					qsvt_tools::circuit::shift(transform.circuit(),
	                                   qsvt_tools::circuit::QubitOffset{1}),
					*outer),
			qsvt_tools::circuit::gate(
					qsvt_tools::gates::Hadamard{qsvt_tools::circuit::Qubit{0U}}));
	auto interferometer = qsvt_tools::circuit::freeze(
			std::move(expression), qsvt_tools::circuit::RegisterShape{
																 transform.circuit().shape().qubits + 1U});
	REQUIRE(interferometer.has_value());

	auto const actual = execute_full_unitary(*interferometer);
	auto const direct = reference::full_transform(
			fixture.source.U, fixture.source.PiR, controls.sequence().gates);
	auto const inverse_sqrt_two = 1.0 / std::sqrt(2.0);
	auto const hadamard = (Eigen::Matrix2cd{} << inverse_sqrt_two,
	                       inverse_sqrt_two, inverse_sqrt_two, -inverse_sqrt_two)
	                          .finished();
	auto expected = reference::response_gate(hadamard, direct.rows());
	expected = (reference::closed_controlled_source(direct) * expected).eval();
	expected =
			(reference::response_gate(hadamard, direct.rows()) * expected).eval();
	CAPTURE(reference::max_error(actual, expected));
	CHECK(actual.isApprox(expected, 5e-11));
}
