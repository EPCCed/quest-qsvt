#include "foundation_test_support.hpp"

using namespace qsp_disc_norm_foundation_test;

TEST_CASE("General disc norm reports deterministic staged resource precedence",
          "[unit][supnorm][disc][certified][foundation][resources]") {
	using Complex = std::complex<double>;
	struct DyadicCellAccountingLayout {
		std::int64_t center_numerator;
		std::uint32_t denominator_power;
		std::uint64_t lineage;
	};
	struct InitialArcAccountingLayout {
		DyadicCellAccountingLayout cell;
		polynomial::ComplexRectangle<double> physical_point;
		double sample_lower;
		double range_upper;
		bool unresolved;
		std::size_t heap_position;
	};
	auto const disabled_workspace = std::numeric_limits<std::size_t>::max();
	auto const source_count = std::size_t{3};
	auto const rectangle_bytes = sizeof(polynomial::ComplexRectangle<double>);
	auto const preparation_workspace = 4 * source_count * rectangle_bytes;
	auto const retained_span = std::size_t{2};
	auto const stage_a_work = std::size_t{28};
	auto const prepared_work = std::size_t{49};
	auto const initial_grid = std::size_t{16};
	// T0-T1+T2=-z+2z^2, so each initial arc charges two source recurrences,
	// two Taylor recurrences,
	// one point, one interval operation, construction, and evaluation.
	auto const per_arc_work = std::size_t{8};
	auto const initial_work = prepared_work + (initial_grid * per_arc_work);
	auto const initial_workspace =
			std::max(preparation_workspace,
	             (retained_span * rectangle_bytes) +
	                 (initial_grid * sizeof(InitialArcAccountingLayout)) +
	                 (initial_grid * sizeof(std::size_t)));
	polynomial::Chebyshev<Complex> const value{
			{Complex{1.0, 0.0}, Complex{-1.0, 0.0}, Complex{1.0, 0.0}}};
	auto run = [&](polynomial::SupNormOptions<double> options) {
		auto config =
				require_value(polynomial::SupNormConfig<double>::create(options));
		return require_value(certify(value, Complex{}, 1.0, config));
	};
	auto check_exact_requirement = [](auto const& requirement,
	                                  std::size_t expected) {
		REQUIRE(requirement.has_value());
		REQUIRE(requirement->upper_bound().has_value());
		CHECK(requirement->lower_bound() == expected);
		CHECK(*requirement->upper_bound() == expected);
	};
	auto check_preparation_prefix = [&](auto const& resource) {
		check_exact_requirement(resource.workspace_peak_bytes_requirement(),
		                        preparation_workspace);
		CHECK_FALSE(resource.live_arcs_requirement());
		CHECK_FALSE(resource.grid_size_requirement());
		CHECK_FALSE(resource.refinement_count_requirement());
		check_exact_requirement(resource.adaptive_work_requirement(), stage_a_work);
	};
	auto check_initial_prefix = [&](auto const& resource) {
		check_exact_requirement(resource.workspace_peak_bytes_requirement(),
		                        initial_workspace);
		check_exact_requirement(resource.live_arcs_requirement(), initial_grid);
		check_exact_requirement(resource.grid_size_requirement(), initial_grid);
		CHECK_FALSE(resource.refinement_count_requirement());
		check_exact_requirement(resource.adaptive_work_requirement(), initial_work);
	};
	auto check_resource = [](auto const& report,
	                         polynomial::SupNormTermination termination,
	                         polynomial::SupNormResourceKind kind,
	                         std::size_t current, std::size_t required,
	                         std::size_t retained_adaptive_work) {
		CHECK(report.termination() == termination);
		REQUIRE(report.resource_evidence());
		CHECK(report.resource_evidence()->kind() == kind);
		CHECK(report.resource_evidence()->current() == current);
		CHECK(report.resource_evidence()->required_next_lower_bound() == required);
		CHECK(report.resource_evidence()->required_next_upper_bound() == required);
		CHECK(report.work().adaptive_work_units() == retained_adaptive_work);
	};

	auto grid = run(
			{.maximum_grid_size = 0, .maximum_workspace_bytes = disabled_workspace});
	check_resource(grid, polynomial::SupNormTermination::GridLimit,
	               polynomial::SupNormResourceKind::GridSize, 0, initial_grid,
	               prepared_work);
	check_initial_prefix(*grid.resource_evidence());
	CHECK(grid.tail().applied());
	REQUIRE(grid.support().converted_nonzero_support());
	CHECK(grid.support().converted_nonzero_support()->first_exponent() == 1);
	CHECK(grid.support().converted_nonzero_support()->last_exponent() == 2);
	CHECK(grid.support().converted_nonzero_support()->nonzero_count() == 2);
	REQUIRE(grid.support().retained_nonzero_support());
	CHECK(grid.support().retained_nonzero_support()->first_exponent() == 1);
	CHECK(grid.support().retained_nonzero_support()->last_exponent() == 2);
	CHECK(grid.support().retained_nonzero_support()->nonzero_count() == 2);
	CHECK(grid.work().adaptive_coefficient_scans() == 15);
	CHECK(grid.work().adaptive_native_recurrence_steps() == 1);
	CHECK(grid.work().adaptive_point_evaluations() == 0);
	CHECK(grid.work().adaptive_interval_operations() == 33);

	auto workspace = run({.maximum_workspace_bytes = 0});
	check_resource(workspace, polynomial::SupNormTermination::MemoryLimit,
	               polynomial::SupNormResourceKind::WorkspacePeakBytes, 0,
	               preparation_workspace, 0);
	check_preparation_prefix(*workspace.resource_evidence());
	CHECK_FALSE(workspace.tail().applied());

	auto arcs = run(
			{.maximum_arc_count = 0, .maximum_workspace_bytes = disabled_workspace});
	check_resource(arcs, polynomial::SupNormTermination::MemoryLimit,
	               polynomial::SupNormResourceKind::LiveArcs, 0, initial_grid,
	               prepared_work);
	check_initial_prefix(*arcs.resource_evidence());
	CHECK(arcs.tail().applied());

	auto work = run({.maximum_adaptive_work = 0,
	                 .maximum_workspace_bytes = disabled_workspace});
	check_resource(work, polynomial::SupNormTermination::WorkLimit,
	               polynomial::SupNormResourceKind::AdaptiveWork, 0, stage_a_work,
	               0);
	check_preparation_prefix(*work.resource_evidence());
	CHECK_FALSE(work.tail().applied());

	for (auto const* report : {&workspace, &arcs, &grid, &work}) {
		CHECK(report->lower_bound() == grid.lower_bound());
		CHECK(report->upper_bound() == grid.upper_bound());
	}
	auto simultaneous = run({.maximum_grid_size = 0,
	                         .maximum_adaptive_work = 0,
	                         .maximum_workspace_bytes = 0});
	check_resource(simultaneous, polynomial::SupNormTermination::MemoryLimit,
	               polynomial::SupNormResourceKind::WorkspacePeakBytes, 0,
	               preparation_workspace, 0);
	check_preparation_prefix(*simultaneous.resource_evidence());
	CHECK(simultaneous.rigor() == polynomial::SupNormRigor::OutwardRounded);
	CHECK(simultaneous.lower_bound() <= simultaneous.upper_bound());
	auto grid_before_later = run({.maximum_grid_size = 0,
	                              .maximum_adaptive_work = 0,
	                              .maximum_workspace_bytes = disabled_workspace});
	check_resource(grid_before_later, polynomial::SupNormTermination::WorkLimit,
	               polynomial::SupNormResourceKind::AdaptiveWork, 0, stage_a_work,
	               0);
	check_preparation_prefix(*grid_before_later.resource_evidence());
	CHECK(grid_before_later.lower_bound() == work.lower_bound());
	CHECK(grid_before_later.upper_bound() == work.upper_bound());
	CHECK(work.work().total_work_units() > 0);
	auto refinement = run({.maximum_refinements = 0});
	check_resource(refinement, polynomial::SupNormTermination::RefinementLimit,
	               polynomial::SupNormResourceKind::RefinementCount, 0, 1,
	               initial_work);
	auto const& refinement_resource = *refinement.resource_evidence();
	REQUIRE(refinement_resource.workspace_peak_bytes_requirement());
	REQUIRE(
			refinement_resource.workspace_peak_bytes_requirement()->upper_bound());
	CHECK(refinement_resource.workspace_peak_bytes_requirement()->lower_bound() ==
	      *refinement_resource.workspace_peak_bytes_requirement()->upper_bound());
	CHECK(refinement_resource.workspace_peak_bytes_requirement()->lower_bound() >=
	      initial_workspace);
	check_exact_requirement(refinement_resource.live_arcs_requirement(),
	                        initial_grid + 2);
	CHECK_FALSE(refinement_resource.grid_size_requirement());
	check_exact_requirement(refinement_resource.refinement_count_requirement(),
	                        1);
	check_exact_requirement(refinement_resource.adaptive_work_requirement(),
	                        initial_work + (2 * per_arc_work) + 1);
	CHECK(refinement.tail().applied());
	CHECK(refinement.work().adaptive_coefficient_scans() == 15);
	CHECK(refinement.work().adaptive_native_recurrence_steps() == 65);
	CHECK(refinement.work().adaptive_point_evaluations() == initial_grid);
	CHECK(refinement.work().adaptive_interval_operations() == 49);
	CHECK(refinement.work().arcs_constructed() == initial_grid);
	CHECK(refinement.work().arcs_evaluated() == initial_grid);
	CHECK(refinement.work().arc_refinements() == 0);
}

TEST_CASE(
		"Disc-norm preflight uses retained span and the full initial grid bound",
		"[unit][supnorm][disc][certified][foundation][resources][preflight]") {
	using Complex = std::complex<double>;
	struct DyadicCellAccountingLayout {
		std::int64_t center_numerator;
		std::uint32_t denominator_power;
		std::uint64_t lineage;
	};
	struct InitialArcAccountingLayout {
		DyadicCellAccountingLayout cell;
		polynomial::ComplexRectangle<double> physical_point;
		double sample_lower;
		double range_upper;
		bool unresolved;
		std::size_t heap_position;
	};
	auto const disabled_workspace = std::numeric_limits<std::size_t>::max();
	auto const rectangle_bytes = sizeof(polynomial::ComplexRectangle<double>);
	auto const conversion_workspace = [](std::size_t count) {
		return std::max(4 * count * rectangle_bytes,
		                (count * rectangle_bytes) + count);
	};
	auto const prepared_workspace =
			[conversion_workspace](std::size_t count, std::size_t active_span) {
				return std::max(conversion_workspace(count),
		                    ((2 * count + active_span) * rectangle_bytes) + count);
			};
	auto const prepared_coefficient_bytes = [](std::size_t count,
	                                           std::size_t active_span) {
		return std::max(4 * count * rectangle_bytes,
		                (2 * count + active_span) * rectangle_bytes);
	};
	auto const conversion_work = [](std::size_t count,
	                                std::size_t active_basis_count) {
		auto const scans = (3 * count) + active_basis_count;
		auto const recurrence =
				active_basis_count > 2 ? active_basis_count - 2 : std::size_t{};
		auto const intervals =
				(active_basis_count * (active_basis_count + 1)) + count;
		return scans + recurrence + intervals;
	};
	auto check_exact = [](auto const& requirement, std::size_t expected) {
		REQUIRE(requirement.has_value());
		REQUIRE(requirement->upper_bound().has_value());
		CHECK(requirement->lower_bound() == expected);
		CHECK(*requirement->upper_bound() == expected);
	};
	auto check_preparation_prefix = [&](auto const& resource,
	                                    std::size_t workspace, std::size_t work) {
		check_exact(resource.workspace_peak_bytes_requirement(), workspace);
		CHECK_FALSE(resource.live_arcs_requirement().has_value());
		CHECK_FALSE(resource.grid_size_requirement().has_value());
		CHECK_FALSE(resource.refinement_count_requirement().has_value());
		check_exact(resource.adaptive_work_requirement(), work);
	};
	auto check_initial_prefix = [&](auto const& resource, std::size_t workspace,
	                                std::size_t grid, std::size_t work) {
		check_exact(resource.workspace_peak_bytes_requirement(), workspace);
		check_exact(resource.live_arcs_requirement(), grid);
		check_exact(resource.grid_size_requirement(), grid);
		CHECK_FALSE(resource.refinement_count_requirement().has_value());
		check_exact(resource.adaptive_work_requirement(), work);
	};

	SECTION("preparation workspace is exact despite retained edge zeros") {
		constexpr auto source_count = std::size_t{65};
		Eigen::VectorX<Complex> edge_zero_coefficients =
				Eigen::VectorX<Complex>::Zero(source_count);
		edge_zero_coefficients[10] = Complex{1.0, 0.0};
		edge_zero_coefficients[11] = Complex{-1.0, 0.0};
		auto const edge_zero_value =
				polynomial::Chebyshev<Complex>{std::move(edge_zero_coefficients)};
		auto edge_workspace_config =
				require_value(polynomial::SupNormConfig<double>::create(
						{.maximum_workspace_bytes = (2 * rectangle_bytes) - 1}));
		auto edge_workspace = require_value(
				certify(edge_zero_value, Complex{}, 1.0, edge_workspace_config));
		CHECK(edge_workspace.termination() ==
		      polynomial::SupNormTermination::MemoryLimit);
		REQUIRE(edge_workspace.resource_evidence());
		CHECK(edge_workspace.resource_evidence()->kind() ==
		      polynomial::SupNormResourceKind::WorkspacePeakBytes);
		auto const expected_workspace = conversion_workspace(source_count);
		auto const expected_work = conversion_work(source_count, 12);
		CHECK(edge_workspace.resource_evidence()->current() == 0);
		CHECK(edge_workspace.resource_evidence()->required_next_lower_bound() ==
		      expected_workspace);
		CHECK(edge_workspace.resource_evidence()->required_next_upper_bound() ==
		      expected_workspace);
		check_preparation_prefix(*edge_workspace.resource_evidence(),
		                         expected_workspace, expected_work);
		CHECK(edge_workspace.work().adaptive_work_units() == 0);
		CHECK(edge_workspace.memory().prepared_coefficient_bytes() == 0);
	}

	SECTION("a finite cap rejects the exact preparation prefix") {
		constexpr auto source_count = std::size_t{2};
		auto exact_prefix_config =
				require_value(polynomial::SupNormConfig<double>::create(
						{.maximum_grid_size = 0,
		         .maximum_workspace_bytes = 2 * rectangle_bytes}));
		auto exact_prefix = require_value(certify(
				polynomial::Chebyshev<Complex>{{Complex{1.0, 0.0}, Complex{-1.0, 0.0}}},
				Complex{}, 1.0, exact_prefix_config));
		CHECK(exact_prefix.termination() ==
		      polynomial::SupNormTermination::MemoryLimit);
		REQUIRE(exact_prefix.resource_evidence());
		auto const& resource = *exact_prefix.resource_evidence();
		auto const expected_workspace = conversion_workspace(source_count);
		auto const expected_work = conversion_work(source_count, source_count);
		CHECK(resource.kind() ==
		      polynomial::SupNormResourceKind::WorkspacePeakBytes);
		CHECK(resource.current() == 0);
		CHECK(resource.required_next_lower_bound() == expected_workspace);
		CHECK(resource.required_next_upper_bound() == expected_workspace);
		check_preparation_prefix(resource, expected_workspace, expected_work);
	}

	SECTION("topology scales with the retained exponent span") {
		constexpr auto source_count = std::size_t{10};
		constexpr auto minimum_grid = std::size_t{16};
		Eigen::VectorX<Complex> high_span_coefficients(source_count);
		for (auto index = Eigen::Index{}; index < high_span_coefficients.size();
		     ++index) {
			high_span_coefficients[index] = Complex{index % 2 == 0 ? 1.0 : -1.0, 0.0};
		}
		auto const high_span =
				polynomial::Chebyshev<Complex>{std::move(high_span_coefficients)};
		auto run_high_span = [&](polynomial::SupNormOptions<double> options) {
			options.maximum_workspace_bytes = disabled_workspace;
			return require_value(certify(
					high_span, Complex{}, 1.0,
					require_value(polynomial::SupNormConfig<double>::create(options))));
		};

		auto grid = run_high_span({.maximum_grid_size = 32});
		CHECK(grid.termination() == polynomial::SupNormTermination::GridLimit);
		REQUIRE(grid.resource_evidence());
		auto const& grid_resource = *grid.resource_evidence();
		CHECK(grid_resource.kind() == polynomial::SupNormResourceKind::GridSize);
		REQUIRE(grid.support().source_nonzero_support());
		REQUIRE(grid.support().retained_nonzero_support());
		auto const& source_support = *grid.support().source_nonzero_support();
		auto const& retained_support = *grid.support().retained_nonzero_support();
		CHECK(source_support.first_exponent() == 0);
		CHECK(source_support.last_exponent() == 9);
		CHECK(retained_support.first_exponent() == 0);
		CHECK(retained_support.last_exponent() == 9);
		auto const retained_span =
				static_cast<std::size_t>(retained_support.last_exponent() -
		                             retained_support.first_exponent() + 1);
		auto const required_grid =
				std::bit_ceil(std::max(minimum_grid, 4 * retained_span));
		CHECK(required_grid == 64);

		auto const binary_power_work = [](std::uint64_t exponent) {
			return exponent == 0
			           ? std::size_t{}
			           : static_cast<std::size_t>(std::popcount(exponent) +
			                                      std::bit_width(exponent) - 1);
		};
		auto const taylor_coefficient_work = [binary_power_work](int exponent) {
			if (exponent == 0) {
				return std::size_t{};
			}
			if (exponent == 1) {
				return std::size_t{2};
			}
			return std::size_t{6} +
			       binary_power_work(static_cast<std::uint64_t>(exponent - 2));
		};
		auto taylor_b2_coefficient_work = std::size_t{};
		for (auto index = std::size_t{}; index < retained_span; ++index) {
			auto const exponent =
					retained_support.first_exponent() + static_cast<int>(index);
			taylor_b2_coefficient_work += taylor_coefficient_work(exponent);
		}
		CHECK(taylor_b2_coefficient_work == 72);

		auto const stage_a_work = conversion_work(source_count, source_count);
		// Stage B scans once, performs three trim operations per source
		// coefficient, seals B2, and shares the center-magnitude/rho geometry.
		auto const stage_b_interval_work =
				(3 * source_count) + taylor_b2_coefficient_work + 2;
		auto const stage_b_work = source_count + stage_b_interval_work;
		CHECK(stage_b_work == 114);
		auto const prepared_work = stage_a_work + stage_b_work;
		auto const source_recurrence =
				static_cast<std::size_t>(source_support.last_exponent());
		auto const working_recurrence = 2 * (retained_span - 1);
		// Point evaluation, Taylor upper, arc construction, and arc evaluation.
		auto const per_arc_work =
				source_recurrence + working_recurrence + std::size_t{4};
		CHECK(per_arc_work == 31);
		auto const initial_work = prepared_work + (required_grid * per_arc_work);
		auto const expected_prepared_workspace =
				prepared_workspace(source_count, retained_span);
		auto const expected_prepared_bytes =
				prepared_coefficient_bytes(source_count, retained_span);
		auto const expected_heap_bytes = required_grid * sizeof(std::size_t);
		auto const expected_arc_bytes =
				required_grid * sizeof(InitialArcAccountingLayout);
		auto const expected_initial_workspace =
				std::max(expected_prepared_workspace,
		             (retained_span * rectangle_bytes) + expected_arc_bytes +
		                 expected_heap_bytes);
		CHECK(grid.memory().prepared_coefficient_bytes() ==
		      expected_prepared_bytes);
		CHECK(grid.memory().arc_pool_bytes() == 0);
		CHECK(grid.memory().heap_id_bytes() == 0);
		CHECK(grid.memory().transition_index_bytes() == source_count);
		CHECK(grid.memory().logical_workspace_peak_bytes() ==
		      expected_prepared_workspace);
		CHECK(grid.work().adaptive_work_units() == prepared_work);
		CHECK(grid.work().initial_grid_size() == 0);
		CHECK(grid.work().final_grid_size() == 0);
		CHECK(grid.work().largest_grid_size() == 0);
		check_initial_prefix(grid_resource, expected_initial_workspace,
		                     required_grid, initial_work);
		CHECK(grid_resource.required_next_lower_bound() == required_grid);
		CHECK(grid_resource.required_next_upper_bound() == required_grid);

		auto arcs = run_high_span({.maximum_grid_size = required_grid,
		                           .maximum_arc_count = required_grid / 2});
		CHECK(arcs.termination() == polynomial::SupNormTermination::MemoryLimit);
		REQUIRE(arcs.resource_evidence());
		auto const& arcs_resource = *arcs.resource_evidence();
		CHECK(arcs_resource.kind() == polynomial::SupNormResourceKind::LiveArcs);
		check_initial_prefix(arcs_resource, expected_initial_workspace,
		                     required_grid, initial_work);
		CHECK(arcs_resource.required_next_lower_bound() == required_grid);
		CHECK(arcs_resource.required_next_upper_bound() == required_grid);

		auto work = run_high_span({.maximum_grid_size = required_grid,
		                           .maximum_arc_count = required_grid,
		                           .maximum_adaptive_work = prepared_work});
		CHECK(work.termination() == polynomial::SupNormTermination::WorkLimit);
		REQUIRE(work.resource_evidence());
		auto const& work_resource = *work.resource_evidence();
		CHECK(work_resource.kind() ==
		      polynomial::SupNormResourceKind::AdaptiveWork);
		CHECK(work_resource.current() == prepared_work);
		check_initial_prefix(work_resource, expected_initial_workspace,
		                     required_grid, initial_work);
		CHECK(work_resource.required_next_lower_bound() == initial_work);
		CHECK(work_resource.required_next_upper_bound() == initial_work);
	}
}

TEST_CASE("Forced no-grid fallback streams coefficients with bounded workspace",
          "[unit][supnorm][disc][certified][foundation][resources][large]") {
	using Complex = std::complex<double>;
	auto check = [](Eigen::Index count) {
		Eigen::VectorX<Complex> coefficients(count);
		for (auto index = Eigen::Index{}; index < count; ++index) {
			coefficients[index] = Complex{
					(index % 2 == 0 ? 1.0 : -1.0) / static_cast<double>(count), 0.0};
		}
		auto report = require_value(
				certify(polynomial::Monomial<Complex>{std::move(coefficients)},
		            Complex{}, 1.0, no_grid_config()));
		CHECK(report.termination() == polynomial::SupNormTermination::GridLimit);
		CHECK(report.memory().prepared_coefficient_bytes() == 0);
		CHECK(report.memory().logical_workspace_peak_bytes() == 0);
		CHECK(report.memory().source_coefficient_payload_bytes() ==
		      static_cast<std::size_t>(count) * sizeof(Complex));
		return report.memory().source_coefficient_payload_bytes();
	};
	auto const small = check(1001);
	auto const large = check(2001);
	CHECK(large > small);
	CHECK(large - small == 1000 * sizeof(Complex));
}
