#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <limits>
#include <ranges>

#include "detail/nlft_plan.hpp"

namespace {

namespace plan = qsp_tools::nlft::details;

template <typename Result>
auto require_failure(Result const& result, plan::PlanFailure expected) -> void {
	REQUIRE_FALSE(result.has_value());
	CHECK(result.error() == expected);
}

TEST_CASE("NLFT work policy matches the hand-derived recursive scores",
          "[unit][nlft][plan][work]") {
	struct WorkCase final {
		std::size_t coefficient_count;
		std::size_t forward;
		std::size_t inverse;
		std::size_t gamma;
	};

	constexpr auto cases = std::array{
			WorkCase{1, 1, 1, 1},
			WorkCase{2, 22, 40, 20},
			WorkCase{3, 85, 161, 99},
			WorkCase{4, 108, 308, 244},
			WorkCase{2047, 903127, 2867017, 2723659},
			WorkCase{2048, 903168, 2867200, 2723840},
			WorkCase{2049, 1206299, 3170389, 2863187},
			WorkCase{3884, 2108516, 6667076, 6356204},
			WorkCase{8106, 4903138, 15483356, 14811784},
	};

	for (auto const& [coefficient_count, forward, inverse, gamma] : cases) {
		INFO("coefficient count: " << coefficient_count);
		auto const forward_result = plan::forward_work(coefficient_count);
		auto const inverse_result = plan::inverse_work(coefficient_count);
		auto const gamma_result = plan::gamma_work(coefficient_count);
		REQUIRE(forward_result.has_value());
		REQUIRE(inverse_result.has_value());
		REQUIRE(gamma_result.has_value());
		CHECK(*forward_result == forward);
		CHECK(*inverse_result == inverse);
		CHECK(*gamma_result == gamma);
	}

	auto const fft = plan::fft_units(8);
	auto const kernel = plan::kernel_units(8, 5, 5);
	REQUIRE(fft.has_value());
	REQUIRE(kernel.has_value());
	CHECK(*fft == 24);
	CHECK(*kernel == 170);
	CHECK(plan::work_policy_id == "nlft-work-v1");
}

TEST_CASE("NLFT planning evaluates each balanced subtree size only once",
          "[unit][nlft][plan][work][memoization]") {
	constexpr auto coefficient_count = std::size_t{8106};
	constexpr auto distinct_size_bound =
			2U * static_cast<std::size_t>(std::bit_width(coefficient_count)) + 1U;

	auto const forward =
			plan::make_forward_plan(coefficient_count, 0, sizeof(double));
	auto const inverse = plan::make_inverse_plan(
			coefficient_count, -static_cast<int>(coefficient_count - 1U), 0,
			sizeof(double));
	auto const gamma = plan::make_gamma_plan(
			coefficient_count, -static_cast<int>(coefficient_count - 1U), 0,
			sizeof(double));

	REQUIRE(forward.has_value());
	REQUIRE(inverse.has_value());
	REQUIRE(gamma.has_value());
	CHECK(forward->work_score_evaluations() <= distinct_size_bound);
	CHECK(inverse->work_score_evaluations() <= distinct_size_bound);
	CHECK(gamma->work_score_evaluations() <= distinct_size_bound);
	CHECK(forward->work() == 4903138U);
	CHECK(inverse->work() == 15483356U);
	CHECK(gamma->work() == 14811784U);
}

TEST_CASE("NLFT work and FFT sizing reject invalid or overflowing arithmetic",
          "[unit][nlft][plan][overflow]") {
	require_failure(plan::checked_bit_ceil(0), plan::PlanFailure::InvalidSize);
	require_failure(plan::fft_units(3), plan::PlanFailure::FftDomain);
	require_failure(plan::kernel_units(8, 9, 1), plan::PlanFailure::InvalidSize);
	require_failure(plan::forward_work(0), plan::PlanFailure::InvalidSize);
	require_failure(plan::inverse_work(0), plan::PlanFailure::InvalidSize);
	require_failure(plan::gamma_work(0), plan::PlanFailure::InvalidSize);

	constexpr auto maximum = std::numeric_limits<std::size_t>::max();
	constexpr auto largest_power = std::bit_floor(maximum);
	require_failure(plan::checked_bit_ceil(largest_power + 1),
	                plan::PlanFailure::ArithmeticOverflow);
	require_failure(plan::fft_units(largest_power),
	                plan::PlanFailure::ArithmeticOverflow);

	CHECK(plan::classify_plan_failure(plan::PlanFailure::InvalidSize) ==
	      plan::PlanFailureClass::InvalidInput);
	CHECK(plan::classify_plan_failure(plan::PlanFailure::InvalidSupport) ==
	      plan::PlanFailureClass::InvalidInput);
	CHECK(plan::classify_plan_failure(plan::PlanFailure::FftDomain) ==
	      plan::PlanFailureClass::FftDomain);
	CHECK(plan::classify_plan_failure(plan::PlanFailure::ArithmeticOverflow) ==
	      plan::PlanFailureClass::ResourceLimit);
	CHECK(plan::classify_plan_failure(plan::PlanFailure::WorkLimit) ==
	      plan::PlanFailureClass::ResourceLimit);
	CHECK(plan::classify_plan_failure(plan::PlanFailure::ResidentLimit) ==
	      plan::PlanFailureClass::ResourceLimit);
	CHECK(plan::classify_plan_failure(plan::PlanFailure::AllocationFailure) ==
	      plan::PlanFailureClass::ResourceLimit);
}

TEST_CASE("NLFT support and signed FFT boundaries are checked before narrowing",
          "[unit][nlft][plan][support][fft-domain]") {
	auto const displaced = plan::checked_support(-3, 4);
	REQUIRE(displaced.has_value());
	CHECK(*displaced == plan::Support{.first = -3, .last = 0});

	require_failure(plan::checked_support(0, 0), plan::PlanFailure::InvalidSize);
	require_failure(plan::checked_support(std::numeric_limits<int>::max(), 2),
	                plan::PlanFailure::InvalidSupport);

	constexpr auto maximum_fft =
			std::bit_floor(static_cast<std::size_t>(std::numeric_limits<int>::max()));
	auto const accepted = plan::checked_fft_length(maximum_fft);
	REQUIRE(accepted.has_value());
	CHECK(*accepted == static_cast<int>(maximum_fft));
	require_failure(plan::checked_fft_length(maximum_fft + 1),
	                plan::PlanFailure::FftDomain);
}

TEST_CASE("Forward plans preserve displaced output support",
          "[unit][nlft][plan][support][forward]") {
	auto const accepted = plan::make_forward_plan(4, 7, sizeof(double));
	REQUIRE(accepted.has_value());
	CHECK(accepted->a_support() == plan::Support{.first = -3, .last = 0});
	CHECK(accepted->b_support() == plan::Support{.first = 7, .last = 10});

	auto const maximum_offset = std::numeric_limits<int>::max() - 3;
	CHECK(plan::make_forward_plan(4, maximum_offset, sizeof(double)).has_value());
	require_failure(
			plan::make_forward_plan(4, maximum_offset + 1, sizeof(double)),
			plan::PlanFailure::InvalidSupport);
	require_failure(plan::make_forward_plan(0, 0, sizeof(double)),
	                plan::PlanFailure::InvalidSize);
	require_failure(plan::make_forward_plan(4, 0, 0),
	                plan::PlanFailure::InvalidSize);
}

TEST_CASE(
		"Inverse plans require canonical a support and representable b support",
		"[unit][nlft][plan][support][inverse]") {
	constexpr auto maximum_offset = std::numeric_limits<int>::max() - 3;
	auto const accepted =
			plan::make_inverse_plan(4, -3, maximum_offset, sizeof(double));
	REQUIRE(accepted.has_value());
	CHECK(accepted->a_support() == plan::Support{.first = -3, .last = 0});
	CHECK(accepted->b_support() ==
	      plan::Support{.first = maximum_offset,
	                    .last = std::numeric_limits<int>::max()});

	require_failure(plan::make_inverse_plan(4, -2, 0, sizeof(double)),
	                plan::PlanFailure::InvalidSupport);
	require_failure(
			plan::make_inverse_plan(4, -3, maximum_offset + 1, sizeof(double)),
			plan::PlanFailure::InvalidSupport);
}

TEST_CASE("Forward cutoff topology has stable fork join and merge ordinals",
          "[unit][nlft][plan][topology][forward]") {
	for (auto const coefficient_count : {std::size_t{2047}, std::size_t{2048}}) {
		auto const plan_result =
				plan::make_forward_plan(coefficient_count, 0, sizeof(double));
		REQUIRE(plan_result.has_value());
		REQUIRE(plan_result->nodes().size() == 1);
		CHECK(plan_result->nodes().front().kind == plan::NodeKind::ForwardSerial);
		CHECK(plan_result->dependencies().empty());
	}

	auto const plan_result = plan::make_forward_plan(2049, 0, sizeof(double));
	REQUIRE(plan_result.has_value());
	auto const nodes = plan_result->nodes();
	auto const dependencies = plan_result->dependencies();
	REQUIRE(nodes.size() == 4);
	REQUIRE(dependencies.size() == 3);

	CHECK(nodes[0].ordinal == 0);
	CHECK(nodes[0].kind == plan::NodeKind::ForwardSerial);
	CHECK(nodes[0].coefficients == plan::CoefficientRange{0, 1024});
	CHECK(nodes[1].ordinal == 1);
	CHECK(nodes[1].kind == plan::NodeKind::ForwardSerial);
	CHECK(nodes[1].coefficients == plan::CoefficientRange{1024, 1025});
	CHECK(nodes[2].ordinal == 2);
	CHECK(nodes[2].kind == plan::NodeKind::ForwardJoin);
	CHECK(nodes[3].ordinal == 3);
	CHECK(nodes[3].kind == plan::NodeKind::ForwardMerge);
	CHECK(nodes[3].fft_length == 4096);
	CHECK(nodes[3].output0_count == 2049);
	CHECK(nodes[3].output1_count == 2049);

	CHECK(dependencies[0] == plan::Dependency{0, 2});
	CHECK(dependencies[1] == plan::Dependency{1, 2});
	CHECK(dependencies[2] == plan::Dependency{2, 3});

	auto const repeated = plan::make_forward_plan(2049, 0, sizeof(double));
	REQUIRE(repeated.has_value());
	CHECK(std::ranges::equal(plan_result->nodes(), repeated->nodes()));
	CHECK(std::ranges::equal(plan_result->dependencies(),
	                         repeated->dependencies()));
}

TEST_CASE("Inverse cutoff topology preserves the strict Algorithm 1 chain",
          "[unit][nlft][plan][topology][inverse]") {
	for (auto const coefficient_count : {std::size_t{2047}, std::size_t{2048}}) {
		auto const inverse = plan::make_inverse_plan(
				coefficient_count, -static_cast<int>(coefficient_count - 1), 0,
				sizeof(double));
		auto const gamma = plan::make_gamma_plan(
				coefficient_count, -static_cast<int>(coefficient_count - 1), 0,
				sizeof(double));
		REQUIRE(inverse.has_value());
		REQUIRE(gamma.has_value());
		REQUIRE(inverse->nodes().size() == 1);
		REQUIRE(gamma->nodes().size() == 1);
		CHECK(inverse->nodes().front().kind == plan::NodeKind::InverseSerial);
		CHECK(gamma->nodes().front().kind == plan::NodeKind::GammaSerial);
	}

	auto const inverse = plan::make_inverse_plan(2049, -2048, 0, sizeof(double));
	REQUIRE(inverse.has_value());
	REQUIRE(inverse->nodes().size() == 5);
	REQUIRE(inverse->dependencies().size() == 4);
	CHECK(inverse->nodes()[0].kind == plan::NodeKind::InverseSerial);
	CHECK(inverse->nodes()[0].coefficients == plan::CoefficientRange{0, 1025});
	CHECK(inverse->nodes()[1].kind == plan::NodeKind::InverseMidpoint);
	CHECK(inverse->nodes()[1].fft_length == 4096);
	CHECK(inverse->nodes()[2].kind == plan::NodeKind::InverseLowerDispatch);
	CHECK(inverse->nodes()[2].coefficients == plan::CoefficientRange{0, 2049});
	CHECK(inverse->nodes()[2].fft_length == 0);
	CHECK(inverse->nodes()[2].output0_count == 0);
	CHECK(inverse->nodes()[2].output1_count == 0);
	CHECK(inverse->nodes()[2].modeled_work == 0);
	CHECK(inverse->nodes()[2].transforms == plan::TransformCounts{});
	CHECK(inverse->nodes()[2].resident_scalar_slots == 0);
	CHECK(inverse->nodes()[3].kind == plan::NodeKind::InverseSerial);
	CHECK(inverse->nodes()[3].coefficients == plan::CoefficientRange{1025, 1024});
	CHECK(inverse->nodes()[4].kind == plan::NodeKind::InverseOutput);
	CHECK(inverse->dependencies()[0] == plan::Dependency{0, 1});
	CHECK(inverse->dependencies()[1] == plan::Dependency{1, 2});
	CHECK(inverse->dependencies()[2] == plan::Dependency{1, 3});
	CHECK(inverse->dependencies()[3] == plan::Dependency{3, 4});

	auto const gamma = plan::make_gamma_plan(2049, -2048, 0, sizeof(double));
	REQUIRE(gamma.has_value());
	REQUIRE(gamma->nodes().size() == 4);
	REQUIRE(gamma->dependencies().size() == 3);
	CHECK(gamma->nodes()[0].kind == plan::NodeKind::InverseSerial);
	CHECK(gamma->nodes()[1].kind == plan::NodeKind::InverseMidpoint);
	CHECK(gamma->nodes()[2].kind == plan::NodeKind::InverseLowerDispatch);
	CHECK(gamma->nodes()[3].kind == plan::NodeKind::InverseSerial);
	CHECK(gamma->dependencies()[0] == plan::Dependency{0, 1});
	CHECK(gamma->dependencies()[1] == plan::Dependency{1, 2});
	CHECK(gamma->dependencies()[2] == plan::Dependency{1, 3});

	// Dispatch is graph structure, not arithmetic work or storage authority.
	CHECK(inverse->work() ==
	      std::ranges::fold_left(inverse->nodes(), std::size_t{},
	                             [](auto total, auto const& node) {
																 return total + node.modeled_work;
															 }));
	CHECK(gamma->work() ==
	      std::ranges::fold_left(gamma->nodes(), std::size_t{},
	                             [](auto total, auto const& node) {
																 return total + node.modeled_work;
															 }));
}

TEST_CASE("Gamma planning omits only the root inverse output kernel",
          "[unit][nlft][plan][topology][gamma]") {
	constexpr auto coefficient_count = std::size_t{8106};
	auto const inverse = plan::make_inverse_plan(
			coefficient_count, -static_cast<int>(coefficient_count - 1), 0,
			sizeof(double));
	auto const gamma = plan::make_gamma_plan(
			coefficient_count, -static_cast<int>(coefficient_count - 1), 0,
			sizeof(double));
	REQUIRE(inverse.has_value());
	REQUIRE(gamma.has_value());
	REQUIRE(inverse->nodes().size() == gamma->nodes().size() + 1);
	REQUIRE(inverse->dependencies().size() == gamma->dependencies().size() + 1);
	CHECK(std::ranges::equal(gamma->nodes(),
	                         inverse->nodes().first(gamma->nodes().size())));
	CHECK(std::ranges::equal(
			gamma->dependencies(),
			inverse->dependencies().first(gamma->dependencies().size())));
	CHECK(inverse->nodes().back().kind == plan::NodeKind::InverseOutput);
	CHECK(std::ranges::count(inverse->nodes(), plan::NodeKind::InverseOutput,
	                         &plan::PlanNode::kind) ==
	      std::ranges::count(gamma->nodes(), plan::NodeKind::InverseOutput,
	                         &plan::PlanNode::kind) +
	          1);
	CHECK(inverse->transforms().forward == gamma->transforms().forward + 4);
	CHECK(inverse->transforms().inverse == gamma->transforms().inverse + 2);
	CHECK(inverse->work() - gamma->work() == 671572);
}

TEST_CASE("NLFT plans bind 4 plus 2 transforms and exact resource admission",
          "[unit][nlft][plan][resources]") {
	constexpr auto coefficient_count = std::size_t{3884};
	constexpr auto scalar_bytes = std::size_t{16};

	auto const forward =
			plan::make_forward_plan(coefficient_count, 0, scalar_bytes);
	auto const inverse = plan::make_inverse_plan(
			coefficient_count, -static_cast<int>(coefficient_count - 1), 0,
			scalar_bytes);
	auto const gamma = plan::make_gamma_plan(
			coefficient_count, -static_cast<int>(coefficient_count - 1), 0,
			scalar_bytes);
	REQUIRE(forward.has_value());
	REQUIRE(inverse.has_value());
	REQUIRE(gamma.has_value());

	CHECK(forward->work() == 2108516);
	CHECK(forward->transforms() ==
	      plan::TransformCounts{.forward = 15532, .inverse = 7766});
	CHECK(forward->known_resident_bytes() == 786432);
	CHECK(forward->requested_workspace_bytes() == 1491456);
	CHECK(forward->admitted_workspace_bytes() == 1491456);

	CHECK(inverse->work() == 6667076);
	CHECK(inverse->transforms() ==
	      plan::TransformCounts{.forward = 31064, .inverse = 15532});
	CHECK(inverse->known_resident_bytes() == 1048576);
	CHECK(inverse->requested_workspace_bytes() == 2237184);

	CHECK(gamma->work() == 6356204);
	CHECK(gamma->transforms() ==
	      plan::TransformCounts{.forward = 31060, .inverse = 15530});
	CHECK(gamma->known_resident_bytes() == 1048576);
	CHECK(gamma->requested_workspace_bytes() == 2237184);

	auto const exact = plan::make_forward_plan(
			coefficient_count, 0, scalar_bytes,
			plan::PlanLimits{
					.max_work = forward->work(),
					.max_resident_bytes = forward->requested_workspace_bytes()});
	REQUIRE(exact.has_value());
	CHECK(exact->admitted_workspace_bytes() ==
	      forward->requested_workspace_bytes());

	require_failure(
			plan::make_forward_plan(
					coefficient_count, 0, scalar_bytes,
					plan::PlanLimits{
							.max_work = forward->work() - 1,
							.max_resident_bytes = forward->requested_workspace_bytes()}),
			plan::PlanFailure::WorkLimit);
	require_failure(
			plan::make_forward_plan(
					coefficient_count, 0, scalar_bytes,
					plan::PlanLimits{
							.max_work = forward->work(),
							.max_resident_bytes = forward->requested_workspace_bytes() - 1}),
			plan::PlanFailure::ResidentLimit);

	constexpr auto owned_source_slots = coefficient_count + 257U;
	constexpr auto owned_workspace_bytes =
			(24U * coefficient_count + owned_source_slots - coefficient_count) *
			scalar_bytes;
	auto const owned_exact = plan::make_forward_plan(
			coefficient_count, 0, scalar_bytes,
			plan::PlanLimits{.max_resident_bytes = owned_workspace_bytes},
			owned_source_slots);
	REQUIRE(owned_exact.has_value());
	CHECK(owned_exact->requested_workspace_bytes() == owned_workspace_bytes);
	require_failure(
			plan::make_forward_plan(
					coefficient_count, 0, scalar_bytes,
					plan::PlanLimits{.max_resident_bytes = owned_workspace_bytes - 1U},
					owned_source_slots),
			plan::PlanFailure::ResidentLimit);
}

TEST_CASE("Singleton NLFT plans retain honest coefficient workspace admission",
          "[unit][nlft][plan][resources][singleton]") {
	constexpr auto coefficient_count = std::size_t{1};
	constexpr auto scalar_bytes = std::size_t{16};
	constexpr auto forward_bytes = std::size_t{384};
	constexpr auto inverse_bytes = std::size_t{576};

	auto const forward =
			plan::make_forward_plan(coefficient_count, 0, scalar_bytes);
	auto const inverse =
			plan::make_inverse_plan(coefficient_count, 0, 0, scalar_bytes);
	auto const gamma =
			plan::make_gamma_plan(coefficient_count, 0, 0, scalar_bytes);
	REQUIRE(forward.has_value());
	REQUIRE(inverse.has_value());
	REQUIRE(gamma.has_value());
	CHECK(forward->requested_workspace_bytes() == forward_bytes);
	CHECK(forward->admitted_workspace_bytes() == forward_bytes);
	CHECK(inverse->requested_workspace_bytes() == inverse_bytes);
	CHECK(inverse->admitted_workspace_bytes() == inverse_bytes);
	CHECK(gamma->requested_workspace_bytes() == inverse_bytes);
	CHECK(gamma->admitted_workspace_bytes() == inverse_bytes);

	REQUIRE(
			plan::make_forward_plan(
					coefficient_count, 0, scalar_bytes,
					plan::PlanLimits{.max_work = 1, .max_resident_bytes = forward_bytes})
					.has_value());
	require_failure(
			plan::make_forward_plan(
					coefficient_count, 0, scalar_bytes,
					plan::PlanLimits{.max_work = 1,
	                         .max_resident_bytes = forward_bytes - 1U}),
			plan::PlanFailure::ResidentLimit);

	REQUIRE(
			plan::make_inverse_plan(
					coefficient_count, 0, 0, scalar_bytes,
					plan::PlanLimits{.max_work = 1, .max_resident_bytes = inverse_bytes})
					.has_value());
	require_failure(
			plan::make_inverse_plan(
					coefficient_count, 0, 0, scalar_bytes,
					plan::PlanLimits{.max_work = 1,
	                         .max_resident_bytes = inverse_bytes - 1U}),
			plan::PlanFailure::ResidentLimit);

	REQUIRE(
			plan::make_gamma_plan(
					coefficient_count, 0, 0, scalar_bytes,
					plan::PlanLimits{.max_work = 1, .max_resident_bytes = inverse_bytes})
					.has_value());
	require_failure(
			plan::make_gamma_plan(
					coefficient_count, 0, 0, scalar_bytes,
					plan::PlanLimits{.max_work = 1,
	                         .max_resident_bytes = inverse_bytes - 1U}),
			plan::PlanFailure::ResidentLimit);
}

}  // namespace
