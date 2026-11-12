#include "support/standard_qsvt_reference.hpp"

#include <backend/quest_executor.hpp>
#include <standard_qsvt.hpp>

#include "qsp_oracles.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <Eigen/Core>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

namespace reference = test::standard_qsvt_reference;
using qsvt_tools::QSVTTransform;
using qsvt_tools::TransformBuildError;
using qsvt_tools::backend::quest::QuESTExecutor;
using qsvt_tools::block_encoding::BlockEncoding;
using TransformResult = std::expected<QSVTTransform, TransformBuildError>;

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

auto scalar_encoding(double x) -> BlockEncoding<Eigen::MatrixXcd> {
	auto const complement = std::sqrt(std::max(0.0, 1.0 - x * x));
	Eigen::MatrixXcd oracle(2, 2);
	oracle << x, complement, complement, -x;
	Eigen::MatrixXcd isometry = Eigen::MatrixXcd::Zero(2, 1);
	isometry(0, 0) = 1.0;
	return {.U = std::move(oracle),
	        .PiL = isometry,
	        .PiR = std::move(isometry),
	        .alpha = 1.0};
}

auto asymmetric_encoding() -> BlockEncoding<Eigen::MatrixXcd> {
	Eigen::MatrixXcd oracle = Eigen::Matrix4cd::Zero();
	oracle(1, 0) = 1.0;
	oracle(2, 1) = 1.0;
	oracle(3, 2) = 1.0;
	oracle(0, 3) = 1.0;
	Eigen::MatrixXcd left = Eigen::MatrixXcd::Zero(4, 1);
	left(0, 0) = 1.0;
	Eigen::MatrixXcd right = Eigen::MatrixXcd::Zero(4, 1);
	right(2, 0) = 1.0;
	return {.U = std::move(oracle),
	        .PiL = std::move(left),
	        .PiR = std::move(right),
	        .alpha = 1.0};
}

auto interior_rectangular_encoding(Eigen::MatrixXcd const& matrix, double alpha)
		-> BlockEncoding<Eigen::MatrixXcd> {
	auto const normalized = (matrix / alpha).eval();
	auto const rows = matrix.rows();
	auto const columns = matrix.cols();
	auto left_root = qsvt_tools::block_encoding::matrix_sqrt(
			(Eigen::MatrixXcd::Identity(rows, rows) -
	     normalized * normalized.adjoint())
					.eval());
	auto right_root = qsvt_tools::block_encoding::matrix_sqrt(
			(Eigen::MatrixXcd::Identity(columns, columns) -
	     normalized.adjoint() * normalized)
					.eval());
	REQUIRE(left_root.has_value());
	REQUIRE(right_root.has_value());

	auto const canonical_dimension = rows + columns;
	auto const ambient_dimension = static_cast<Eigen::Index>(
			std::bit_ceil(static_cast<std::uint64_t>(canonical_dimension)));
	auto oracle =
			Eigen::MatrixXcd::Identity(ambient_dimension, ambient_dimension).eval();
	oracle.block(0, 0, rows, columns) = normalized;
	oracle.block(0, columns, rows, rows) = *left_root;
	oracle.block(rows, 0, columns, columns) = *right_root;
	oracle.block(rows, columns, columns, rows) = -normalized.adjoint();

	Eigen::MatrixXcd left = Eigen::MatrixXcd::Zero(ambient_dimension, rows);
	Eigen::MatrixXcd right = Eigen::MatrixXcd::Zero(ambient_dimension, columns);
	left.topRows(rows).setIdentity();
	right.topRows(columns).setIdentity();
	return {.U = std::move(oracle),
	        .PiL = std::move(left),
	        .PiR = std::move(right),
	        .alpha = alpha};
}

auto create_transform(
		qsvt_tools::encoding::ProjectedUnitaryEncodingCircuit const& encoding,
		test::oracles::PyQSPConventionCase const& fixture) -> TransformResult {
	if (fixture.convention == "pyqsp-wx-symmetric") {
		auto phases = qsp_tools::solvers::make_pyqsp_wx_symmetric_phases<double>(
				fixture.angles);
		if (!phases) {
			return std::unexpected{TransformBuildError{
					.code = qsvt_tools::TransformBuildErrorCode::invalid_phase_sequence,
					.cause = std::monostate{},
					.detail = "fixture symmetric phases were rejected"}};
		}
		return qsvt_tools::create_qsvt_transform(encoding, *phases);
	}
	auto phases =
			qsp_tools::solvers::make_pyqsp_wx_laurent_phases<double>(fixture.angles);
	if (!phases) {
		return std::unexpected{TransformBuildError{
				.code = qsvt_tools::TransformBuildErrorCode::invalid_phase_sequence,
				.cause = std::monostate{},
				.detail = "fixture Laurent phases were rejected"}};
	}
	return qsvt_tools::create_qsvt_transform(encoding, *phases);
}

auto create_transform(Eigen::MatrixXcd const& matrix,
                      test::oracles::PyQSPConventionCase const& fixture)
		-> TransformResult {
	if (fixture.convention == "pyqsp-wx-symmetric") {
		auto phases = qsp_tools::solvers::make_pyqsp_wx_symmetric_phases<double>(
				fixture.angles);
		if (!phases) {
			return std::unexpected{TransformBuildError{
					.code = qsvt_tools::TransformBuildErrorCode::invalid_phase_sequence,
					.cause = std::monostate{},
					.detail = "fixture symmetric phases were rejected"}};
		}
		return qsvt_tools::create_qsvt_transform(matrix, *phases);
	}
	auto phases =
			qsp_tools::solvers::make_pyqsp_wx_laurent_phases<double>(fixture.angles);
	if (!phases) {
		return std::unexpected{TransformBuildError{
				.code = qsvt_tools::TransformBuildErrorCode::invalid_phase_sequence,
				.cause = std::monostate{},
				.detail = "fixture Laurent phases were rejected"}};
	}
	return qsvt_tools::create_qsvt_transform(matrix, *phases);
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
		Eigen::VectorXcd input = Eigen::VectorXcd::Zero(dimension);
		input(column) = 1.0;
		result.col(column) = execute_state(circuit, input);
	}
	return result;
}

auto effective_block(QSVTTransform const& transform) -> Eigen::MatrixXcd {
	auto const input_dimension =
			transform.input_layout()->isometry()->value().cols();
	auto const output_dimension =
			transform.output_layout()->isometry()->value().cols();
	auto result = Eigen::MatrixXcd{output_dimension, input_dimension};
	auto prepared = QuESTExecutor{}.prepare(transform.circuit());
	REQUIRE(prepared.has_value());
	auto owner =
			ScopedQureg{static_cast<int>(transform.circuit().shape().qubits)};
	for (Eigen::Index column = 0; column < input_dimension; ++column) {
		Eigen::VectorXcd logical = Eigen::VectorXcd::Zero(input_dimension);
		logical(column) = 1.0;
		auto input = reference::embed(*transform.input_layout(), logical,
		                              transform.circuit().shape().qubits);
		auto values = std::vector<qcomp>{};
		values.reserve(static_cast<std::size_t>(input.size()));
		std::ranges::transform(input, std::back_inserter(values),
		                       [](std::complex<double> value) {
														 return qcomp{value.real(), value.imag()};
													 });
		setQuregAmps(owner.get(), 0, values);
		auto executed = prepared->execute(owner.get());
		REQUIRE(executed.has_value());
		auto const raw = getQuregAmps(owner.get(), 0, owner.get().numAmps);
		auto physical = Eigen::VectorXcd{static_cast<Eigen::Index>(raw.size())};
		std::ranges::transform(raw, physical.begin(), [](qcomp value) {
			return std::complex<double>{std::real(value), std::imag(value)};
		});
		result.col(column) =
				reference::extract(*transform.output_layout(), physical);
	}
	return result;
}

auto find_case(test::oracles::PyQSPConventionFixture const& fixture,
               std::string_view convention,
               std::string_view name)
		-> test::oracles::PyQSPConventionCase const& {
	auto const found =
			std::ranges::find_if(fixture.cases, [&](auto const& entry) {
				return entry.convention == convention && entry.name == name;
			});
	REQUIRE(found != fixture.cases.end());
	return *found;
}

struct OperatorCase final {
	std::string name;
	Eigen::MatrixXcd matrix;
	std::string_view convention;
	std::string_view fixture_name;
};

auto operator_cases() -> std::vector<OperatorCase> {
	Eigen::MatrixXcd square(2, 2);
	square << std::complex<double>{0.61, 0.13}, std::complex<double>{-0.08, 0.17},
			std::complex<double>{0.21, -0.19}, std::complex<double>{0.34, 0.07};
	Eigen::MatrixXcd tall(2, 1);
	tall << std::complex<double>{0.3, 0.4}, std::complex<double>{-0.2, 0.1};
	Eigen::MatrixXcd wide(1, 2);
	wide << std::complex<double>{0.2, 0.1}, std::complex<double>{-0.4, 0.3};
	Eigen::MatrixXcd rank_deficient(2, 2);
	rank_deficient << std::complex<double>{0.6, 0.2},
			std::complex<double>{0.1, -0.3}, 0.0, 0.0;
	auto zero = Eigen::MatrixXcd::Zero(2, 2).eval();
	Eigen::MatrixXcd near_unit = Eigen::Matrix2cd::Zero();
	near_unit(0, 0) = 1.0;
	near_unit(1, 1) = 0.999999;
	return {
			{"square degree zero", square, "pyqsp-wx-symmetric", "constant"},
			{"square odd monomial", square, "pyqsp-wx-symmetric", "monomial_x"},
			{"square even monomial", square, "pyqsp-wx-laurent", "monomial_x2"},
			{"square multiterm odd", square, "pyqsp-wx-laurent", "multiterm_odd"},
			{"square multiterm even", square, "pyqsp-wx-symmetric", "multiterm_even"},
			{"tall odd", tall, "pyqsp-wx-symmetric", "monomial_x"},
			{"tall even", tall, "pyqsp-wx-laurent", "monomial_x2"},
			{"wide degree zero", wide, "pyqsp-wx-symmetric", "constant"},
			{"wide odd", wide, "pyqsp-wx-laurent", "multiterm_odd"},
			{"wide even nullspace", wide, "pyqsp-wx-symmetric", "multiterm_even"},
			{"rank deficient even", rank_deficient, "pyqsp-wx-laurent",
	     "monomial_x2"},
			{"zero degree zero", zero, "pyqsp-wx-symmetric", "constant"},
			{"zero odd", zero, "pyqsp-wx-symmetric", "monomial_x"},
			{"zero even", zero, "pyqsp-wx-laurent", "multiterm_even"},
			{"clustered near unit", near_unit, "pyqsp-wx-symmetric",
	     "multiterm_even"},
	};
}

auto independently_pad(Eigen::MatrixXcd const& matrix) -> Eigen::MatrixXcd {
	auto const rows = static_cast<Eigen::Index>(
			std::bit_ceil(static_cast<std::uint64_t>(matrix.rows())));
	auto const columns = static_cast<Eigen::Index>(
			std::bit_ceil(static_cast<std::uint64_t>(matrix.cols())));
	auto padded = Eigen::MatrixXcd::Zero(rows, columns).eval();
	padded.topLeftCorner(matrix.rows(), matrix.cols()) = matrix;
	return padded;
}

}  // namespace

TEST_CASE(
		"all py-qsp 0.2.0 fixtures execute with their public response semantics",
		"[qsvt_transforms][standard][quest][pyqsp]") {
	auto fixture = test::oracles::load_pyqsp_conventions();
	REQUIRE(fixture.has_value());
	REQUIRE(fixture->pyqsp_version == "0.2.0");
	REQUIRE(fixture->cases.size() == 12U);

	for (auto const& fixture_case : fixture->cases) {
		CAPTURE(fixture_case.name, fixture_case.convention, fixture_case.degree);
		auto const symmetric = fixture_case.convention == "pyqsp-wx-symmetric";
		for (auto const& sample : fixture_case.samples) {
			CAPTURE(sample.x, sample.value);
			auto const raw_reference =
					reference::raw_response(fixture_case.angles, symmetric, sample.x);
			CHECK(raw_reference == Catch::Approx(sample.value).margin(2e-12));

			auto encoding =
					qsvt_tools::encoding::from_block_encoding(scalar_encoding(sample.x));
			REQUIRE(encoding.has_value());
			auto transform = create_transform(*encoding, fixture_case);
			REQUIRE(transform.has_value());
			Eigen::VectorXcd input = Eigen::VectorXcd::Zero(4);
			input(0) = 1.0;
			auto const output = execute_state(transform->circuit(), input);
			CHECK(output(0).real() == Catch::Approx(sample.value).margin(2e-10));
			CHECK(output(0).imag() == Catch::Approx(0.0).margin(2e-10));
		}
	}
}

TEST_CASE(
		"QuEST full-unitary execution preserves projector side and phase order",
		"[qsvt_transforms][standard][quest][phase_order]") {
	auto source = asymmetric_encoding();
	auto encoding = qsvt_tools::encoding::from_block_encoding(source);
	REQUIRE(encoding.has_value());
	for (auto const& raw :
	     {std::vector{0.37}, std::vector{0.17, -0.41, 0.73, 1.19}}) {
		CAPTURE(raw.size());
		auto phases = qsp_tools::solvers::make_pyqsp_wx_laurent_phases<double>(raw);
		REQUIRE(phases.has_value());
		auto transform = qsvt_tools::create_qsvt_transform(*encoding, *phases);
		REQUIRE(transform.has_value());

		auto const actual = execute_full_unitary(transform->circuit());
		auto const expected =
				reference::full_transform(source.U, source.PiL, source.PiR, raw, true);
		CAPTURE(reference::max_error(actual, expected));
		CHECK(actual.isApprox(expected, 2e-11));
	}
}

TEST_CASE("large symmetric Wx phases retain their executed response",
          "[qsvt_transforms][standard][quest][large_angle]") {
	std::array const raw{1e20};
	auto phases = qsp_tools::solvers::make_pyqsp_wx_symmetric_phases<double>(raw);
	REQUIRE(phases.has_value());
	auto encoding = qsvt_tools::encoding::from_block_encoding(scalar_encoding(0.3));
	REQUIRE(encoding.has_value());
	auto transform = qsvt_tools::create_qsvt_transform(*encoding, *phases);
	REQUIRE(transform.has_value());
	Eigen::VectorXcd input = Eigen::VectorXcd::Zero(4);
	input(0) = 1.0;
	auto const output = execute_state(transform->circuit(), input);
	auto const expected = reference::raw_response(raw, true, 0.3);
	CHECK(output(0).real() == Catch::Approx(expected).margin(2e-12));
	CHECK(output(0).imag() == Catch::Approx(0.0).margin(2e-12));
	CHECK(std::ranges::equal(phases->values(), raw));
}

TEST_CASE("standard QSVT effective blocks match direct full-SVD references",
          "[qsvt_transforms][standard][quest][svd][rectangular]") {
	auto fixture = test::oracles::load_pyqsp_conventions();
	REQUIRE(fixture.has_value());
	for (auto const& sample : operator_cases()) {
		CAPTURE(sample.name, sample.matrix.rows(), sample.matrix.cols());
		auto const& phases =
				find_case(*fixture, sample.convention, sample.fixture_name);
		auto transform = create_transform(sample.matrix, phases);
		REQUIRE(transform.has_value());
		auto const actual = effective_block(*transform);
		auto const expected = reference::svd_transform(
				sample.matrix, transform->normalization(), phases.angles,
				phases.convention == "pyqsp-wx-symmetric");
		CAPTURE(reference::max_error(actual, expected));
		CHECK(actual.rows() == expected.rows());
		CHECK(actual.cols() == expected.cols());
		CHECK(actual.isApprox(expected, 5e-10));
	}
}

TEST_CASE("near-unit standard QSVT preserves independent full and SVD actions",
          "[qsvt_transforms][standard][quest][svd][psd_endpoint]") {
	auto const near_unit = 1.0 - 0x1p-44;
	Eigen::MatrixXcd matrix(2, 2);
	matrix << 0.0, std::complex<double>{0.0, 1.0}, near_unit, 0.0;

	// Analytic completion for this matrix, independent of production roots.
	// The exact unit singular value has zero complement; the other binary64
	// squared deficit is 2^-43 and must produce a nonzero ambient amplitude.
	auto const complement = std::sqrt(0x1p-43);
	Eigen::Matrix4cd oracle;
	oracle << 0.0, std::complex<double>{0.0, 1.0}, 0.0, 0.0, near_unit, 0.0, 0.0,
			complement, complement, 0.0, 0.0, -near_unit, 0.0, 0.0,
			std::complex<double>{0.0, 1.0}, 0.0;
	Eigen::MatrixXcd isometry = Eigen::MatrixXcd::Zero(4, 2);
	isometry.topRows(2).setIdentity();

	for (auto const& raw :
	     {std::vector{0.17, -0.41}, std::vector{0.17, -0.41, 0.73},
	      std::vector{0.17, -0.41, 0.73, 1.19}}) {
		CAPTURE(raw.size());
		auto const phases =
				qsp_tools::solvers::make_pyqsp_wx_laurent_phases<double>(raw);
		REQUIRE(phases.has_value());
		auto const transform = qsvt_tools::create_qsvt_transform(matrix, *phases);
		REQUIRE(transform.has_value());
		CHECK(transform->normalization() == 1.0);

		auto const full_actual = execute_full_unitary(transform->circuit());
		auto const full_expected =
				reference::full_transform(oracle, isometry, isometry, raw, true);
		CHECK(reference::max_error(full_actual, full_expected) < 2e-12);

		auto const block_actual = effective_block(*transform);
		auto const block_expected =
				reference::svd_transform(matrix, 1.0, raw, false);
		CHECK(reference::max_error(block_actual, block_expected) < 2e-12);
	}
}

TEST_CASE("standard QSVT padded layouts match explicit padded SVD references",
          "[qsvt_transforms][standard][quest][svd][padding]") {
	auto fixture = test::oracles::load_pyqsp_conventions();
	REQUIRE(fixture.has_value());
	Eigen::MatrixXcd tall(3, 2);
	tall << std::complex<double>{0.31, 0.07}, std::complex<double>{-0.08, 0.12},
			std::complex<double>{0.14, -0.19}, std::complex<double>{0.27, 0.04},
			std::complex<double>{-0.11, 0.16}, std::complex<double>{0.05, -0.09};
	Eigen::MatrixXcd wide(2, 3);
	wide << std::complex<double>{0.23, -0.06}, std::complex<double>{0.07, 0.15},
			std::complex<double>{-0.18, 0.11}, std::complex<double>{0.09, 0.17},
			std::complex<double>{0.21, -0.13}, std::complex<double>{-0.04, 0.08};

	struct PaddingCase final {
		std::string_view name;
		Eigen::MatrixXcd const* matrix;
		std::string_view convention;
		std::string_view fixture_name;
	};
	auto const cases = std::array{
			PaddingCase{"tall padded odd", &tall, "pyqsp-wx-symmetric", "monomial_x"},
			PaddingCase{"tall padded even", &tall, "pyqsp-wx-laurent",
	                "multiterm_even"},
			PaddingCase{"wide padded odd", &wide, "pyqsp-wx-laurent",
	                "multiterm_odd"},
			PaddingCase{"wide padded even nullspace", &wide, "pyqsp-wx-symmetric",
	                "multiterm_even"},
	};

	for (auto const& sample : cases) {
		CAPTURE(sample.name, sample.matrix->rows(), sample.matrix->cols());
		auto const& phases =
				find_case(*fixture, sample.convention, sample.fixture_name);
		auto transform = create_transform(*sample.matrix, phases);
		REQUIRE(transform.has_value());
		auto const padded = independently_pad(*sample.matrix);
		CHECK(transform->input_layout()->isometry()->value().cols() ==
		      padded.cols());
		auto const even_degree =
				(static_cast<std::size_t>(phases.degree) % 2U) == 0U;
		CHECK(transform->output_layout()->isometry()->value().cols() ==
		      (even_degree ? padded.cols() : padded.rows()));
		auto const actual = effective_block(*transform);
		auto const expected = reference::svd_transform(
				padded, transform->normalization(), phases.angles,
				phases.convention == "pyqsp-wx-symmetric");
		CAPTURE(reference::max_error(actual, expected));
		CHECK(actual.isApprox(expected, 5e-10));
	}
}

TEST_CASE("rectangular standard QSVT covers interior singular values",
          "[qsvt_transforms][standard][quest][svd][rectangular]"
          "[interior]") {
	auto fixture = test::oracles::load_pyqsp_conventions();
	REQUIRE(fixture.has_value());
	Eigen::MatrixXcd tall(2, 1);
	tall << std::complex<double>{0.3, 0.4}, std::complex<double>{-0.2, 0.1};
	Eigen::MatrixXcd wide(1, 2);
	wide << std::complex<double>{0.2, 0.1}, std::complex<double>{-0.4, 0.3};

	struct InteriorCase final {
		std::string_view name;
		Eigen::MatrixXcd const* matrix;
		double alpha;
		std::string_view convention;
		std::string_view fixture_name;
	};
	auto const cases = std::array{
			InteriorCase{"tall odd interior", &tall, 1.25, "pyqsp-wx-symmetric",
	                 "monomial_x"},
			InteriorCase{"tall even interior", &tall, 1.25, "pyqsp-wx-laurent",
	                 "multiterm_even"},
			InteriorCase{"wide odd interior", &wide, 1.40, "pyqsp-wx-laurent",
	                 "multiterm_odd"},
			InteriorCase{"wide even interior", &wide, 1.40, "pyqsp-wx-symmetric",
	                 "multiterm_even"},
	};

	for (auto const& sample : cases) {
		CAPTURE(sample.name, sample.alpha);
		auto const normalized_singular_value = sample.matrix->norm() / sample.alpha;
		REQUIRE(normalized_singular_value > 0.0);
		REQUIRE(normalized_singular_value < 1.0);
		auto encoding = qsvt_tools::encoding::from_block_encoding(
				interior_rectangular_encoding(*sample.matrix, sample.alpha));
		REQUIRE(encoding.has_value());
		auto const& phases =
				find_case(*fixture, sample.convention, sample.fixture_name);
		auto transform = create_transform(*encoding, phases);
		REQUIRE(transform.has_value());
		auto const actual = effective_block(*transform);
		auto const expected =
				reference::svd_transform(*sample.matrix, sample.alpha, phases.angles,
		                             phases.convention == "pyqsp-wx-symmetric");
		CAPTURE(reference::max_error(actual, expected));
		CHECK(actual.isApprox(expected, 5e-10));
	}
}

TEST_CASE("prepared standard QSVT compiles each used oracle orientation once",
          "[qsvt_transforms][standard][quest][prepared][cache]") {
	auto encoding =
			qsvt_tools::encoding::from_block_encoding(asymmetric_encoding());
	REQUIRE(encoding.has_value());
	for (auto const [degree, expected_compilations] :
	     std::array{std::pair{0U, 0U}, std::pair{1U, 1U}, std::pair{3U, 2U}}) {
		CAPTURE(degree);
		auto raw = std::vector<double>(degree + 1U, 0.21);
		auto phases = qsp_tools::solvers::make_pyqsp_wx_laurent_phases<double>(raw);
		REQUIRE(phases.has_value());
		auto transform = qsvt_tools::create_qsvt_transform(*encoding, *phases);
		REQUIRE(transform.has_value());
		auto prepared = QuESTExecutor{}.prepare(transform->circuit());
		REQUIRE(prepared.has_value());
		auto const stats = prepared->stats();
		CHECK(stats.native_matrix_compilations == expected_compilations);
		CHECK(stats.live_native_handles == expected_compilations);

		auto owner =
				ScopedQureg{static_cast<int>(transform->circuit().shape().qubits)};
		initZeroState(owner.get());
		auto executed = prepared->execute(owner.get());
		REQUIRE(executed.has_value());
		CHECK(prepared->stats().native_matrix_compilations ==
		      expected_compilations);
	}
}
