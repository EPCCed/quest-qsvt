#pragma once
#include <array>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <vector>

namespace test::approximation_bench {
static_assert(std::numeric_limits<double>::radix == 2 &&
              std::numeric_limits<double>::digits == 53);
using ComplexText = std::array<std::string, 2>;
using GateText = std::array<ComplexText, 4>;
// Physical x = map_center + map_radius * y, where stored Chebyshev data uses y.
// Filter center, half-width, transition width and gap are physical quantities.
// effective_time is the signed dimensionless Hamiltonian product alpha * t.
struct TargetParameters final {
	double effective_time{1};
	double map_center{}, map_radius{1};
	double center{}, half_width{}, transition_width{}, gap{};
};
struct ConstructorParameters final {
	double smoothing{}, approximation_tolerance{1e-6};
	// Even window factor degree; fixed odd product degree minus this value is
	// the removable inverse degree. Smoothing uses the standard coordinate.
	int window_degree{};
	std::size_t sampling_nodes{};
	std::string degree_mode{"fixed"};
	int max_degree{32767};
	std::string resolution_policy{"sampled"}, degree_schedule{"additive"};
	int degree_step{1};
	double coefficient_tolerance{1e-12};
	// Bound on the stored normalized polynomial over the real unit interval;
	// it does not establish analytic-disc contractivity for a control lift.
	std::optional<double> global_bound;
	double optimizer_tolerance{1e-10};
	std::size_t separation_nodes{1025}, max_optimizer_iterations{4096};
	bool retain_candidate_on_failure{};
	// Optional ordered references in the stored polynomial's standard coordinate.
	std::vector<double> initial_references;
	double conversion_tolerance{1e-10}, max_evaluation_condition{1e12};
};
// Observed interpolation resolution is separate from uniform error evidence.
struct InterpolationEvidence final {
	std::size_t sample_count{}, target_calls{}, reused_samples{};
	std::size_t retained_sample_bytes{}, peak_sample_bytes{};
	std::size_t effective_degree{}, resolution_cutoff{};
	std::string coefficient_tail_estimate;
	bool coefficient_resolution{};
	std::optional<std::string> refinement_agreement_estimate;
	// Separate profiling only; absent from ordinary timing and RSS runs.
	std::optional<std::int64_t> target_evaluation_ns, transform_ns;
	// Independent finite-sample acceptance; never a uniform error bound.
	std::optional<std::string> sampled_error_estimate;
	std::size_t validation_calls{};
};
// Finite-grid optimizer observations; none is a uniform or minimax certificate.
struct ConstrainedEvidence final {
	std::optional<std::string> finite_objective, primal_residual;
	std::optional<std::string> sampled_fitting_error, sampled_global_max;
	std::size_t outer_iterations{}, optimizer_iterations{};
	std::size_t constraint_rows{}, separation_evaluations{};
};
// Finite-search exchange and conversion observations, never a minimax bound.
struct BarycentricEvidence final {
	std::optional<std::string> level_amplitude, sampled_fitting_error;
	std::optional<std::string> sampled_conversion_error, stopping_gap;
	std::optional<std::string> observed_max_evaluation_condition;
	std::size_t iterations{}, reference_count{}, validation_evaluations{};
};
struct ReciprocalEvidence final {
	std::size_t inverse_degree{}, window_degree{};
	// Outward coefficient-L1 sum bounds the stored window on real [-1,1].
	// W/L is bounded, with compensation L in the inverse amplitude. This is
	// not a bound on the rounded convolution or on its analytic-disc lift.
	std::optional<std::string> stored_window_coefficient_l1_upper_bound;
};
struct Request final {
	std::string schema_version{"1.0.0"}, case_id, candidate_id, name, method;
	std::string route, executor, mode{"timing"}, parity, target;
	std::string request_sha256;
	std::uint32_t workers{1};
	std::size_t samples{1}, warmups{};
	std::vector<std::string> raw_coefficients;
	TargetParameters target_parameters;
	ConstructorParameters constructor_parameters;
	double output_scale{1}, normalization{1}, strict_slack{};
	double required_contractivity_margin{0.03125};
	double completion_tolerance{2e-12};
	std::array<double, 2> physical_domain{-1, 1};
	std::vector<std::array<double, 2>> fitting_set;
	int degree{};
	std::size_t max_coefficients{32768}, max_grid_size{1048576};
	std::size_t max_workspace_bytes{268435456}, max_work{8589934592};
	std::size_t max_iterations{10};
};
struct Resource final {
	std::string unit;
	std::size_t requested{}, available{};
};
struct Failure final {
	std::string stage, code;
	std::size_t index{};
	std::optional<Resource> exhausted;
	std::optional<std::string> remez_cause{};
};
struct ProfileEvent final {
	std::string stage, task, kind;
	std::int64_t ns{};
};
struct Row final {
	std::string schema_version{"1.0.0"}, case_id, candidate_id, name, method;
	std::string route, executor, mode, request_sha256, status{"not_run"};
	std::string native_precision{"binary64"}, scalar_format{"hex_binary64"};
	std::string output_scale_native, normalization_native, strict_slack_native,
			required_margin_native;
	std::string scalar_fact_scope{"last_attempt"};
	std::string admission_domain{"unavailable"};
	std::optional<ComplexText> admitted_norm_center;
	std::optional<std::string> admitted_norm_radius;
	bool admitted_target_analytic{};
	std::uint32_t effective_workers{1};
	bool numerical_completed{}, analysis_requested{}, analysis_outcomes_present{};
	std::optional<Failure> failure, execution_failure;
	std::vector<std::int64_t> duration_samples_ns,
			materialization_duration_samples_ns;
	std::optional<std::vector<std::int64_t>> construction_duration_samples_ns;
	std::vector<std::int64_t> admission_duration_samples_ns,
			synthesis_duration_samples_ns;
	std::optional<std::vector<std::int64_t>> completion_duration_samples_ns,
			inverse_duration_samples_ns, lowering_duration_samples_ns;
	std::vector<std::string> sample_statuses, warmup_statuses;
	std::vector<std::string> stored_coefficients, phases;
	std::vector<GateText> controls;
	std::vector<ComplexText> admitted_target;
	int admitted_target_offset{};
	std::optional<std::size_t> actual_degree, target_evaluations;
	std::optional<std::size_t> target_point_evaluations,
			target_interval_evaluations, target_dual_evaluations;
	std::optional<std::size_t> construction_charged_work,
			construction_peak_workspace_bytes, construction_output_owned_bytes;
	// Numerical evaluation of a method's analytic tail expression, not an
	// outward-rounded certificate for stored coefficients or synthesized output.
	std::optional<std::string> construction_numerical_tail_log_estimate;
	std::optional<std::size_t> construction_first_omitted_order;
	std::optional<InterpolationEvidence> construction_interpolation;
	std::optional<ConstrainedEvidence> construction_constrained;
	std::optional<BarycentricEvidence> construction_barycentric;
	std::optional<ReciprocalEvidence> construction_reciprocal;
	std::optional<std::string> fitting_uniform_upper_bound,
			minimax_optimality_gap;
	std::optional<std::string> minimax_lower_bound, optimizer_residual,
			optimizer_termination;
	std::optional<std::string> admitted_gap_lower_bound, norm_lower_bound,
			norm_upper_bound;
	std::optional<std::size_t> admission_charged_work, final_enclosure_work,
			completion_charged_work;
	std::optional<std::string> completion_residual_upper_bound;
	std::optional<std::size_t> completion_iterations, completion_final_grid_size,
			completion_peak_grid_size;
	std::optional<std::size_t> completion_peak_workspace_bytes,
			completion_last_workspace_model_bytes;
	std::optional<std::size_t> inverse_logical_work,
			inverse_planned_workspace_bytes, inverse_known_resident_bytes;
	std::optional<std::size_t> inverse_measured_leased_bytes, output_owned_bytes;
	std::optional<std::size_t> backend_scratch_bytes, allocator_peak_bytes,
			process_peak_rss_bytes;
	bool repeated_artifacts_identical{true};
	std::string profile_status{"not_selected"};
	std::vector<ProfileEvent> profile_events;
	std::optional<std::size_t> profile_buffer_payload_bytes,
			profile_dropped_events;
};
struct Construction final {
	std::vector<double> coefficients;
	std::optional<Failure> failure;
	std::optional<std::int64_t> elapsed_ns;
	std::optional<std::size_t> target_evaluations;
	std::optional<std::size_t> target_point_evaluations,
			target_interval_evaluations, target_dual_evaluations, output_owned_bytes;
	std::optional<std::size_t> charged_work, peak_workspace_bytes;
	std::optional<std::string> numerical_tail_log_estimate;
	std::optional<std::size_t> first_omitted_order;
	std::optional<InterpolationEvidence> interpolation;
	std::optional<ConstrainedEvidence> constrained;
	std::optional<BarycentricEvidence> barycentric;
	std::optional<ReciprocalEvidence> reciprocal;
	std::optional<std::string> fitting_uniform_upper_bound,
			minimax_optimality_gap, optimizer_termination;
};
[[nodiscard]] auto parse_scalar(std::string const& text) -> double;
[[nodiscard]] auto scalar_text(double value) -> std::string;
[[nodiscard]] auto fixture(Request const& request) -> Construction;
[[nodiscard]] auto metadata(Request const& request) -> Row;
}  // namespace test::approximation_bench
