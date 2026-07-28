#include "detail.hpp"

namespace qsvt::driver::impl {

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

auto make_direct_controls(std::vector<Eigen::Matrix2cd> gates)
		-> std::expected<qsvt_tools::GQSVTControls, std::string> {
	auto admitted = qsvt_tools::GQSVTControls::direct(
			qsp_tools::solvers::GQSPControlSequence<double>{std::move(gates)});
	if (!admitted) {
		return std::unexpected("Generalized controls violate the Ni convention");
	}
	return std::move(*admitted);
}

auto make_multiplication_controls(std::vector<Eigen::Matrix2cd> gates,
                                  qsvt_tools::GQSVTPostselection postselection)
		-> std::expected<qsvt_tools::GQSVTControls, std::string> {
	switch (postselection) {
		case qsvt_tools::GQSVTPostselection::Odd:
			if (auto admitted = qsvt_tools::GQSVTControls::reduced_odd(
							qsp_tools::solvers::GQSPControlSequence<double>{
									std::move(gates)})) {
				return std::move(*admitted);
			}
			return std::unexpected("Reduced odd controls violate the Ni convention");
		case qsvt_tools::GQSVTPostselection::Even:
			if (auto admitted = qsvt_tools::GQSVTControls::reduced_even(
							qsp_tools::solvers::GQSPControlSequence<double>{
									std::move(gates)})) {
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
	for (Eigen::Index i = 0; i < vec.size(); ++i) {
		vec(i) = amps[static_cast<std::size_t>(i)];
	}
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
			for (Eigen::Index i = 0; i < dim; ++i) {
				state(i) = std::complex<double>{dist(rng), dist(rng)};
			}
			state.normalize();
			return state;
		}
	}
	state(0) = std::complex<double>{1.0, 0.0};
	return state;
}

auto embed_original_rhs_classic(Eigen::VectorXcd const& rhs, int total_qubits)
		-> Eigen::VectorXcd {
	Eigen::VectorXcd full =
			Eigen::VectorXcd::Zero(static_cast<Eigen::Index>(1ULL << total_qubits));
	for (Eigen::Index i = 0; i < rhs.size(); ++i) {
		auto const idx = static_cast<std::size_t>(i) << 1U;
		full(static_cast<Eigen::Index>(idx)) = rhs(i);
	}
	return full;
}

auto extract_classic_solution(Eigen::VectorXcd const& state,
                              Eigen::Index padded_dim,
                              std::size_t phase_count) -> Eigen::VectorXcd {
	(void)phase_count;
	Eigen::VectorXcd result = Eigen::VectorXcd::Zero(padded_dim);
	for (Eigen::Index i = 0; i < padded_dim; ++i) {
		auto const full_index = static_cast<std::size_t>(i) << 1U;
		result(i) = state(static_cast<Eigen::Index>(full_index));
	}
	return result;
}

auto crop_original_solution(Eigen::VectorXcd const& padded_solution,
                            Eigen::Index original_dim) -> Eigen::VectorXcd {
	return padded_solution.head(original_dim);
}

auto normalize_solution(Eigen::VectorXcd solution)
		-> std::expected<Eigen::VectorXcd, std::string> {
	double const norm = solution.norm();
	if (!std::isfinite(norm) || norm <= 1e-15) {
		return std::unexpected(
				std::string{"Extracted solution block has zero norm"});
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

auto capture_block_encoding_factory(RuntimeBlockEncoding const& encoding)
		-> BlockEncodingFactory {
	return [encoding](
						 Eigen::MatrixXcd const&) -> std::optional<RuntimeBlockEncoding> {
		return encoding;
	};
}

auto load_runtime_block_encoding(OperatorInput const& input)
		-> std::expected<RuntimeBlockEncoding, std::string> {
	auto encoding_opt =
			input.factory
					? input.factory(input.matrix)
					: qsvt_tools::block_encoding::create_block_encoding(input.matrix);
	if (!encoding_opt) {
		return std::unexpected(
				"Failed to construct the canonical block encoding for generalized "
				"QSVT");
	}
	return *encoding_opt;
}

auto load_projected_unitary_encoding(Eigen::MatrixXcd const& matrix,
                                     BlockEncodingFactory const& factory)
		-> std::expected<ProjectedUnitaryEncoding, std::string> {
	auto encoding_opt =
			factory ? factory(matrix)
							: qsvt_tools::block_encoding::create_block_encoding(matrix);
	if (!encoding_opt) {
		return std::unexpected(
				"Failed to construct the canonical block encoding for circuit QSVT");
	}
	auto projected =
			qsvt_tools::encoding::from_block_encoding(*encoding_opt, 1e-12);
	if (!projected) {
		return std::unexpected(
				"Failed to lift the block encoding into a projected-unitary circuit "
				"encoding");
	}
	return *projected;
}

auto is_projected_hermitian(RuntimeBlockEncoding const& encoding,
                            double tolerance) -> bool {
	if (encoding.PiL.cols() != encoding.PiR.cols()) {
		return false;
	}
	auto const u_diff =
			(encoding.U - encoding.U.adjoint()).lpNorm<Eigen::Infinity>();
	auto const pi_diff = (encoding.PiL - encoding.PiR).lpNorm<Eigen::Infinity>();
	return u_diff <= tolerance && pi_diff <= tolerance;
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

auto run_gqsvt(Qureg& qureg,
               qsvt_tools::circuit::Circuit const& circuit,
               qsvt_tools::GQSVTPostselection postselection,
               bool renormalize_postselection) -> bool {
	auto const status = qsvt_tools::apply_gqsvt_checked(
			qureg, circuit, postselection, renormalize_postselection);
	if (status == qsvt_tools::GQSVTApplyStatus::Success) {
		return true;
	}
	spdlog::error("GQSVT application failed: {}",
	              qsvt_tools::gqsvt_apply_status_label(status));
	return false;
}

auto run_qsvt(Qureg& qureg,
              Eigen::MatrixXcd const& matrix,
              ClassicPayload const& payload,
              qsvt_tools::GQSVTPostselection postselection,
              BlockEncodingFactory block_encoding_factory) -> bool {
	auto encoding =
			load_projected_unitary_encoding(matrix, block_encoding_factory);
	if (!encoding) {
		spdlog::error("QSVT circuit encoding failed: {}", encoding.error());
		return false;
	}
	auto const status = std::visit(
			[&](auto const& phases) {
				return qsvt_tools::apply_qsvt_checked(qureg, *encoding, phases,
		                                          postselection);
			},
			payload.phases);
	if (status == qsvt_tools::QSVTApplyStatus::Success) {
		return true;
	}
	spdlog::error("QSVT application failed: {}",
	              qsvt_tools::qsvt_apply_status_label(status));
	return false;
}
}  // namespace qsvt::driver::impl
