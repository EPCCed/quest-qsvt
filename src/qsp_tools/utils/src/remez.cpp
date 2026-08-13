#include "remez.hpp"

#include "remez_impl.hpp"

namespace qsp_tools::remez {
namespace detail {
template <critical_point::interval_real Real, typename Core>
[[nodiscard]] auto run_public_endpoint(
		CertifiedRemezTarget<Real> const& target,
		int degree,
		critical_point::interval_t<Real> const& domain,
		RemezConfig<Real> const& config)
		-> std::expected<RemezReport<Real>, RemezFailure> {
	try {
		return Core::run(target, degree, domain, config);
	} catch (std::bad_alloc const&) {
		return std::unexpected(RemezFailure::AllocationFailure);
	} catch (std::length_error const&) {
		return std::unexpected(RemezFailure::AllocationFailure);
	}
}

template <critical_point::interval_real Real>
[[nodiscard]] auto validated_gap(RemezReportInputs<Real> const& inputs)
		-> std::expected<RemezGapCertificate<Real>, RemezFailure> {
	return validate_report_evidence(
			inputs.polynomial, inputs.alternation, inputs.lower_bound,
			inputs.upper_bound, inputs.termination, inputs.proof_kind,
			inputs.iterations,
			inputs.root_isolation ? &*inputs.root_isolation : nullptr, inputs.config);
}

auto FloatRemezCore::run(CertifiedRemezTarget<float> const& target,
                         int degree,
                         critical_point::interval_t<float> const& domain,
                         RemezConfig<float> const& config)
		-> std::expected<RemezReport<float>, RemezFailure> {
	auto report_factory = [](RemezReportInputs<float> inputs)
			-> std::expected<RemezReport<float>, RemezFailure> {
		auto gap_certificate = validated_gap(inputs);
		if (!gap_certificate) {
			return std::unexpected(gap_certificate.error());
		}
		return RemezReport<float>{std::move(inputs.polynomial),
		                          std::move(inputs.alternation),
		                          inputs.lower_bound,
		                          inputs.upper_bound,
		                          *gap_certificate,
		                          inputs.termination,
		                          inputs.proof_kind,
		                          inputs.iterations,
		                          inputs.work,
		                          std::move(inputs.root_isolation),
		                          std::move(inputs.config)};
	};
	return run_remez_impl<float>(target, degree, domain, config, report_factory);
}

auto DoubleRemezCore::run(CertifiedRemezTarget<double> const& target,
                          int degree,
                          critical_point::interval_t<double> const& domain,
                          RemezConfig<double> const& config)
		-> std::expected<RemezReport<double>, RemezFailure> {
	auto report_factory = [](RemezReportInputs<double> inputs)
			-> std::expected<RemezReport<double>, RemezFailure> {
		auto gap_certificate = validated_gap(inputs);
		if (!gap_certificate) {
			return std::unexpected(gap_certificate.error());
		}
		return RemezReport<double>{std::move(inputs.polynomial),
		                           std::move(inputs.alternation),
		                           inputs.lower_bound,
		                           inputs.upper_bound,
		                           *gap_certificate,
		                           inputs.termination,
		                           inputs.proof_kind,
		                           inputs.iterations,
		                           inputs.work,
		                           std::move(inputs.root_isolation),
		                           std::move(inputs.config)};
	};
	return run_remez_impl<double>(target, degree, domain, config, report_factory);
}

auto LongDoubleRemezCore::run(
		CertifiedRemezTarget<long double> const& target,
		int degree,
		critical_point::interval_t<long double> const& domain,
		RemezConfig<long double> const& config)
		-> std::expected<RemezReport<long double>, RemezFailure> {
	auto report_factory = [](RemezReportInputs<long double> inputs)
			-> std::expected<RemezReport<long double>, RemezFailure> {
		auto gap_certificate = validated_gap(inputs);
		if (!gap_certificate) {
			return std::unexpected(gap_certificate.error());
		}
		return RemezReport<long double>{std::move(inputs.polynomial),
		                                std::move(inputs.alternation),
		                                inputs.lower_bound,
		                                inputs.upper_bound,
		                                *gap_certificate,
		                                inputs.termination,
		                                inputs.proof_kind,
		                                inputs.iterations,
		                                inputs.work,
		                                std::move(inputs.root_isolation),
		                                std::move(inputs.config)};
	};
	return run_remez_impl<long double>(target, degree, domain, config,
	                                   report_factory);
}
}  // namespace detail

auto remez_approximation(CertifiedRemezTarget<float> const& target,
                         int degree,
                         critical_point::interval_t<float> const& domain,
                         RemezConfig<float> const& config)
		-> std::expected<RemezReport<float>, RemezFailure> {
	return detail::run_public_endpoint<float, detail::FloatRemezCore>(
			target, degree, domain, config);
}

auto remez_approximation(CertifiedRemezTarget<double> const& target,
                         int degree,
                         critical_point::interval_t<double> const& domain,
                         RemezConfig<double> const& config)
		-> std::expected<RemezReport<double>, RemezFailure> {
	return detail::run_public_endpoint<double, detail::DoubleRemezCore>(
			target, degree, domain, config);
}

auto remez_approximation(CertifiedRemezTarget<long double> const& target,
                         int degree,
                         critical_point::interval_t<long double> const& domain,
                         RemezConfig<long double> const& config)
		-> std::expected<RemezReport<long double>, RemezFailure> {
	return detail::run_public_endpoint<long double, detail::LongDoubleRemezCore>(
			target, degree, domain, config);
}
}  // namespace qsp_tools::remez
