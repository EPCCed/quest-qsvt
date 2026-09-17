#include <nlft.hpp>
#include <qsp_solver.hpp>
#include <remez.hpp>
#include <weiss.hpp>

#include <hpx/modules/executors.hpp>
#include <hpx/modules/futures.hpp>

#include <complex>
#include <concepts>
#include <cstddef>
#include <expected>
#include <memory>
#include <optional>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace {

using scalar_type = std::complex<double>;
using polynomial_type = qsp_tools::polynomial::Laurent<scalar_type>;

struct StaticCertifiedConstant final {
	template <typename Scalar>
	[[nodiscard]] auto operator()(Scalar const&) const -> Scalar {
		return Scalar{0.25};
	}
};

class MoveOnlyCertifiedConstant final {
 public:
	MoveOnlyCertifiedConstant() = default;
	MoveOnlyCertifiedConstant(MoveOnlyCertifiedConstant const&) = delete;
	auto operator=(MoveOnlyCertifiedConstant const&)
			-> MoveOnlyCertifiedConstant& = delete;
	MoveOnlyCertifiedConstant(MoveOnlyCertifiedConstant&&) noexcept = default;
	auto operator=(MoveOnlyCertifiedConstant&&) noexcept
			-> MoveOnlyCertifiedConstant& = default;

	template <typename Scalar>
	[[nodiscard]] auto operator()(Scalar const&) const -> Scalar {
		return Scalar{0.25};
	}
};

template <typename Function>
concept DirectRemezCall =
		requires(Function&& function,
		         qsp_tools::remez::RemezConfig<double> const& config) {
			{
				qsp_tools::remez::remez_approximation<double>(
						std::forward<Function>(function), 0,
						qsp_tools::critical_point::interval_t<double>{-1.0, 1.0}, config)
			} -> std::same_as<std::expected<qsp_tools::remez::RemezReport<double>,
			                                qsp_tools::remez::RemezFailure>>;
		};

static_assert(DirectRemezCall<StaticCertifiedConstant>);
static_assert(DirectRemezCall<StaticCertifiedConstant&>);
static_assert(DirectRemezCall<MoveOnlyCertifiedConstant>);
static_assert(!DirectRemezCall<MoveOnlyCertifiedConstant&>);
static_assert(!DirectRemezCall<decltype([](double value) { return value; })>);
static_assert(
		requires(qsp_tools::remez::RemezApproximation<double> const& remez,
		         StaticCertifiedConstant function) {
			{
				remez.approximate(std::move(function), 0)
			} -> std::same_as<std::expected<qsp_tools::remez::RemezReport<double>,
			                                qsp_tools::remez::RemezFailure>>;
		});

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

using pipeline_options = qsp_tools::solvers::PipelineOptions<double>;
using pipeline_failure = qsp_tools::solvers::PipelineFailure<double>;
using pipeline_report = qsp_tools::solvers::PipelineReport<double>;
using pipeline_result = qsp_tools::solvers::PipelineResult<double>;
using function_phase_request =
		qsp_tools::solvers::FunctionPhaseRequest<double, StaticCertifiedConstant>;
using move_only_function_phase_request =
		qsp_tools::solvers::FunctionPhaseRequest<double, MoveOnlyCertifiedConstant>;
using polynomial_phase_request =
		qsp_tools::solvers::PolynomialPhaseRequest<polynomial_type>;
using polynomial_control_request =
		qsp_tools::solvers::PolynomialControlRequest<polynomial_type>;
using phase_value = qsp_tools::solvers::WxSymmetricPhases<double>;
using control_value = qsp_tools::solvers::GQSPControlSequence<double>;
using phase_outcome = qsp_tools::solvers::PhasePipelineOutcome<double>;
using control_outcome = qsp_tools::solvers::ControlPipelineOutcome<double>;
using pipeline_outcome = qsp_tools::solvers::PipelineOutcome<double>;

template <typename Function>
concept PipelineFunctionRequest = requires(Function&& function) {
	qsp_tools::solvers::make_function_phase_request<double>(
			std::forward<Function>(function), 0,
			qsp_tools::critical_point::interval_t<double>{-1.0, 1.0},
			pipeline_options{});
};

static_assert(qsp_tools::solvers::PipelineReal<float>);
static_assert(qsp_tools::solvers::PipelineReal<double>);
static_assert(qsp_tools::solvers::PipelineReal<long double>);
static_assert(!qsp_tools::solvers::PipelineReal<int>);
static_assert(PipelineFunctionRequest<StaticCertifiedConstant>);
static_assert(PipelineFunctionRequest<StaticCertifiedConstant&>);
static_assert(PipelineFunctionRequest<MoveOnlyCertifiedConstant>);
static_assert(!PipelineFunctionRequest<MoveOnlyCertifiedConstant&>);
static_assert(std::same_as<typename function_phase_request::callable_type,
                           StaticCertifiedConstant>);
static_assert(
		!std::same_as<function_phase_request, move_only_function_phase_request>);
static_assert(std::same_as<
							decltype(qsp_tools::solvers::make_function_phase_request<double>(
									StaticCertifiedConstant{},
									0,
									qsp_tools::critical_point::interval_t<double>{-1.0, 1.0},
									pipeline_options{})),
							std::expected<function_phase_request, pipeline_failure>>);
static_assert(
		std::same_as<decltype(qsp_tools::solvers::make_polynomial_phase_request(
										 std::declval<polynomial_type>(),
										 pipeline_options{})),
		             std::expected<polynomial_phase_request, pipeline_failure>>);
static_assert(
		std::same_as<decltype(qsp_tools::solvers::make_polynomial_control_request(
										 std::declval<polynomial_type>(),
										 pipeline_options{})),
		             std::expected<polynomial_control_request, pipeline_failure>>);
static_assert(qsp_tools::solvers::QSPPipelineRequest<function_phase_request>);
static_assert(qsp_tools::solvers::QSPPipelineRequest<polynomial_phase_request>);
static_assert(
		qsp_tools::solvers::QSPPipelineRequest<polynomial_control_request>);
static_assert(function_phase_request::route ==
              qsp_tools::solvers::PipelineRoute::phases);
static_assert(polynomial_phase_request::route ==
              qsp_tools::solvers::PipelineRoute::phases);
static_assert(polynomial_control_request::route ==
              qsp_tools::solvers::PipelineRoute::controls);
static_assert(requires(function_phase_request const& function_request,
                       polynomial_phase_request const& phase_request,
                       polynomial_control_request const& control_request) {
	{
		function_request.function()
	} -> std::same_as<StaticCertifiedConstant const&>;
	{ function_request.degree() } -> std::same_as<int>;
	{
		function_request.domain_map()
	} -> std::same_as<qsp_tools::remez::RemezDomainMap<double> const&>;
	{ function_request.options() } -> std::same_as<pipeline_options const&>;
	{ phase_request.polynomial() } -> std::same_as<polynomial_type const&>;
	{ phase_request.options() } -> std::same_as<pipeline_options const&>;
	{ control_request.polynomial() } -> std::same_as<polynomial_type const&>;
	{ control_request.options() } -> std::same_as<pipeline_options const&>;
});
static_assert(!std::is_default_constructible_v<function_phase_request>);
static_assert(!std::is_default_constructible_v<polynomial_phase_request>);
static_assert(!std::is_default_constructible_v<polynomial_control_request>);
static_assert(std::is_default_constructible_v<pipeline_options>);
static_assert(requires(pipeline_options options) {
	{ options.projection_tolerance } -> std::same_as<double&>;
	{ options.completion_tolerance } -> std::same_as<double&>;
	{ options.gamma_reconstruction_tolerance } -> std::same_as<double&>;
	{ options.gamma_response_tolerance } -> std::same_as<double&>;
	{ options.phase_response_tolerance } -> std::same_as<double&>;
	{
		options.preparation
	} -> std::same_as<qsp_tools::solvers::PipelinePreparationOptions&>;
	{ options.norm } -> std::same_as<qsp_tools::solvers::PipelineNormOptions&>;
	{ options.completion } -> std::same_as<qsp_tools::weiss::Options&>;
	{ options.nlft } -> std::same_as<qsp_tools::nlft::Options&>;
	{
		options.direct_certificate
	} -> std::same_as<qsp_tools::solvers::direct_certificate::Options&>;
	{
		options.lowering
	} -> std::same_as<qsp_tools::solvers::PipelineLoweringOptions&>;
	{ options.max_graph_transient_workspace_bytes } -> std::same_as<std::size_t&>;
	{
		options.max_outward_response_error
	} -> std::same_as<std::optional<double>&>;
	{ options.verbose } -> std::same_as<bool&>;
});
static_assert(requires(hpx::execution::sequenced_executor executor,
                       function_phase_request function_request,
                       polynomial_phase_request phase_request,
                       polynomial_control_request control_request) {
	{
		qsp_tools::solvers::submit_qsp(executor, std::move(function_request))
	} -> std::same_as<hpx::future<pipeline_result>>;
	{
		qsp_tools::solvers::submit_qsp(executor, std::move(phase_request))
	} -> std::same_as<hpx::future<pipeline_result>>;
	{
		qsp_tools::solvers::run_qsp(executor, std::move(control_request))
	} -> std::same_as<pipeline_result>;
});
static_assert(std::same_as<pipeline_result,
                           std::expected<pipeline_report, pipeline_failure>>);
static_assert(!std::is_default_constructible_v<pipeline_report>);
static_assert(std::is_move_constructible_v<pipeline_report>);
static_assert(!std::is_move_assignable_v<pipeline_report>);
static_assert(requires(pipeline_report const& report, pipeline_report owned) {
	{
		report.source()
	} -> std::same_as<qsp_tools::solvers::PipelineSourceEvidence<double> const&>;
	{
		report.reflection()
	} -> std::same_as<
			qsp_tools::solvers::PipelineReflectionEvidence<double> const&>;
	{ report.outcome() } -> std::same_as<pipeline_outcome const&>;
	{ report.options() } -> std::same_as<pipeline_options const&>;
	{ report.outward_total_upper_bound() } -> std::same_as<std::optional<double>>;
	{ std::move(owned).into_outcome() } -> std::same_as<pipeline_outcome>;
});
static_assert(requires(pipeline_failure const& failure) {
	{
		failure.location()
	} -> std::same_as<qsp_tools::solvers::PipelineFailureLocation>;
	{ failure.code() } -> std::same_as<qsp_tools::solvers::PipelineFailureCode>;
	{
		failure.cause()
	} -> std::same_as<qsp_tools::solvers::PipelineFailureCause<double> const&>;
	{
		failure.available_evidence()
	} -> std::same_as<std::shared_ptr<
			qsp_tools::solvers::PipelinePartialEvidence<double> const> const&>;
});
static_assert(requires(phase_outcome const& phases,
                       control_outcome const& controls) {
	{ phases.phases } -> std::same_as<phase_value const&>;
	{
		phases.evidence.exported_phase_certificate.response_upper_bound()
	} -> std::same_as<double>;
	{ controls.controls } -> std::same_as<control_value const&>;
});

}  // namespace
