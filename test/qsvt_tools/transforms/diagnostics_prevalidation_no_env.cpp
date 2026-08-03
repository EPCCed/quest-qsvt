#include <backend/quest_diagnostics.hpp>
#include <standard_qsvt.hpp>

#include <array>
#include <Eigen/Core>

namespace {

auto transform() -> std::optional<qsvt_tools::QSVTTransform> {
	auto column = Eigen::MatrixXcd::Zero(2, 1).eval();
	column(0, 0) = 1.0;
	auto source = qsvt_tools::block_encoding::BlockEncoding<Eigen::MatrixXcd>{
			.U = Eigen::Matrix2cd::Identity(),
			.PiL = column,
			.PiR = column,
			.alpha = 1.0,
	};
	auto encoding = qsvt_tools::encoding::from_block_encoding(source);
	if (!encoding) {
		return std::nullopt;
	}
	constexpr auto raw = std::array{0.11, -0.23};
	auto phases = qsp_tools::solvers::make_pyqsp_wx_laurent_phases<double>(raw);
	if (!phases) {
		return std::nullopt;
	}
	auto result = qsvt_tools::create_qsvt_transform(*encoding, *phases);
	if (!result) {
		return std::nullopt;
	}
	return std::move(*result);
}

}  // namespace

int main() {
	auto value = transform();
	if (!value) {
		return 1;
	}
	auto mismatch = qsvt_tools::analysis::estimate_empirical_transform(
			*value, qsvt_tools::backend::quest::QuESTExecutor{},
			qsvt_tools::analysis::TransformReference{
					qsvt_tools::analysis::DenseReferenceOperator{
							Eigen::MatrixXcd::Zero(2, 1)}},
			qsvt_tools::analysis::ErrorEstimationOptions{.enabled = true});
	if (mismatch !=
	    std::unexpected(
					qsvt_tools::analysis::GuaranteeError::DimensionMismatch)) {
		return 2;
	}

	auto zero_counts = qsvt_tools::analysis::estimate_empirical_transform(
			*value, qsvt_tools::backend::quest::QuESTExecutor{},
			qsvt_tools::analysis::TransformReference{
					qsvt_tools::analysis::DenseReferenceOperator{
							Eigen::MatrixXcd::Zero(1, 1)}},
			qsvt_tools::analysis::ErrorEstimationOptions{
					.enabled = true,
					.dense_dimension_limit = 0,
					.probes = 0,
					.power_iterations = 0,
			});
	if (zero_counts !=
	    std::unexpected(qsvt_tools::analysis::GuaranteeError::InvalidOptions)) {
		return 3;
	}
	return 0;
}
