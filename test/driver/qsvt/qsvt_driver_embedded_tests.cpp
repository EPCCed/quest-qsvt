#include "qsvt_driver_test_helpers.hpp"

#include "detail.hpp"

#include <backend/quest_executor.hpp>
#include <encoding/block_encoding.hpp>

#include <fstream>

TEST_CASE("embedded workflow rejects every untyped classic JSON spelling",
          "[qsvt-driver][integration][qsp][json][invalid]") {
	auto sandbox = TestSandbox{"driver-test"};
	auto matrix_file = sandbox.file("matrix-json-invalid", ".h5");
	write_dense_matrix_h5(matrix_file, Eigen::Matrix2d::Identity());

	auto const invalid_payloads = std::array{
			std::string_view{R"([0.1,0.1])"},
			std::string_view{R"({"angles":[0.1,0.1]})"},
			std::string_view{R"({"convention":"unsupported","angles":[0.1,0.1]})"},
			std::string_view{R"({"convention":"pyqsp-wx-symmetric","angles":[]})"},
			std::string_view{
					R"({"convention":"pyqsp-wx-symmetric","angles":[0.1,0.2,0.3]})"},
			std::string_view{R"({"theta":[0.1,0.1]})"},
			std::string_view{
					R"({"convention":"pyqsp-wx-laurent","angles":[0.1,0.2],"lambda":0.0})"},
	};

	for (auto const payload : invalid_payloads) {
		DYNAMIC_SECTION(payload) {
			auto qsp_file = sandbox.file("qsp-json-invalid", ".json");
			auto output_file = sandbox.file("state-json-invalid", ".h5");
			std::ofstream output{qsp_file};
			REQUIRE(output.good());
			output << payload;
			output.close();

			auto const config = qsvt::driver::CliConfig{
					.matrix_path = matrix_file,
					.embedded_operator_file = std::nullopt,
					.qsp_input_path = qsp_file,
					.verbose = false,
					.quiet = true,
					.workflow = WorkflowMode::Embedded,
					.method = QSVTMethod::Classic,
					.rhs_state_file = std::nullopt,
					.state_file = std::nullopt,
					.data_state_file = std::nullopt,
					.preset_state = InitialStatePreset::Zero,
					.state_output = output_file,
					.solution_output = std::nullopt,
					.postselection = PostselectionMode::None,
					.qsp_profile = std::nullopt,
			};
			CHECK(qsvt::driver::run_simulation(config) == EXIT_FAILURE);
			CHECK_FALSE(std::filesystem::exists(output_file));
		}
	}
}

TEST_CASE("generalized workflow rejects both tagged classic phase types",
          "[qsvt-driver][integration][qsp][json][generalized]") {
	auto sandbox = TestSandbox{"driver-test"};
	auto matrix_file = sandbox.file("matrix-classic-rejected", ".h5");
	write_dense_matrix_h5(matrix_file, Eigen::Matrix2d::Identity());

	for (auto const convention : {"pyqsp-wx-symmetric", "pyqsp-wx-laurent"}) {
		DYNAMIC_SECTION(convention) {
			auto qsp_file = sandbox.file("qsp-classic-rejected", ".json");
			auto output_file = sandbox.file("state-classic-rejected", ".h5");
			test::support::ClassicPhaseJson const payload{
					.convention = convention,
					.angles = {0.3, -0.2, 0.3},
			};
			auto error =
					glz::write_file_json(payload, qsp_file.string(), std::string{});
			REQUIRE_FALSE(error);

			auto const config = qsvt::driver::CliConfig{
					.matrix_path = matrix_file,
					.embedded_operator_file = std::nullopt,
					.qsp_input_path = qsp_file,
					.verbose = false,
					.quiet = true,
					.workflow = WorkflowMode::Embedded,
					.method = QSVTMethod::Generalized,
					.rhs_state_file = std::nullopt,
					.state_file = std::nullopt,
					.data_state_file = std::nullopt,
					.preset_state = InitialStatePreset::Zero,
					.state_output = output_file,
					.solution_output = std::nullopt,
					.postselection = PostselectionMode::None,
					.qsp_profile = std::nullopt,
			};
			CHECK(qsvt::driver::run_simulation(config) == EXIT_FAILURE);
			CHECK_FALSE(std::filesystem::exists(output_file));
		}
	}
}

TEST_CASE("driver layout helpers preserve asymmetric rectangular subspaces",
          "[qsvt-driver][layout][rectangular]") {
	auto sandbox = TestSandbox{"driver-test"};
	auto oracle = Eigen::Matrix4cd::Identity().eval();
	auto left = Eigen::MatrixXcd::Zero(4, 3).eval();
	left(0, 0) = 1.0;
	left(2, 1) = 1.0;
	left(3, 2) = 1.0;
	auto right = Eigen::MatrixXcd::Zero(4, 2).eval();
	right(1, 0) = 1.0;
	right(3, 1) = 1.0;

	auto encoding = qsvt_tools::encoding::from_block_encoding(
			qsvt_tools::block_encoding::BlockEncoding<Eigen::MatrixXcd>{
					.U = std::move(oracle),
					.PiL = left,
					.PiR = right,
					.alpha = 1.0,
			});
	REQUIRE(encoding);
	constexpr auto raw_phases = std::array{0.19, 0.19};
	auto phases =
			qsp_tools::solvers::make_pyqsp_wx_symmetric_phases<double>(raw_phases);
	REQUIRE(phases);
	auto transform = qsvt_tools::create_qsvt_transform(*encoding, *phases);
	REQUIRE(transform);

	auto spec = qsvt::driver::impl::TransformSpec{
			std::in_place_type<qsvt::driver::impl::QSVTSpec>,
			qsvt::driver::impl::QSVTSpec{
					.transform = std::move(*transform),
					.presentation_phase_count = raw_phases.size(),
			}};
	auto const& input = qsvt::driver::impl::input_layout(spec);
	auto output = qsvt::driver::impl::output_layout(spec);
	REQUIRE(output);
	CHECK(input.isometry()->value().rows() == 4);
	CHECK(input.isometry()->value().cols() == 2);
	CHECK(output->get().isometry()->value().rows() == 4);
	CHECK(output->get().isometry()->value().cols() == 3);
	CHECK((input.isometry()->value() - right).norm() < 1e-14);
	CHECK((output->get().isometry()->value() - left).norm() < 1e-14);

	Eigen::Vector2cd logical_input;
	logical_input << std::complex<double>{0.3, -0.4},
			std::complex<double>{-0.2, 0.7};
	auto embedded =
			qsvt::driver::impl::embed_logical_state(input, logical_input, 3);
	REQUIRE(embedded);
	auto expected_embedded = Eigen::VectorXcd::Zero(8).eval();
	expected_embedded(2) = logical_input(0);
	expected_embedded(6) = logical_input(1);
	CHECK((*embedded - expected_embedded).norm() < 1e-14);

	auto physical_output = Eigen::VectorXcd::Zero(8).eval();
	physical_output(0) = std::complex<double>{0.11, 0.23};
	physical_output(2) = std::complex<double>{0.97, -0.31};
	physical_output(4) = std::complex<double>{-0.37, 0.41};
	physical_output(6) = std::complex<double>{0.53, -0.29};
	physical_output(7) = std::complex<double>{-0.61, 0.17};
	auto extracted =
			qsvt::driver::impl::extract_logical_state(output->get(), physical_output);
	REQUIRE(extracted);
	Eigen::Vector3cd expected_extracted;
	expected_extracted << physical_output(0), physical_output(4),
			physical_output(6);
	CHECK((*extracted - expected_extracted).norm() < 1e-14);
}

TEST_CASE("embedded workflow accepts serialized block encodings",
          "[qsvt-driver][integration][embedded][block-encoding]") {
	auto sandbox = TestSandbox{"driver-test"};
	Eigen::Matrix<double, 3, 2> const matrix =
			(Eigen::Matrix<double, 3, 2>{} << 0.75, -0.10, 0.20, 0.61, -0.42, 0.08)
					.finished();

	auto matrix_file = sandbox.file("matrix", ".h5");
	auto operator_file = sandbox.file("embedded-op", ".h5");
	auto qsp_file = sandbox.file("poly", ".json");
	auto data_file = sandbox.file("data", ".h5");

	write_dense_matrix_h5(matrix_file, matrix);
	write_block_encoding_h5(operator_file,
	                        matrix.cast<std::complex<double>>());
	write_polynomial_json(qsp_file, {0.0, 0.5},
	                      utils::reader::json::Basis::Monomial);

	Eigen::Vector2cd data_state;
	data_state << std::complex<double>{0.81, -0.12},
			std::complex<double>{0.41, 0.39};
	data_state.normalize();
	REQUIRE(
			utils::io::state_vector::write_state_vector(data_file, data_state));

	for (auto method : {QSVTMethod::Generalized, QSVTMethod::Classic}) {
		auto matrix_output = sandbox.file(method == QSVTMethod::Generalized
		                           ? "embedded-matrix-gqsvt"
		                           : "embedded-matrix-qsvt",
		                       ".h5");
		auto operator_output = sandbox.file(method == QSVTMethod::Generalized
		                             ? "embedded-operator-gqsvt"
		                             : "embedded-operator-qsvt",
		                         ".h5");

		REQUIRE(run_driver_with_data_state(matrix_file, qsp_file,
		                                   data_file, matrix_output,
		                                   PostselectionMode::None, false,
		                                   method) == EXIT_SUCCESS);
		REQUIRE(run_driver_with_embedded_operator(
								operator_file, qsp_file, data_file,
								operator_output, PostselectionMode::None, false,
								method) == EXIT_SUCCESS);

		auto matrix_state =
				utils::io::state_vector::read_state_vector(matrix_output);
		auto operator_state =
				utils::io::state_vector::read_state_vector(operator_output);
		REQUIRE(matrix_state);
		REQUIRE(operator_state);

		Eigen::VectorXcd aligned_operator =
				align_global_phase(*operator_state, *matrix_state);
		REQUIRE((aligned_operator - *matrix_state).norm() < 1e-10);
	}
}

TEST_CASE("embedded classic QSP angle JSON applies the native QSVT convention",
          "[qsvt-driver][integration][qsp]") {
	auto sandbox = TestSandbox{"driver-test"};
	Eigen::Matrix2d const identity = Eigen::Matrix2d::Identity();
	Eigen::MatrixXcd matrix_dynamic = identity.cast<std::complex<double>>();
	auto qubits_expected = qsvt::driver::detail::compute_required_qubits(
			matrix_dynamic, QSVTMethod::Classic);
	REQUIRE(qubits_expected);
	int const total_qubits = qubits_expected.value_or(0);
	REQUIRE(total_qubits > 0);
	int const total_dim = 1 << total_qubits;

	std::vector<double> const qsp_angles{
			0.23, -0.41, 0.17, -0.41, 0.23,
	};
	auto phases =
			qsp_tools::solvers::make_pyqsp_wx_symmetric_phases<double>(qsp_angles);
	REQUIRE(phases);

	auto matrix_file = sandbox.file("matrix", ".h5");
	auto qsp_file = sandbox.file("qsp", ".json");
	auto input_state_file = sandbox.file("state-in", ".h5");
	auto output_state_file = sandbox.file("state-out", ".h5");

	write_dense_matrix_h5(matrix_file, identity);
	write_qsp_angles_json(qsp_file, qsp_angles);

	Eigen::VectorXcd full_input = Eigen::VectorXcd::Zero(total_dim);
	full_input(0) = 1.0;
	REQUIRE(utils::io::state_vector::write_state_vector(input_state_file,
	                                                    full_input));

	int const rc = run_driver_with_state(
			matrix_file, qsp_file, input_state_file,
			output_state_file, PostselectionMode::None, false,
			QSVTMethod::Classic);
	REQUIRE(rc == EXIT_SUCCESS);

	auto output_state =
			utils::io::state_vector::read_state_vector(output_state_file);
	REQUIRE(output_state);

	auto transform = qsvt_tools::create_qsvt_transform(matrix_dynamic, *phases);
	REQUIRE(transform);
	Qureg qureg = createQureg(total_qubits);
	initZeroState(qureg);
	auto executed = qsvt_tools::backend::quest::QuESTExecutor{}.execute(
			transform->circuit(), qureg);
	REQUIRE(executed);
	Eigen::VectorXcd expected = qureg_amps_to_eigen(qureg);
	destroyQureg(qureg);

	auto aligned_output = align_global_phase(*output_state, expected);
	REQUIRE((aligned_output - expected).norm() < 1e-10);
}

TEST_CASE("Laurent JSON preserves non-palindromic py-qsp phase order and gauge",
          "[qsvt-driver][integration][qsp][laurent][convention]") {
	auto sandbox = TestSandbox{"driver-test"};
	Eigen::Matrix2d const matrix = (Eigen::Vector2d{0.25, -0.75}).asDiagonal();
	auto const matrix_dynamic = matrix.cast<std::complex<double>>().eval();
	std::vector<double> const angles{0.13, -0.41, 0.72, -0.08};
	auto phases =
			qsp_tools::solvers::make_pyqsp_wx_laurent_phases<double>(angles);
	REQUIRE(phases);
	auto transform = qsvt_tools::create_qsvt_transform(matrix_dynamic, *phases);
	REQUIRE(transform);

	auto const total_qubits =
			static_cast<int>(transform->circuit().shape().qubits);
	Eigen::VectorXcd input(
			static_cast<Eigen::Index>(std::size_t{1} << total_qubits));
	for (Eigen::Index index = 0; index < input.size(); ++index) {
		auto const value = static_cast<double>(index);
		input(index) =
				std::complex<double>{0.1 + 0.07 * value, -0.2 + 0.03 * value};
	}
	input.normalize();

	auto matrix_file = sandbox.file("matrix-laurent", ".h5");
	auto qsp_file = sandbox.file("qsp-laurent", ".json");
	auto input_file = sandbox.file("state-laurent-in", ".h5");
	auto output_file = sandbox.file("state-laurent-out", ".h5");
	write_dense_matrix_h5(matrix_file, matrix);
	write_laurent_angles_json(qsp_file, angles);
	REQUIRE(utils::io::state_vector::write_state_vector(input_file, input));

	REQUIRE(run_driver_with_state(matrix_file, qsp_file,
	                              input_file, output_file,
	                              PostselectionMode::None, false,
	                              QSVTMethod::Classic) == EXIT_SUCCESS);
	auto actual = utils::io::state_vector::read_state_vector(output_file);
	REQUIRE(actual);

	Qureg qureg = createQureg(total_qubits);
	std::vector<qcomp> amplitudes(static_cast<std::size_t>(input.size()));
	std::ranges::copy(input, amplitudes.begin());
	initArbitraryPureState(qureg, amplitudes.data());
	auto executed = qsvt_tools::backend::quest::QuESTExecutor{}.execute(
			transform->circuit(), qureg);
	REQUIRE(executed);
	auto expected = qureg_amps_to_eigen(qureg);
	destroyQureg(qureg);

	auto aligned = align_global_phase(*actual, expected);
	CHECK((aligned - expected).norm() < 1e-10);
}

TEST_CASE(
		"run_simulation data-state-file embedding matches full state-file "
		"embedding",
		"[qsvt-driver][integration][state][data-state-file]") {
	auto sandbox = TestSandbox{"driver-test"};
	Eigen::Matrix4d const identity = Eigen::Matrix4d::Identity();
	Eigen::MatrixXcd matrix_dynamic = identity.cast<std::complex<double>>();
	auto qubits_expected = qsvt::driver::detail::compute_required_qubits(
			matrix_dynamic, QSVTMethod::Classic);
	REQUIRE(qubits_expected);
	int const total_qubits = qubits_expected.value_or(0);
	REQUIRE(total_qubits > 0);

	std::vector<double> const qsp_angles{
			0.23, -0.41, 0.17, -0.41, 0.23,
	};

	auto matrix_file = sandbox.file("matrix", ".h5");
	auto qsp_file = sandbox.file("qsp", ".json");
	auto full_input_state_file = sandbox.file("state-in-full", ".h5");
	auto data_input_state_file = sandbox.file("state-in-data", ".h5");
	auto output_from_full_state = sandbox.file("state-out-full", ".h5");
	auto output_from_data_state = sandbox.file("state-out-data", ".h5");

	write_dense_matrix_h5(matrix_file, identity);
	write_qsp_angles_json(qsp_file, qsp_angles);

	Eigen::VectorXcd data_state(4);
	data_state << std::complex<double>{0.18257419, 0.0},
			std::complex<double>{0.36514837, 0.0},
			std::complex<double>{0.54772256, 0.0},
			std::complex<double>{0.73029674, 0.0};
	data_state.normalize();
	REQUIRE(utils::io::state_vector::write_state_vector(
			data_input_state_file, data_state));

	auto full_input = embed_classic_input(data_state, total_qubits);
	REQUIRE(utils::io::state_vector::write_state_vector(
			full_input_state_file, full_input));

	int const rc_full = run_driver_with_state(
			matrix_file, qsp_file, full_input_state_file,
			output_from_full_state, PostselectionMode::None, false,
			QSVTMethod::Classic);
	REQUIRE(rc_full == EXIT_SUCCESS);

	int const rc_data = run_driver_with_data_state(
			matrix_file, qsp_file, data_input_state_file,
			output_from_data_state, PostselectionMode::None, false,
			QSVTMethod::Classic);
	REQUIRE(rc_data == EXIT_SUCCESS);

	auto out_full =
			utils::io::state_vector::read_state_vector(output_from_full_state);
	auto out_data =
			utils::io::state_vector::read_state_vector(output_from_data_state);
	REQUIRE(out_full);
	REQUIRE(out_data);
	auto aligned_data = align_global_phase(*out_data, *out_full);
	REQUIRE((aligned_data - *out_full).norm() < 1e-10);
}

TEST_CASE(
		"run_simulation honors explicit postselection rejection for classic QSP "
		"angle input",
		"[qsvt-driver][integration][qsp][postselection]") {
	auto sandbox = TestSandbox{"driver-test"};
	Eigen::Matrix2d const identity = Eigen::Matrix2d::Identity();
	Eigen::MatrixXcd matrix_dynamic = identity.cast<std::complex<double>>();
	auto qubits_expected = qsvt::driver::detail::compute_required_qubits(
			matrix_dynamic, QSVTMethod::Classic);
	REQUIRE(qubits_expected);
	int const total_qubits = qubits_expected.value_or(0);
	REQUIRE(total_qubits > 0);

	auto matrix_file = sandbox.file("matrix", ".h5");
	auto qsp_file = sandbox.file("qsp", ".json");
	auto input_state_file = sandbox.file("state-in", ".h5");
	auto output_none = sandbox.file("state-out-none", ".h5");
	auto output_odd = sandbox.file("state-out-odd", ".h5");
	write_dense_matrix_h5(matrix_file, identity);
	write_qsp_angles_json(qsp_file, {0.3, -0.2, 0.3});
	Eigen::VectorXcd input_state = Eigen::VectorXcd::Zero(1 << total_qubits);
	input_state(0) = std::complex<double>{1.0, 0.0};
	REQUIRE(utils::io::state_vector::write_state_vector(input_state_file,
	                                                    input_state));

	int const rc_none = run_driver_with_state(
			matrix_file, qsp_file, input_state_file, output_none,
			PostselectionMode::None, false, QSVTMethod::Classic);
	REQUIRE(rc_none == EXIT_SUCCESS);

	int const rc_odd = run_driver_with_state(
			matrix_file, qsp_file, input_state_file, output_odd,
			PostselectionMode::Odd, false, QSVTMethod::Classic);
	REQUIRE(rc_odd == EXIT_FAILURE);
}
