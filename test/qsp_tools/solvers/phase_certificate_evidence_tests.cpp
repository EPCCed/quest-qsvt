#include "solver_test_support.hpp"

#include <nlft.hpp>
#include <polynomial.hpp>
#include <qsp_solver.hpp>

#include <hpx/modules/executors.hpp>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <complex>
#include <limits>
#include <utility>
#include <variant>
#include <vector>

using namespace qsp_tools;
using namespace qsp_tools::solvers;
using namespace test::qsp_solvers;

namespace {

template <typename Scalar>
[[nodiscard]] auto coefficient_l1_residual(
		polynomial::Laurent<Scalar> const& expected,
		polynomial::Laurent<Scalar> const& actual) -> real_t<Scalar> {
	auto const first = std::min(expected.offset(), actual.offset());
	auto const last = std::max(expected.offset() + expected.size(),
	                           actual.offset() + actual.size());
	auto residual = real_t<Scalar>{};
	for (auto exponent = first; exponent < last; ++exponent) {
		residual += std::abs(expected.at(exponent) - actual.at(exponent));
	}
	return residual;
}

}  // namespace

TEST_CASE("Classic synthesis bounds the ideal converted Chebyshev response",
          "[unit][qsp_solver][classic][certificate]") {
	using Scalar = std::complex<double>;
	Eigen::VectorX<Scalar> coefficients = Eigen::VectorX<Scalar>::Zero(6);
	coefficients(5) = Scalar{0.5, 0.0};
	polynomial::Monomial<Scalar> const target{std::move(coefficients), 0};
	auto const converted =
			target.template convert_to<polynomial::Basis::Chebyshev>();
	REQUIRE(converted.has_value());
	auto options = PipelineOptions<double>{};
	options.projection_tolerance = 1e-9;
	options.completion_tolerance = 1e-9;
	options.gamma_reconstruction_tolerance = 1e-9;
	options.gamma_response_tolerance = 1e-9;
	options.phase_response_tolerance = 1e-9;
	options.analysis.phase_certificate = true;
	options.completion.max_iterations = 10;
	auto request = make_polynomial_phase_request(
			polynomial::Monomial<Scalar>{target}, options);
	REQUIRE(request.has_value());

	auto report =
			run_qsp(hpx::execution::sequenced_executor{}, std::move(*request));

	REQUIRE(report.has_value());
	auto const* outcome = report->numerical.get();
	REQUIRE(report->analysis.phase_certificate);
	REQUIRE(report->analysis.phase_certificate->has_value());
	auto const& certificate = report->analysis.phase_certificate->value();
	REQUIRE(outcome != nullptr);
	CHECK(outcome->facts.projection_upper_bound <= options.projection_tolerance);
	auto const certificate_bound = certificate.report().response_upper_bound();
	CHECK(certificate_bound <= options.phase_response_tolerance);
	std::vector<Scalar> exported_gamma;
	exported_gamma.reserve(outcome->phases.values().size());
	for (auto const phase : outcome->phases.values()) {
		exported_gamma.emplace_back(std::tan(phase), 0.0);
	}
	auto const reconstructed = nlft::forward_transform(exported_gamma);
	REQUIRE(reconstructed.has_value());
	auto const coefficient_bound =
			coefficient_l1_residual(certificate.target(), reconstructed->b);
	CHECK(coefficient_bound <= certificate_bound);

	// This dense evaluation is an empirical check. Ordinary matrix
	// multiplication roundoff is separate from the ideal coefficient certificate.
	auto const evaluation_roundoff =
			64.0 * std::numeric_limits<double>::epsilon();
	for (int sample = 0; sample <= 64; ++sample) {
		auto const x = -1.0 + 2.0 * static_cast<double>(sample) / 64.0;
		auto const response = std::imag(
				eval_qsp_sequence(outcome->phases.values(), wx_signal(x))(0, 0));
		auto const error = std::abs(response - std::real(converted->evaluate(x)));
		INFO("sample=" << sample);
		CHECK(error <= certificate_bound + evaluation_roundoff);
	}
}

TEST_CASE("Positive-offset synthesis retains the normalized target evidence",
          "[unit][qsp_solver][gqsp][support][evidence]") {
	using Scalar = std::complex<double>;
	Eigen::VectorX<Scalar> values(2);
	values << Scalar{0.12, 0.03}, Scalar{-0.04, 0.02};
	polynomial::Laurent<Scalar> const target{std::move(values), 2};
	auto options = PipelineOptions<double>{};
	options.completion_tolerance = 1e-9;
	options.gamma_reconstruction_tolerance = 1e-9;
	options.gamma_response_tolerance = 1e-9;
	options.analysis.reflection_certificate = true;
	options.retention.source = true;
	auto request = make_polynomial_control_request(
			polynomial::Laurent<Scalar>{target}, options);
	REQUIRE(request.has_value());

	auto report =
			run_qsp(hpx::execution::sequenced_executor{}, std::move(*request));

	REQUIRE(report.has_value());
	auto const* outcome = report->numerical.get();
	REQUIRE(report->analysis.reflection_certificate);
	REQUIRE(report->analysis.reflection_certificate->has_value());
	auto const& certificate = report->analysis.reflection_certificate->value();
	REQUIRE(outcome != nullptr);
	CHECK_FALSE(outcome->controls.gates.empty());
	CHECK(outcome->facts.original_support_shift == 0);
	CHECK(certificate.target().offset() == 0);
	CHECK(certificate.target().size() == 4);
	CHECK(certificate.target().at(0) == Scalar{});
	CHECK(certificate.target().at(1) == Scalar{});
	CHECK(certificate.target().at(2) == target.at(2));
	CHECK(certificate.target().at(3) == target.at(3));
	CHECK_FALSE(certificate.reflection_coefficients().empty());
	CHECK(outcome->controls.gates.size() ==
	      certificate.reflection_coefficients().size());
	REQUIRE(certificate.report().reconstruction_upper_bound());
	CHECK(*certificate.report().reconstruction_upper_bound() <=
	      options.gamma_reconstruction_tolerance);
	CHECK(certificate.report().response_upper_bound() <=
	      options.gamma_response_tolerance);
	CHECK(certificate.completion().residual().upper_bound() <=
	      options.completion_tolerance);
	auto const* source = std::get_if<PolynomialSourceSnapshot<double>>(
			report->retained->source.get());
	REQUIRE(source != nullptr);
	CHECK(source->basis == polynomial::Basis::Laurent);
	CHECK(source->offset == target.offset());
	CHECK(source->coefficients.size() == target.size());
	CHECK(source->coefficients(0) == target.coeffs_dense()(0));
	CHECK(source->coefficients(1) == target.coeffs_dense()(1));
}
