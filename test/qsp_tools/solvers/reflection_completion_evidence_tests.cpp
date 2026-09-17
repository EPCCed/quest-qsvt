#include <nlft.hpp>
#include <polynomial.hpp>
#include <qsp_solver.hpp>
#include <weiss.hpp>

#include <hpx/modules/executors.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cmath>
#include <complex>
#include <cstddef>
#include <utility>
#include <variant>
#include <vector>

using namespace qsp_tools;
using namespace qsp_tools::solvers;

TEST_CASE("Reflection report preserves Weiss factor, target, and coefficients",
          "[unit][qsp_solver][known]") {
	using Scalar = std::complex<double>;
	polynomial::Laurent b{
			{Scalar{0.1, 0.0}, Scalar{0.1, 0.0}, Scalar{0.1, 0.0}, Scalar{0.1, 0.0}},
			0};
	auto options = PipelineOptions<double>{};
	options.gamma_reconstruction_tolerance = 1e-12;
	options.gamma_response_tolerance = 1e-12;
	auto weiss_res =
			weiss::complete(b, options.completion_tolerance, options.completion);
	REQUIRE(weiss_res.has_value());
	auto const& a = weiss_res->factor();

	auto nlft_res = nlft::inverse_transform(a, b);
	REQUIRE(nlft_res.has_value());
	auto const& gamma = nlft_res->reflection_coefficients;

	auto request =
			make_polynomial_control_request(polynomial::Laurent<Scalar>{b}, options);
	REQUIRE(request.has_value());
	auto report =
			run_qsp(hpx::execution::sequenced_executor{}, std::move(*request));
	REQUIRE(report.has_value());

	auto const& reflection = report->reflection();
	CHECK(reflection.completion.factor().offset() == a.offset());
	CHECK(reflection.completion.factor().size() == a.size());
	CHECK(reflection.normalized_target.offset() == b.offset());
	CHECK(reflection.normalized_target.size() == b.size());
	CHECK(reflection.original_support_shift == 0);
	REQUIRE(reflection.direct_certificate.reconstruction_upper_bound());
	CHECK(*reflection.direct_certificate.reconstruction_upper_bound() <=
	      options.gamma_reconstruction_tolerance);
	CHECK(reflection.direct_certificate.response_upper_bound() <=
	      options.gamma_response_tolerance);
	CHECK(reflection.completion.residual().upper_bound() <=
	      options.completion_tolerance);
	for (int index = 0; index < a.size(); ++index) {
		CHECK_THAT(std::abs(reflection.completion.factor().coeffs_dense()(index) -
		                    a.coeffs_dense()(index)),
		           Catch::Matchers::WithinAbs(0.0, 1e-12));
	}
	for (int index = 0; index < b.size(); ++index) {
		CHECK_THAT(std::abs(reflection.normalized_target.coeffs_dense()(index) -
		                    b.coeffs_dense()(index)),
		           Catch::Matchers::WithinAbs(0.0, 1e-12));
	}
	REQUIRE(reflection.reflection_coefficients);
	REQUIRE(reflection.reflection_coefficients->size() == gamma.size());
	for (std::size_t index = 0; index < gamma.size(); ++index) {
		CHECK_THAT(
				std::abs((*reflection.reflection_coefficients)[index] - gamma[index]),
				Catch::Matchers::WithinAbs(0.0, 1e-12));
	}

	std::vector<double> psi;
	std::vector<double> phi;
	psi.reserve(reflection.reflection_coefficients->size());
	phi.reserve(reflection.reflection_coefficients->size());
	for (auto const& gamma_k : *reflection.reflection_coefficients) {
		psi.push_back(std::atan(std::abs(gamma_k)));
		phi.push_back(std::arg(gamma_k));
	}
	auto controls = make_gqsp_control_sequence<double>(psi, phi);
	REQUIRE(controls.has_value());
	auto const* outcome =
			std::get_if<ControlPipelineOutcome<double>>(&report->outcome());
	REQUIRE(outcome != nullptr);
	REQUIRE(controls->gates.size() == reflection.reflection_coefficients->size());
	REQUIRE(outcome->controls.gates.size() == controls->gates.size());

	Eigen::Matrix2cd const k_matrix =
			(Eigen::Matrix2cd{} << std::complex<double>{0.0, 0.0},
			 std::complex<double>{-1.0, 0.0}, std::complex<double>{1.0, 0.0},
			 std::complex<double>{0.0, 0.0})
					.finished();
	for (std::size_t index = 0; index < controls->gates.size(); ++index) {
		auto const& gate = controls->gates[index];
		CHECK(
				(gate.adjoint() * gate).isApprox(Eigen::Matrix2cd::Identity(), 1e-12));
		CHECK(gate.isApprox(outcome->controls.gates[index], 1e-12));
		if (index + 1U == controls->gates.size()) {
			std::complex<double> const phase =
					std::exp(std::complex<double>{0.0, phi[index]});
			Eigen::Matrix2cd const raw_gate =
					(Eigen::Matrix2cd{} << std::cos(psi[index]),
					 phase * std::sin(psi[index]),
					 -std::conj(phase) * std::sin(psi[index]), std::cos(psi[index]))
							.finished();
			CHECK(gate.isApprox(raw_gate * k_matrix, 1e-12));
		}
	}

	polynomial::Laurent<double> p{{0.3, 0.2, 0.1, 0.0, 0.1, 0.2, 0.3}, -3};
	auto poly_res = p.convert_to<polynomial::Basis::Chebyshev>();
	REQUIRE(poly_res.has_value());
	auto back_res = poly_res->convert_to<polynomial::Basis::Laurent>();
	REQUIRE(back_res.has_value());
	CHECK(back_res->offset() == p.offset());
	CHECK(back_res->size() == p.size());
}

TEST_CASE("Synthesis reports retain scoped immutable completion evidence",
          "[unit][qsp_solver][evidence]") {
	using Scalar = std::complex<double>;
	Eigen::VectorX<Scalar> coefficients = Eigen::VectorX<Scalar>::Zero(4);
	coefficients(3) = Scalar{0.4, 0.0};
	polynomial::Monomial<Scalar> const target{std::move(coefficients), 0};
	auto options = PipelineOptions<double>{};
	options.projection_tolerance = 1e-9;
	options.completion_tolerance = 1e-9;
	options.gamma_reconstruction_tolerance = 1e-9;
	options.gamma_response_tolerance = 1e-9;
	options.phase_response_tolerance = 1e-9;
	options.completion.max_iterations = 10;

	auto phase_request = make_polynomial_phase_request(
			polynomial::Monomial<Scalar>{target}, options);
	auto control_request = make_polynomial_control_request(
			polynomial::Monomial<Scalar>{target}, options);
	REQUIRE(phase_request.has_value());
	REQUIRE(control_request.has_value());
	auto classic =
			run_qsp(hpx::execution::sequenced_executor{}, std::move(*phase_request));
	auto generalized = run_qsp(hpx::execution::sequenced_executor{},
	                           std::move(*control_request));

	REQUIRE(classic.has_value());
	REQUIRE(generalized.has_value());
	auto const* phase =
			std::get_if<PhasePipelineOutcome<double>>(&classic->outcome());
	auto const* control =
			std::get_if<ControlPipelineOutcome<double>>(&generalized->outcome());
	REQUIRE(phase != nullptr);
	REQUIRE(control != nullptr);
	CHECK(classic->options().completion_tolerance ==
	      options.completion_tolerance);
	CHECK(generalized->options().completion_tolerance ==
	      options.completion_tolerance);
	CHECK(classic->options().projection_tolerance ==
	      options.projection_tolerance);
	CHECK(classic->options().phase_response_tolerance ==
	      options.phase_response_tolerance);
	CHECK(generalized->options().gamma_response_tolerance ==
	      options.gamma_response_tolerance);
	CHECK(phase->evidence.projection_upper_bound <= options.projection_tolerance);
	CHECK(phase->evidence.exported_phase_certificate.response_upper_bound() <=
	      options.phase_response_tolerance);
	REQUIRE(
			classic->reflection().direct_certificate.reconstruction_upper_bound());
	REQUIRE(generalized->reflection()
	            .direct_certificate.reconstruction_upper_bound());
	CHECK(
			*classic->reflection().direct_certificate.reconstruction_upper_bound() <=
			options.gamma_reconstruction_tolerance);
	CHECK(*generalized->reflection()
	           .direct_certificate.reconstruction_upper_bound() <=
	      options.gamma_reconstruction_tolerance);
	CHECK(classic->reflection().direct_certificate.response_upper_bound() <=
	      options.gamma_response_tolerance);
	CHECK(generalized->reflection().direct_certificate.response_upper_bound() <=
	      options.gamma_response_tolerance);
	CHECK(classic->reflection().completion.residual().upper_bound() <=
	      options.completion_tolerance);
	CHECK(generalized->reflection().completion.residual().upper_bound() <=
	      options.completion_tolerance);
	CHECK_FALSE(phase->phases.values().empty());
	CHECK_FALSE(control->controls.gates.empty());
}

TEST_CASE("Constant routes retain exact Weiss and scoped reflection evidence",
          "[unit][qsp_solver][constant][evidence]") {
	using Scalar = std::complex<double>;

	for (auto const coefficient : {0.0, 0.5}) {
		Eigen::VectorX<Scalar> values =
				Eigen::VectorX<Scalar>::Constant(1, Scalar{coefficient, 0.0});
		polynomial::Monomial<Scalar> const target{std::move(values), 0};
		auto phase_request =
				make_polynomial_phase_request(polynomial::Monomial<Scalar>{target});
		auto control_request =
				make_polynomial_control_request(polynomial::Monomial<Scalar>{target});
		REQUIRE(phase_request.has_value());
		REQUIRE(control_request.has_value());
		auto classic = run_qsp(hpx::execution::sequenced_executor{},
		                       std::move(*phase_request));
		auto generalized = run_qsp(hpx::execution::sequenced_executor{},
		                           std::move(*control_request));

		INFO("coefficient=" << coefficient);
		REQUIRE(classic.has_value());
		REQUIRE(generalized.has_value());
		auto const* phase =
				std::get_if<PhasePipelineOutcome<double>>(&classic->outcome());
		auto const* control =
				std::get_if<ControlPipelineOutcome<double>>(&generalized->outcome());
		REQUIRE(phase != nullptr);
		REQUIRE(control != nullptr);
		CHECK(classic->reflection().completion.termination() ==
		      weiss::Termination::ExactConstant);
		CHECK(generalized->reflection().completion.termination() ==
		      weiss::Termination::ExactConstant);
		CHECK(classic->reflection().normalized_target.at(0) ==
		      Scalar{coefficient, 0.0});
		CHECK(generalized->reflection().normalized_target.at(0) ==
		      Scalar{coefficient, 0.0});
		CHECK(classic->reflection().direct_certificate.response_upper_bound() <=
		      classic->options().gamma_response_tolerance);
		CHECK(generalized->reflection().direct_certificate.response_upper_bound() <=
		      generalized->options().gamma_response_tolerance);
		CHECK(phase->evidence.exported_phase_certificate.response_upper_bound() <=
		      classic->options().phase_response_tolerance);
		CHECK_FALSE(phase->phases.values().empty());
		CHECK_FALSE(control->controls.gates.empty());
	}
}
