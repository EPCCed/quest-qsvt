#include <nlft.hpp>
#include <qsp_solver.hpp>
#include <weiss.hpp>

#include <complex>
#include <concepts>
#include <expected>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

using scalar_type = std::complex<double>;
using polynomial_type = qsp_tools::polynomial::Laurent<scalar_type>;

using weiss_options = qsp_tools::weiss::Options;
using weiss_error = qsp_tools::weiss::Error;
using weiss_report = qsp_tools::weiss::CompletionReport<scalar_type>;
using weiss_result = qsp_tools::weiss::CompletionResult<scalar_type>;

static_assert(
		std::same_as<weiss_result, std::expected<weiss_report, weiss_error>>);
static_assert(!std::is_default_constructible_v<weiss_report>);
static_assert(std::is_move_constructible_v<weiss_report>);
static_assert(!std::is_move_assignable_v<weiss_report>);
static_assert(requires(weiss_report const& report,
                       polynomial_type const& target,
                       weiss_options const& options) {
	{ report.factor() } -> std::same_as<polynomial_type const&>;
	{ report.admission().norm_enclosure() };
	{ report.admission().gap_lower_bound() } -> std::same_as<double>;
	{ report.residual().upper_bound() } -> std::same_as<double>;
	{ report.resources().iterations() } -> std::same_as<std::size_t>;
	{ report.resources().final_grid_size() } -> std::same_as<std::size_t>;
	{ report.resources().peak_grid_size() } -> std::same_as<std::size_t>;
	{ report.resources().final_workspace_bytes() } -> std::same_as<std::size_t>;
	{ report.resources().peak_workspace_bytes() } -> std::same_as<std::size_t>;
	{ report.resources().work() } -> std::same_as<std::size_t>;
	{ report.termination() } -> std::same_as<qsp_tools::weiss::Termination>;
	{
		qsp_tools::weiss::complete(target, 1e-12, options)
	} -> std::same_as<weiss_result>;
	{
		qsp_tools::weiss::interpolate_laurent(
				std::declval<Eigen::VectorX<scalar_type> const&>())
	};
});

using scattering_pair = qsp_tools::nlft::ScatteringPair<scalar_type>;
using factorization = qsp_tools::nlft::Factorization<scalar_type>;
static_assert(
		std::same_as<qsp_tools::nlft::ForwardResult<scalar_type>,
                 std::expected<scattering_pair, qsp_tools::nlft::Error>>);
static_assert(
		std::same_as<qsp_tools::nlft::InverseResult<scalar_type>,
                 std::expected<factorization, qsp_tools::nlft::Error>>);
static_assert(requires(scattering_pair const& pair,
                       factorization const& value) {
	{ pair.a } -> std::same_as<polynomial_type const&>;
	{ pair.b } -> std::same_as<polynomial_type const&>;
	{
		value.reflection_coefficients
	} -> std::same_as<std::vector<scalar_type> const&>;
	{ value.xi } -> std::same_as<polynomial_type const&>;
	{ value.eta } -> std::same_as<polynomial_type const&>;
});

using reflection_report = qsp_tools::solvers::ReflectionReport<double>;
using phase_report = qsp_tools::solvers::PhaseSynthesisReport<double>;
using control_report = qsp_tools::solvers::ControlSynthesisReport<double>;
using synthesis_error = qsp_tools::solvers::SynthesisError;
static_assert(std::same_as<qsp_tools::solvers::ReflectionResult<double>,
                           std::expected<reflection_report, synthesis_error>>);
static_assert(std::same_as<qsp_tools::solvers::PhaseResult<double>,
                           std::expected<phase_report, synthesis_error>>);
static_assert(std::same_as<qsp_tools::solvers::ControlResult<double>,
                           std::expected<control_report, synthesis_error>>);
static_assert(!std::is_default_constructible_v<reflection_report>);
static_assert(!std::is_default_constructible_v<phase_report>);
static_assert(!std::is_default_constructible_v<control_report>);
static_assert(requires(reflection_report const& reflection,
                       phase_report const& phases,
                       control_report const& controls) {
	{ reflection.completion() };
	{ reflection.target() } -> std::same_as<polynomial_type const&>;
	{
		reflection.reflection_coefficients()
	} -> std::same_as<std::vector<scalar_type> const&>;
	{ reflection.support_shift() } -> std::same_as<int>;
	{
		reflection.evidence().reconstruction().upper_bound()
	} -> std::same_as<double>;
	{ reflection.evidence().response().upper_bound() } -> std::same_as<double>;
	{ phases.tolerance() } -> std::same_as<double>;
	{ phases.evidence().projection().upper_bound() } -> std::same_as<double>;
	{ phases.evidence().response().upper_bound() } -> std::same_as<double>;
	{ controls.tolerance() } -> std::same_as<double>;
	{ controls.reflection() } -> std::same_as<reflection_report const&>;
});

}  // namespace
