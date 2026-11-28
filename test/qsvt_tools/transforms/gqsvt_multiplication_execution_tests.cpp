#include <backend/quest_transforms.hpp>
#include <encoding/block_encoding.hpp>
#include <qsvt.hpp>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstddef>
#include <Eigen/Core>
#include <Eigen/Eigenvalues>
#include <Eigen/SVD>
#include <numbers>
#include <ranges>
#include <span>
#include <utility>
#include <vector>

namespace {

using qsp_tools::solvers::GQSPControlSequence;
using qsvt_tools::GQSVTControls;
using qsvt_tools::GQSVTParity;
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

auto kron(Eigen::MatrixXcd const& left, Eigen::MatrixXcd const& right)
		-> Eigen::MatrixXcd {
	auto result =
			Eigen::MatrixXcd{left.rows() * right.rows(), left.cols() * right.cols()};
	for (Eigen::Index row = 0; row < left.rows(); ++row) {
		for (Eigen::Index column = 0; column < left.cols(); ++column) {
			result.block(row * right.rows(), column * right.cols(), right.rows(),
			             right.cols()) = left(row, column) * right;
		}
	}
	return result;
}

struct ProductReference final {
	Eigen::MatrixXcd block;
	Eigen::MatrixXcd left_projector;
	Eigen::MatrixXcd right_projector;
	Eigen::MatrixXcd flag_flip;
	Eigen::MatrixXcd product_oracle;
	Eigen::MatrixXcd reflection;
	Eigen::MatrixXcd walk;
};

auto product_reference(Eigen::MatrixXcd const& unitary,
                       Eigen::MatrixXcd const& left,
                       Eigen::MatrixXcd const& right) -> ProductReference {
	auto const dimension = unitary.rows();
	auto identity = Eigen::MatrixXcd::Identity(dimension, dimension).eval();
	auto left_projector = (left * left.adjoint()).eval();
	auto right_projector = (right * right.adjoint()).eval();
	auto flag_flip = Eigen::MatrixXcd::Zero(2 * dimension, 2 * dimension).eval();
	flag_flip.topLeftCorner(dimension, dimension) = left_projector;
	flag_flip.bottomRightCorner(dimension, dimension) = left_projector;
	flag_flip.topRightCorner(dimension, dimension) = identity - left_projector;
	flag_flip.bottomLeftCorner(dimension, dimension) = identity - left_projector;
	auto identity_flag = Eigen::Matrix2cd::Identity().eval();
	auto product_oracle = (kron(identity_flag, unitary.adjoint()) * flag_flip *
	                       kron(identity_flag, unitary))
	                          .eval();
	auto reflection = Eigen::MatrixXcd::Zero(2 * dimension, 2 * dimension).eval();
	reflection.topLeftCorner(dimension, dimension) =
			2.0 * right_projector - identity;
	reflection.bottomRightCorner(dimension, dimension) = -identity;
	return {
			.block = (left.adjoint() * unitary * right).eval(),
			.left_projector = std::move(left_projector),
			.right_projector = std::move(right_projector),
			.flag_flip = std::move(flag_flip),
			.product_oracle = product_oracle,
			.reflection = reflection,
			.walk = (reflection * product_oracle).eval(),
	};
}

auto response_core(Eigen::MatrixXcd const& walk,
                   std::span<Eigen::Matrix2cd const> controls)
		-> Eigen::MatrixXcd {
	auto const product_dimension = walk.rows();
	auto identity =
			Eigen::MatrixXcd::Identity(product_dimension, product_dimension).eval();
	auto controlled_walk =
			Eigen::MatrixXcd::Zero(2 * product_dimension, 2 * product_dimension)
					.eval();
	controlled_walk.topLeftCorner(product_dimension, product_dimension) = walk;
	controlled_walk.bottomRightCorner(product_dimension, product_dimension) =
			identity;
	auto result = kron(controls.front(), identity);
	for (auto const index : std::views::iota(std::size_t{1}, controls.size())) {
		result =
				(result * controlled_walk * kron(controls[index], identity)).eval();
	}
	return result;
}

auto tensor_to_quest_permutation(Eigen::Index query_dimension)
		-> Eigen::MatrixXcd {
	auto result =
			Eigen::MatrixXcd::Zero(4 * query_dimension, 4 * query_dimension).eval();
	for (Eigen::Index response = 0; response < 2; ++response) {
		for (Eigen::Index flag = 0; flag < 2; ++flag) {
			for (Eigen::Index query = 0; query < query_dimension; ++query) {
				auto const tensor = (2 * response + flag) * query_dimension + query;
				auto const quest = response + 2 * flag + 4 * query;
				result(quest, tensor) = 1.0;
			}
		}
	}
	return result;
}

auto logical_isometry(Eigen::MatrixXcd const& isometry) -> Eigen::MatrixXcd {
	auto tensor =
			Eigen::MatrixXcd::Zero(4 * isometry.rows(), isometry.cols()).eval();
	tensor.topRows(isometry.rows()) = isometry;
	return (tensor_to_quest_permutation(isometry.rows()) * tensor).eval();
}

auto set_state(Qureg& qureg, Eigen::VectorXcd const& state) -> void {
	auto values = std::vector<qcomp>{};
	values.reserve(static_cast<std::size_t>(state.size()));
	std::ranges::transform(state, std::back_inserter(values),
	                       [](std::complex<double> value) {
													 return qcomp{value.real(), value.imag()};
												 });
	setQuregAmps(qureg, 0, values);
}

auto state(Qureg& qureg) -> Eigen::VectorXcd {
	auto const values = getQuregAmps(qureg, 0, qureg.numAmps);
	auto result = Eigen::VectorXcd{static_cast<Eigen::Index>(values.size())};
	std::ranges::transform(values, result.begin(), [](qcomp value) {
		return std::complex<double>{std::real(value), std::imag(value)};
	});
	return result;
}

auto execute_state(qsvt_tools::circuit::UnitaryCircuit const& circuit,
                   Eigen::VectorXcd const& input) -> Eigen::VectorXcd {
	auto owner = ScopedQureg{static_cast<int>(circuit.shape().qubits)};
	set_state(owner.get(), input);
	auto executed = QuESTExecutor{}.execute(circuit, owner.get());
	REQUIRE(executed.has_value());
	return state(owner.get());
}

auto execute_unitary(qsvt_tools::circuit::UnitaryCircuit const& circuit)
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

auto distinct_source(Eigen::Matrix2cd unitary = Eigen::Matrix2cd::Identity())
		-> BlockEncoding<Eigen::MatrixXcd> {
	auto constexpr inverse_sqrt_two = 0.707106781186547524400844362104849039;
	auto left = Eigen::MatrixXcd::Constant(2, 1, inverse_sqrt_two).eval();
	auto right = Eigen::MatrixXcd::Zero(2, 1).eval();
	right(0, 0) = inverse_sqrt_two;
	right(1, 0) = std::complex<double>{0.0, inverse_sqrt_two};
	return {.U = std::move(unitary),
	        .PiL = std::move(left),
	        .PiR = std::move(right),
	        .alpha = 1.0};
}

auto q_t_controls() -> GQSPControlSequence<double> {
	return {
			.gates = {Eigen::Matrix2cd::Identity(), Eigen::Matrix2cd::Identity()}};
}

auto q_mix_controls() -> GQSPControlSequence<double> {
	auto const inverse_sqrt_two = 1.0 / std::sqrt(2.0);
	auto const phase = std::polar(1.0, std::numbers::pi / 3.0);
	auto first = ((Eigen::Matrix2cd{} << 1.0, std::complex<double>{0.0, 1.0},
	               std::complex<double>{0.0, 1.0}, 1.0)
	                  .finished() *
	              inverse_sqrt_two)
	                 .eval();
	auto last =
			((Eigen::Matrix2cd{} << phase, -1.0, 1.0, std::conj(phase)).finished() *
	     inverse_sqrt_two)
					.eval();
	return {.gates = {std::move(first), std::move(last)}};
}

auto q_constant_controls() -> GQSPControlSequence<double> {
	auto const phase = std::polar(1.0, std::numbers::pi / 3.0);
	auto const root_three_over_two = std::sqrt(3.0) / 2.0;
	return {.gates = {(Eigen::Matrix2cd{} << 0.5 * phase, -root_three_over_two,
	                   root_three_over_two, 0.5 * std::conj(phase))
	                      .finished()}};
}

auto q_zero_controls() -> GQSPControlSequence<double> {
	return {.gates = {(Eigen::Matrix2cd{} << 0.0, -1.0, 1.0, 0.0).finished()}};
}

auto transform(BlockEncoding<Eigen::MatrixXcd> const& source,
               GQSPControlSequence<double> const& sequence,
               GQSVTParity parity) -> GQSVTTransform {
	auto encoding = qsvt_tools::encoding::from_block_encoding(source);
	REQUIRE(encoding.has_value());
	auto controls = parity == GQSVTParity::Even
	                    ? GQSVTControls::reduced_even(sequence)
	                    : GQSVTControls::reduced_odd(sequence);
	REQUIRE(controls.has_value());
	auto result = qsvt_tools::create_gqsvt_transform(
			*encoding, *controls,
			parity == GQSVTParity::Even ? GQSVTPostselection::Even
																	: GQSVTPostselection::Odd,
			GQSVTStrategy::Multiplication);
	REQUIRE(result.has_value());
	return std::move(*result);
}

auto execute_logical_map(GQSVTTransform const& selected,
                         Eigen::MatrixXcd const& input,
                         Eigen::MatrixXcd const& output) -> Eigen::MatrixXcd {
	auto result = Eigen::MatrixXcd{output.cols(), input.cols()};
	for (Eigen::Index column = 0; column < input.cols(); ++column) {
		auto owner =
				ScopedQureg{static_cast<int>(selected.circuit().shape().qubits)};
		set_state(owner.get(), input.col(column));
		auto executed = qsvt_tools::backend::quest::execute(QuESTExecutor{},
		                                                    selected, owner.get());
		REQUIRE(executed.has_value());
		auto full = state(owner.get());
		auto logical = (output.adjoint() * full).eval();
		auto selected_full = (output * logical).eval();
		CAPTURE(column, (full - selected_full).cwiseAbs().maxCoeff());
		CHECK(full.isApprox(selected_full, 5e-11));
		CHECK(std::abs(calcTotalProb(owner.get()) - logical.squaredNorm()) < 5e-11);
		CHECK(std::abs(executed->output_probability - logical.squaredNorm()) <
		      5e-11);
		result.col(column) = std::move(logical);
	}
	return result;
}

auto check_logical_reference(GQSVTTransform const& selected,
                             Eigen::MatrixXcd const& input,
                             Eigen::MatrixXcd const& output,
                             Eigen::MatrixXcd const& expected) -> void {
	REQUIRE(expected.rows() == output.cols());
	REQUIRE(expected.cols() == input.cols());
	for (Eigen::Index column = 0; column < input.cols(); ++column) {
		auto owner =
				ScopedQureg{static_cast<int>(selected.circuit().shape().qubits)};
		set_state(owner.get(), input.col(column));
		auto executed = qsvt_tools::backend::quest::execute(QuESTExecutor{},
		                                                    selected, owner.get());
		REQUIRE(executed.has_value());
		auto const expected_full = (output * expected.col(column)).eval();
		auto const expected_probability = expected.col(column).squaredNorm();
		auto const actual_full = state(owner.get());
		CAPTURE(column, expected_probability,
		        (actual_full - expected_full).cwiseAbs().maxCoeff());
		CHECK(actual_full.isApprox(expected_full, 8e-11));
		CHECK(std::abs(calcTotalProb(owner.get()) - expected_probability) < 8e-11);
		CHECK(std::abs(executed->output_probability - expected_probability) <
		      8e-11);
	}
}

auto positive_sqrt(Eigen::MatrixXcd const& matrix) -> Eigen::MatrixXcd {
	Eigen::SelfAdjointEigenSolver<Eigen::MatrixXcd> solver(matrix);
	REQUIRE(solver.info() == Eigen::Success);
	auto roots = solver.eigenvalues().unaryExpr(
			[](double value) { return std::sqrt(std::max(0.0, value)); });
	return (solver.eigenvectors() * roots.asDiagonal() *
	        solver.eigenvectors().adjoint())
	    .eval();
}

struct EncodedMatrixFixture final {
	BlockEncoding<Eigen::MatrixXcd> source;
	Eigen::MatrixXcd normalized;
};

auto rectangular_padded_source() -> EncodedMatrixFixture {
	auto block = Eigen::MatrixXcd::Zero(2, 3).eval();
	block(0, 0) = 1.0;
	block(1, 1) = 0.6;
	auto dilation = Eigen::MatrixXcd::Zero(5, 5).eval();
	dilation.topLeftCorner(2, 3) = block;
	dilation.topRightCorner(2, 2) =
			positive_sqrt(Eigen::Matrix2cd::Identity() - block * block.adjoint());
	dilation.bottomLeftCorner(3, 3) =
			positive_sqrt(Eigen::Matrix3cd::Identity() - block.adjoint() * block);
	dilation.bottomRightCorner(3, 2) = -block.adjoint();
	auto unitary = Eigen::MatrixXcd::Identity(8, 8).eval();
	unitary.topLeftCorner(5, 5) = dilation;
	auto left = Eigen::MatrixXcd::Zero(8, 2).eval();
	left(0, 0) = 1.0;
	left(1, 1) = 1.0;
	auto right = Eigen::MatrixXcd::Zero(8, 4).eval();
	right(0, 0) = 1.0;
	right(1, 1) = 1.0;
	right(2, 2) = 1.0;
	right(5, 3) = 1.0;
	auto padded = Eigen::MatrixXcd::Zero(2, 4).eval();
	padded.leftCols(3) = block;
	return {
			.source = {.U = std::move(unitary),
	               .PiL = std::move(left),
	               .PiR = std::move(right),
	               .alpha = 1.0},
			.normalized = std::move(padded),
	};
}

auto square_contraction_source(std::array<double, 4> singular_values)
		-> EncodedMatrixFixture {
	auto const imaginary = std::complex<double>{0.0, 1.0};
	auto left =
			((Eigen::Matrix4cd{} << 1.0, 1.0, 1.0, 1.0, 1.0, imaginary, -1.0,
	      -imaginary, 1.0, -1.0, 1.0, -1.0, 1.0, -imaginary, -1.0, imaginary)
	         .finished() *
	     0.5)
					.eval();
	auto right = ((Eigen::Matrix4cd{} << 1.0, 1.0, 1.0, 1.0, 1.0, -1.0, 1.0, -1.0,
	               1.0, 1.0, -1.0, -1.0, 1.0, -1.0, -1.0, 1.0)
	                  .finished() *
	              0.5)
	                 .eval();
	auto singulars = Eigen::Vector4d{};
	std::ranges::copy(singular_values, singulars.data());
	auto normalized =
			(left * singulars.cast<std::complex<double>>().asDiagonal() *
	     right.adjoint())
					.eval();
	auto unitary = Eigen::MatrixXcd::Zero(8, 8).eval();
	unitary.topLeftCorner(4, 4) = normalized;
	unitary.topRightCorner(4, 4) = positive_sqrt(
			Eigen::Matrix4cd::Identity() - normalized * normalized.adjoint());
	unitary.bottomLeftCorner(4, 4) = positive_sqrt(
			Eigen::Matrix4cd::Identity() - normalized.adjoint() * normalized);
	unitary.bottomRightCorner(4, 4) = -normalized.adjoint();
	REQUIRE(unitary.isUnitary(2e-10));
	auto isometry = Eigen::MatrixXcd::Zero(8, 4).eval();
	isometry.topRows(4) = Eigen::Matrix4cd::Identity();
	return {
			.source = {.U = std::move(unitary),
	               .PiL = isometry,
	               .PiR = std::move(isometry),
	               .alpha = 1.0},
			.normalized = std::move(normalized),
	};
}

}  // namespace

TEST_CASE(
		"multiplication core matches the independent complex response unitary",
		"[qsvt_transforms][multiplication][quest][independent-core]") {
	auto source = distinct_source();
	auto sequence = q_mix_controls();
	auto selected = transform(source, sequence, GQSVTParity::Even);
	auto product = product_reference(source.U, source.PiL, source.PiR);
	auto tensor = response_core(product.walk, sequence.gates);
	auto permutation = tensor_to_quest_permutation(source.U.rows());
	auto expected = (permutation * tensor * permutation.adjoint()).eval();
	auto actual = execute_unitary(selected.circuit());
	CHECK(product.product_oracle.isUnitary(5e-12));
	CHECK(product.reflection.isUnitary(5e-12));
	CHECK(product.walk.isUnitary(5e-12));
	CHECK(actual.isApprox(expected, 5e-11));
	CHECK((actual - expected).cwiseAbs().maxCoeff() < 5e-11);

	// The entire response-one sector and its absolute phase are included above.
	auto const product_dimension = 2 * source.U.rows();
	CHECK(actual.bottomRightCorner(product_dimension, product_dimension)
	          .isApprox(expected.bottomRightCorner(product_dimension,
	                                               product_dimension),
	                    5e-11));
}

TEST_CASE("multiplication kills source-order and bridge-projector mutations",
          "[qsvt_transforms][multiplication][quest][mutation]") {
	auto source = distinct_source();
	auto product = product_reference(source.U, source.PiL, source.PiR);
	auto input = logical_isometry(source.PiR);
	auto product_input = Eigen::MatrixXcd::Zero(2 * source.U.rows(), 1).eval();
	product_input.topRows(source.U.rows()) = source.PiR;
	auto encoded =
			(product_input.adjoint() * product.product_oracle * product_input)(0, 0);
	CHECK(std::abs(encoded - std::complex<double>{0.5, 0.0}) < 5e-12);

	auto wrong = product_reference(source.U, source.PiR, source.PiR);
	auto wrong_encoded =
			(product_input.adjoint() * wrong.product_oracle * product_input)(0, 0);
	CHECK(std::abs(wrong_encoded - std::complex<double>{1.0, 0.0}) < 5e-12);

	auto orientation_source = distinct_source(
			(Eigen::Matrix2cd{} << 1.0, 0.0, 0.0, std::complex<double>{0.0, 1.0})
					.finished());
	auto selected =
			transform(orientation_source, q_t_controls(), GQSVTParity::Even);
	auto output = logical_isometry(orientation_source.PiR);
	auto actual = execute_logical_map(selected, output, output);
	CHECK(actual.norm() < 5e-11);
	CHECK(input.cols() == 1);
}

TEST_CASE("degree-zero multiplication has exact even and staged odd semantics",
          "[qsvt_transforms][multiplication][quest][degree-zero]") {
	auto source = distinct_source();
	auto sequence = q_constant_controls();
	auto const constant = std::polar(0.5, std::numbers::pi / 3.0);
	for (auto const parity : {GQSVTParity::Even, GQSVTParity::Odd}) {
		auto selected = transform(source, sequence, parity);
		auto input = logical_isometry(source.PiR);
		auto output =
				logical_isometry(parity == GQSVTParity::Even ? source.PiR : source.PiL);
		auto actual = execute_logical_map(selected, input, output);
		auto block = (source.PiL.adjoint() * source.U * source.PiR)(0, 0);
		auto const expected =
				parity == GQSVTParity::Even ? constant : block * constant;
		CHECK(std::abs(actual(0, 0) - expected) < 5e-11);
		CHECK(selected.degree() == 0U);
		CHECK(selected.source_queries().forward ==
		      (parity == GQSVTParity::Odd ? 1U : 0U));
		CHECK(selected.source_queries().adjoint == 0U);
	}
}

TEST_CASE(
		"degree-zero zero response retains an exact zero selected state",
		"[qsvt_transforms][multiplication][quest][degree-zero][zero-success]") {
	auto source = distinct_source();
	for (auto const parity : {GQSVTParity::Even, GQSVTParity::Odd}) {
		auto selected = transform(source, q_zero_controls(), parity);
		auto input = logical_isometry(source.PiR);
		auto output =
				logical_isometry(parity == GQSVTParity::Even ? source.PiR : source.PiL);
		auto actual = execute_logical_map(selected, input, output);
		CHECK(actual.isZero(5e-12));
		CHECK(selected.degree() == 0U);
	}
}

TEST_CASE(
		"multiplication reports absolute probability for partial input support",
		"[qsvt_transforms][multiplication][postselection][partial-support]") {
	auto source = distinct_source();
	auto selected = transform(source, q_t_controls(), GQSVTParity::Odd);
	auto admitted = logical_isometry(source.PiR).col(0).eval();
	auto rejected = admitted;
	for (Eigen::Index query = 0; query < source.U.rows(); ++query) {
		rejected(4 * query) = 0.0;
		rejected(1 + 4 * query) = source.PiR(query, 0);
	}
	auto input = (0.5 * admitted + std::sqrt(3.0) / 2.0 * rejected).eval();
	auto owner = ScopedQureg{3};
	set_state(owner.get(), input);
	auto executed = qsvt_tools::backend::quest::execute(QuESTExecutor{}, selected,
	                                                    owner.get());
	REQUIRE(executed.has_value());
	CHECK(std::abs(executed->input_probability - 0.25) < 5e-12);
	CHECK(std::abs(executed->output_probability - 0.03125) < 5e-11);
	auto expected = (logical_isometry(source.PiL).col(0) *
	                 (std::complex<double>{1.0, 1.0} / 8.0))
	                    .eval();
	CHECK(state(owner.get()).isApprox(expected, 5e-11));
}

TEST_CASE(
		"rectangular padded multiplication preserves q zero on the full nullspace",
		"[qsvt_transforms][multiplication][quest][rectangular][padding][svd]") {
	auto fixture = rectangular_padded_source();
	auto sequence = q_mix_controls();
	auto const a = std::polar(0.5, std::numbers::pi / 3.0);
	auto const b = std::complex<double>{0.0, 0.5};
	auto h = (fixture.normalized.adjoint() * fixture.normalized).eval();
	auto even_expected = (a * h + b * Eigen::Matrix4cd::Identity()).eval();
	auto odd_expected = (fixture.normalized * even_expected).eval();

	Eigen::JacobiSVD<Eigen::MatrixXcd> svd(
			fixture.normalized, Eigen::ComputeFullU | Eigen::ComputeFullV);
	REQUIRE(svd.info() == Eigen::Success);
	auto diagonal = Eigen::VectorXcd::Constant(4, b).eval();
	for (Eigen::Index index = 0; index < svd.singularValues().size(); ++index) {
		auto const sigma = svd.singularValues()(index);
		diagonal(index) = a * sigma * sigma + b;
	}
	auto even_svd =
			(svd.matrixV() * diagonal.asDiagonal() * svd.matrixV().adjoint()).eval();
	CHECK(even_svd.isApprox(even_expected, 5e-12));

	for (auto const parity : {GQSVTParity::Even, GQSVTParity::Odd}) {
		auto selected = transform(fixture.source, sequence, parity);
		auto input = logical_isometry(fixture.source.PiR);
		auto output = logical_isometry(
				parity == GQSVTParity::Even ? fixture.source.PiR : fixture.source.PiL);
		auto actual = execute_logical_map(selected, input, output);
		auto const& expected =
				parity == GQSVTParity::Even ? even_expected : odd_expected;
		CHECK(actual.isApprox(expected, 8e-11));
	}
	CHECK(std::abs(even_expected(2, 2) - b) < 5e-12);
	CHECK(std::abs(even_expected(3, 3) - b) < 5e-12);
	CHECK(odd_expected.col(2).norm() < 5e-12);
	CHECK(odd_expected.col(3).norm() < 5e-12);
}

TEST_CASE(
		"square multiplication preserves clustered and near-unit singular spectra",
		"[qsvt_transforms][multiplication][quest][square][svd][conditioning]") {
	struct Spectrum final {
		char const* label;
		std::array<double, 4> singular_values;
	};
	constexpr auto spectra = std::array{
			Spectrum{"clustered", {0.8200002, 0.82, 0.3100003, 0.31}},
			Spectrum{"near-unit", {0.9999999, 0.99997, 0.995, 0.73}},
	};
	auto const sequence = q_mix_controls();
	auto const a = std::polar(0.5, std::numbers::pi / 3.0);
	auto const b = std::complex<double>{0.0, 0.5};

	for (auto const& spectrum : spectra) {
		CAPTURE(spectrum.label);
		auto fixture = square_contraction_source(spectrum.singular_values);
		Eigen::JacobiSVD<Eigen::MatrixXcd> svd(
				fixture.normalized, Eigen::ComputeFullU | Eigen::ComputeFullV);
		REQUIRE(svd.info() == Eigen::Success);
		auto response = Eigen::Vector4cd{};
		auto odd_response = Eigen::Vector4cd{};
		for (Eigen::Index index = 0; index < 4; ++index) {
			auto const sigma = svd.singularValues()(index);
			response(index) = a * sigma * sigma + b;
			odd_response(index) = sigma * response(index);
		}
		auto const even_svd =
				(svd.matrixV() * response.asDiagonal() * svd.matrixV().adjoint())
						.eval();
		auto const odd_svd =
				(svd.matrixU() * odd_response.asDiagonal() * svd.matrixV().adjoint())
						.eval();
		auto const gram =
				(fixture.normalized.adjoint() * fixture.normalized).eval();
		auto const even_dense =
				(a * gram + b * Eigen::Matrix4cd::Identity()).eval();
		auto const odd_dense = (fixture.normalized * even_dense).eval();
		REQUIRE(even_svd.isApprox(even_dense, 2e-11));
		REQUIRE(odd_svd.isApprox(odd_dense, 2e-11));

		for (auto const parity : {GQSVTParity::Even, GQSVTParity::Odd}) {
			CAPTURE(parity == GQSVTParity::Even);
			auto selected = transform(fixture.source, sequence, parity);
			auto const input = logical_isometry(fixture.source.PiR);
			auto const output =
					logical_isometry(parity == GQSVTParity::Even ? fixture.source.PiR
			                                                 : fixture.source.PiL);
			auto const& expected = parity == GQSVTParity::Even ? even_svd : odd_svd;
			check_logical_reference(selected, input, output, expected);
		}
	}
}
