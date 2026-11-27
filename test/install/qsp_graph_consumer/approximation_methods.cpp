#include <qsp_approximation_barycentric.hpp>
#include <qsp_approximation_constrained.hpp>
#include <qsp_approximation_filters.hpp>
#include <qsp_approximation_hamiltonian.hpp>
#include <qsp_approximation_interpolation.hpp>
#include <qsp_approximation_reciprocal.hpp>
#include <qsp_approximation_synthesis.hpp>

#include <concepts>
#include <expected>

namespace {
namespace app = qsp_tools::approximation;
namespace execution = qsp_tools::execution;

struct LinearTarget final {
	template <typename Real>
	auto operator()(Real const& x) const -> Real { return 0.25 * x; }
};

// This consumer combines the independent method headers in one translation
// unit and uses only the exported solver target's transitive dependencies.
// Public-header isolation remains generated from production FILE_SETs.
template <typename Method, typename Target>
concept InstalledMethod =
		app::FixedDegreeConstructor<Method, execution::SequencedExecutor, Target, double> &&
		app::FixedDegreeConstructor<Method, execution::ScheduledExecutor, Target, double> &&
		requires(Method const& method, Target const& target,
		         app::FixedDegreeRequest<double> const& request,
		         execution::SequencedExecutor const& sequenced,
		         execution::ScheduledExecutor const& scheduled) {
			{ app::approximate(sequenced, method, target, request) } ->
					std::same_as<std::expected<app::ChebyshevApproximation<double>, app::Failure>>;
			{ app::approximate(scheduled, method, target, request) } ->
					std::same_as<std::expected<app::ChebyshevApproximation<double>, app::Failure>>;
		};

static_assert(InstalledMethod<app::CertifiedRemez<double>, LinearTarget>);
static_assert(InstalledMethod<app::BarycentricRemez<double>, LinearTarget>);
static_assert(InstalledMethod<app::FftChebyshev<app::InterpolationGrid::extrema>, LinearTarget>);
static_assert(InstalledMethod<app::FftChebyshev<app::InterpolationGrid::roots>, LinearTarget>);
static_assert(InstalledMethod<app::ConstrainedMinimax<app::ConstrainedMethod::simplex>, LinearTarget>);
static_assert(InstalledMethod<app::ConstrainedMinimax<app::ConstrainedMethod::active_set>, LinearTarget>);
static_assert(InstalledMethod<app::ErfSign<double>, app::SignTarget<double>>);
static_assert(InstalledMethod<app::GaussianSign<double>, app::SignTarget<double>>);
static_assert(InstalledMethod<app::ErfWindow<double>, app::WindowTarget<double>>);
static_assert(InstalledMethod<app::GaussianWindow<double>, app::WindowTarget<double>>);
static_assert(InstalledMethod<app::LinTongIsolated<double>, app::IsolatedTarget<double>>);
static_assert(InstalledMethod<app::SunderhaufReciprocal<double>, app::ReciprocalTarget<double>>);
static_assert(InstalledMethod<app::WindowedInverse<double>, app::ReciprocalTarget<double>>);
static_assert(InstalledMethod<app::JacobiAnger<double>, app::HamiltonianCosine<double>>);
static_assert(InstalledMethod<app::JacobiAnger<double>, app::HamiltonianSine<double>>);
static_assert(requires {
	qsp_tools::solvers::make_function_phase_request<double>(LinearTarget{}, 1);
});
}  // namespace
