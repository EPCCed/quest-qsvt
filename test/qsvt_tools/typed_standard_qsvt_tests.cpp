#include <standard_qsvt.hpp>

#include "transforms/projected_encoding_factory_access.hpp"

#include <circuit/expression.hpp>
#include <circuit/freeze.hpp>
#include <circuit/recording.hpp>
#include <circuit/stats.hpp>
#include <gates/gates.hpp>

#include <spdlog/sinks/ostream_sink.h>
#include <spdlog/spdlog.h>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <complex>
#include <concepts>
#include <cstddef>
#include <expected>
#include <limits>
#include <memory>
#include <numbers>
#include <optional>
#include <ranges>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace {

using qsp_tools::solvers::CanonicalWxImagU00Phases;
using qsp_tools::solvers::QSPResponse;
using qsp_tools::solvers::WxLaurentPhases;
using qsp_tools::solvers::WxSymmetricPhases;
using qsvt_tools::BlockEncodingFactory;
using qsvt_tools::LogicalSubspaceLayout;
using qsvt_tools::QSVTTransform;
using qsvt_tools::TransformBuildError;
using qsvt_tools::circuit::UnitaryCircuit;
using qsvt_tools::encoding::ProjectedUnitaryEncodingCircuit;

using TransformResult = std::expected<QSVTTransform, TransformBuildError>;

class ScopedDefaultLogger final {
 public:
	explicit ScopedDefaultLogger(std::shared_ptr<spdlog::logger> replacement)
			: previous_(spdlog::default_logger()) {
		spdlog::set_default_logger(std::move(replacement));
	}
	~ScopedDefaultLogger() { spdlog::set_default_logger(std::move(previous_)); }

	ScopedDefaultLogger(ScopedDefaultLogger const&) = delete;
	auto operator=(ScopedDefaultLogger const&) -> ScopedDefaultLogger& = delete;

 private:
	std::shared_ptr<spdlog::logger> previous_;
};

struct ArbitraryConvention final {
	using value_type = double;
	static constexpr std::string_view convention = "arbitrary";
	static constexpr QSPResponse response = QSPResponse::ImagU00;

	[[nodiscard]] auto values() const -> std::span<double const> { return {}; }
};

template <typename Phases>
concept ProjectedEncodingAccepted =
		requires(ProjectedUnitaryEncodingCircuit const& encoding,
             Phases const& phases) {
			{
				qsvt_tools::create_qsvt_transform(encoding, phases)
			} -> std::same_as<TransformResult>;
		};

template <typename Phases>
concept MatrixAccepted = requires(Eigen::MatrixXcd const& matrix,
                                  Phases const& phases,
                                  BlockEncodingFactory factory) {
	{
		qsvt_tools::create_qsvt_transform(matrix, phases)
	} -> std::same_as<TransformResult>;
	{
		qsvt_tools::create_qsvt_transform(matrix, phases, 1e-12, factory)
	} -> std::same_as<TransformResult>;
};

template <typename Transform>
concept ReadOnlyTransform = requires(Transform const& transform) {
	{ transform.circuit() } -> std::same_as<UnitaryCircuit const&>;
	{
		transform.input_layout()
	} -> std::same_as<std::shared_ptr<LogicalSubspaceLayout const> const&>;
	{
		transform.output_layout()
	} -> std::same_as<std::shared_ptr<LogicalSubspaceLayout const> const&>;
	{ transform.degree() } -> std::same_as<std::size_t>;
	{ transform.normalization() } -> std::same_as<double>;
	{
		transform.source_guarantee()
	} -> std::same_as<qsvt_tools::analysis::BlockEncodingGuarantee const&>;
};

static_assert(qsp_tools::solvers::QSPPhaseConvention<ArbitraryConvention>);
static_assert(ProjectedEncodingAccepted<WxSymmetricPhases<double>>);
static_assert(ProjectedEncodingAccepted<WxLaurentPhases<double>>);
static_assert(MatrixAccepted<WxSymmetricPhases<double>>);
static_assert(MatrixAccepted<WxLaurentPhases<double>>);
static_assert(!ProjectedEncodingAccepted<CanonicalWxImagU00Phases<double>>);
static_assert(!ProjectedEncodingAccepted<std::vector<double>>);
static_assert(!ProjectedEncodingAccepted<std::span<double const>>);
static_assert(!ProjectedEncodingAccepted<ArbitraryConvention>);
static_assert(!ProjectedEncodingAccepted<WxSymmetricPhases<float>>);
static_assert(!ProjectedEncodingAccepted<WxLaurentPhases<float>>);
static_assert(!MatrixAccepted<CanonicalWxImagU00Phases<double>>);
static_assert(!MatrixAccepted<std::vector<double>>);
static_assert(!MatrixAccepted<ArbitraryConvention>);
static_assert(ReadOnlyTransform<QSVTTransform>);
static_assert(!std::is_aggregate_v<QSVTTransform>);
static_assert(!std::default_initializable<QSVTTransform>);
static_assert(
		!std::is_constructible_v<QSVTTransform,
                             UnitaryCircuit,
                             std::shared_ptr<LogicalSubspaceLayout const>,
                             std::shared_ptr<LogicalSubspaceLayout const>,
                             std::size_t,
                             double,
                             qsvt_tools::analysis::BlockEncodingGuarantee>);
static_assert(std::same_as<decltype(qsvt_tools::analysis::ValidationEvidence{}
                                        .observed_unitarity_defect),
                           std::optional<double>>);
static_assert(std::same_as<decltype(qsvt_tools::analysis::ValidationEvidence{}
                                        .observed_isometry_defect),
                           std::optional<double>>);
static_assert(std::same_as<decltype(qsvt_tools::analysis::ValidationEvidence{}
                                        .observed_oracle_hermiticity_defect),
                           std::optional<double>>);
static_assert(std::same_as<decltype(qsvt_tools::analysis::ValidationEvidence{}
                                        .hermiticity_tolerance),
                           std::optional<double>>);
static_assert(std::is_nothrow_move_constructible_v<
							qsvt_tools::encoding::ProjectedSubspace>);
static_assert(
		std::is_nothrow_move_assignable_v<qsvt_tools::encoding::ProjectedSubspace>);
static_assert(
		std::is_nothrow_move_constructible_v<ProjectedUnitaryEncodingCircuit>);
static_assert(
		std::is_nothrow_move_assignable_v<ProjectedUnitaryEncodingCircuit>);
static_assert(std::is_nothrow_move_constructible_v<QSVTTransform>);
static_assert(std::is_nothrow_move_assignable_v<QSVTTransform>);

auto identity_block_encoding()
		-> qsvt_tools::block_encoding::BlockEncoding<Eigen::MatrixXcd> {
	return {
			.U = Eigen::Matrix2cd::Identity(),
			.PiL = Eigen::Matrix2cd::Identity(),
			.PiR = Eigen::Matrix2cd::Identity(),
			.alpha = 1.0,
	};
}

auto scalar_block_encoding(double value, double alpha = 1.0)
		-> qsvt_tools::block_encoding::BlockEncoding<Eigen::MatrixXcd> {
	auto const normalized = value / alpha;
	auto const complement = std::sqrt(1.0 - normalized * normalized);
	auto oracle =
			(Eigen::Matrix2cd{} << normalized, complement, complement, -normalized)
					.finished();
	Eigen::MatrixXcd isometry = Eigen::MatrixXcd::Zero(2, 1);
	isometry(0, 0) = 1.0;
	return {.U = std::move(oracle),
	        .PiL = isometry,
	        .PiR = std::move(isometry),
	        .alpha = alpha};
}

auto asymmetric_encoding()
		-> qsvt_tools::block_encoding::BlockEncoding<Eigen::MatrixXcd> {
	auto oracle = Eigen::Matrix4cd::Zero().eval();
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

auto independent_laurent_projector_phases(std::span<double const> raw)
		-> std::vector<double> {
	auto result = std::vector<double>{raw.begin(), raw.end()};
	result.front() += std::numbers::pi / 2.0;
	result.front() -= std::numbers::pi / 4.0;
	if (result.size() == 1U) {
		result.front() -= std::numbers::pi / 4.0;
		return result;
	}
	for (std::size_t index = 1U; index + 1U < result.size(); ++index) {
		result[index] -= std::numbers::pi / 2.0;
	}
	result.back() -= std::numbers::pi / 4.0;
	return result;
}

struct ExpectedBranchInstruction final {
	std::string_view gate;
	qsvt_tools::gates::Orientation orientation;
	bool right_projector{};
	std::size_t phase_index{};
};

auto expected_branch(std::size_t degree)
		-> std::vector<ExpectedBranchInstruction> {
	auto expected = std::vector<ExpectedBranchInstruction>{};
	expected.reserve(2U * degree + 1U);
	for (std::size_t k = degree;; --k) {
		expected.push_back({.gate = "projector_phase",
		                    .orientation = qsvt_tools::gates::Orientation::forward,
		                    .right_projector = (k % 2U) == (degree % 2U),
		                    .phase_index = k});
		if (k == 0U) {
			break;
		}
		expected.push_back(
				{.gate = "dense_unitary",
		     .orientation = (k % 2U) == (degree % 2U)
		                        ? qsvt_tools::gates::Orientation::forward
		                        : qsvt_tools::gates::Orientation::adjoint});
	}
	return expected;
}

auto require_uncontrolled_gate(
		qsvt_tools::circuit::RecordedInstruction const& instruction,
		std::string_view gate,
		qsvt_tools::circuit::Qubit target) -> void {
	CHECK(instruction.gate == gate);
	CHECK(instruction.orientation == qsvt_tools::gates::Orientation::forward);
	CHECK(instruction.targets == std::vector{target});
	CHECK(instruction.controls.empty());
}

auto require_recorded_branch(
		std::span<qsvt_tools::circuit::RecordedInstruction const> instructions,
		std::span<ExpectedBranchInstruction const> expected,
		std::span<double const> phases,
		bool conjugate,
		qsvt_tools::circuit::PayloadKey left_projector,
		qsvt_tools::circuit::PayloadKey right_projector,
		qsvt_tools::circuit::PayloadKey oracle) -> void {
	REQUIRE(instructions.size() == expected.size());
	for (std::size_t index = 0; index < expected.size(); ++index) {
		auto const& actual = instructions[index];
		auto const& wanted = expected[index];
		CAPTURE(index, actual.gate);
		CHECK(actual.gate == wanted.gate);
		CHECK(actual.orientation == wanted.orientation);
		CHECK(actual.targets == std::vector{qsvt_tools::circuit::Qubit{1U},
		                                    qsvt_tools::circuit::Qubit{2U}});
		CHECK(actual.controls == std::vector{qsvt_tools::circuit::Control{
																 qsvt_tools::circuit::Qubit{0U}, true}});
		if (wanted.gate == "dense_unitary") {
			CHECK(actual.payload_keys == std::vector{oracle});
			CHECK(actual.scalars.empty());
		} else {
			auto const projector =
					wanted.right_projector ? right_projector : left_projector;
			CHECK(actual.payload_keys == std::vector{projector});
			REQUIRE(actual.scalars.size() == 1U);
			auto const sign = conjugate ? -1.0 : 1.0;
			CHECK(actual.scalars.front() ==
			      Catch::Approx(sign * phases[wanted.phase_index]).margin(1e-14));
		}
	}
}

auto projector_marker(qsvt_tools::encoding::ProjectedSubspace const& subspace) {
	auto targets = std::vector<qsvt_tools::circuit::Qubit>{
			subspace.query().begin(), subspace.query().end()};
	return qsvt_tools::circuit::shift(
			qsvt_tools::circuit::control(
					qsvt_tools::circuit::gate(qsvt_tools::gates::ProjectorPhase{
							std::move(targets), subspace.projector(),
							qsvt_tools::circuit::Radians{0.0}}),
					subspace.layout()->ancillas()),
			qsvt_tools::circuit::QubitOffset{1});
}

}  // namespace

TEST_CASE("typed standard QSVT public surface links independently",
          "[qsvt_transforms][typed][standard][api]") {
	auto encoding =
			qsvt_tools::encoding::from_block_encoding(identity_block_encoding());
	REQUIRE(encoding.has_value());

	constexpr auto raw = std::array{0.37};
	auto phases = qsp_tools::solvers::make_pyqsp_wx_symmetric_phases<double>(raw);
	REQUIRE(phases.has_value());

	auto transform = qsvt_tools::create_qsvt_transform(*encoding, *phases);
	REQUIRE(transform.has_value());
}

TEST_CASE("standard QSVT records the Tang--Tian physical schedule",
          "[qsvt_transforms][typed][standard][recording]") {
	auto encoding =
			qsvt_tools::encoding::from_block_encoding(asymmetric_encoding());
	REQUIRE(encoding.has_value());
	CHECK_FALSE(encoding->projected_hermitian());

	for (std::size_t degree = 0U; degree <= 3U; ++degree) {
		CAPTURE(degree);
		auto raw = std::vector<double>{};
		raw.reserve(degree + 1U);
		for (std::size_t index = 0; index <= degree; ++index) {
			raw.push_back(0.13 + 0.19 * static_cast<double>(index));
		}
		auto phases = qsp_tools::solvers::make_pyqsp_wx_laurent_phases<double>(raw);
		REQUIRE(phases.has_value());
		auto transform = qsvt_tools::create_qsvt_transform(*encoding, *phases);
		REQUIRE(transform.has_value());
		auto marked = qsvt_tools::circuit::freeze(
				qsvt_tools::circuit::sequence(
						projector_marker(encoding->left()),
						projector_marker(encoding->right()),
						qsvt_tools::circuit::shift(encoding->unitary(),
		                                   qsvt_tools::circuit::QubitOffset{1}),
						transform->circuit()),
				transform->circuit().shape());
		REQUIRE(marked.has_value());
		auto recording = qsvt_tools::circuit::record(*marked);
		REQUIRE(recording.has_value());

		auto const marked_instructions = recording->instructions();
		REQUIRE(marked_instructions.size() >= 3U);
		REQUIRE(marked_instructions[0].gate == "projector_phase");
		REQUIRE(marked_instructions[1].gate == "projector_phase");
		REQUIRE(marked_instructions[2].gate == "dense_unitary");
		REQUIRE(marked_instructions[0].payload_keys.size() == 1U);
		REQUIRE(marked_instructions[1].payload_keys.size() == 1U);
		REQUIRE(marked_instructions[2].payload_keys.size() == 1U);
		auto const left_projector = marked_instructions[0].payload_keys.front();
		auto const right_projector = marked_instructions[1].payload_keys.front();
		auto const oracle = marked_instructions[2].payload_keys.front();
		CHECK(left_projector != right_projector);
		auto const instructions = marked_instructions.subspan(3U);
		auto const branch = expected_branch(degree);
		REQUIRE(instructions.size() == 2U * branch.size() + 5U);
		require_uncontrolled_gate(instructions[0], "hadamard",
		                          qsvt_tools::circuit::Qubit{0U});
		require_uncontrolled_gate(instructions[1], "pauli_x",
		                          qsvt_tools::circuit::Qubit{0U});

		auto const canonical = instructions.subspan(2U, branch.size());
		auto const separator = 2U + branch.size();
		require_uncontrolled_gate(instructions[separator], "pauli_x",
		                          qsvt_tools::circuit::Qubit{0U});
		auto const conjugate = instructions.subspan(separator + 1U, branch.size());
		auto const readout = separator + branch.size() + 1U;
		require_uncontrolled_gate(instructions[readout], "rotate_z",
		                          qsvt_tools::circuit::Qubit{0U});
		require_uncontrolled_gate(instructions[readout + 1U], "hadamard",
		                          qsvt_tools::circuit::Qubit{0U});
		REQUIRE(instructions[readout].scalars.size() == 1U);
		auto const reduced = degree == 0U ? 0U : (degree - 1U) % 4U;
		CHECK(instructions[readout].scalars.front() ==
		      Catch::Approx(-static_cast<double>(reduced) * std::numbers::pi)
		          .margin(1e-14));

		auto const projector_phases = independent_laurent_projector_phases(raw);
		require_recorded_branch(canonical, branch, projector_phases, false,
		                        left_projector, right_projector, oracle);
		require_recorded_branch(conjugate, branch, projector_phases, true,
		                        left_projector, right_projector, oracle);
	}
}

TEST_CASE("conjugate projector phases are the exact canonical response image",
          "[qsvt_transforms][typed][standard][convention]") {
	constexpr auto raw = std::array{0.17, -0.41, 0.73, 1.19};
	auto public_phases =
			qsp_tools::solvers::make_pyqsp_wx_laurent_phases<double>(raw);
	REQUIRE(public_phases.has_value());
	auto canonical = qsp_tools::solvers::lower_to_canonical(*public_phases);
	auto positive = qsp_tools::solvers::wx_to_projector_phases(canonical);
	auto conjugate = qsp_tools::solvers::wx_to_projector_phases(
			qsp_tools::solvers::canonical_wx_conjugate_response(canonical));
	REQUIRE(positive.size() == conjugate.size());
	for (std::size_t index = 0; index < positive.size(); ++index) {
		CHECK(conjugate[index] == Catch::Approx(-positive[index]).margin(1e-14));
	}
}

TEST_CASE("standard QSVT metadata preserves the admitted logical subspaces",
          "[qsvt_transforms][typed][standard][metadata]") {
	auto source = asymmetric_encoding();
	source.alpha = 2.75;
	auto encoding = qsvt_tools::encoding::from_block_encoding(source);
	REQUIRE(encoding.has_value());

	for (std::size_t degree : {1U, 2U}) {
		CAPTURE(degree);
		auto raw = std::vector<double>(degree + 1U, 0.23);
		auto phases = qsp_tools::solvers::make_pyqsp_wx_laurent_phases<double>(raw);
		REQUIRE(phases.has_value());
		auto transform = qsvt_tools::create_qsvt_transform(*encoding, *phases);
		REQUIRE(transform.has_value());

		CHECK(transform->degree() == degree);
		CHECK(transform->normalization() == 2.75);
		CHECK(std::ranges::equal(transform->input_layout()->ancillas().values(),
		                         std::array{qsvt_tools::circuit::Control{
																 qsvt_tools::circuit::Qubit{0U}, false}}));
		CHECK(std::ranges::equal(transform->input_layout()->query(),
		                         std::array{qsvt_tools::circuit::Qubit{1U},
		                                    qsvt_tools::circuit::Qubit{2U}}));
		CHECK(transform->input_layout()->isometry() ==
		      encoding->right().isometry());
		CHECK(transform->output_layout()->isometry() ==
		      (degree % 2U == 0U ? encoding->right().isometry()
		                         : encoding->left().isometry()));
		CHECK((transform->input_layout() == transform->output_layout()) ==
		      (degree % 2U == 0U));

		auto const& guarantee = transform->source_guarantee();
		CHECK(guarantee.alpha == 2.75);
		CHECK(guarantee.block_error == 0.0);
		CHECK_FALSE(guarantee.full_oracle_error.has_value());
		CHECK(guarantee.provenance.find("admitted logical block") !=
		      std::string::npos);
		CHECK(guarantee.validation.finite_matrices);
		CHECK(guarantee.validation.power_of_two_dimensions);
		CHECK(guarantee.validation.unitary_controls);
		CHECK(guarantee.validation.controls_disjoint);
		CHECK(guarantee.validation.normalized_isometries);
		CHECK(guarantee.validation.route_contract);
		CHECK(guarantee.validation.postselection_layout);
		CHECK(guarantee.validation.polynomial_has_required_parity);
		CHECK(guarantee.validation.qsvt_bounded);
		CHECK(guarantee.validation.encoding_contractive);
		CHECK_FALSE(guarantee.validation.reference_contractive);
		CHECK_FALSE(guarantee.validation.observed_unitarity_defect.has_value());
		CHECK_FALSE(guarantee.validation.observed_isometry_defect.has_value());
	}
}

TEST_CASE("standard QSVT matrix factories are admitted strictly and once",
          "[qsvt_transforms][typed][standard][factory][validation]") {
	constexpr auto raw = std::array{0.31, -0.27};
	auto phases = qsp_tools::solvers::make_pyqsp_wx_laurent_phases<double>(raw);
	REQUIRE(phases.has_value());
	Eigen::MatrixXcd matrix(1, 1);
	matrix << std::complex<double>{0.4, -0.2};

	SECTION("matching factory") {
		std::size_t invocations = 0U;
		BlockEncodingFactory factory = [&](Eigen::MatrixXcd const& supplied) {
			++invocations;
			CHECK(supplied.isApprox(matrix, 0.0));
			return qsvt_tools::block_encoding::create_block_encoding(supplied);
		};
		auto transform =
				qsvt_tools::create_qsvt_transform(matrix, *phases, 1e-12, factory);
		REQUIRE(transform.has_value());
		CHECK(invocations == 1U);
		CHECK(transform->source_guarantee().block_error <= 1e-10);
		CHECK(transform->source_guarantee().provenance.find("custom") !=
		      std::string::npos);
	}

	SECTION("empty factory result") {
		std::size_t invocations = 0U;
		BlockEncodingFactory factory = [&](Eigen::MatrixXcd const&)
				-> std::optional<
						qsvt_tools::block_encoding::BlockEncoding<Eigen::MatrixXcd>> {
			++invocations;
			return std::nullopt;
		};
		auto transform =
				qsvt_tools::create_qsvt_transform(matrix, *phases, 1e-12, factory);
		REQUIRE_FALSE(transform.has_value());
		CHECK(invocations == 1U);
		CHECK(transform.error().code ==
		      qsvt_tools::TransformBuildErrorCode::invalid_encoding);
		CHECK(std::holds_alternative<std::monostate>(transform.error().cause));
	}

	SECTION("unrelated valid block") {
		std::size_t invocations = 0U;
		BlockEncodingFactory factory = [&](Eigen::MatrixXcd const&) {
			++invocations;
			Eigen::MatrixXcd unrelated(1, 1);
			unrelated << -0.7;
			return qsvt_tools::block_encoding::create_block_encoding(unrelated);
		};
		auto transform =
				qsvt_tools::create_qsvt_transform(matrix, *phases, 1e-12, factory);
		REQUIRE_FALSE(transform.has_value());
		CHECK(invocations == 1U);
		CHECK(transform.error().code ==
		      qsvt_tools::TransformBuildErrorCode::invalid_encoding);
		CHECK(transform.error().detail.find("does not encode") !=
		      std::string::npos);
	}

	SECTION("near-boundary source above its claimed normalization") {
		Eigen::MatrixXcd near_boundary(1, 1);
		near_boundary << 1.0 + 5e-11;
		std::size_t invocations = 0U;
		BlockEncodingFactory factory = [&](Eigen::MatrixXcd const& supplied) {
			++invocations;
			CHECK(supplied.isApprox(near_boundary, 0.0));
			return std::optional{scalar_block_encoding(1.0)};
		};
		auto transform = qsvt_tools::create_qsvt_transform(
				near_boundary, *phases, 1e-12, std::move(factory));
		if (!transform) {
			INFO(transform.error().detail);
		}
		REQUIRE(transform.has_value());
		CHECK(invocations == 1U);
		CHECK(transform->source_guarantee().block_error == Catch::Approx(5e-11));
		CHECK_FALSE(transform->source_guarantee().validation.reference_contractive);
	}

	SECTION("malformed block") {
		std::size_t invocations = 0U;
		BlockEncodingFactory factory = [&](Eigen::MatrixXcd const&) {
			++invocations;
			auto malformed = identity_block_encoding();
			malformed.U(0, 0) = 0.5;
			return std::optional{std::move(malformed)};
		};
		auto transform =
				qsvt_tools::create_qsvt_transform(matrix, *phases, 1e-12, factory);
		REQUIRE_FALSE(transform.has_value());
		CHECK(invocations == 1U);
		CHECK(transform.error().code ==
		      qsvt_tools::TransformBuildErrorCode::invalid_encoding);
		CHECK(std::holds_alternative<qsvt_tools::circuit::BuildError>(
				transform.error().cause));
	}

	SECTION("overflowing block residual") {
		auto const maximum = std::numeric_limits<double>::max();
		Eigen::MatrixXcd extreme(1, 1);
		extreme << -maximum;
		std::size_t invocations = 0U;
		BlockEncodingFactory factory = [&](Eigen::MatrixXcd const&) {
			++invocations;
			auto source = scalar_block_encoding(maximum, maximum);
			return std::optional{std::move(source)};
		};
		auto transform = qsvt_tools::create_qsvt_transform(extreme, *phases, 1e-12,
		                                                   std::move(factory));
		REQUIRE_FALSE(transform.has_value());
		CHECK(invocations == 1U);
		CHECK(transform.error().code ==
		      qsvt_tools::TransformBuildErrorCode::invalid_encoding);
		CHECK(transform.error().detail.find("non-finite") != std::string::npos);
	}
}

TEST_CASE("source guarantees replace without rebuilding admitted payloads",
          "[qsvt_transforms][typed][standard][factory][admission][storage]") {
	auto admitted =
			qsvt_tools::encoding::from_block_encoding(asymmetric_encoding());
	REQUIRE(admitted);
	auto replacement = qsvt_tools::analysis::BlockEncodingGuarantee{
			.alpha = admitted->alpha(),
			.block_error = 0.125,
			.provenance = "matrix-level residual",
	};
	auto replaced = qsvt_tools::encoding::detail::replace_source_guarantee(
			*admitted, std::move(replacement));
	REQUIRE(replaced);

	auto const roots = std::array{admitted->unitary(), replaced->unitary()};
	auto const stats = qsvt_tools::circuit::storage_stats(
			std::span{roots.data(), roots.size()});
	CHECK(stats.unique_unitary_payload_count == 1U);
	CHECK(admitted->left().isometry() != admitted->right().isometry());
	CHECK(replaced->left().isometry() == admitted->left().isometry());
	CHECK(replaced->right().isometry() == admitted->right().isometry());
	CHECK(replaced->left().projector() == admitted->left().projector());
	CHECK(replaced->right().projector() == admitted->right().projector());
	CHECK(replaced->projected_hermitian() == admitted->projected_hermitian());
	CHECK(replaced->observed_oracle_hermiticity_defect() ==
	      admitted->observed_oracle_hermiticity_defect());
	CHECK(replaced->hermiticity_tolerance() == admitted->hermiticity_tolerance());
	CHECK(replaced->source_guarantee().block_error == 0.125);
	CHECK(replaced->source_guarantee().provenance == "matrix-level residual");

	auto mismatched = qsvt_tools::analysis::BlockEncodingGuarantee{
			.alpha = admitted->alpha() + 1.0,
			.block_error = 0.0,
			.provenance = "mismatched",
	};
	auto mismatch = qsvt_tools::encoding::detail::replace_source_guarantee(
			*admitted, std::move(mismatched));
	REQUIRE_FALSE(mismatch);
	CHECK(mismatch.error().code ==
	      qsvt_tools::TransformBuildErrorCode::invalid_encoding);
	CHECK(mismatch.error().detail ==
	      "source guarantee is malformed or its normalization mismatches the block "
	      "encoding");

	auto malformed = qsvt_tools::analysis::BlockEncodingGuarantee{
			.alpha = admitted->alpha(),
			.block_error = -1.0,
			.provenance = "malformed",
	};
	auto rejected = qsvt_tools::encoding::detail::replace_source_guarantee(
			*admitted, std::move(malformed));
	REQUIRE_FALSE(rejected);
	CHECK(rejected.error().code ==
	      qsvt_tools::TransformBuildErrorCode::invalid_encoding);
	CHECK(rejected.error().detail == mismatch.error().detail);
}

TEST_CASE("standard QSVT matrix construction does not log",
          "[qsvt_transforms][typed][standard][validation][logging]") {
	constexpr auto raw = std::array{0.21};
	auto phases = qsp_tools::solvers::make_pyqsp_wx_symmetric_phases<double>(raw);
	REQUIRE(phases.has_value());
	auto captured = std::ostringstream{};
	auto sink = std::make_shared<spdlog::sinks::ostream_sink_mt>(captured);
	auto logger = std::make_shared<spdlog::logger>("qsvt-core-capture", sink);
	logger->set_level(spdlog::level::trace);
	logger->flush_on(spdlog::level::trace);
	{
		auto scoped_logger = ScopedDefaultLogger{logger};
		SECTION("padded default construction") {
			auto matrix = (0.4 * Eigen::Matrix3cd::Identity()).eval();
			auto transform = qsvt_tools::create_qsvt_transform(matrix, *phases);
			REQUIRE(transform.has_value());
		}

		SECTION("malformed custom factory result") {
			Eigen::MatrixXcd matrix(1, 1);
			matrix << 0.4;
			BlockEncodingFactory factory = [](Eigen::MatrixXcd const&) {
				auto malformed = identity_block_encoding();
				malformed.U(0, 0) = 0.5;
				return std::optional{std::move(malformed)};
			};
			auto transform = qsvt_tools::create_qsvt_transform(matrix, *phases, 1e-12,
			                                                   std::move(factory));
			REQUIRE_FALSE(transform.has_value());
			CHECK(transform.error().code ==
			      qsvt_tools::TransformBuildErrorCode::invalid_encoding);
			CHECK(std::holds_alternative<qsvt_tools::circuit::BuildError>(
					transform.error().cause));
		}
	}
	CHECK(captured.str().empty());
}

TEST_CASE("standard QSVT preserves public phase values across moves",
          "[qsvt_transforms][typed][standard][lifetime][moved_phase]") {
	auto encoding =
			qsvt_tools::encoding::from_block_encoding(identity_block_encoding());
	REQUIRE(encoding.has_value());
	Eigen::MatrixXcd matrix(1, 1);
	matrix << 0.4;

	SECTION("projected symmetric") {
		constexpr auto raw = std::array{0.21};
		auto source =
				qsp_tools::solvers::make_pyqsp_wx_symmetric_phases<double>(raw);
		REQUIRE(source.has_value());
		auto owner = std::move(*source);
		REQUIRE(std::ranges::equal(source->values(), raw));
		REQUIRE(std::ranges::equal(owner.values(), raw));
		auto result = qsvt_tools::create_qsvt_transform(*encoding, *source);
		REQUIRE(result.has_value());
	}

	SECTION("projected Laurent") {
		constexpr auto raw = std::array{0.21, -0.17};
		auto source = qsp_tools::solvers::make_pyqsp_wx_laurent_phases<double>(raw);
		REQUIRE(source.has_value());
		auto owner = std::move(*source);
		REQUIRE(std::ranges::equal(source->values(), raw));
		REQUIRE(std::ranges::equal(owner.values(), raw));
		auto result = qsvt_tools::create_qsvt_transform(*encoding, *source);
		REQUIRE(result.has_value());
	}

	SECTION("matrix symmetric") {
		constexpr auto raw = std::array{0.21};
		auto source =
				qsp_tools::solvers::make_pyqsp_wx_symmetric_phases<double>(raw);
		REQUIRE(source.has_value());
		auto owner = std::move(*source);
		REQUIRE(std::ranges::equal(source->values(), raw));
		REQUIRE(std::ranges::equal(owner.values(), raw));
		std::size_t invocations = 0U;
		BlockEncodingFactory factory = [&](Eigen::MatrixXcd const&) {
			++invocations;
			return std::optional{scalar_block_encoding(0.4)};
		};
		auto result =
				qsvt_tools::create_qsvt_transform(matrix, *source, 1e-12, factory);
		REQUIRE(result.has_value());
		CHECK(invocations == 1U);
	}

	SECTION("matrix Laurent") {
		constexpr auto raw = std::array{0.21, -0.17};
		auto source = qsp_tools::solvers::make_pyqsp_wx_laurent_phases<double>(raw);
		REQUIRE(source.has_value());
		auto owner = std::move(*source);
		REQUIRE(std::ranges::equal(source->values(), raw));
		REQUIRE(std::ranges::equal(owner.values(), raw));
		std::size_t invocations = 0U;
		BlockEncodingFactory factory = [&](Eigen::MatrixXcd const&) {
			++invocations;
			return std::optional{scalar_block_encoding(0.4)};
		};
		auto result =
				qsvt_tools::create_qsvt_transform(matrix, *source, 1e-12, factory);
		REQUIRE(result.has_value());
		CHECK(invocations == 1U);
	}
}

TEST_CASE("immutable QSVT handles preserve both values across moves",
          "[qsvt_transforms][typed][standard][lifetime][copy_like_move]") {
	auto admitted =
			qsvt_tools::encoding::from_block_encoding(identity_block_encoding());
	REQUIRE(admitted.has_value());
	auto source_encoding = std::move(*admitted);
	auto const left_layout = source_encoding.left().layout();
	auto const right_layout = source_encoding.right().layout();
	auto const oracle_shape = source_encoding.unitary().shape();
	auto destination_encoding = std::move(source_encoding);
	auto assigned_encoding = destination_encoding;
	assigned_encoding = std::move(source_encoding);

	for (auto const* encoding :
	     {&source_encoding, &destination_encoding, &assigned_encoding}) {
		REQUIRE(encoding->left().layout());
		REQUIRE(encoding->right().layout());
		CHECK(encoding->left().layout() == left_layout);
		CHECK(encoding->right().layout() == right_layout);
		CHECK(encoding->unitary().shape() == oracle_shape);
	}

	constexpr auto raw = std::array{0.21, -0.17};
	auto phases = qsp_tools::solvers::make_pyqsp_wx_laurent_phases<double>(raw);
	REQUIRE(phases.has_value());
	auto source_transform =
			qsvt_tools::create_qsvt_transform(source_encoding, *phases);
	REQUIRE(source_transform.has_value());
	auto const input_layout = source_transform->input_layout();
	auto const output_layout = source_transform->output_layout();
	auto const degree = source_transform->degree();
	auto const normalization = source_transform->normalization();
	auto const* guarantee = &source_transform->source_guarantee();
	auto destination_transform = std::move(*source_transform);
	auto assigned_transform = destination_transform;
	assigned_transform = std::move(*source_transform);

	for (auto const* transform :
	     {&*source_transform, &destination_transform, &assigned_transform}) {
		REQUIRE(transform->input_layout());
		REQUIRE(transform->output_layout());
		CHECK(transform->input_layout() == input_layout);
		CHECK(transform->output_layout() == output_layout);
		CHECK(transform->degree() == degree);
		CHECK(transform->normalization() == normalization);
		CHECK(&transform->source_guarantee() == guarantee);
		auto recording = qsvt_tools::circuit::record(transform->circuit());
		REQUIRE(recording.has_value());
		CHECK(recording->instructions().size() == 11U);
	}
}

TEST_CASE("standard QSVT retains one oracle payload with linear scalar storage",
          "[qsvt_transforms][typed][standard][storage]") {
	auto encoding =
			qsvt_tools::encoding::from_block_encoding(asymmetric_encoding());
	REQUIRE(encoding.has_value());
	auto oracle_bytes = std::optional<std::size_t>{};

	for (std::size_t degree : {1U, 16U, 64U, 128U, 8105U}) {
		CAPTURE(degree);
		auto raw = std::vector<double>{};
		raw.reserve(degree + 1U);
		std::ranges::transform(std::views::iota(std::size_t{0}, degree + 1U),
		                       std::back_inserter(raw), [](std::size_t index) {
														 return 0.01 +
			                              static_cast<double>(index % 17U) * 0.007;
													 });
		auto phases = qsp_tools::solvers::make_pyqsp_wx_laurent_phases<double>(raw);
		REQUIRE(phases.has_value());
		auto transform = qsvt_tools::create_qsvt_transform(*encoding, *phases);
		REQUIRE(transform.has_value());
		auto const stats = qsvt_tools::circuit::storage_stats(transform->circuit());
		CHECK(stats.complete);
		CHECK_FALSE(stats.overflow);
		CHECK(stats.unique_unitary_payload_count == 1U);
		CHECK(stats.unique_dense_projector_payload_count == 0U);
		CHECK(stats.unique_dense_projector_payload_bytes == 0U);
		CHECK(stats.logical_gate_count == 4U * degree + 7U);
		CHECK(stats.scalar_count == 2U * degree + 3U);
		CHECK(stats.unique_unitary_payload_bytes > 0U);
		if (!oracle_bytes) {
			oracle_bytes = stats.unique_unitary_payload_bytes;
		}
		CHECK(stats.unique_unitary_payload_bytes == *oracle_bytes);
		CHECK(stats.unique_physical_node_count <= 16U * degree + 64U);
		CHECK(stats.edge_count <= 20U * degree + 64U);

		if (degree == 8105U) {
			auto recording = qsvt_tools::circuit::record(transform->circuit());
			REQUIRE(recording.has_value());
			CHECK(recording->instructions().size() == 4U * degree + 7U);
		}
	}
}
