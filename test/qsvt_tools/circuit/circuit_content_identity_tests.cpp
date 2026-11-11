#if defined(__clang__)
#pragma clang diagnostic ignored "-Wc2y-extensions"
#endif

#include "content_identity_test_support.hpp"
#include "freeze_inspector.hpp"
#include "numeric_environment.hpp"

#include <circuit/freeze.hpp>
#include <circuit/payloads.hpp>
#include <circuit/stats.hpp>
#include <gates/gates.hpp>

#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <complex>
#include <concepts>
#include <cstddef>
#include <Eigen/Core>
#include <expected>
#include <memory>
#include <ranges>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace {

using namespace qsvt_tools::circuit;
using namespace qsvt_tools::gates;
namespace testing = qsvt_tools::circuit::detail::testing;
namespace numeric_testing = qsvt_tools::circuit::testing;
namespace circuit_detail = qsvt_tools::circuit::detail;
using qsvt_tools::circuit::detail::PayloadValue;

constexpr auto first_fingerprint = NumericEnvironmentFingerprint{
		.proof_model_version = 7U,
		.rounding_mode = 11,
		.gradual_underflow = true,
		.relevant_fp_control_bits = 13U,
};

constexpr auto second_fingerprint = NumericEnvironmentFingerprint{
		.proof_model_version = 17U,
		.rounding_mode = 19,
		.gradual_underflow = false,
		.relevant_fp_control_bits = 23U,
};

auto first_environment() noexcept
		-> std::expected<NumericEnvironmentFingerprint, NumericEnvironmentIssue> {
	return first_fingerprint;
}

auto second_environment() noexcept
		-> std::expected<NumericEnvironmentFingerprint, NumericEnvironmentIssue> {
	return second_fingerprint;
}

auto identity_unitary() -> UnitaryHandle {
	auto made = make_unitary(Eigen::Matrix2cd::Identity());
	REQUIRE(made);
	return *made;
}

auto make_basis_isometry(Eigen::Index rows) -> IsometryHandle {
	auto value = Eigen::MatrixXcd::Zero(rows, 1).eval();
	value(0, 0) = 1.0;
	auto made = make_isometry(std::move(value));
	REQUIRE(made);
	return *made;
}

auto coordinate_projector(std::size_t dimension,
                          std::vector<std::size_t> basis_indices)
		-> ProjectorHandle {
	auto made = make_projector(CoordinateProjector{
			.dimension = dimension,
			.basis_indices = std::move(basis_indices),
	});
	REQUIRE(made);
	return *made;
}

auto distinct_unitary_gates(std::size_t count) {
	auto gates = std::vector<decltype(gate(
			DenseUnitary{{Qubit{0U}}, std::declval<UnitaryHandle>()}))>{};
	gates.reserve(count);
	for (auto const index : std::views::iota(std::size_t{0}, count)) {
		auto value = Eigen::Matrix2cd::Identity().eval();
		value(0, 0) = std::polar(1.0, static_cast<double>(index + 1U) / 1024.0);
		auto payload = make_unitary(std::move(value));
		REQUIRE(payload);
		gates.push_back(gate(DenseUnitary{{Qubit{0U}}, *payload}));
	}
	return gates;
}

auto distinct_isometry_projector_gates(std::size_t count) {
	auto gates = std::vector<decltype(gate(
			ProjectorReflection{{Qubit{0U}}, std::declval<ProjectorHandle>()}))>{};
	gates.reserve(count);
	for (auto const index : std::views::iota(std::size_t{0}, count)) {
		auto const angle =
				static_cast<double>(index + 1U) / static_cast<double>(2U * count + 1U);
		auto value = Eigen::MatrixXcd{2, 1};
		value << std::complex<double>{std::cos(angle), 0.0},
				std::complex<double>{std::sin(angle), 0.0};
		auto isometry = make_isometry(std::move(value));
		REQUIRE(isometry);
		auto projector = make_projector(IsometryProjector{*isometry});
		REQUIRE(projector);
		gates.push_back(gate(ProjectorReflection{{Qubit{0U}}, *projector}));
	}
	return gates;
}

TEST_CASE("Canonical content identity is kind shape and exact-value sensitive",
          "[circuit][content-identity]") {
	auto const first = identity_unitary();
	auto const equal = identity_unitary();
	CHECK(testing::exact_content_equal(PayloadValue{first}, PayloadValue{equal}));

	auto positive_zero = Eigen::VectorXcd::Ones(2).eval();
	positive_zero(0) = std::complex<double>{1.0, 0.0};
	auto negative_zero = positive_zero;
	negative_zero(0) = std::complex<double>{1.0, -0.0};
	auto const positive = make_diagonal(std::move(positive_zero));
	auto const negative = make_diagonal(std::move(negative_zero));
	REQUIRE(positive);
	REQUIRE(negative);
	CHECK(testing::exact_content_equal(PayloadValue{*positive},
	                                   PayloadValue{*negative}));

	auto adjacent_values = Eigen::VectorXcd::Ones(2).eval();
	adjacent_values(0) = std::nextafter(1.0, 0.0);
	auto const adjacent = make_diagonal(std::move(adjacent_values));
	REQUIRE(adjacent);
	CHECK_FALSE(testing::exact_content_equal(PayloadValue{*positive},
	                                         PayloadValue{*adjacent}));

	auto const narrow = make_basis_isometry(2);
	auto const tall = make_basis_isometry(4);
	CHECK_FALSE(
			testing::exact_content_equal(PayloadValue{narrow}, PayloadValue{tall}));

	auto const projector = make_dense_projector(Eigen::Matrix2cd::Identity());
	REQUIRE(projector);
	CHECK_FALSE(testing::exact_content_equal(PayloadValue{first},
	                                         PayloadValue{*projector}));
}

TEST_CASE(
		"One freeze pool shares content while retaining copied descriptor evidence",
		"[circuit][content-identity][pool][evidence]") {
	auto const first = numeric_testing::make_unitary_with_capture(
			Eigen::Matrix2cd::Identity(), ValidationTolerance{}, &first_environment);
	auto const second = numeric_testing::make_unitary_with_capture(
			Eigen::Matrix2cd::Identity(), ValidationTolerance{}, &second_environment);
	REQUIRE(first);
	REQUIRE(second);
	REQUIRE(first->get() != second->get());
	auto const first_copy = std::make_shared<UnitaryPayload>(**first);
	auto second_copy = **second;
	auto const second_owner =
			std::make_shared<UnitaryPayload>(std::move(second_copy));
	CHECK(first_copy.get() != first->get());
	CHECK(PayloadNumericsAccess::fingerprint(second_copy) == second_fingerprint);

	auto frozen = freeze(sequence(gate(DenseUnitary{{Qubit{0U}}, first_copy}),
	                              gate(DenseUnitary{{Qubit{0U}}, second_owner})),
	                     RegisterShape{1U});
	REQUIRE(frozen);
	auto const payloads = testing::inspect_payloads(*frozen);
	REQUIRE(payloads.size() == 2U);
	auto const retained_first = std::get<UnitaryHandle>(payloads[0]);
	auto const retained_second = std::get<UnitaryHandle>(payloads[1]);
	CHECK(retained_first.get() != retained_second.get());
	CHECK(testing::content_token(retained_first) ==
	      testing::content_token(retained_second));
	CHECK(PayloadNumericsAccess::fingerprint(*retained_first) ==
	      first_fingerprint);
	CHECK(PayloadNumericsAccess::fingerprint(*retained_second) ==
	      second_fingerprint);
	for (auto const& [retained, admitted] :
	     std::array{std::pair{retained_first, *first},
	                std::pair{retained_second, *second}}) {
		CHECK(testing::exact_content_equal(PayloadValue{retained},
		                                   PayloadValue{admitted}));
		auto const retained_numerics = PayloadNumericsAccess::numerics(*retained);
		auto const admitted_numerics = PayloadNumericsAccess::numerics(*admitted);
		CHECK(retained_numerics.dimension == admitted_numerics.dimension);
		CHECK(retained_numerics.left_gram_error_bound ==
		      admitted_numerics.left_gram_error_bound);
		CHECK(retained_numerics.right_gram_error_bound ==
		      admitted_numerics.right_gram_error_bound);
		CHECK(retained_numerics.max_row_norm_bound ==
		      admitted_numerics.max_row_norm_bound);
		CHECK(retained_numerics.max_column_norm_bound ==
		      admitted_numerics.max_column_norm_bound);
	}

	auto const stats = storage_stats(*frozen);
	CHECK(stats.unique_unitary_payload_count == 1U);
	CHECK(stats.physically_retained_numerical_content_count == 1U);
	CHECK(stats.physically_retained_numerical_content_bytes ==
	      first->get()->bytes());
	CHECK(stats.payload_descriptor_evidence_count == 2U);
	CHECK(stats.payload_descriptor_evidence_bytes > 0U);
}

TEST_CASE("A digest collision cannot merge unequal numerical content",
          "[circuit][content-identity][collision]") {
	auto const collision = testing::ScopedContentDigestCollision{};
	auto first_value = Eigen::Matrix2cd::Identity().eval();
	auto second_value = Eigen::Matrix2cd::Identity().eval();
	second_value(0, 0) = -1.0;
	auto const first = make_unitary(std::move(first_value));
	auto const second = make_unitary(std::move(second_value));
	REQUIRE(first);
	REQUIRE(second);
	REQUIRE_FALSE(testing::exact_content_equal(PayloadValue{*first},
	                                           PayloadValue{*second}));

	auto frozen = freeze(sequence(gate(DenseUnitary{{Qubit{0U}}, *first}),
	                              gate(DenseUnitary{{Qubit{0U}}, *second})),
	                     RegisterShape{1U});
	REQUIRE(frozen);
	auto const payloads = testing::inspect_payloads(*frozen);
	REQUIRE(payloads.size() == 2U);
	CHECK(testing::content_token(std::get<UnitaryHandle>(payloads[0])) !=
	      testing::content_token(std::get<UnitaryHandle>(payloads[1])));
	auto const stats = storage_stats(*frozen);
	CHECK(stats.unique_unitary_payload_count == 2U);
	CHECK(stats.physically_retained_numerical_content_count == 2U);
}

TEST_CASE("Distinct payload indexing performs no cross-digest comparisons",
          "[circuit][content-identity][work][linear]") {
	constexpr auto count = std::size_t{96U};
	auto gates = distinct_unitary_gates(count);
	// The freeze pool indexes the digests retained by factory admission.
	testing::reset_exact_content_index_work();

	auto frozen = freeze(sequence(std::move(gates)), RegisterShape{1U});
	REQUIRE(frozen);
	auto const freeze_work = testing::exact_content_index_work();
	CHECK(freeze_work.alias_index_lookups == count);
	CHECK(freeze_work.digest_index_lookups == count);
	CHECK(freeze_work.exact_content_comparisons == 0U);

	testing::reset_exact_content_index_work();
	auto const stats = storage_stats(*frozen);
	CHECK(stats.unique_unitary_payload_count == count);
	auto const stats_work = testing::exact_content_index_work();
	CHECK(stats_work.alias_index_lookups == count);
	CHECK(stats_work.digest_index_lookups == count);
	CHECK(stats_work.exact_content_comparisons == 0U);
}

TEST_CASE("Forced digest buckets retain exact collision comparisons",
          "[circuit][content-identity][work][collision]") {
	constexpr auto count = std::size_t{24U};
	constexpr auto collision_comparisons = count * (count - 1U) / 2U;
	auto const collision = testing::ScopedContentDigestCollision{};
	auto gates = distinct_unitary_gates(count);
	testing::reset_exact_content_index_work();

	auto frozen = freeze(sequence(std::move(gates)), RegisterShape{1U});
	REQUIRE(frozen);
	CHECK(testing::exact_content_index_work().exact_content_comparisons ==
	      collision_comparisons);

	testing::reset_exact_content_index_work();
	auto const stats = storage_stats(*frozen);
	CHECK(stats.unique_unitary_payload_count == count);
	CHECK(testing::exact_content_index_work().exact_content_comparisons ==
	      collision_comparisons);
}

TEST_CASE("Nested projector rewrites use typed alias indexes",
          "[circuit][content-identity][work][projector]") {
	constexpr auto count = std::size_t{48U};
	auto gates = distinct_isometry_projector_gates(count);
	testing::reset_exact_content_index_work();

	auto frozen = freeze(sequence(std::move(gates)), RegisterShape{1U});
	REQUIRE(frozen);
	auto const freeze_work = testing::exact_content_index_work();
	CHECK(freeze_work.alias_index_lookups == 2U * count);
	CHECK(freeze_work.digest_index_lookups == count);
	CHECK(freeze_work.exact_content_comparisons == 0U);

	testing::reset_exact_content_index_work();
	auto const stats = storage_stats(*frozen);
	CHECK(stats.unique_projector_payload_count == count);
	CHECK(stats.unique_isometry_payload_count == count);
	auto const stats_work = testing::exact_content_index_work();
	CHECK(stats_work.alias_index_lookups == 3U * count);
	CHECK(stats_work.digest_index_lookups == 2U * count);
	CHECK(stats_work.exact_content_comparisons == 0U);
}

TEST_CASE("Coordinate projector content is canonical and exactly compared",
          "[circuit][content-identity][projector][coordinate]") {
	auto const first = coordinate_projector(8U, {4U, 0U, 1U});
	auto const equal = coordinate_projector(8U, {1U, 4U, 0U});
	auto const one_index = coordinate_projector(8U, {0U, 1U, 5U});
	auto const one_dimension = coordinate_projector(16U, {0U, 1U, 4U});

	CHECK(testing::exact_projector_equal(first, equal));
	CHECK_FALSE(testing::exact_projector_equal(first, one_index));
	CHECK_FALSE(testing::exact_projector_equal(first, one_dimension));
	CHECK(testing::content_token(first) != testing::content_token(equal));
}

TEST_CASE("One freeze pool shares equal coordinate projector storage",
          "[circuit][content-identity][pool][projector][coordinate]") {
	auto const first = coordinate_projector(8U, {0U, 1U, 4U});
	auto const equal = coordinate_projector(8U, {4U, 1U, 0U});
	REQUIRE(first.get() != equal.get());

	auto frozen = freeze(
			sequence(
					gate(ProjectorReflection{{Qubit{0U}, Qubit{1U}, Qubit{2U}}, first}),
					gate(ProjectorReflection{{Qubit{0U}, Qubit{1U}, Qubit{2U}}, equal})),
			RegisterShape{3U});
	REQUIRE(frozen);
	auto const payloads = testing::inspect_payloads(*frozen);
	REQUIRE(payloads.size() == 2U);
	auto const retained_first = std::get<ProjectorHandle>(payloads[0]);
	auto const retained_equal = std::get<ProjectorHandle>(payloads[1]);
	CHECK(testing::content_token(retained_first) ==
	      testing::content_token(retained_equal));

	auto const stats = storage_stats(*frozen);
	CHECK(stats.unique_projector_payload_count == 1U);
	CHECK(stats.unique_projector_payload_bytes == 3U * sizeof(std::size_t));
	CHECK(
			stats.physically_retained_payload_content_bytes ==
			std::get<CoordinateProjector>(*retained_first).basis_indices.capacity() *
					sizeof(std::size_t));
}

TEST_CASE(
		"Coordinate projector physical storage counts retained vector capacity",
		"[circuit][content-identity][projector][stats][capacity]") {
	SECTION("non-empty projector") {
		auto indices = std::vector<std::size_t>{4U, 0U, 1U};
		indices.reserve(64U);
		REQUIRE(indices.capacity() >= 64U);
		auto const projector = coordinate_projector(8U, std::move(indices));
		auto const& retained = std::get<CoordinateProjector>(*projector);
		REQUIRE(retained.basis_indices.capacity() >= 64U);

		auto frozen = freeze(
				gate(ProjectorReflection{{Qubit{0U}, Qubit{1U}, Qubit{2U}}, projector}),
				RegisterShape{3U});
		REQUIRE(frozen);
		auto const stats = storage_stats(*frozen);
		auto const retained_bytes =
				retained.basis_indices.capacity() * sizeof(std::size_t);

		CHECK(stats.unique_projector_payload_bytes == 3U * sizeof(std::size_t));
		CHECK(stats.physically_retained_payload_content_bytes == retained_bytes);
		CHECK(stats.total_unique_persistent_host_bytes ==
		      stats.graph_capacity_bytes + retained_bytes +
		          sizeof(circuit_detail::CoordinateProjectorDescriptor));
	}

	SECTION("empty projector") {
		auto indices = std::vector<std::size_t>{};
		indices.reserve(64U);
		REQUIRE(indices.capacity() >= 64U);
		auto const projector = coordinate_projector(8U, std::move(indices));
		auto const& retained = std::get<CoordinateProjector>(*projector);
		REQUIRE(retained.basis_indices.empty());
		REQUIRE(retained.basis_indices.capacity() >= 64U);

		auto frozen = freeze(
				gate(ProjectorReflection{{Qubit{0U}, Qubit{1U}, Qubit{2U}}, projector}),
				RegisterShape{3U});
		REQUIRE(frozen);
		auto const stats = storage_stats(*frozen);
		auto const retained_bytes =
				retained.basis_indices.capacity() * sizeof(std::size_t);

		CHECK(stats.unique_projector_payload_bytes == 0U);
		CHECK(stats.physically_retained_payload_content_bytes == retained_bytes);
		CHECK(stats.total_unique_persistent_host_bytes ==
		      stats.graph_capacity_bytes + retained_bytes +
		          sizeof(circuit_detail::CoordinateProjectorDescriptor));
	}
}

TEST_CASE("Coordinate projector pooling counts one retained vector capacity",
          "[circuit][content-identity][pool][projector][stats][capacity]") {
	auto first_indices = std::vector<std::size_t>{0U, 1U, 4U};
	first_indices.reserve(64U);
	auto equal_indices = std::vector<std::size_t>{4U, 1U, 0U};
	equal_indices.reserve(128U);
	auto const first = coordinate_projector(8U, std::move(first_indices));
	auto const equal = coordinate_projector(8U, std::move(equal_indices));

	auto frozen = freeze(
			sequence(
					gate(ProjectorReflection{{Qubit{0U}, Qubit{1U}, Qubit{2U}}, first}),
					gate(ProjectorReflection{{Qubit{0U}, Qubit{1U}, Qubit{2U}}, equal})),
			RegisterShape{3U});
	REQUIRE(frozen);
	auto const payloads = testing::inspect_payloads(*frozen);
	REQUIRE(payloads.size() == 2U);
	auto const retained_first = std::get<ProjectorHandle>(payloads[0]);
	auto const retained_equal = std::get<ProjectorHandle>(payloads[1]);
	REQUIRE(retained_first.get() == retained_equal.get());
	auto const& retained = std::get<CoordinateProjector>(*retained_first);
	REQUIRE(retained.basis_indices.capacity() >= 64U);
	auto const retained_bytes =
			retained.basis_indices.capacity() * sizeof(std::size_t);

	auto const stats = storage_stats(*frozen);
	CHECK(stats.unique_projector_payload_count == 1U);
	CHECK(stats.unique_projector_payload_bytes == 3U * sizeof(std::size_t));
	CHECK(stats.physically_retained_payload_content_bytes == retained_bytes);
	CHECK(stats.payload_descriptor_evidence_count == 1U);
	CHECK(stats.total_unique_persistent_host_bytes ==
	      stats.graph_capacity_bytes + retained_bytes +
	          sizeof(circuit_detail::CoordinateProjectorDescriptor));
}

TEST_CASE("Independent coordinate imports count every retained vector capacity",
          "[circuit][content-identity][import][projector][stats][capacity]") {
	auto first_indices = std::vector<std::size_t>{0U, 1U, 4U};
	first_indices.reserve(64U);
	auto second_indices = std::vector<std::size_t>{4U, 1U, 0U};
	second_indices.reserve(128U);
	auto const first = coordinate_projector(8U, std::move(first_indices));
	auto const second = coordinate_projector(8U, std::move(second_indices));
	auto first_circuit = freeze(
			gate(ProjectorReflection{{Qubit{0U}, Qubit{1U}, Qubit{2U}}, first}),
			RegisterShape{3U});
	auto second_circuit = freeze(
			gate(ProjectorReflection{{Qubit{0U}, Qubit{1U}, Qubit{2U}}, second}),
			RegisterShape{3U});
	REQUIRE(first_circuit);
	REQUIRE(second_circuit);
	auto combined =
			freeze(sequence(*first_circuit, *second_circuit), RegisterShape{3U});
	REQUIRE(combined);

	auto const first_capacity =
			std::get<CoordinateProjector>(*first).basis_indices.capacity();
	auto const second_capacity =
			std::get<CoordinateProjector>(*second).basis_indices.capacity();
	REQUIRE(first_capacity >= 64U);
	REQUIRE(second_capacity >= 128U);
	auto const retained_bytes =
			(first_capacity + second_capacity) * sizeof(std::size_t);
	auto const stats = storage_stats(*combined);

	CHECK(stats.unique_projector_payload_count == 1U);
	CHECK(stats.unique_projector_payload_bytes == 3U * sizeof(std::size_t));
	CHECK(stats.physically_retained_payload_content_bytes == retained_bytes);
	CHECK(stats.payload_descriptor_evidence_count == 2U);
	CHECK(stats.total_unique_persistent_host_bytes ==
	      stats.graph_capacity_bytes + retained_bytes +
	          2U * sizeof(circuit_detail::CoordinateProjectorDescriptor));
}

TEST_CASE("Projector storage stats account for coordinate digests exactly",
          "[circuit][content-identity][projector][stats]") {
	auto const coordinate = coordinate_projector(2U, {0U});
	auto coordinate_circuit = freeze(
			gate(ProjectorReflection{{Qubit{0U}}, coordinate}), RegisterShape{1U});
	REQUIRE(coordinate_circuit);
	auto const coordinate_stats = storage_stats(*coordinate_circuit);

	auto const isometry = make_basis_isometry(2);
	auto const wrapper = make_projector(IsometryProjector{isometry});
	REQUIRE(wrapper);
	auto wrapper_circuit = freeze(
			gate(ProjectorReflection{{Qubit{0U}}, *wrapper}), RegisterShape{1U});
	REQUIRE(wrapper_circuit);
	auto const wrapper_stats = storage_stats(*wrapper_circuit);

	STATIC_REQUIRE(sizeof(circuit_detail::CoordinateProjectorDescriptor) >
	               sizeof(circuit_detail::ProjectorDescriptor));
	CHECK(coordinate_stats.payload_descriptor_evidence_count == 1U);
	CHECK(coordinate_stats.payload_descriptor_evidence_bytes ==
	      sizeof(circuit_detail::CoordinateProjectorDescriptor));
	auto const coordinate_content_bytes =
			std::get<CoordinateProjector>(*coordinate).basis_indices.capacity() *
			sizeof(std::size_t);
	CHECK(coordinate_stats.physically_retained_payload_content_bytes ==
	      coordinate_content_bytes);
	CHECK(coordinate_stats.total_unique_persistent_host_bytes ==
	      coordinate_stats.graph_capacity_bytes + coordinate_content_bytes +
	          sizeof(circuit_detail::CoordinateProjectorDescriptor));

	CHECK(wrapper_stats.payload_descriptor_evidence_count == 2U);
	CHECK(wrapper_stats.payload_descriptor_evidence_bytes ==
	      sizeof(circuit_detail::ProjectorDescriptor) + sizeof(IsometryPayload));
}

TEST_CASE("A coordinate digest collision cannot merge unequal structure",
          "[circuit][content-identity][collision][projector][coordinate]") {
	auto const collision = testing::ScopedContentDigestCollision{};
	auto const first = coordinate_projector(8U, {0U, 1U, 4U});
	auto const one_index = coordinate_projector(8U, {0U, 1U, 5U});
	REQUIRE_FALSE(testing::exact_projector_equal(first, one_index));

	auto frozen = freeze(
			sequence(
					gate(ProjectorReflection{{Qubit{0U}, Qubit{1U}, Qubit{2U}}, first}),
					gate(ProjectorReflection{{Qubit{0U}, Qubit{1U}, Qubit{2U}},
	                                 one_index})),
			RegisterShape{3U});
	REQUIRE(frozen);
	auto const payloads = testing::inspect_payloads(*frozen);
	REQUIRE(payloads.size() == 2U);
	CHECK(testing::content_token(std::get<ProjectorHandle>(payloads[0])) !=
	      testing::content_token(std::get<ProjectorHandle>(payloads[1])));
	CHECK(storage_stats(*frozen).unique_projector_payload_count == 2U);
}

TEST_CASE("Isometry projector wrappers retain exact flattened descriptors",
          "[circuit][content-identity][pool][projector][descriptor]") {
	auto const first_isometry = make_basis_isometry(2);
	auto const second_isometry = make_basis_isometry(2);
	REQUIRE(first_isometry.get() != second_isometry.get());
	auto const first_projector =
			make_projector(IsometryProjector{first_isometry});
	auto const second_projector =
			make_projector(IsometryProjector{second_isometry});
	REQUIRE(first_projector);
	REQUIRE(second_projector);

	auto frozen = freeze(
			sequence(gate(ProjectorReflection{{Qubit{0U}}, *first_projector}),
	             gate(ProjectorReflection{{Qubit{0U}}, *second_projector})),
			RegisterShape{1U});
	REQUIRE(frozen);
	auto const payloads = testing::inspect_payloads(*frozen);
	REQUIRE(payloads.size() == 4U);
	auto const retained_first = std::get<IsometryHandle>(payloads[1]);
	auto const retained_second = std::get<IsometryHandle>(payloads[3]);
	REQUIRE(retained_first.get() != retained_second.get());
	CHECK(testing::content_token(retained_first) ==
	      testing::content_token(retained_second));

	auto const first_nested =
			std::get<IsometryProjector>(*std::get<ProjectorHandle>(payloads[0]));
	auto const second_nested =
			std::get<IsometryProjector>(*std::get<ProjectorHandle>(payloads[2]));
	CHECK(first_nested.isometry.get() == retained_first.get());
	CHECK(second_nested.isometry.get() == retained_second.get());
	auto const stats = storage_stats(*frozen);
	CHECK(stats.physically_retained_numerical_content_count == 1U);
	CHECK(stats.payload_descriptor_evidence_count == payloads.size());
}

TEST_CASE("Dense projector wrappers retain exact flattened descriptors",
          "[circuit][content-identity][pool][projector][descriptor]") {
	auto const first_dense = make_dense_projector(Eigen::Matrix2cd::Identity());
	auto const second_dense = make_dense_projector(Eigen::Matrix2cd::Identity());
	REQUIRE(first_dense);
	REQUIRE(second_dense);
	REQUIRE(first_dense->get() != second_dense->get());
	auto const first_projector = make_projector(DenseProjector{*first_dense});
	auto const second_projector = make_projector(DenseProjector{*second_dense});
	REQUIRE(first_projector);
	REQUIRE(second_projector);

	auto frozen = freeze(
			sequence(gate(ProjectorReflection{{Qubit{0U}}, *first_projector}),
	             gate(ProjectorReflection{{Qubit{0U}}, *second_projector})),
			RegisterShape{1U});
	REQUIRE(frozen);
	auto const payloads = testing::inspect_payloads(*frozen);
	REQUIRE(payloads.size() == 4U);
	auto const retained_first = std::get<DenseProjectorHandle>(payloads[1]);
	auto const retained_second = std::get<DenseProjectorHandle>(payloads[3]);
	REQUIRE(retained_first.get() != retained_second.get());
	CHECK(testing::content_token(retained_first) ==
	      testing::content_token(retained_second));

	auto const first_nested =
			std::get<DenseProjector>(*std::get<ProjectorHandle>(payloads[0]));
	auto const second_nested =
			std::get<DenseProjector>(*std::get<ProjectorHandle>(payloads[2]));
	CHECK(first_nested.projector.get() == retained_first.get());
	CHECK(second_nested.projector.get() == retained_second.get());
	auto const stats = storage_stats(*frozen);
	CHECK(stats.physically_retained_numerical_content_count == 1U);
	CHECK(stats.payload_descriptor_evidence_count == payloads.size());
}

TEST_CASE("Independent frozen imports remain O(1) and physically independent",
          "[circuit][content-identity][import]") {
	testing::reset_content_digest_work();
	auto const first_payload = identity_unitary();
	auto const second_payload = identity_unitary();
	auto first =
			freeze(gate(DenseUnitary{{Qubit{0U}}, first_payload}), RegisterShape{1U});
	auto second = freeze(gate(DenseUnitary{{Qubit{0U}}, second_payload}),
	                     RegisterShape{1U});
	REQUIRE(first);
	REQUIRE(second);
	REQUIRE(testing::content_token(first_payload) !=
	        testing::content_token(second_payload));
	auto const before_import = testing::content_digest_work();

	auto combined = freeze(sequence(*first, *second), RegisterShape{1U});
	REQUIRE(combined);
	CHECK(testing::content_digest_work() == before_import);
	auto const snapshot = testing::inspect(*combined);
	CHECK(snapshot.emitted_nodes == 1U);
	CHECK(snapshot.emitted_imports == 2U);
	auto const stats = storage_stats(*combined);
	CHECK(stats.unique_unitary_payload_count == 1U);
	CHECK(stats.physically_retained_numerical_content_count == 2U);
	CHECK(stats.physically_retained_numerical_content_bytes ==
	      2U * first_payload->bytes());
}

TEST_CASE("Transform nodes retain no additional numerical content",
          "[circuit][content-identity][transform]") {
	auto const payload = identity_unitary();
	auto base =
			freeze(gate(DenseUnitary{{Qubit{0U}}, payload}), RegisterShape{4U});
	REQUIRE(base);
	auto const control_values = std::array{Control{Qubit{1U}, true}};
	auto transformed = freeze(
			shift(control(adjoint(*base), Controls::make(control_values).value()),
	          QubitOffset{2}),
			RegisterShape{4U});
	REQUIRE(transformed);
	auto const before = storage_stats(*base);
	auto const after = storage_stats(*transformed);
	CHECK(after.physically_retained_numerical_content_count ==
	      before.physically_retained_numerical_content_count);
	CHECK(after.physically_retained_numerical_content_bytes ==
	      before.physically_retained_numerical_content_bytes);
	CHECK(after.payload_descriptor_evidence_count ==
	      before.payload_descriptor_evidence_count);
}

TEST_CASE("Digest work scales with admitted unique bytes not circuit degree",
          "[circuit][content-identity][work]") {
	testing::reset_content_digest_work();
	auto const payload = identity_unitary();
	auto const admitted = testing::content_digest_work();
	CHECK(admitted.canonical_value_bytes == payload->bytes());
	CHECK(admitted.canonical_words > 0U);

	auto gates =
			std::vector<decltype(gate(DenseUnitary{{Qubit{0U}}, payload}))>{};
	gates.reserve(512U);
	for (std::size_t index = 0; index < 512U; ++index) {
		gates.push_back(gate(DenseUnitary{{Qubit{0U}}, payload}));
	}
	auto frozen = freeze(sequence(std::move(gates)), RegisterShape{1U});
	REQUIRE(frozen);
	CHECK(testing::content_digest_work() == admitted);
	CHECK(storage_stats(*frozen).unique_unitary_payload_bytes ==
	      payload->bytes());
}

static_assert(
		!std::integral<decltype(testing::FreezeSnapshot{}.graph_identity)>);
static_assert(
		!std::integral<decltype(testing::FreezeSnapshot{}.segment_identity)>);

}  // namespace
