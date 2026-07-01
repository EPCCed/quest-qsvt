module;

#include <filesystem>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include <glaze/glaze.hpp>

#ifndef QUEST_QSVT_QSP_ORACLE_FIXTURE_DIR
#	error "QUEST_QSVT_QSP_ORACLE_FIXTURE_DIR must be provided by CMake"
#endif

export module quest.test.support:qsp_oracles;

export namespace test::oracles {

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

}  // namespace test::oracles

export {
template <>
struct glz::meta<test::oracles::SamplePoint> {
	using T = test::oracles::SamplePoint;
	static constexpr auto value =
			glz::object("x", &T::x, "value", &T::value);
};

template <>
struct glz::meta<test::oracles::ClassicCase> {
	using T = test::oracles::ClassicCase;
	static constexpr auto value = glz::object(
			"name", &T::name, "degree", &T::degree, "monomial_coefficients",
			&T::monomial_coefficients, "chebyshev_coefficients",
			&T::chebyshev_coefficients, "pyqsp_angles", &T::pyqsp_angles,
			"nlft_qsp_angles", &T::nlft_qsp_angles, "pyqsp_samples",
			&T::pyqsp_samples, "nlft_qsp_samples", &T::nlft_qsp_samples);
};

template <>
struct glz::meta<test::oracles::ClassicFixture> {
	using T = test::oracles::ClassicFixture;
	static constexpr auto value = glz::object(
			"generator", &T::generator, "grid_size", &T::grid_size, "cases",
			&T::cases);
};

template <>
struct glz::meta<test::oracles::GeneralizedCase> {
	using T = test::oracles::GeneralizedCase;
	static constexpr auto value = glz::object(
			"name", &T::name, "solver", &T::solver, "degree", &T::degree,
			"monomial_coefficients", &T::monomial_coefficients,
			"chebyshev_coefficients", &T::chebyshev_coefficients,
			"safety_scale", &T::safety_scale, "min_abs_x", &T::min_abs_x,
			"samples", &T::samples);
};

template <>
struct glz::meta<test::oracles::GeneralizedFixture> {
	using T = test::oracles::GeneralizedFixture;
	static constexpr auto value =
			glz::object("generator", &T::generator, "cases", &T::cases);
};
}

export namespace test::oracles {

inline auto fixture_dir() -> std::filesystem::path {
	return std::filesystem::path{QUEST_QSVT_QSP_ORACLE_FIXTURE_DIR};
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

}  // namespace test::oracles
