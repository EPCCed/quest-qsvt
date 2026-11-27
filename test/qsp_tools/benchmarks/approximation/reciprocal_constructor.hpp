#pragma once

#include <qsp_approximation_reciprocal.hpp>

namespace test::approximation_bench::reciprocal {
namespace app = qsp_tools::approximation;

// Compatibility adapters for the preserved build-tree comparison requests.
// The stable coefficient kernels now have one definition in the library.
struct Explicit final {
	static constexpr std::string_view name = "sunderhauf_reciprocal";
	double gap{}, physical_radius{1};

	template <typename Executor, typename Function>
	auto operator()(Executor const& executor,
	                Function const&,
	                app::FixedDegreeRequest<double> const& request) const
			-> std::expected<app::NumericalConstruction<double>, app::Failure> {
		return hpx::dataflow(
							 executor,
							 [&]() -> std::expected<app::NumericalConstruction<double>,
							                        app::Failure> {
								 auto rounding =
										 qsp_tools::remez::detail::NearestRoundingGuard::create();
								 if (!rounding)
									 return std::unexpected(app::Failure{
											 .code = app::FailureCode::construction_failure,
											 .remez_cause = rounding.error()});
								 auto coefficients =
										 app::detail::reciprocal_explicit_coefficients(
												 request.degree(), gap, physical_radius,
												 request.output_scale());
								 if (auto restored = rounding->restore(); !restored)
									 return std::unexpected(app::Failure{
											 .code = app::FailureCode::construction_failure,
											 .remez_cause = restored.error()});
								 return app::NumericalConstruction<double>{
										 .coefficients = std::move(coefficients)};
							 })
		    .get();
	}
};

struct Windowed final {
	static constexpr std::string_view name = "windowed_inverse";
	double gap{}, physical_radius{1};
	int window_degree{};
	double smoothing{};
	double* stored_window_l1_upper{};

	template <typename Executor, typename Function>
	auto operator()(Executor const& executor,
	                Function const&,
	                app::FixedDegreeRequest<double> const& request) const
			-> std::expected<app::NumericalConstruction<double>, app::Failure> {
		return hpx::dataflow(
							 executor,
							 [&]() -> std::expected<app::NumericalConstruction<double>,
							                        app::Failure> {
								 auto rounding =
										 qsp_tools::remez::detail::NearestRoundingGuard::create();
								 if (!rounding)
									 return std::unexpected(app::Failure{
											 .code = app::FailureCode::construction_failure,
											 .remez_cause = rounding.error()});
								 auto product = app::detail::reciprocal_windowed_coefficients(
										 request.degree(), gap, physical_radius,
										 request.output_scale(), window_degree, smoothing);
								 if (auto restored = rounding->restore(); !restored)
									 return std::unexpected(app::Failure{
											 .code = app::FailureCode::construction_failure,
											 .remez_cause = restored.error()});
								 if (!product)
									 return std::unexpected(product.error());
								 *stored_window_l1_upper = product->stored_window_l1_upper;
								 return app::NumericalConstruction<double>{
										 .coefficients = std::move(product->coefficients)};
							 })
		    .get();
	}
};
}  // namespace test::approximation_bench::reciprocal
