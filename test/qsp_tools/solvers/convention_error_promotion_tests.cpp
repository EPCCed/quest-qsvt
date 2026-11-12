#include <qsp_solver.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <array>
#include <cmath>
#include <complex>
#include <limits>
#include <numbers>
#include <ranges>
#include <utility>
#include <variant>

using namespace qsp_tools;
using namespace qsp_tools::solvers;

TEST_CASE("QSP phase conventions validate and lower explicitly",
          "[unit][qsp_solver][convention]") {
	using std::numbers::pi;

	SECTION("symmetric py-qsp phases are checked modulo two pi") {
		std::array const raw{0.2, -0.4, 0.2 + 2.0 * pi};
		auto phases = make_pyqsp_wx_symmetric_phases<double>(raw);
		REQUIRE(phases);
		REQUIRE(phases->values().size() == raw.size());

		auto canonical = lower_to_canonical(*phases);
		REQUIRE(canonical.values().size() == raw.size());
		CHECK_THAT(canonical.values().front(),
		           Catch::Matchers::WithinAbs(raw.front(), 1e-12));

		std::array const asymmetric{0.2, -0.4, 0.3};
		auto rejected = make_pyqsp_wx_symmetric_phases<double>(asymmetric);
		REQUIRE_FALSE(rejected);
		CHECK(rejected.error() == QSPPhaseError::NotSymmetric);
	}

	SECTION("invalid symmetry tolerances are rejected before comparison") {
		std::array const asymmetric{0.2, -0.4, 0.3};
		for (auto const tolerance : {
						 -1.0,
						 std::numeric_limits<double>::infinity(),
						 std::numeric_limits<double>::quiet_NaN(),
				 }) {
			auto rejected =
					make_pyqsp_wx_symmetric_phases<double>(asymmetric, tolerance);
			INFO("tolerance=" << tolerance);
			REQUIRE_FALSE(rejected);
			CHECK(rejected.error() == QSPPhaseError::InvalidTolerance);
		}
	}

	SECTION("Laurent response is gauged into imag U00") {
		std::array const raw{0.1, -0.2, 0.3};
		auto phases = make_pyqsp_wx_laurent_phases<double>(raw);
		REQUIRE(phases);

		auto canonical = lower_to_canonical(*phases);
		REQUIRE(canonical.values().size() == raw.size());
		CHECK_THAT(canonical.values().front(),
		           Catch::Matchers::WithinAbs(raw.front() + pi / 2.0, 1e-12));
		CHECK_THAT(canonical.values()[1],
		           Catch::Matchers::WithinAbs(raw[1], 1e-12));
	}

	SECTION("all public phase inputs reject empty and non-finite sequences") {
		std::array<double, 0> const empty{};
		auto empty_symmetric = make_pyqsp_wx_symmetric_phases<double>(empty);
		auto empty_laurent = make_pyqsp_wx_laurent_phases<double>(empty);
		REQUIRE_FALSE(empty_symmetric);
		REQUIRE_FALSE(empty_laurent);
		CHECK(empty_symmetric.error() == QSPPhaseError::Empty);
		CHECK(empty_laurent.error() == QSPPhaseError::Empty);

		std::array const non_finite{0.1, std::numeric_limits<double>::infinity(),
		                            0.1};
		auto rejected = make_pyqsp_wx_symmetric_phases<double>(non_finite);
		REQUIRE_FALSE(rejected);
		CHECK(rejected.error() == QSPPhaseError::NonFinite);
	}

	SECTION("phase moves preserve the validated non-empty invariant") {
		std::array const symmetric_raw{0.2, -0.4, 0.2};
		auto symmetric = make_pyqsp_wx_symmetric_phases<double>(symmetric_raw);
		REQUIRE(symmetric);
		auto symmetric_owner = std::move(*symmetric);
		CHECK(std::ranges::equal(symmetric->values(), symmetric_raw));
		CHECK(std::ranges::equal(symmetric_owner.values(), symmetric_raw));
		CHECK(lower_to_canonical(*symmetric).values().size() ==
		      symmetric_raw.size());

		std::array const laurent_raw{0.1, -0.3};
		std::array const replacement_raw{0.8};
		auto laurent = make_pyqsp_wx_laurent_phases<double>(laurent_raw);
		auto replacement = make_pyqsp_wx_laurent_phases<double>(replacement_raw);
		REQUIRE(laurent);
		REQUIRE(replacement);
		*replacement = std::move(*laurent);
		CHECK(std::ranges::equal(laurent->values(), laurent_raw));
		CHECK(std::ranges::equal(replacement->values(), laurent_raw));

		auto canonical = lower_to_canonical(*laurent);
		auto canonical_owner = std::move(canonical);
		CHECK(canonical.values().size() == laurent_raw.size());
		CHECK(std::ranges::equal(canonical.values(), canonical_owner.values()));
		CHECK(wx_to_projector_phases(canonical).size() == laurent_raw.size());
	}

	SECTION("canonical Wx lowering uses the single projector conversion") {
		std::array const raw{0.25, -0.5, 0.25};
		auto phases = make_pyqsp_wx_symmetric_phases<double>(raw);
		REQUIRE(phases);
		auto projector = wx_to_projector_phases(lower_to_canonical(*phases));
		REQUIRE(projector.size() == raw.size());
		CHECK_THAT(projector[0],
		           Catch::Matchers::WithinAbs(raw[0] - pi / 4.0, 1e-12));
		CHECK_THAT(projector[1],
		           Catch::Matchers::WithinAbs(raw[1] - pi / 2.0, 1e-12));
		CHECK_THAT(projector[2],
		           Catch::Matchers::WithinAbs(raw[2] - pi / 4.0, 1e-12));
	}

	SECTION("the conjugate response gauge is an explicit canonical transform") {
		std::array const raw{0.25, -0.5, 0.25};
		auto phases = make_pyqsp_wx_symmetric_phases<double>(raw);
		REQUIRE(phases);
		auto conjugate =
				canonical_wx_conjugate_response(lower_to_canonical(*phases));
		CHECK_THAT(conjugate.values()[0],
		           Catch::Matchers::WithinAbs(pi / 2.0 - raw[0], 1e-12));
		CHECK_THAT(conjugate.values()[1],
		           Catch::Matchers::WithinAbs(pi - raw[1], 1e-12));
		CHECK_THAT(conjugate.values()[2],
		           Catch::Matchers::WithinAbs(pi / 2.0 - raw[2], 1e-12));
	}
}

TEST_CASE("large Wx convention gauges preserve unit phase action",
          "[unit][qsp_solver][convention][large_angle]") {
	constexpr auto angle = 1e20;
	constexpr auto imaginary = std::complex<double>{0.0, 1.0};
	auto const unit_phase = [](double value) {
		return std::complex<double>{std::cos(value), std::sin(value)};
	};
	auto const check_phase = [&](double actual, std::complex<double> expected) {
		auto const observed = unit_phase(actual);
		CHECK_THAT(observed.real(),
		           Catch::Matchers::WithinAbs(expected.real(), 1e-12));
		CHECK_THAT(observed.imag(),
		           Catch::Matchers::WithinAbs(expected.imag(), 1e-12));
	};

	SECTION("Laurent pi-half gauge composes with the original phase action") {
		std::array const raw{angle};
		auto phases = make_pyqsp_wx_laurent_phases<double>(raw);
		REQUIRE(phases);
		auto const canonical = lower_to_canonical(*phases);
		check_phase(canonical.values().front(), imaginary * unit_phase(angle));
		check_phase(wx_to_projector_phases(canonical).front(), unit_phase(angle));
		CHECK(std::ranges::equal(phases->values(), raw));
	}

	SECTION("single-phase conjugate response retains its pi gauge") {
		std::array const raw{angle};
		auto phases = make_pyqsp_wx_symmetric_phases<double>(raw);
		REQUIRE(phases);
		auto const canonical = lower_to_canonical(*phases);
		auto const conjugate = canonical_wx_conjugate_response(canonical);
		check_phase(conjugate.values().front(), -std::conj(unit_phase(angle)));
		check_phase(wx_to_projector_phases(conjugate).front(),
		            imaginary * std::conj(unit_phase(angle)));
		CHECK(std::ranges::equal(canonical.values(), raw));
		CHECK(std::ranges::equal(phases->values(), raw));
	}

	SECTION("conjugate response retains endpoint and interior gauges") {
		std::array const raw{angle, -angle, angle};
		auto phases = make_pyqsp_wx_symmetric_phases<double>(raw);
		REQUIRE(phases);
		auto const canonical = lower_to_canonical(*phases);
		auto const conjugate = canonical_wx_conjugate_response(canonical);
		check_phase(conjugate.values()[0],
		            imaginary * std::conj(unit_phase(raw[0])));
		check_phase(conjugate.values()[1], -std::conj(unit_phase(raw[1])));
		check_phase(conjugate.values()[2],
		            imaginary * std::conj(unit_phase(raw[2])));
		CHECK(std::ranges::equal(canonical.values(), raw));
		CHECK(std::ranges::equal(phases->values(), raw));
	}
}

TEST_CASE("NLFT errors retain their pipeline category and cause",
          "[unit][qsp_solver][error][nlft]") {
	auto check_nlft = [](nlft::Error cause, PipelineFailureCode expected) {
		auto promoted = qsp_tools::solvers::detail::map_nlft_failure<double>(cause);
		CHECK(promoted.code == expected);
		auto const* retained = std::get_if<nlft::Error>(&promoted.cause);
		REQUIRE(retained != nullptr);
		CHECK(*retained == cause);
		CHECK_FALSE(promoted.evidence);
	};

	check_nlft(nlft::Error::FftDomain, PipelineFailureCode::numerical_failure);
	check_nlft(nlft::Error::MultiplyFailed,
	           PipelineFailureCode::numerical_failure);
	check_nlft(nlft::Error::InvalidInput,
	           PipelineFailureCode::invalid_polynomial);
	check_nlft(nlft::Error::SizeMismatch,
	           PipelineFailureCode::invalid_polynomial);
	check_nlft(nlft::Error::ResourceLimit, PipelineFailureCode::resource_limit);
}

TEST_CASE(
		"Polynomial conversion failures retain their pipeline category and cause",
		"[unit][qsp_solver][error][conversion][resource]") {
	auto const check_polynomial = [](polynomial::PolynomialError cause,
	                                 PipelineFailureCode expected) {
		auto promoted =
				qsp_tools::solvers::detail::map_polynomial_failure<double>(cause);
		CHECK(promoted.code == expected);
		auto const* retained =
				std::get_if<polynomial::PolynomialError>(&promoted.cause);
		REQUIRE(retained != nullptr);
		CHECK(*retained == cause);
		CHECK_FALSE(promoted.evidence);
	};

	// 0.4 requests own one of the concrete polynomial variants. Conversion
	// failures therefore enter through this shared typed boundary, while actual
	// preparation-cap failures are exercised end-to-end in the resource suite.
	using polynomial::PolynomialError;
	check_polynomial(PolynomialError::ResourceOverflow,
	                 PipelineFailureCode::resource_limit);
	check_polynomial(PolynomialError::AllocationFailure,
	                 PipelineFailureCode::resource_limit);
	check_polynomial(PolynomialError::ExponentRangeOverflow,
	                 PipelineFailureCode::resource_limit);
	check_polynomial(PolynomialError::UnsupportedBasisConversion,
	                 PipelineFailureCode::basis_conversion_failure);
}
