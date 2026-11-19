#include "detail.hpp"

#include <algorithm>

#include <config/config.hpp>

namespace qsvt::driver {
using namespace impl;

auto parse_init_state(std::string_view name)
		-> std::optional<InitialStatePreset> {
	using enum InitialStatePreset;
	if (name == "zero") {
		return Zero;
	}
	if (name == "plus") {
		return Plus;
	}
	if (name == "random") {
		return Random;
	}
	return std::nullopt;
}

auto init_state_label(InitialStatePreset preset) -> std::string_view {
	using enum InitialStatePreset;
	switch (preset) {
		case Zero:
			return "zero";
		case Plus:
			return "plus";
		case Random:
			return "random";
	}
	return "unknown";
}

auto parse_postselection(std::string_view name)
		-> std::optional<PostselectionMode> {
	auto parsed = driver_common::parse_postselection(name);
	if (!parsed) {
		return std::nullopt;
	}
	switch (*parsed) {
		case driver_common::PostselectionMode::Auto:
			return PostselectionMode::Auto;
		case driver_common::PostselectionMode::None:
			return PostselectionMode::None;
		case driver_common::PostselectionMode::Odd:
			return PostselectionMode::Odd;
		case driver_common::PostselectionMode::Even:
			return PostselectionMode::Even;
	}
	return std::nullopt;
}

auto postselection_label(PostselectionMode mode) -> std::string_view {
	return driver_common::postselection_label(
			static_cast<driver_common::PostselectionMode>(mode));
}

auto parse_method(std::string_view name) -> std::optional<QSVTMethod> {
	if (name == "generalized") {
		return QSVTMethod::Generalized;
	}
	if (name == "classic") {
		return QSVTMethod::Classic;
	}
	return std::nullopt;
}

auto method_label(QSVTMethod method) -> std::string_view {
	switch (method) {
		case QSVTMethod::Generalized:
			return "generalized";
		case QSVTMethod::Classic:
			return "classic";
	}
	return "unknown";
}

auto parse_generalized_strategy(std::string_view name)
		-> std::optional<qsvt_tools::GQSVTStrategy> {
	using enum qsvt_tools::GQSVTStrategy;
	if (name == "auto") {
		return Auto;
	}
	if (name == "direct-hermitian") {
		return DirectHermitian;
	}
	if (name == "hermitianized") {
		return Hermitianized;
	}
	if (name == "multiplication") {
		return Multiplication;
	}
	return std::nullopt;
}

auto generalized_strategy_label(qsvt_tools::GQSVTStrategy strategy)
		-> std::string_view {
	return gqsvt_strategy_label(strategy);
}

namespace detail {

auto convert_to_dense(MatrixVariant const& variant) -> Eigen::MatrixXcd {
	return driver_common::matrix_to_dense(variant);
}

auto compute_required_qubits(Eigen::Index block_dimension, QSVTMethod method)
		-> std::expected<int, std::string> {
	auto const block_dimension_u64 = static_cast<std::uint64_t>(block_dimension);

	if (!std::has_single_bit(block_dimension_u64)) {
		auto const message = fmt::format(
				"Block-encoding dimension {} is not a power of two; cannot construct a "
				"{} QSVT circuit.",
				block_dimension, method_label(method));
		return std::unexpected(message);
	}

	int const query_qubits = std::countr_zero(block_dimension_u64);
	if (method == QSVTMethod::Generalized) {
		return query_qubits + 2;
	}
	return query_qubits + 1;
}

auto compute_required_qubits(Eigen::MatrixXcd const& matrix, QSVTMethod method)
		-> std::expected<int, std::string> {
	auto const geometry = describe_matrix_geometry(matrix);
	if (auto qubits = compute_required_qubits(geometry.block_dimension, method);
	    !qubits) {
		return std::unexpected(fmt::format(
				"Block-encoding dimension {} (rows {}, cols {}) is not a power of two "
				"after padding; cannot construct a {} QSVT circuit.",
				geometry.block_dimension, geometry.padded_rows, geometry.padded_cols,
				method_label(method)));
	} else {
		return qubits;
	}
}

}  // namespace detail

namespace {

[[nodiscard]] auto normalize_extracted_direction(Eigen::VectorXcd direction)
		-> std::expected<Eigen::VectorXcd, std::string> {
	if (direction.size() > 0 && direction.allFinite()) {
		auto const largest_component = [](std::complex<double> amplitude) {
			return std::max(std::abs(amplitude.real()), std::abs(amplitude.imag()));
		};
		double const scale = direction.unaryExpr(largest_component).maxCoeff();
		if (scale > 0.0) {
			// A finite nonzero response can be arbitrarily small. Remove its
			// magnitude before applying the physical-solution norm cutoff.
			direction = direction.unaryExpr([scale](std::complex<double> amplitude) {
				return std::complex<double>{amplitude.real() / scale,
				                            amplitude.imag() / scale};
			});
		}
	}
	return normalize_solution(std::move(direction));
}

[[nodiscard]] auto reconstruct_physical_solution(
		Eigen::VectorXcd const& extracted,
		double rhs_norm,
		double sigma_max,
		double reciprocal_scale)
		-> std::expected<Eigen::VectorXcd, std::string> {
	int rhs_exponent{};
	int sigma_exponent{};
	int reciprocal_exponent{};
	double const rhs_fraction = std::frexp(rhs_norm, &rhs_exponent);
	double const sigma_fraction = std::frexp(sigma_max, &sigma_exponent);
	double const reciprocal_fraction =
			std::frexp(reciprocal_scale, &reciprocal_exponent);
	double const fraction = rhs_fraction / (sigma_fraction * reciprocal_fraction);
	int const exponent = rhs_exponent - sigma_exponent - reciprocal_exponent;
	auto const scale_component = [=](double value) {
		int component_exponent{};
		double const component_fraction = std::frexp(value, &component_exponent);
		return std::scalbn(component_fraction * fraction,
		                   component_exponent + exponent);
	};
	// Keep every intermediate in the normal range; only the final scalbn may
	// produce a subnormal physical component.
	Eigen::VectorXcd solution =
			extracted.unaryExpr([&](std::complex<double> amplitude) {
				return std::complex<double>{scale_component(amplitude.real()),
				                            scale_component(amplitude.imag())};
			});
	auto const has_nonzero_component = [](Eigen::VectorXcd const& vector) {
		return std::ranges::any_of(vector, [](std::complex<double> amplitude) {
			return amplitude != std::complex<double>{};
		});
	};
	// Individual components may round to zero at the subnormal boundary.
	// Reject non-finite output or loss of the entire nonzero physical vector.
	if (!solution.allFinite() ||
	    (!has_nonzero_component(solution) && has_nonzero_component(extracted))) {
		return std::unexpected(
				"Physical solution is outside the representable floating-point range");
	}
	return solution;
}

template <typename Execution>
[[nodiscard]] auto synthesize_transform_spec(
		Execution& execution,
		CliConfig const& config,
		std::optional<json_input> const& qsp_payload,
		std::optional<inverse_selection> const& inverse_plan,
		OperatorInput const& operator_input)
		-> std::expected<TransformSpec, std::string> {
	if (config.method == QSVTMethod::Generalized) {
		auto spec_expected =
				qsp_payload ? make_gqsvt_spec(execution, *qsp_payload, operator_input,
				                              config.workflow, config.postselection,
				                              config.generalized_strategy)
				: inverse_plan
		        ? inverse_gqsvt_spec(execution, *inverse_plan, operator_input,
		                             config.generalized_strategy)
		        : std::expected<GQSVTSpec, DriverError>{
									std::unexpected{DriverError{"No QSP payload was selected"}}};
		if (!spec_expected) {
			return std::unexpected(format_driver_error(spec_expected.error()));
		}
		return TransformSpec{std::in_place_type<GQSVTSpec>,
		                     std::move(*spec_expected)};
	}

	auto payload_expected =
			qsp_payload    ? resolve_classic_payload(execution, *qsp_payload)
			: inverse_plan ? classic_inverse_payload(execution, *inverse_plan)
			               : std::expected<ClassicPayload, std::string>{
													 std::unexpected{"No QSP payload was selected"}};
	if (!payload_expected) {
		return std::unexpected(std::move(payload_expected.error()));
	}
	auto spec_expected = build_qsvt_spec(operator_input, *payload_expected,
	                                      config.workflow, config.postselection);
	if (!spec_expected) {
		return std::unexpected(format_driver_error(spec_expected.error()));
	}
	return TransformSpec{std::in_place_type<QSVTSpec>, std::move(*spec_expected)};
}

#if defined(QUEST_QSVT_ENABLE_CALIPER_PROFILING)
[[nodiscard]] auto profile_case_id(
		CliConfig const& config,
		std::optional<inverse_selection> const& inverse_plan) -> std::string {
	if (inverse_plan && !inverse_plan->families.empty()) {
		return std::string{inverse_plan->families.front().get().id};
	}
	if (config.qsp_input_path) {
		return config.qsp_input_path->filename().string();
	}
	return "qsp-payload";
}

[[nodiscard]] auto synthesize_profiled_transform(
		driver_common::QspExecutionOwner& execution,
		CliConfig const& config,
		std::optional<json_input> const& qsp_payload,
		std::optional<inverse_selection> const& inverse_plan,
		OperatorInput const& operator_input,
		std::size_t mpi_rank,
		std::size_t mpi_size) -> std::expected<TransformSpec, std::string> {
	auto ready = execution.ensure_started();
	if (!ready) {
		return std::unexpected(
				fmt::format("QSP execution infrastructure failed: {}", ready.error()));
	}

	auto const& evidence = execution.evidence();
	auto profile = driver_common::profiling::ProfileSession::start(
			driver_common::profiling::ProfileRequest{
					.configuration = config.qsp_profile->configuration,
					.output = config.qsp_profile->output,
					.build_id = fmt::format("{}-{}", quest_qsvt::cmake::project_version,
					                        quest_qsvt::cmake::git_sha),
					.run_id = fmt::format(
							"{}-{}",
							config.workflow == WorkflowMode::Solve ? "solve" : "embedded",
							method_label(config.method)),
					.case_id = profile_case_id(config, inverse_plan),
					.scope = "qsvt-qsp-synthesis",
					.backend =
							execution.scheduled() ? "hpx-executor" : "sequenced-executor",
					.attempt = "ordered-graph",
					.requested_workers = evidence.requested,
					.effective_workers = evidence.effective,
					.mpi_rank = mpi_rank,
					.mpi_size = mpi_size,
					.scheduler_policy = std::string{execution.scheduler_policy()},
					.scheduler_pool = std::string{execution.scheduler_pool()},
			});
	if (!profile) {
		return std::unexpected(
				fmt::format("Could not start QSP profile: {}", profile.error()));
	}

	auto const scheduler_before =
			driver_common::profiling::capture_scheduler_totals(execution.scheduled());
	auto observed = ProfiledQspExecution{execution, profile->observer()};
	auto synthesis = synthesize_transform_spec(observed, config, qsp_payload,
	                                           inverse_plan, operator_input);
	auto scheduler = driver_common::profiling::close_scheduler_window(
			std::move(scheduler_before), execution.scheduled());
	auto artifact = profile->finish(std::move(scheduler));
	if (!artifact) {
		return std::unexpected(
				fmt::format("Could not finish QSP profile: {}", artifact.error()));
	}
	spdlog::info("Wrote QSP profile to {} ({} bytes, sha256={})",
	             artifact->path.string(), artifact->bytes, artifact->sha256);
	return synthesis;
}
#endif

auto run_with_active_environment(CliConfig const& config) -> int {
	bool const rhs_selected = static_cast<bool>(config.rhs_state_file);
	bool const state_file_selected = static_cast<bool>(config.state_file);
	bool const data_state_selected = static_cast<bool>(config.data_state_file);
	bool const preset_selected = static_cast<bool>(config.preset_state);
	bool const matrix_selected = static_cast<bool>(config.matrix_path);
	bool const embedded_operator_selected =
			static_cast<bool>(config.embedded_operator_file);
	auto const quest_env = getQuESTEnv();
	bool const is_root = quest_env.rank == 0;
	bool const is_distributed = quest_env.numNodes > 1;

	// Multiple MPI ranks execute the same CLI code path, so keep user-facing
	// logs on rank 0 until rank-safe gather/write support is implemented.
	if (is_distributed && !is_root) {
		spdlog::set_level(spdlog::level::off);
	}

	auto const qsp_worker_evidence = driver_common::resolve_qsp_worker_request(
			config.qsp_workers, driver_common::qsp_available_worker_count(),
			is_distributed);
	if (!qsp_worker_evidence) {
		spdlog::error("{}", qsp_worker_evidence.error());
		return EXIT_FAILURE;
	}
	auto qsp_execution_expected =
			driver_common::QspExecutionOwner::create(*qsp_worker_evidence);
	if (!qsp_execution_expected) {
		spdlog::error("QSP execution infrastructure failed: {}",
		              qsp_execution_expected.error());
		return EXIT_FAILURE;
	}
	auto qsp_execution = std::move(*qsp_execution_expected);
	spdlog::debug(
			"QSP worker policy: requested={}, available={}, effective={}, "
			"distributed={}",
			qsp_worker_evidence->requested
					? std::to_string(*qsp_worker_evidence->requested)
					: std::string{"auto"},
			qsp_worker_evidence->available, qsp_worker_evidence->effective,
			qsp_worker_evidence->distributed);

	if (config.workflow == WorkflowMode::Solve) {
		int const selected_sources =
				static_cast<int>(rhs_selected) + static_cast<int>(preset_selected);
		if (selected_sources != 1) {
			spdlog::error(
					"Solve workflow requires exactly one of rhs-state-file or "
					"init-state");
			return EXIT_FAILURE;
		}
		if (!matrix_selected || embedded_operator_selected) {
			spdlog::error(
					"Solve workflow requires --matrix and does not accept "
					"--embedded-operator-file");
			return EXIT_FAILURE;
		}
		if (config.solution_output && config.solution_output->empty()) {
			spdlog::error("Solution output path must not be empty");
			return EXIT_FAILURE;
		}
	} else {
		int const selected_sources = static_cast<int>(state_file_selected) +
		                             static_cast<int>(data_state_selected) +
		                             static_cast<int>(preset_selected);
		if (selected_sources != 1) {
			spdlog::error(
					"Embedded workflow requires exactly one of state-file, "
					"data-state-file or init-state");
			return EXIT_FAILURE;
		}
		if (static_cast<int>(matrix_selected) +
		        static_cast<int>(embedded_operator_selected) !=
		    1) {
			spdlog::error(
					"Embedded workflow requires exactly one of matrix or "
					"embedded-operator-file");
			return EXIT_FAILURE;
		}
		if (config.solution_output) {
			spdlog::error("solution-output is only available in the solve workflow");
			return EXIT_FAILURE;
		}
	}

	auto const reject_distributed_feature =
			[&](bool condition, std::string_view message) -> bool {
		if (!is_distributed || !condition) {
			return false;
		}
		if (is_root) {
			spdlog::error("{}", message);
		}
		return true;
	};

	if (reject_distributed_feature(
					config.workflow == WorkflowMode::Solve,
					"Distributed MPI runs do not yet support the solve workflow because "
					"reconstructing the physical solution still requires full-state "
					"extraction.")) {
		return EXIT_FAILURE;
	}
	if (reject_distributed_feature(
					static_cast<bool>(config.state_output) ||
							static_cast<bool>(config.solution_output),
					"Distributed MPI runs do not yet support --state-output or "
					"--solution-output because rank-safe full-state gather/write support "
					"is not implemented.")) {
		return EXIT_FAILURE;
	}
	if (reject_distributed_feature(config.verbose,
	                               "Distributed MPI runs do not yet support "
	                               "verbose full-state reporting.")) {
		return EXIT_FAILURE;
	}

	if (!config.quiet && is_root) {
		qsvt_tools::version();
	}

	std::optional<SolveMatrixInfo> solve_info;
	OperatorInput operator_input{};
	if (config.workflow == WorkflowMode::Solve) {
		if (!config.quiet) {
			spdlog::info("Loading original problem matrix from {}",
			             config.matrix_path->string());
		}
		auto const matrix_result =
				utils::reader::read_h5_matrix(*config.matrix_path);
		if (!matrix_result) {
			spdlog::error("Matrix load failed");
			return EXIT_FAILURE;
		}

		Eigen::MatrixXcd const problem_matrix =
				detail::convert_to_dense(*matrix_result);
		auto info_expected = analyze_solve_matrix(problem_matrix);
		if (!info_expected) {
			spdlog::error("{}", info_expected.error());
			return EXIT_FAILURE;
		}
		solve_info = std::move(*info_expected);
		operator_input = OperatorInput{
				.matrix = solve_info->solve_matrix,
				.geometry = solve_info->solve_geometry,
				.factory = {},
				.alpha = solve_info->sigma_max,
		};
		spdlog::info(
				"Solve workflow uses A^† for reciprocal SVT: input dimension {}, "
				"output dimension {}, method {}",
				solve_info->problem_geometry.original_rows,
				solve_info->problem_geometry.original_cols,
				method_label(config.method));
	} else if (matrix_selected) {
		if (!config.quiet) {
			spdlog::info("Loading matrix from {}", config.matrix_path->string());
		}
		auto const matrix_result =
				utils::reader::read_h5_matrix(*config.matrix_path);
		if (!matrix_result) {
			spdlog::error("Matrix load failed");
			return EXIT_FAILURE;
		}
		Eigen::MatrixXcd const matrix = detail::convert_to_dense(*matrix_result);
		operator_input = OperatorInput{
				.matrix = matrix,
				.geometry = describe_matrix_geometry(matrix),
				.factory = {},
				.alpha = 0.0,
		};
		spdlog::info("Loaded matrix of size {} x {}", matrix.rows(), matrix.cols());
	} else {
		if (!config.quiet) {
			spdlog::info("Loading serialized block encoding from {}",
			             config.embedded_operator_file->string());
		}
		auto stored_result = utils::io::block_encoding::read_block_encoding(
				*config.embedded_operator_file);
		if (!stored_result) {
			spdlog::error(
					"Failed to load embedded operator '{}': {}",
					config.embedded_operator_file->string(),
					utils::io::block_encoding::to_string(stored_result.error()));
			return EXIT_FAILURE;
		}
		auto const& stored = *stored_result;
		operator_input = OperatorInput{
				.matrix = Eigen::MatrixXcd::Zero(
						static_cast<Eigen::Index>(stored.original_rows),
						static_cast<Eigen::Index>(stored.original_cols)),
				.geometry =
						MatrixGeometry{
								.original_rows =
										static_cast<Eigen::Index>(stored.original_rows),
								.original_cols =
										static_cast<Eigen::Index>(stored.original_cols),
								.padded_rows = static_cast<Eigen::Index>(stored.padded_rows),
								.padded_cols = static_cast<Eigen::Index>(stored.padded_cols),
								.block_dimension = stored.U.rows(),
						},
				.factory = make_block_encoding_factory(stored),
				.alpha = stored.alpha,
		};
		spdlog::info(
				"Loaded serialized block encoding: original {}x{}, padded {}x{}, block "
				"dimension {}",
				stored.original_rows, stored.original_cols, stored.padded_rows,
				stored.padded_cols, stored.padded_rows + stored.padded_cols);
	}

	std::optional<json_input> qsp_payload;
	std::optional<inverse_selection> inverse_plan;
	if (config.qsp_input_path) {
		if (!config.quiet) {
			spdlog::info("Loading QSP input from {}",
			             config.qsp_input_path->string());
		}
		auto parsed_qsp =
				utils::reader::json::read_json_input(*config.qsp_input_path);
		if (!parsed_qsp) {
			spdlog::error("Failed to parse QSP JSON: {}", parsed_qsp.error());
			return EXIT_FAILURE;
		}
		qsp_payload = std::move(*parsed_qsp);
		if (config.workflow == WorkflowMode::Solve &&
		    config.has_inverse_max_error) {
			spdlog::warn(
					"Ignoring --inverse-max-error because an explicit --qsp payload was "
					"provided");
		}
	} else if (config.workflow == WorkflowMode::Solve) {
		auto selection = resolve_inverse_selection(*solve_info, config);
		if (!selection) {
			spdlog::error("{}", selection.error());
			return EXIT_FAILURE;
		}
		driver_common::log_inverse_selection(*selection);
		inverse_plan = std::move(*selection);
	} else {
		spdlog::error("Embedded workflow requires an explicit QSP payload");
		return EXIT_FAILURE;
	}

	std::optional<SolveScale> solve_scale;
	if (config.workflow == WorkflowMode::Solve) {
		if (qsp_payload) {
			auto payload_valid = validate_solve_payload(*qsp_payload);
			if (!payload_valid) {
				spdlog::error("{}", payload_valid.error());
				return EXIT_FAILURE;
			}
		}
		auto const* selected_family =
				inverse_plan ? &inverse_plan->families.front().get() : nullptr;
		auto scale_expected = resolve_solve_scale(config, selected_family);
		if (!scale_expected) {
			spdlog::error("{}", scale_expected.error());
			return EXIT_FAILURE;
		}
		solve_scale = *scale_expected;
	}

	auto transform_expected = [&]() -> std::expected<TransformSpec, std::string> {
#if defined(QUEST_QSVT_ENABLE_CALIPER_PROFILING)
		if (config.qsp_profile) {
			return synthesize_profiled_transform(
					qsp_execution, config, qsp_payload, inverse_plan, operator_input,
					static_cast<std::size_t>(quest_env.rank),
					static_cast<std::size_t>(quest_env.numNodes));
		}
#else
		if (config.qsp_profile) {
			return std::unexpected(
					"This qsvt_bin was built without Caliper QSP profiling support");
		}
#endif
		auto observed = UnprofiledQspExecution{
				qsp_execution, driver_common::qsp_graph::NoopObserver{}};
		return synthesize_transform_spec(observed, config, qsp_payload,
		                                 inverse_plan, operator_input);
	}();
	if (!transform_expected) {
		spdlog::error("{}", transform_expected.error());
		return EXIT_FAILURE;
	}
	auto transform_spec =
			std::optional<TransformSpec>{std::move(*transform_expected)};
	if (config.method == QSVTMethod::Generalized) {
		auto const& spec = std::get<GQSVTSpec>(*transform_spec);
		spdlog::info(
				"Applying {} QSVT with {} generalized control gates (route = {}, "
				"postselection = {}, parity = {})",
				method_label(config.method), spec.presentation_gate_count,
				gqsvt_strategy_label(spec.transform.route()),
				gqsvt_postselection_label(spec.transform.postselection().requested()),
				gqsvt_parity_label(spec.transform.parity()));
	} else {
		auto const& spec = std::get<QSVTSpec>(*transform_spec);
		spdlog::info("Applying classic QSVT with {} py-qsp Wx phase angles",
		             spec.presentation_phase_count);
	}
	if (auto finished = qsp_execution.finish(); !finished) {
		spdlog::error("QSP execution infrastructure failed: {}", finished.error());
		return EXIT_FAILURE;
	}
	auto prepared_expected = prepare_transform(*transform_spec);
	if (!prepared_expected) {
		spdlog::error("{}", format_driver_error(prepared_expected.error()));
		return EXIT_FAILURE;
	}
	auto prepared = std::move(*prepared_expected);
	auto qubits_expected = required_qubits(prepared);
	if (!qubits_expected) {
		spdlog::error("{}", qubits_expected.error());
		return EXIT_FAILURE;
	}
	int const total_qubits = *qubits_expected;

	QuregGuard qureg_guard{total_qubits};
	auto& qureg = qureg_guard.qureg;
	std::optional<double> rhs_norm;

	if (config.workflow == WorkflowMode::Solve) {
		Eigen::VectorXcd rhs_original;
		if (rhs_selected) {
			auto rhs_expected =
					load_vector(*config.rhs_state_file, "right-hand-side vector", false);
			if (!rhs_expected) {
				spdlog::error("{}", rhs_expected.error());
				return EXIT_FAILURE;
			}
			if (rhs_expected->size() > solve_info->problem_geometry.original_rows) {
				spdlog::error(
						"Right-hand-side vector '{}' has {} amplitudes but the linear "
						"system requires dimension {}",
						config.rhs_state_file->string(), rhs_expected->size(),
						solve_info->problem_geometry.original_rows);
				return EXIT_FAILURE;
			}
			rhs_original =
					Eigen::VectorXcd::Zero(solve_info->problem_geometry.original_rows);
			rhs_original.head(rhs_expected->size()) = *rhs_expected;
		} else {
			rhs_original = make_preset_state(
					solve_info->problem_geometry.original_rows, *config.preset_state);
		}
		rhs_norm = rhs_original.norm();
		if (!std::isfinite(*rhs_norm) || *rhs_norm <= 1e-15) {
			spdlog::error(
					"Solve workflow requires a non-zero right-hand-side vector");
			return EXIT_FAILURE;
		}

		Eigen::VectorXcd rhs_padded =
				Eigen::VectorXcd::Zero(solve_info->solve_geometry.padded_cols);
		rhs_padded.head(rhs_original.size()) = rhs_original / *rhs_norm;

		Eigen::VectorXcd full_state;
		auto embedded = embed_logical_state(input_layout(*transform_spec),
		                                    rhs_padded, qureg.numQubits);
		if (!embedded) {
			spdlog::error("Failed to embed the solve right-hand-side: {}",
			              embedded.error());
			return EXIT_FAILURE;
		}
		full_state = std::move(*embedded);
		auto amps = eigen_to_qcomp_vector(full_state);
		initArbitraryPureState(qureg, amps.data());
	} else if (state_file_selected) {
		auto state_expected = load_vector(*config.state_file, "state vector", true);
		if (!state_expected) {
			spdlog::error("{}", state_expected.error());
			return EXIT_FAILURE;
		}
		if (state_expected->size() != static_cast<Eigen::Index>(qureg.numAmps)) {
			spdlog::error(
					"State vector '{}' has {} amplitudes but register requires {} for {} "
					"qubits",
					config.state_file->string(), state_expected->size(), qureg.numAmps,
					qureg.numQubits);
			return EXIT_FAILURE;
		}
		auto amps = eigen_to_qcomp_vector(*state_expected);
		initArbitraryPureState(qureg, amps.data());
	} else if (data_state_selected) {
		auto data_expected =
				load_vector(*config.data_state_file, "data state vector", true);
		if (!data_expected) {
			spdlog::error("{}", data_expected.error());
			return EXIT_FAILURE;
		}
		if (data_expected->size() > operator_input.geometry.original_cols) {
			spdlog::error(
					"Data state '{}' has {} amplitudes but the original problem "
					"dimension is {}",
					config.data_state_file->string(), data_expected->size(),
					operator_input.geometry.original_cols);
			return EXIT_FAILURE;
		}
		Eigen::VectorXcd padded =
				Eigen::VectorXcd::Zero(operator_input.geometry.padded_cols);
		padded.head(data_expected->size()) = *data_expected;
		Eigen::VectorXcd full_state;
		auto embedded = embed_logical_state(input_layout(*transform_spec), padded,
		                                    qureg.numQubits);
		if (!embedded) {
			spdlog::error("Failed to embed the data-state payload: {}",
			              embedded.error());
			return EXIT_FAILURE;
		}
		full_state = std::move(*embedded);
		auto amps = eigen_to_qcomp_vector(full_state);
		initArbitraryPureState(qureg, amps.data());
	} else {
		switch (*config.preset_state) {
			case InitialStatePreset::Zero:
				initZeroState(qureg);
				break;
			case InitialStatePreset::Plus:
				initPlusState(qureg);
				break;
			case InitialStatePreset::Random:
				setQuESTSeedsToDefault();
				initRandomPureState(qureg);
				break;
		}
	}

	auto run_result =
			run_transform(prepared, *transform_spec, qureg, config.workflow);
	if (!run_result) {
		spdlog::error("{}", format_driver_error(run_result.error()));
		spdlog::error("Failed to apply {} QSVT transformation",
		              method_label(config.method));
		return EXIT_FAILURE;
	}
	if (run_result->postselection) {
		spdlog::info("Postselection input probability (absolute): {:.12g}",
		             run_result->postselection->input_probability);
		spdlog::info("Postselection success probability (absolute): {:.12g}",
		             run_result->postselection->success_probability());
		spdlog::info("Postselection conditioned: {}", run_result->conditioned);
	}

	spdlog::info("{} QSVT transformation applied successfully",
	             method_label(config.method));

	bool const need_embedded_state_output =
			config.workflow == WorkflowMode::Embedded &&
			static_cast<bool>(config.state_output);
	bool const need_solve_outputs = config.workflow == WorkflowMode::Solve &&
	                                (static_cast<bool>(config.state_output) ||
	                                 static_cast<bool>(config.solution_output));
	if (need_embedded_state_output || need_solve_outputs) {
		auto const amps = getQuregAmps(qureg, 0, qureg.numAmps);
		auto const full_state = qcomp_vector_to_eigen(amps);

		if (config.workflow == WorkflowMode::Embedded) {
			if (config.state_output &&
			    !write_state_vector(*config.state_output, full_state)) {
				return EXIT_FAILURE;
			}
		} else {
			auto layout = output_layout(*transform_spec);
			if (!layout) {
				spdlog::error("Solve extraction requires an output layout");
				return EXIT_FAILURE;
			}
			auto extracted = extract_logical_state(layout->get(), full_state);
			if (!extracted) {
				spdlog::error("Failed to extract the solve output: {}",
				              extracted.error());
				return EXIT_FAILURE;
			}
			Eigen::VectorXcd const direction = crop_original_solution(
					*extracted, solve_info->problem_geometry.original_cols);
			std::optional<Eigen::VectorXcd> physical_solution;
			if (config.solution_output) {
				auto solution = reconstruct_physical_solution(
						direction, *rhs_norm, solve_info->sigma_max,
						solve_scale->reciprocal_scale);
				if (!solution) {
					spdlog::error("{}", solution.error());
					return EXIT_FAILURE;
				}
				physical_solution = std::move(*solution);
			}
			std::optional<Eigen::VectorXcd> normalized_state;
			if (config.state_output) {
				// A common physical scale cannot change the normalized direction.
				auto normalized = normalize_extracted_direction(
						direction * std::copysign(1.0, solve_scale->reciprocal_scale));
				if (!normalized) {
					spdlog::error("{}", normalized.error());
					return EXIT_FAILURE;
				}
				normalized_state = std::move(*normalized);
			}
			if (physical_solution &&
			    !write_state_vector(*config.solution_output, *physical_solution)) {
				return EXIT_FAILURE;
			}
			if (normalized_state &&
			    !write_state_vector(*config.state_output, *normalized_state)) {
				return EXIT_FAILURE;
			}
		}
	}

	if (config.verbose) {
		log_storage_stats(*transform_spec, prepared, *run_result, qureg);
		spdlog::info("Final quantum state amplitudes:");
		reportQureg(qureg);
	}

	return EXIT_SUCCESS;
}

}  // namespace

auto run_simulation(CliConfig const& config) -> int {
	driver_common::QuestEnvGuard environment{};
	return run_with_active_environment(config);
}
}  // namespace qsvt::driver
