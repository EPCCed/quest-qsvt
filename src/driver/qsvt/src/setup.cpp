#include "detail.hpp"

namespace qsvt::driver::impl {

namespace {

constexpr auto error_label(qsvt_tools::TransformBuildErrorCode code)
		-> std::string_view {
	using enum qsvt_tools::TransformBuildErrorCode;
	switch (code) {
		case invalid_encoding:
			return "invalid-encoding";
		case invalid_phase_sequence:
			return "invalid-phase-sequence";
		case invalid_layout:
			return "invalid-layout";
		case unsupported_route:
			return "unsupported-route";
		case invalid_route_contract:
			return "invalid-route-contract";
		case circuit_build_failed:
			return "circuit-build-failed";
		case circuit_freeze_failed:
			return "circuit-freeze-failed";
	}
	return "unknown";
}

constexpr auto error_label(qsvt_tools::backend::quest::PrepareErrorCode code)
		-> std::string_view {
	using enum qsvt_tools::backend::quest::PrepareErrorCode;
	switch (code) {
		case environment_inactive:
			return "environment-inactive";
		case lowering_failed:
			return "lowering-failed";
		case size_overflow:
			return "size-overflow";
		case quest_validation_incompatible:
			return "quest-validation-incompatible";
	}
	return "unknown";
}

constexpr auto error_label(qsvt_tools::backend::quest::ExecutionErrorCode code)
		-> std::string_view {
	using enum qsvt_tools::backend::quest::ExecutionErrorCode;
	switch (code) {
		case invalid_prepared_circuit:
			return "invalid-prepared-circuit";
		case environment_inactive:
			return "environment-inactive";
		case invalid_qureg:
			return "invalid-qureg";
		case insufficient_qubits:
			return "insufficient-qubits";
		case distributed_matrix_too_large:
			return "distributed-matrix-too-large";
		case numeric_environment_changed:
			return "numeric-environment-changed";
		case validation_epsilon_changed:
			return "validation-epsilon-changed";
		case preparation_failed:
			return "preparation-failed";
	}
	return "unknown";
}

constexpr auto error_label(
		qsvt_tools::backend::quest::QuregScalarInvariant code) -> std::string_view {
	using enum qsvt_tools::backend::quest::QuregScalarInvariant;
	switch (code) {
		case nonpositive_num_qubits:
			return "nonpositive-num-qubits";
		case invalid_density_flag:
			return "invalid-density-flag";
		case amplitude_exponent_overflow:
			return "amplitude-exponent-overflow";
		case amplitude_count_mismatch:
			return "amplitude-count-mismatch";
	}
	return "unknown";
}

constexpr auto error_label(qsvt_tools::TransformExecutionErrorCode code)
		-> std::string_view {
	using enum qsvt_tools::TransformExecutionErrorCode;
	switch (code) {
		case invalid_layout:
			return "invalid-layout";
		case invalid_register:
			return "invalid-register";
		case resource_preparation_failed:
			return "resource-preparation-failed";
		case input_postselection_failed:
			return "input-postselection-failed";
		case circuit_execution_failed:
			return "circuit-execution-failed";
		case bridge_postselection_failed:
			return "bridge-postselection-failed";
		case continuation_execution_failed:
			return "continuation-execution-failed";
		case output_postselection_failed:
			return "output-postselection-failed";
		case probability_read_failed:
			return "probability-read-failed";
		case conditioning_failed:
			return "conditioning-failed";
		case invalid_probability:
			return "invalid-probability";
		case stale_postselection_result:
			return "stale-postselection-result";
		case zero_success_probability:
			return "zero-success-probability";
	}
	return "unknown";
}

auto instruction_context(std::optional<std::size_t> instruction)
		-> std::string {
	return instruction ? fmt::format(" at instruction {}", *instruction)
	                   : std::string{};
}

auto format_prepare_error(qsvt_tools::backend::quest::PrepareError const& error)
		-> std::string {
	return fmt::format(
			"QuEST preparation failed [{}]{}: {}", error_label(error.code),
			instruction_context(error.instruction_index), error.detail);
}

auto format_transform_build_error(qsvt_tools::TransformBuildError const& error)
		-> std::string {
	auto const cause = std::visit(
			[](auto const& value) -> std::string {
				using Cause = std::remove_cvref_t<decltype(value)>;
				if constexpr (std::same_as<Cause, std::monostate>) {
					return {};
				} else {
					return fmt::format("; cause: {}", value);
				}
			},
			error.cause);
	return fmt::format("Transform build failed [{}]: {}{}",
	                   error_label(error.code), error.detail, cause);
}

auto format_execution_error(
		qsvt_tools::backend::quest::ExecutionError const& error) -> std::string {
	auto const invariant = error.qureg_invariant
	                           ? fmt::format(" (Qureg invariant: {})",
	                                         error_label(*error.qureg_invariant))
	                           : std::string{};
	auto const cause =
			error.preparation_cause
					? fmt::format("; cause: {}",
	                      format_prepare_error(*error.preparation_cause))
					: std::string{};
	return fmt::format("QuEST execution failed [{}]{}{}: {}{}",
	                   error_label(error.code),
	                   instruction_context(error.instruction_index), invariant,
	                   error.detail, cause);
}

auto format_transform_execution_error(
		qsvt_tools::backend::quest::QuestTransformError const& error)
		-> std::string {
	auto const cause = std::visit(
			[](auto const& value) -> std::string {
				using Cause = std::remove_cvref_t<decltype(value)>;
				if constexpr (std::same_as<Cause, std::monostate>) {
					return {};
				} else if constexpr (std::same_as<
																 Cause,
																 qsvt_tools::backend::quest::PrepareError>) {
					return fmt::format("; cause: {}", format_prepare_error(value));
				} else {
					return fmt::format("; cause: {}", format_execution_error(value));
				}
			},
			error.cause);
	return fmt::format("Transform execution failed [{}]: {}{}",
	                   error_label(error.context.code), error.context.detail,
	                   cause);
}

}  // namespace

auto format_driver_error(DriverError const& error) -> std::string {
	return std::visit(
			[](auto const& cause) -> std::string {
				using Error = std::remove_cvref_t<decltype(cause)>;
				if constexpr (std::same_as<Error, std::string>) {
					return cause;
				} else if constexpr (std::same_as<Error,
		                                      qsvt_tools::TransformBuildError>) {
					return format_transform_build_error(cause);
				} else if constexpr (std::same_as<
																 Error,
																 qsvt_tools::backend::quest::PrepareError>) {
					return format_prepare_error(cause);
				} else if constexpr (std::same_as<
																 Error,
																 qsvt_tools::backend::quest::ExecutionError>) {
					return format_execution_error(cause);
				} else {
					return format_transform_execution_error(cause);
				}
			},
			error.cause);
}

auto padded_dimension(Eigen::Index dim) -> Eigen::Index {
	return static_cast<Eigen::Index>(std::bit_ceil(
			static_cast<std::uint64_t>(std::max<Eigen::Index>(1, dim))));
}

auto describe_matrix_geometry(Eigen::MatrixXcd const& matrix)
		-> MatrixGeometry {
	MatrixGeometry geometry;
	geometry.original_rows = matrix.rows();
	geometry.original_cols = matrix.cols();
	geometry.padded_rows = padded_dimension(matrix.rows());
	geometry.padded_cols = padded_dimension(matrix.cols());
	geometry.block_dimension =
			padded_dimension(geometry.padded_rows + geometry.padded_cols);
	return geometry;
}

auto to_library_postselection(PostselectionMode mode)
		-> qsvt_tools::GQSVTPostselection {
	switch (mode) {
		case PostselectionMode::None:
			return qsvt_tools::GQSVTPostselection::None;
		case PostselectionMode::Odd:
			return qsvt_tools::GQSVTPostselection::Odd;
		case PostselectionMode::Even:
			return qsvt_tools::GQSVTPostselection::Even;
		case PostselectionMode::Auto:
			break;
	}
	return qsvt_tools::GQSVTPostselection::None;
}

auto postselection_to_parity(qsvt_tools::GQSVTPostselection postselection)
		-> qsvt_tools::GQSVTParity {
	switch (postselection) {
		case qsvt_tools::GQSVTPostselection::Odd:
			return qsvt_tools::GQSVTParity::Odd;
		case qsvt_tools::GQSVTPostselection::Even:
			return qsvt_tools::GQSVTParity::Even;
		case qsvt_tools::GQSVTPostselection::None:
			return qsvt_tools::GQSVTParity::None;
	}
	return qsvt_tools::GQSVTParity::None;
}

auto parity_to_postselection(qsvt_tools::GQSVTParity parity)
		-> qsvt_tools::GQSVTPostselection {
	switch (parity) {
		case qsvt_tools::GQSVTParity::Odd:
			return qsvt_tools::GQSVTPostselection::Odd;
		case qsvt_tools::GQSVTParity::Even:
			return qsvt_tools::GQSVTPostselection::Even;
		case qsvt_tools::GQSVTParity::None:
			return qsvt_tools::GQSVTPostselection::None;
	}
	return qsvt_tools::GQSVTPostselection::None;
}

auto make_direct_controls(GQSPControlSequence sequence)
		-> std::expected<qsvt_tools::GQSVTControls, std::string> {
	auto admitted = qsvt_tools::GQSVTControls::direct(std::move(sequence));
	if (!admitted) {
		return std::unexpected("Generalized controls violate the Ni convention");
	}
	return std::move(*admitted);
}

auto make_multiplication_controls(GQSPControlSequence sequence,
                                  qsvt_tools::GQSVTPostselection postselection)
		-> std::expected<qsvt_tools::GQSVTControls, std::string> {
	switch (postselection) {
		case qsvt_tools::GQSVTPostselection::Odd:
			if (auto admitted =
			        qsvt_tools::GQSVTControls::reduced_odd(std::move(sequence))) {
				return std::move(*admitted);
			}
			return std::unexpected("Reduced odd controls violate the Ni convention");
		case qsvt_tools::GQSVTPostselection::Even:
			if (auto admitted =
			        qsvt_tools::GQSVTControls::reduced_even(std::move(sequence))) {
				return std::move(*admitted);
			}
			return std::unexpected("Reduced even controls violate the Ni convention");
		case qsvt_tools::GQSVTPostselection::None:
			return std::unexpected(
					"Multiplication controls require odd or even postselection");
	}
	return std::unexpected("Unsupported multiplication postselection");
}

auto resolve_classic_postselection(PostselectionMode requested)
		-> qsvt_tools::GQSVTPostselection {
	if (requested == PostselectionMode::Auto) {
		return qsvt_tools::GQSVTPostselection::None;
	}
	return to_library_postselection(requested);
}

auto gqsvt_postselection_label(qsvt_tools::GQSVTPostselection mode)
		-> std::string_view {
	using enum qsvt_tools::GQSVTPostselection;
	switch (mode) {
		case None:
			return "none";
		case Odd:
			return "odd";
		case Even:
			return "even";
	}
	return "unknown";
}

auto gqsvt_parity_label(qsvt_tools::GQSVTParity parity) -> std::string_view {
	using enum qsvt_tools::GQSVTParity;
	switch (parity) {
		case None:
			return "none";
		case Odd:
			return "odd";
		case Even:
			return "even";
	}
	return "unknown";
}

auto gqsvt_strategy_label(qsvt_tools::GQSVTStrategy strategy)
		-> std::string_view {
	using enum qsvt_tools::GQSVTStrategy;
	switch (strategy) {
		case Auto:
			return "auto";
		case DirectHermitian:
			return "direct-hermitian";
		case Hermitianized:
			return "hermitianized";
		case Multiplication:
			return "multiplication";
	}
	return "unknown";
}

auto eigen_to_qcomp_vector(Eigen::VectorXcd const& vec) -> std::vector<qcomp> {
	std::vector<qcomp> result(static_cast<std::size_t>(vec.size()));
	std::ranges::copy(vec, result.begin());
	return result;
}

auto qcomp_vector_to_eigen(std::vector<qcomp> const& amps) -> Eigen::VectorXcd {
	Eigen::VectorXcd vec(static_cast<Eigen::Index>(amps.size()));
	std::ranges::copy(amps, vec.data());
	return vec;
}

auto load_vector(std::filesystem::path const& path,
                 std::string_view label,
                 bool require_normalized)
		-> std::expected<Eigen::VectorXcd, std::string> {
	auto state_result = utils::io::state_vector::read_state_vector(path);
	if (!state_result) {
		return std::unexpected(
				fmt::format("Failed to load {} '{}': {}", label, path.string(),
		                utils::io::state_vector::to_string(state_result.error())));
	}
	if (state_result->size() <= 0) {
		return std::unexpected(
				fmt::format("{} '{}' must not be empty", label, path.string()));
	}
	double const squared_norm = state_result->squaredNorm();
	if (!std::isfinite(squared_norm) || squared_norm <= 1e-30) {
		return std::unexpected(fmt::format("{} '{}' must have non-zero finite norm",
		                                   label, path.string()));
	}
	if (require_normalized && std::abs(squared_norm - 1.0) > 1e-9) {
		return std::unexpected(
				fmt::format("{} '{}' must be normalised (squared norm {:.6f})", label,
		                path.string(), squared_norm));
	}
	return *state_result;
}

auto make_preset_state(Eigen::Index dim, InitialStatePreset preset)
		-> Eigen::VectorXcd {
	Eigen::VectorXcd state = Eigen::VectorXcd::Zero(dim);
	switch (preset) {
		case InitialStatePreset::Zero:
			state(0) = std::complex<double>{1.0, 0.0};
			return state;
		case InitialStatePreset::Plus:
			state.setConstant(
					std::complex<double>{1.0 / std::sqrt(static_cast<double>(dim)), 0.0});
			return state;
		case InitialStatePreset::Random: {
			std::mt19937_64 rng(std::random_device{}());
			std::normal_distribution<double> dist(0.0, 1.0);
			std::generate_n(state.data(), state.size(), [&] {
				return std::complex<double>{dist(rng), dist(rng)};
			});
			state.normalize();
			return state;
		}
	}
	state(0) = std::complex<double>{1.0, 0.0};
	return state;
}

namespace {

auto physical_basis_index(qsvt_tools::LogicalSubspaceLayout const& layout,
                          std::size_t query_basis) -> std::size_t {
	auto const ancilla_index = std::accumulate(
			layout.ancillas().values().begin(), layout.ancillas().values().end(),
			std::size_t{},
			[](std::size_t index, qsvt_tools::circuit::Control control) {
				return control.on ? index | (std::size_t{1} << control.qubit.value)
		                      : index;
			});
	auto bit = std::size_t{};
	return std::accumulate(
			layout.query().begin(), layout.query().end(), ancilla_index,
			[&](std::size_t index, qsvt_tools::circuit::Qubit qubit) {
				auto const selected = ((query_basis >> bit) & 1U) != 0U;
				++bit;
				return selected ? index | (std::size_t{1} << qubit.value) : index;
			});
}

}  // namespace

auto embed_logical_state(qsvt_tools::LogicalSubspaceLayout const& layout,
                         Eigen::VectorXcd const& logical_state,
                         int total_qubits)
		-> std::expected<Eigen::VectorXcd, std::string> {
	auto const& isometry = layout.isometry()->value();
	if (logical_state.size() <= 0 || logical_state.size() > isometry.cols() ||
	    total_qubits <= 0 ||
	    static_cast<std::size_t>(total_qubits) >=
	        std::numeric_limits<std::size_t>::digits) {
		return std::unexpected(
				"Logical state and transform layout dimensions are incompatible");
	}
	auto logical = Eigen::VectorXcd::Zero(isometry.cols()).eval();
	logical.head(logical_state.size()) = logical_state;
	auto const ambient = (isometry * logical).eval();
	auto physical =
			Eigen::VectorXcd::Zero(
					static_cast<Eigen::Index>(std::size_t{1}
	                                  << static_cast<std::size_t>(total_qubits)))
					.eval();
	for (Eigen::Index basis = 0; basis < ambient.size(); ++basis) {
		auto const index =
				physical_basis_index(layout, static_cast<std::size_t>(basis));
		if (index >= static_cast<std::size_t>(physical.size())) {
			return std::unexpected(
					"Transform layout addresses outside the quantum register");
		}
		physical(static_cast<Eigen::Index>(index)) = ambient(basis);
	}
	return physical;
}

auto extract_logical_state(qsvt_tools::LogicalSubspaceLayout const& layout,
                           Eigen::VectorXcd const& physical_state)
		-> std::expected<Eigen::VectorXcd, std::string> {
	if (physical_state.size() <= 0 ||
	    !std::has_single_bit(static_cast<std::uint64_t>(physical_state.size()))) {
		return std::unexpected(
				"Quantum state dimension is incompatible with transform extraction");
	}
	auto const& isometry = layout.isometry()->value();
	auto ambient = Eigen::VectorXcd::Zero(isometry.rows()).eval();
	for (Eigen::Index basis = 0; basis < ambient.size(); ++basis) {
		auto const index =
				physical_basis_index(layout, static_cast<std::size_t>(basis));
		if (index >= static_cast<std::size_t>(physical_state.size())) {
			return std::unexpected(
					"Extraction layout addresses outside the quantum register");
		}
		ambient(basis) = physical_state(static_cast<Eigen::Index>(index));
	}
	return (isometry.adjoint() * ambient).eval();
}

auto crop_original_solution(Eigen::VectorXcd const& padded_solution,
                            Eigen::Index original_dim) -> Eigen::VectorXcd {
	return padded_solution.head(original_dim);
}

auto normalize_solution(Eigen::VectorXcd solution)
		-> std::expected<Eigen::VectorXcd, std::string> {
	// The block is read from a unit-norm simulated state, whose rounding error
	// is absolute: below this norm the block is indistinguishable from noise.
	constexpr double rounding_floor = 1e-15;
	double const norm = solution.norm();
	if (!std::isfinite(norm)) {
		return std::unexpected(
				std::string{"Extracted solution block is not finite"});
	}
	if (norm <= rounding_floor) {
		return std::unexpected(fmt::format(
				"Extracted solution block norm {:.3g} is below the simulation's "
				"rounding floor {:.0e}",
				norm, rounding_floor));
	}
	solution /= norm;
	return solution;
}

auto write_state_vector(std::filesystem::path const& output_path,
                        Eigen::VectorXcd const& state) -> bool {
	if (auto parent = output_path.parent_path(); !parent.empty()) {
		std::error_code ec;
		std::filesystem::create_directories(parent, ec);
		if (ec) {
			spdlog::error("Failed to create directories for '{}': {}",
			              parent.string(), ec.message());
			return false;
		}
	}

	auto write_result =
			utils::io::state_vector::write_state_vector(output_path, state);
	if (!write_result) {
		spdlog::error("Failed to write state vector '{}': {}", output_path.string(),
		              utils::io::state_vector::to_string(write_result.error()));
		return false;
	}
	return true;
}

auto make_runtime_block_encoding(
		utils::io::block_encoding::StoredBlockEncoding const& stored)
		-> qsvt_tools::block_encoding::BlockEncoding<Eigen::MatrixXcd> {
	return qsvt_tools::block_encoding::BlockEncoding<Eigen::MatrixXcd>{
			.U = stored.U,
			.PiL = stored.PiL,
			.PiR = stored.PiR,
			.alpha = stored.alpha,
	};
}

auto make_block_encoding_factory(
		utils::io::block_encoding::StoredBlockEncoding const& stored)
		-> BlockEncodingFactory {
	auto runtime_encoding = make_runtime_block_encoding(stored);
	return [runtime_encoding](Eigen::MatrixXcd const&)
	           -> std::optional<
								 qsvt_tools::block_encoding::BlockEncoding<Eigen::MatrixXcd>> {
		return runtime_encoding;
	};
}

auto load_projected_unitary_encoding(Eigen::MatrixXcd const& matrix,
                                     BlockEncodingFactory const& factory)
		-> std::expected<ProjectedUnitaryEncoding, DriverError> {
	auto encoding_opt =
			factory ? factory(matrix)
							: qsvt_tools::block_encoding::create_block_encoding(matrix);
	if (!encoding_opt) {
		return std::unexpected(qsvt_tools::TransformBuildError{
				.code = qsvt_tools::TransformBuildErrorCode::invalid_encoding,
				.cause = std::monostate{},
				.detail = "canonical projected-unitary block encoding failed",
		});
	}
	auto projected =
			qsvt_tools::encoding::from_block_encoding(*encoding_opt, 1e-12);
	if (!projected) {
		return std::unexpected(projected.error());
	}
	return *projected;
}

auto analyze_solve_matrix(Eigen::MatrixXcd const& matrix)
		-> std::expected<SolveMatrixInfo, std::string> {
	if (matrix.rows() <= 0 || matrix.cols() <= 0) {
		return std::unexpected("Solve workflow requires a non-empty matrix");
	}
	if (matrix.rows() != matrix.cols()) {
		return std::unexpected(
				fmt::format("Solve workflow currently supports full-rank square "
		                "matrices only; got shape {}x{}",
		                matrix.rows(), matrix.cols()));
	}

	Eigen::JacobiSVD<Eigen::MatrixXcd> svd(
			matrix, Eigen::ComputeThinU | Eigen::ComputeThinV);
	Eigen::VectorXd const singular_values = svd.singularValues();
	if (singular_values.size() == 0) {
		return std::unexpected(
				"Solve workflow could not compute matrix singular values");
	}
	double const sigma_max = singular_values(0);
	double const sigma_min = singular_values(singular_values.size() - 1);
	double const rank_tol = std::max<double>(
			sigma_max * std::numeric_limits<double>::epsilon() *
					static_cast<double>(std::max(matrix.rows(), matrix.cols())) * 64.0,
			1e-12);
	Eigen::Index const rank =
			std::count_if(singular_values.begin(), singular_values.end(),
	                  [rank_tol](double sigma) { return sigma > rank_tol; });
	Eigen::Index const full_rank = std::min(matrix.rows(), matrix.cols());
	if (!std::isfinite(sigma_max) || sigma_max <= rank_tol) {
		return std::unexpected(
				"Solve workflow requires a numerically non-singular full-rank matrix");
	}
	if (rank != full_rank || !std::isfinite(sigma_min) || sigma_min <= rank_tol) {
		return std::unexpected(fmt::format(
				"Solve workflow requires a full-rank matrix, but estimated rank is {} "
				"< {} (sigma_max = {:.6e}, sigma_min = {:.6e}, tol = {:.6e})",
				rank, full_rank, sigma_max, sigma_min, rank_tol));
	}

	double const condition_number = sigma_max / sigma_min;
	SolveMatrixInfo info{
			.problem_matrix = matrix,
			.solve_matrix = matrix.adjoint(),
			.problem_geometry = describe_matrix_geometry(matrix),
			.solve_geometry = describe_matrix_geometry(matrix.adjoint()),
			.sigma_max = sigma_max,
			.sigma_min = sigma_min,
			.condition_number = condition_number,
			.rank = rank,
	};

	spdlog::info(
			"Solve matrix diagnostics: shape {}x{}, rank {}, sigma_max {:.6e}, "
			"sigma_min {:.6e}, kappa {:.6e}",
			matrix.rows(), matrix.cols(), rank, sigma_max, sigma_min,
			condition_number);
	return info;
}

auto prepare_transform(TransformSpec const& spec)
		-> std::expected<PreparedTransform, DriverError> {
	auto const executor = qsvt_tools::backend::quest::QuESTExecutor{};
	return std::visit(
			[&](auto const& value) -> std::expected<PreparedTransform, DriverError> {
				using Spec = std::remove_cvref_t<decltype(value)>;
				if constexpr (std::same_as<Spec, QSVTSpec>) {
					auto prepared = executor.prepare(value.transform.circuit());
					if (!prepared) {
						return std::unexpected(prepared.error());
					}
					return PreparedTransform{
							std::in_place_type<qsvt_tools::backend::quest::PreparedCircuit>,
							std::move(*prepared)};
				} else {
					auto prepared =
							qsvt_tools::backend::quest::prepare(executor, value.transform);
					if (!prepared) {
						return std::unexpected(prepared.error());
					}
					return PreparedTransform{
							std::in_place_type<qsvt_tools::backend::quest::PreparedTransform>,
							std::move(*prepared)};
				}
			},
			spec);
}

auto run_transform(PreparedTransform& prepared,
                   TransformSpec const& spec,
                   Qureg& qureg,
                   WorkflowMode workflow)
		-> std::expected<TransformRunResult, DriverError> {
	return std::visit(
			[&](auto& owner,
	        auto const& value) -> std::expected<TransformRunResult, DriverError> {
				using Owner = std::remove_cvref_t<decltype(owner)>;
				using Spec = std::remove_cvref_t<decltype(value)>;
				if constexpr (std::same_as<
													Owner, qsvt_tools::backend::quest::PreparedCircuit> &&
		                  std::same_as<Spec, QSVTSpec>) {
					auto executed = owner.execute(qureg);
					if (!executed) {
						return std::unexpected(executed.error());
					}
					return TransformRunResult{
							.postselection = std::nullopt,
							.execution = *executed,
							.conditioned = false,
					};
				} else if constexpr (std::same_as<Owner, qsvt_tools::backend::quest::
		                                                 PreparedTransform> &&
		                         std::same_as<Spec, GQSVTSpec>) {
					auto executed = owner.execute(qureg);
					if (!executed) {
						return std::unexpected(executed.error());
					}
					auto const should_condition =
							workflow == WorkflowMode::Embedded &&
							value.transform.postselection().requested() !=
									qsvt_tools::GQSVTPostselection::None;
					if (should_condition) {
						auto conditioned =
								qsvt_tools::backend::quest::condition(qureg, *executed);
						if (!conditioned) {
							return std::unexpected(conditioned.error());
						}
					}
					return TransformRunResult{
							.postselection = *executed,
							.execution = owner.stats().last_execution,
							.conditioned = should_condition,
					};
				} else {
					return std::unexpected(
							"Prepared execution plan does not match its transform");
				}
			},
			prepared, spec);
}

auto required_qubits(PreparedTransform const& prepared)
		-> std::expected<int, std::string> {
	auto const qubits = std::visit(
			[](auto const& owner) { return owner.required_qubits(); }, prepared);
	if (!qubits || *qubits == 0U ||
	    *qubits > static_cast<std::uint32_t>(std::numeric_limits<int>::max())) {
		return std::unexpected(
				"Prepared transform has no representable register width");
	}
	return static_cast<int>(*qubits);
}

auto input_layout(TransformSpec const& spec)
		-> qsvt_tools::LogicalSubspaceLayout const& {
	return std::visit(
			[](auto const& value) -> qsvt_tools::LogicalSubspaceLayout const& {
				using Spec = std::remove_cvref_t<decltype(value)>;
				if constexpr (std::same_as<Spec, QSVTSpec>) {
					return *value.transform.input_layout();
				} else {
					return *value.transform.layout()->input();
				}
			},
			spec);
}

auto output_layout(TransformSpec const& spec) -> std::optional<
		std::reference_wrapper<qsvt_tools::LogicalSubspaceLayout const>> {
	return std::visit(
			[](auto const& value)
					-> std::optional<
							std::reference_wrapper<qsvt_tools::LogicalSubspaceLayout const>> {
				using Spec = std::remove_cvref_t<decltype(value)>;
				if constexpr (std::same_as<Spec, QSVTSpec>) {
					return std::cref(*value.transform.output_layout());
				} else {
					auto const& output = value.transform.layout()->output();
					return output ? std::optional{std::cref(**output)} : std::nullopt;
				}
			},
			spec);
}

namespace {

struct PreparedMemoryStats {
	std::size_t host_model_bytes{};
	std::size_t shared_program_host_model_bytes{};
	std::size_t transform_owner_host_bytes{};
	qsvt_tools::backend::quest::PreparedHostCapacityBytes
			shared_program_host_capacity_bytes{};
	std::size_t native_host_element_bytes{};
	std::optional<std::size_t> native_device_element_bytes;
	std::size_t projector_host_element_bytes{};
	std::size_t resident_scratch_element_bytes{};
	std::size_t largest_scratch_element_bytes{};
	std::size_t scratch_matrix_count{};
	std::size_t native_matrix_compilations{};
	std::size_t native_matrix_cache_hits{};
	std::size_t coordinate_projector_compilations{};
	std::size_t coordinate_projector_cache_hits{};
	std::size_t coordinate_cover_cubes{};
	std::size_t coordinate_cover_cube_capacity{};
	std::size_t coordinate_uncompressed_selected_count{};
	std::size_t predicted_coordinate_native_calls{};
	std::size_t live_native_handles{};
	std::size_t main_instruction_count{};
	std::size_t continuation_instruction_count{};
	bool arithmetic_complete{true};
	bool overflow{};
};

auto prepared_memory_stats(PreparedTransform const& prepared)
		-> PreparedMemoryStats {
	return std::visit(
			[](auto const& owner) -> PreparedMemoryStats {
				using Owner = std::remove_cvref_t<decltype(owner)>;
				if constexpr (std::same_as<
													Owner, qsvt_tools::backend::quest::PreparedCircuit>) {
					auto const stats = owner.stats();
					return {
							.host_model_bytes = stats.total_modeled_prepared_host_bytes,
							.shared_program_host_model_bytes =
									stats.total_modeled_prepared_host_bytes,
							.transform_owner_host_bytes = 0U,
							.shared_program_host_capacity_bytes = stats.host_capacity_bytes,
							.native_host_element_bytes = stats.native_host_element_bytes,
							.native_device_element_bytes =
									stats.modeled_native_device_element_bytes,
							.projector_host_element_bytes = 0U,
							.resident_scratch_element_bytes =
									stats.resident_scratch_element_bytes,
							.largest_scratch_element_bytes =
									stats.largest_scratch_element_bytes,
							.scratch_matrix_count = stats.structured_scratch_matrices,
							.native_matrix_compilations = stats.native_matrix_compilations,
							.native_matrix_cache_hits = stats.native_matrix_cache_hits,
							.coordinate_projector_compilations =
									stats.coordinate_projector_compilations,
							.coordinate_projector_cache_hits =
									stats.coordinate_projector_cache_hits,
							.coordinate_cover_cubes = stats.coordinate_cover_cubes,
							.coordinate_cover_cube_capacity =
									stats.coordinate_cover_cube_capacity,
							.coordinate_uncompressed_selected_count =
									stats.coordinate_uncompressed_selected_count,
							.predicted_coordinate_native_calls =
									stats.predicted_coordinate_native_calls,
							.live_native_handles = stats.live_native_handles,
							.main_instruction_count = stats.instruction_count,
							.continuation_instruction_count = 0U,
							.arithmetic_complete = stats.host_model_arithmetic_complete,
							.overflow = stats.overflow,
					};
				} else {
					auto const stats = owner.stats();
					auto const& shared = stats.shared_program;
					return {
							.host_model_bytes = stats.total_modeled_prepared_host_bytes,
							.shared_program_host_model_bytes =
									shared.total_modeled_prepared_host_bytes,
							.transform_owner_host_bytes = stats.transform_owner_host_bytes,
							.shared_program_host_capacity_bytes = shared.host_capacity_bytes,
							.native_host_element_bytes =
									stats.total_native_host_element_bytes,
							.native_device_element_bytes =
									shared.modeled_native_device_element_bytes,
							.projector_host_element_bytes =
									stats.native_projector_host_element_bytes,
							.resident_scratch_element_bytes =
									stats.resident_scratch_element_bytes,
							.largest_scratch_element_bytes =
									shared.largest_scratch_element_bytes,
							.scratch_matrix_count = stats.structured_scratch_matrices,
							.native_matrix_compilations = shared.native_matrix_compilations +
			                                      stats.native_projector_compilations,
							.native_matrix_cache_hits =
									shared.native_matrix_cache_hits + stats.projector_cache_hits,
							.coordinate_projector_compilations =
									shared.coordinate_projector_compilations,
							.coordinate_projector_cache_hits =
									shared.coordinate_projector_cache_hits,
							.coordinate_cover_cubes = shared.coordinate_cover_cubes,
							.coordinate_cover_cube_capacity =
									shared.coordinate_cover_cube_capacity,
							.coordinate_uncompressed_selected_count =
									shared.coordinate_uncompressed_selected_count,
							.predicted_coordinate_native_calls =
									shared.predicted_coordinate_native_calls,
							.live_native_handles =
									shared.live_native_handles + stats.unique_projectors,
							.main_instruction_count = stats.main_instruction_count,
							.continuation_instruction_count =
									stats.continuation_instruction_count,
							.arithmetic_complete = stats.host_model_arithmetic_complete,
							.overflow = stats.overflow,
					};
				}
			},
			prepared);
}

}  // namespace

void log_storage_stats(TransformSpec const& spec,
                       PreparedTransform const& prepared,
                       TransformRunResult const& run,
                       Qureg const& qureg) {
	auto const persistent = std::visit(
			[](auto const& value) {
				using Spec = std::remove_cvref_t<decltype(value)>;
				if constexpr (std::same_as<Spec, QSVTSpec>) {
					return qsvt_tools::circuit::storage_stats(value.transform.circuit());
				} else {
					auto roots = std::vector<qsvt_tools::circuit::UnitaryCircuit>{
							value.transform.circuit()};
					if (value.transform.postselection().continuation()) {
						roots.push_back(
								value.transform.postselection().continuation()->circuit());
					}
					return qsvt_tools::circuit::storage_stats(
							std::span<qsvt_tools::circuit::UnitaryCircuit const>{roots});
				}
			},
			spec);
	auto const memory = prepared_memory_stats(prepared);
	auto const amplitude_count = qureg.numAmps > 0
	                                 ? static_cast<std::size_t>(qureg.numAmps)
	                                 : std::size_t{};
	auto const state_bytes =
			amplitude_count == 0U ||
							amplitude_count >
									std::numeric_limits<std::size_t>::max() / sizeof(qcomp)
					? std::numeric_limits<std::size_t>::max()
					: amplitude_count * sizeof(qcomp);

	spdlog::info("Circuit persistent host model bytes: {}",
	             persistent.total_unique_persistent_host_bytes);
	spdlog::info("Circuit persistent graph bytes: {}",
	             persistent.graph_capacity_bytes);
	spdlog::info("Circuit persistent payload bytes: {}",
	             persistent.total_unique_payload_bytes);
	spdlog::info("Circuit persistent unique unitary payload bytes: {}",
	             persistent.unique_unitary_payload_bytes);
	spdlog::info("Circuit persistent storage complete: {}", persistent.complete);
	spdlog::info("Circuit persistent storage overflow: {}", persistent.overflow);
	spdlog::info("Prepared host model total bytes: {}", memory.host_model_bytes);
	spdlog::info("Prepared shared program host model bytes: {}",
	             memory.shared_program_host_model_bytes);
	spdlog::info("Prepared transform owner host bytes: {}",
	             memory.transform_owner_host_bytes);
	auto const& host_capacity = memory.shared_program_host_capacity_bytes;
	spdlog::info("Prepared shared program implementation object bytes: {}",
	             host_capacity.implementation_object_bytes);
	spdlog::info("Prepared shared program lowered program capacity bytes: {}",
	             host_capacity.lowered_program_capacity_bytes);
	spdlog::info("Prepared shared program native binding capacity bytes: {}",
	             host_capacity.native_binding_capacity_bytes);
	spdlog::info(
			"Prepared shared program application metadata capacity bytes: {}",
			host_capacity.application_metadata_capacity_bytes);
	spdlog::info("Prepared shared program execution workspace capacity bytes: {}",
	             host_capacity.execution_workspace_capacity_bytes);
	spdlog::info("Prepared shared program native cache owner capacity bytes: {}",
	             host_capacity.native_cache_owner_capacity_bytes);
	spdlog::info("Prepared shared program native cache lookup capacity bytes: {}",
	             host_capacity.native_cache_lookup_capacity_bytes);
	spdlog::info("Prepared shared program scratch entry capacity bytes: {}",
	             host_capacity.scratch_entry_capacity_bytes);
	spdlog::info(
			"Prepared shared program coordinate workspace capacity bytes: {}",
			host_capacity.coordinate_workspace_capacity_bytes);
	spdlog::info("Prepared shared program coordinate cover capacity bytes: {}",
	             host_capacity.coordinate_cover_capacity_bytes);
	spdlog::info("Prepared native host element bytes: {}",
	             memory.native_host_element_bytes);
	spdlog::info("Prepared projector host element bytes: {}",
	             memory.projector_host_element_bytes);
	if (memory.native_device_element_bytes) {
		spdlog::info("Prepared modelled native device element bytes: {}",
		             *memory.native_device_element_bytes);
	} else {
		spdlog::info("Prepared modelled native device element bytes: unavailable");
	}
	spdlog::info("Prepared structured scratch resident bytes: {}",
	             memory.resident_scratch_element_bytes);
	spdlog::info("Prepared largest structured scratch bytes: {}",
	             memory.largest_scratch_element_bytes);
	spdlog::info("Prepared structured scratch matrix count: {}",
	             memory.scratch_matrix_count);
	spdlog::info("Prepared native matrix compilations: {}",
	             memory.native_matrix_compilations);
	spdlog::info("Prepared native matrix cache hits: {}",
	             memory.native_matrix_cache_hits);
	spdlog::info("Prepared coordinate projector compilations: {}",
	             memory.coordinate_projector_compilations);
	spdlog::info("Prepared coordinate projector cache hits: {}",
	             memory.coordinate_projector_cache_hits);
	spdlog::info("Prepared coordinate cover cube count: {}",
	             memory.coordinate_cover_cubes);
	spdlog::info("Prepared coordinate cover cube capacity: {}",
	             memory.coordinate_cover_cube_capacity);
	spdlog::info("Prepared coordinate uncompressed selected count: {}",
	             memory.coordinate_uncompressed_selected_count);
	spdlog::info("Prepared predicted coordinate native calls: {}",
	             memory.predicted_coordinate_native_calls);
	spdlog::info("Prepared live native handles: {}", memory.live_native_handles);
	spdlog::info("Prepared main instruction count: {}",
	             memory.main_instruction_count);
	spdlog::info("Prepared continuation instruction count: {}",
	             memory.continuation_instruction_count);
	spdlog::info("Prepared host model arithmetic complete: {}",
	             memory.arithmetic_complete);
	spdlog::info("Prepared host model overflow: {}", memory.overflow);
	spdlog::info("Warm execution instructions applied: {}",
	             run.execution.instructions_applied);
	spdlog::info("Warm execution preparation storage blocks: {}",
	             run.execution.preparation_storage_blocks);
	spdlog::info("Warm execution application storage blocks: {}",
	             run.execution.application_storage_blocks);
	spdlog::info("Warm execution native matrix compilations: {}",
	             run.execution.native_matrix_compilations);
	spdlog::info("Warm execution scratch refills: {}",
	             run.execution.scratch_refills);
	spdlog::info("Warm execution scratch syncs: {}", run.execution.scratch_syncs);
	spdlog::info("Warm execution coordinate native calls: {}",
	             run.execution.coordinate_native_calls);
	spdlog::info("QuEST state-vector logical amplitude bytes: {}", state_bytes);
	spdlog::info("Measured process peak RSS (external): not measured by driver");
}
}  // namespace qsvt::driver::impl
