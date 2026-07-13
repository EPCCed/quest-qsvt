#pragma once

#include <filesystem>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include <glaze/glaze.hpp>

namespace test::oracles {

struct SamplePoint {
	double x = 0.0;
	double value = 0.0;
};

struct ClassicCase {
	std::string name;
	int degree = 0;
	std::vector<double> monomial_coefficients;
	std::vector<double> chebyshev_coefficients;
	std::vector<double> pyqsp_angles;
	std::vector<double> nlft_qsp_angles;
	std::vector<SamplePoint> pyqsp_samples;
	std::vector<SamplePoint> nlft_qsp_samples;
};

struct ClassicFixture {
	std::string generator;
	int grid_size = 0;
	std::vector<ClassicCase> cases;
};

struct PyQSPConventionCase {
	std::string name;
	std::string convention;
	std::string response;
	int degree = 0;
	std::vector<double> chebyshev_coefficients;
	std::vector<double> angles;
	std::vector<SamplePoint> samples;
	double max_target_error = 0.0;
};

struct PyQSPConventionFixture {
	std::string generator;
	std::string pyqsp_version;
	int grid_size = 0;
	std::vector<PyQSPConventionCase> cases;
};

struct GeneralizedCase {
	std::string name;
	std::string solver;
	int degree = 0;
	std::vector<double> monomial_coefficients;
	std::vector<double> chebyshev_coefficients;
	double safety_scale = 0.0;
	double min_abs_x = 0.0;
	std::vector<SamplePoint> samples;
};

struct GeneralizedFixture {
	std::string generator;
	std::vector<GeneralizedCase> cases;
};

inline auto fixture_dir() -> std::filesystem::path {
	return std::filesystem::path{__FILE__}.parent_path().parent_path() / "data" /
	       "qsp_oracles";
}

template <typename Fixture>
inline auto load_fixture(std::filesystem::path const& path)
		-> std::optional<Fixture> {
	if (!std::filesystem::exists(path)) {
		return std::nullopt;
	}

	Fixture fixture;
	auto err = glz::read_file_json(fixture, path.string(), std::string{});
	if (err) {
		throw std::runtime_error(glz::format_error(err, path.string()));
	}
	return fixture;
}

inline auto load_classic() -> std::optional<ClassicFixture> {
	return load_fixture<ClassicFixture>(fixture_dir() /
	                                    "classic_half_x_pows.json");
}

inline auto load_generalized() -> std::optional<GeneralizedFixture> {
	return load_fixture<GeneralizedFixture>(fixture_dir() /
	                                        "generalized_half_x_pows.json");
}

inline auto load_pyqsp_conventions() -> std::optional<PyQSPConventionFixture> {
	return load_fixture<PyQSPConventionFixture>(fixture_dir() /
	                                            "pyqsp_wx_conventions.json");
}

}  // namespace test::oracles

template <>
struct glz::meta<test::oracles::SamplePoint> {
	using T = test::oracles::SamplePoint;
	static constexpr auto value = glz::object("x", &T::x, "value", &T::value);
};

template <>
struct glz::meta<test::oracles::ClassicCase> {
	using T = test::oracles::ClassicCase;
	static constexpr auto value = glz::object("name",
	                                          &T::name,
	                                          "degree",
	                                          &T::degree,
	                                          "monomial_coefficients",
	                                          &T::monomial_coefficients,
	                                          "chebyshev_coefficients",
	                                          &T::chebyshev_coefficients,
	                                          "pyqsp_angles",
	                                          &T::pyqsp_angles,
	                                          "nlft_qsp_angles",
	                                          &T::nlft_qsp_angles,
	                                          "pyqsp_samples",
	                                          &T::pyqsp_samples,
	                                          "nlft_qsp_samples",
	                                          &T::nlft_qsp_samples);
};

template <>
struct glz::meta<test::oracles::ClassicFixture> {
	using T = test::oracles::ClassicFixture;
	static constexpr auto value = glz::object("generator",
	                                          &T::generator,
	                                          "grid_size",
	                                          &T::grid_size,
	                                          "cases",
	                                          &T::cases);
};

template <>
struct glz::meta<test::oracles::PyQSPConventionCase> {
	using T = test::oracles::PyQSPConventionCase;
	static constexpr auto value = glz::object("name",
	                                          &T::name,
	                                          "convention",
	                                          &T::convention,
	                                          "response",
	                                          &T::response,
	                                          "degree",
	                                          &T::degree,
	                                          "chebyshev_coefficients",
	                                          &T::chebyshev_coefficients,
	                                          "angles",
	                                          &T::angles,
	                                          "samples",
	                                          &T::samples,
	                                          "max_target_error",
	                                          &T::max_target_error);
};

template <>
struct glz::meta<test::oracles::PyQSPConventionFixture> {
	using T = test::oracles::PyQSPConventionFixture;
	static constexpr auto value = glz::object("generator",
	                                          &T::generator,
	                                          "pyqsp_version",
	                                          &T::pyqsp_version,
	                                          "grid_size",
	                                          &T::grid_size,
	                                          "cases",
	                                          &T::cases);
};

template <>
struct glz::meta<test::oracles::GeneralizedCase> {
	using T = test::oracles::GeneralizedCase;
	static constexpr auto value = glz::object("name",
	                                          &T::name,
	                                          "solver",
	                                          &T::solver,
	                                          "degree",
	                                          &T::degree,
	                                          "monomial_coefficients",
	                                          &T::monomial_coefficients,
	                                          "chebyshev_coefficients",
	                                          &T::chebyshev_coefficients,
	                                          "safety_scale",
	                                          &T::safety_scale,
	                                          "min_abs_x",
	                                          &T::min_abs_x,
	                                          "samples",
	                                          &T::samples);
};

template <>
struct glz::meta<test::oracles::GeneralizedFixture> {
	using T = test::oracles::GeneralizedFixture;
	static constexpr auto value =
			glz::object("generator", &T::generator, "cases", &T::cases);
};
