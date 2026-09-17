//
// Stock-Eigen structured Laurent convolution kernels for the NLFT recurrences.
//
#pragma once

#include "config/eigen.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <complex>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <limits>
#include <new>
#include <numbers>
#include <ranges>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include <vector>

#include <unsupported/Eigen/FFT>

#include "detail/nlft_plan.hpp"
#include "function_info.hpp"
#include "polynomial/core.hpp"

namespace qsp_tools::nlft::details {

enum class SpectralOrientation : std::uint8_t {
	Identity,
	Conjugate,
	Sharp,
};

struct SpectralOperand {
	std::size_t input;
	SpectralOrientation orientation;
};

struct SpectralProduct {
	SpectralOperand lhs;
	SpectralOperand rhs;
	int sign;
};

using StructuredOutputTerms = std::array<SpectralProduct, 2>;
using StructuredCompositionTerms = std::array<StructuredOutputTerms, 2>;

/** Static descriptor for Laneve's forward SU(2) composition law. */
struct ForwardCompose {
	static constexpr StructuredCompositionTerms terms{{
			{{{{0U, SpectralOrientation::Identity},
	       {2U, SpectralOrientation::Identity},
	       1},
	      {{1U, SpectralOrientation::Identity},
	       {3U, SpectralOrientation::Conjugate},
	       -1}}},
			{{{{0U, SpectralOrientation::Identity},
	       {3U, SpectralOrientation::Identity},
	       1},
	      {{1U, SpectralOrientation::Identity},
	       {2U, SpectralOrientation::Conjugate},
	       1}}},
	}};
};

/**
 * Static descriptor for Ni--Sarkar--Ying--Lin Eq. 39.
 *
 * On the allocated supports used by the inverse recursion,
 * `conjugate(p) == z^-m sharp(p)`. The output support policy supplies the
 * explicit `z^-m` shift for the second row before cropping.
 */
struct InverseMidpoint {
	static constexpr StructuredCompositionTerms terms{{
			{{{{0U, SpectralOrientation::Conjugate},
	       {2U, SpectralOrientation::Identity},
	       1},
	      {{1U, SpectralOrientation::Conjugate},
	       {3U, SpectralOrientation::Identity},
	       1}}},
			{{{{0U, SpectralOrientation::Identity},
	       {3U, SpectralOrientation::Identity},
	       1},
	      {{1U, SpectralOrientation::Identity},
	       {2U, SpectralOrientation::Identity},
	       -1}}},
	}};
};

/** Static descriptor for the two output factors in Eq. 40. */
struct InverseOutput {
	static constexpr StructuredCompositionTerms terms{{
			{{{{0U, SpectralOrientation::Sharp},
	       {2U, SpectralOrientation::Identity},
	       1},
	      {{1U, SpectralOrientation::Identity},
	       {3U, SpectralOrientation::Identity},
	       1}}},
			{{{{0U, SpectralOrientation::Identity},
	       {3U, SpectralOrientation::Identity},
	       1},
	      {{1U, SpectralOrientation::Sharp},
	       {2U, SpectralOrientation::Identity},
	       -1}}},
	}};
};

template <typename Descriptor>
concept StaticStructuredComposition = requires {
	{ Descriptor::terms } -> std::convertible_to<StructuredCompositionTerms>;
};

struct OutputWindow {
	int first;
	int last;
	int shift;
};

struct FullOutputSupport {};

struct CroppedOutputSupport {
	std::array<OutputWindow, 2> outputs;
};

struct StructuredConvolutionEvidence {
	std::size_t fft_length;
	TransformCounts transforms;
};

template <typename Scalar>
struct StructuredConvolutionResult {
	using Laurent = polynomial::Polynomial<Scalar, polynomial::Basis::Laurent>;
	std::array<Laurent, 2> outputs;
	StructuredConvolutionEvidence evidence;
};

struct NullStructuredTransformObserver {
	constexpr auto on_forward_transform() const noexcept -> void {}
	constexpr auto on_inverse_transform() const noexcept -> void {}
};

template <typename Observer>
concept StructuredTransformObserver = requires(Observer& observer) {
	{ observer.on_forward_transform() } -> std::same_as<void>;
	{ observer.on_inverse_transform() } -> std::same_as<void>;
};

template <typename Lane, typename Real>
concept StructuredConvolutionLane = requires(Lane& lane, std::size_t size) {
	{ lane.fft() } -> std::same_as<Eigen::FFT<Real>&>;
	{
		lane.resize_buffers(size)
	} -> std::same_as<std::expected<void, polynomial::PolynomialError>>;
	{ lane.buffers().size() } -> std::convertible_to<std::size_t>;
	{ lane.buffers()[0].size() } -> std::convertible_to<std::size_t>;
	{ lane.buffers()[0].data() } -> std::same_as<std::complex<Real>*>;
	{ lane.buffers()[0][size] } -> std::same_as<std::complex<Real>&>;
};

template <typename Input>
using LaurentCoefficientScalar = std::remove_cv_t<std::ranges::range_value_t<
		decltype(std::declval<Input const&>().coeffs_dense())>>;

template <typename Input>
concept LaurentCoefficientInput =
		complex_number<LaurentCoefficientScalar<Input>> &&
		std::floating_point<real_t<LaurentCoefficientScalar<Input>>> &&
		requires(Input const& input) {
			{ input.size() } -> std::convertible_to<std::size_t>;
			{ input.allocated_range() } -> std::same_as<std::pair<int, int>>;
			{
				input.params()
			} -> std::same_as<polynomial::BasisParams<
					real_t<LaurentCoefficientScalar<Input>>> const&>;
		};

namespace structured_convolution_detail {

using Error = polynomial::PolynomialError;

struct ExponentRange {
	int first;
	int last;
};

[[nodiscard]] constexpr auto checked_int(std::int64_t value)
		-> std::expected<int, Error> {
	if (value < std::numeric_limits<int>::min() ||
	    value > std::numeric_limits<int>::max()) {
		return std::unexpected(Error::ExponentRangeOverflow);
	}
	return static_cast<int>(value);
}

[[nodiscard]] constexpr auto coefficient_count(ExponentRange range)
		-> std::expected<std::size_t, Error> {
	if (range.first > range.last) {
		return std::unexpected(Error::InvalidArgument);
	}
	auto const count = static_cast<std::int64_t>(range.last) - range.first + 1;
	if (count <= 0 || count > std::numeric_limits<int>::max()) {
		return std::unexpected(Error::ExponentRangeOverflow);
	}
	return static_cast<std::size_t>(count);
}

[[nodiscard]] constexpr auto reflected(ExponentRange range)
		-> std::expected<ExponentRange, Error> {
	auto const first = checked_int(-static_cast<std::int64_t>(range.last));
	auto const last = checked_int(-static_cast<std::int64_t>(range.first));
	if (!first || !last) {
		return std::unexpected(Error::ExponentRangeOverflow);
	}
	return ExponentRange{*first, *last};
}

[[nodiscard]] constexpr auto sharp_shift(ExponentRange range) -> std::int64_t {
	auto const first = static_cast<std::int64_t>(range.first);
	auto const last = static_cast<std::int64_t>(range.last);
	return range.first == range.last || range.first >= 0 ? last + 1
	                                                     : last - first + 1;
}

[[nodiscard]] constexpr auto sharp_range(ExponentRange range)
		-> std::expected<ExponentRange, Error> {
	auto const shift = sharp_shift(range);
	auto const first =
			checked_int(-static_cast<std::int64_t>(range.last) + shift);
	auto const last =
			checked_int(-static_cast<std::int64_t>(range.first) + shift);
	if (!first || !last) {
		return std::unexpected(Error::ExponentRangeOverflow);
	}
	return ExponentRange{*first, *last};
}

[[nodiscard]] constexpr auto orient(ExponentRange range,
                                    SpectralOrientation orientation)
		-> std::expected<ExponentRange, Error> {
	switch (orientation) {
		case SpectralOrientation::Identity:
			return range;
		case SpectralOrientation::Conjugate:
			return reflected(range);
		case SpectralOrientation::Sharp:
			return sharp_range(range);
	}
	return std::unexpected(Error::InvalidArgument);
}

[[nodiscard]] constexpr auto product(ExponentRange lhs, ExponentRange rhs)
		-> std::expected<ExponentRange, Error> {
	auto const first =
			checked_int(static_cast<std::int64_t>(lhs.first) + rhs.first);
	auto const last = checked_int(static_cast<std::int64_t>(lhs.last) + rhs.last);
	if (!first || !last) {
		return std::unexpected(Error::ExponentRangeOverflow);
	}
	return ExponentRange{*first, *last};
}

[[nodiscard]] constexpr auto united(ExponentRange lhs, ExponentRange rhs)
		-> ExponentRange {
	return {std::min(lhs.first, rhs.first), std::max(lhs.last, rhs.last)};
}

template <StaticStructuredComposition Descriptor>
[[nodiscard]] auto output_ranges(std::array<ExponentRange, 4> const& inputs)
		-> std::expected<std::array<ExponentRange, 2>, Error> {
	auto result = std::array<ExponentRange, 2>{};
	for (auto output = std::size_t{0}; output < result.size(); ++output) {
		auto products = std::array<ExponentRange, 2>{};
		for (auto term = std::size_t{0}; term < products.size(); ++term) {
			auto const description = Descriptor::terms[output][term];
			if (description.lhs.input >= inputs.size() ||
			    description.rhs.input >= inputs.size() ||
			    (description.sign != -1 && description.sign != 1)) {
				return std::unexpected(Error::InvalidArgument);
			}
			auto const lhs =
					orient(inputs[description.lhs.input], description.lhs.orientation);
			auto const rhs =
					orient(inputs[description.rhs.input], description.rhs.orientation);
			if (!lhs || !rhs) {
				return std::unexpected(Error::ExponentRangeOverflow);
			}
			auto const range = product(*lhs, *rhs);
			if (!range) {
				return std::unexpected(range.error());
			}
			products[term] = *range;
		}
		result[output] = united(products[0], products[1]);
		if (!coefficient_count(result[output])) {
			return std::unexpected(Error::ExponentRangeOverflow);
		}
	}
	return result;
}

[[nodiscard]] constexpr auto resolve_windows(
		std::array<ExponentRange, 2> const& raw,
		FullOutputSupport) -> std::expected<std::array<OutputWindow, 2>, Error> {
	return std::array{OutputWindow{raw[0].first, raw[0].last, 0},
	                  OutputWindow{raw[1].first, raw[1].last, 0}};
}

[[nodiscard]] constexpr auto resolve_windows(
		std::array<ExponentRange, 2> const& raw,
		CroppedOutputSupport support)
		-> std::expected<std::array<OutputWindow, 2>, Error> {
	for (auto index = std::size_t{0}; index < support.outputs.size(); ++index) {
		auto const window = support.outputs[index];
		if (window.first > window.last) {
			return std::unexpected(Error::InvalidArgument);
		}
		auto const selected_count = coefficient_count({window.first, window.last});
		if (!selected_count) {
			return std::unexpected(selected_count.error());
		}
		auto const shifted_first =
				checked_int(static_cast<std::int64_t>(raw[index].first) + window.shift);
		auto const shifted_last =
				checked_int(static_cast<std::int64_t>(raw[index].last) + window.shift);
		if (!shifted_first || !shifted_last) {
			return std::unexpected(Error::ExponentRangeOverflow);
		}
	}
	return support.outputs;
}

template <typename Real>
[[nodiscard]] auto finite(std::complex<Real> value) -> bool {
	using std::isfinite;
	return isfinite(value.real()) && isfinite(value.imag());
}

[[nodiscard]] constexpr auto buffer_index(std::int64_t exponent,
                                          std::size_t fft_length)
		-> std::size_t {
	auto const modulus = static_cast<std::int64_t>(fft_length);
	auto const remainder = exponent % modulus;
	return static_cast<std::size_t>(remainder < 0 ? remainder + modulus
	                                              : remainder);
}

template <typename Real>
[[nodiscard]] auto sharp_phase_at(ExponentRange range,
                                  std::size_t frequency,
                                  std::size_t fft_length)
		-> std::complex<Real> {
	auto const reduced_shift = buffer_index(sharp_shift(range), fft_length);
	// fft_length is at most INT_MAX and production presets use 64-bit size_t,
	// so the reduced product is representable before taking the modulus.
	auto const phase_index = (reduced_shift * frequency) % fft_length;
	auto const angle =
			-(Real{2} * std::numbers::pi_v<Real> * static_cast<Real>(phase_index)) /
			static_cast<Real>(fft_length);
	return {std::cos(angle), std::sin(angle)};
}

template <typename Real>
[[nodiscard]] auto sharp_phase_step(ExponentRange range, std::size_t fft_length)
		-> std::complex<Real> {
	return sharp_phase_at<Real>(range, 1U, fft_length);
}

template <typename Real>
[[nodiscard]] auto oriented_value(
		std::array<std::complex<Real>, 4> const& spectra,
		std::array<std::complex<Real>, 4> const& sharp_phases,
		SpectralOperand operand) -> std::complex<Real> {
	auto const value = spectra[operand.input];
	switch (operand.orientation) {
		case SpectralOrientation::Identity:
			return value;
		case SpectralOrientation::Conjugate:
			return std::conj(value);
		case SpectralOrientation::Sharp:
			return sharp_phases[operand.input] * std::conj(value);
	}
	return {};
}

template <StaticStructuredComposition Descriptor, typename Real>
[[nodiscard]] auto evaluate_output(
		std::size_t output,
		std::array<std::complex<Real>, 4> const& spectra,
		std::array<std::complex<Real>, 4> const& sharp_phases)
		-> std::complex<Real> {
	return std::ranges::fold_left(
			Descriptor::terms[output], std::complex<Real>{},
			[&](std::complex<Real> sum, SpectralProduct term) {
				auto const lhs = oriented_value(spectra, sharp_phases, term.lhs);
				auto const rhs = oriented_value(spectra, sharp_phases, term.rhs);
				return sum + static_cast<Real>(term.sign) * lhs * rhs;
			});
}

template <StaticStructuredComposition Descriptor>
[[nodiscard]] consteval auto uses_sharp(std::size_t input) -> bool {
	for (auto const& output : Descriptor::terms) {
		for (auto const& term : output) {
			if ((term.lhs.input == input &&
			     term.lhs.orientation == SpectralOrientation::Sharp) ||
			    (term.rhs.input == input &&
			     term.rhs.orientation == SpectralOrientation::Sharp)) {
				return true;
			}
		}
	}
	return false;
}

template <LaurentCoefficientInput Input>
[[nodiscard]] auto input_ranges(std::array<Input, 4> const& inputs)
		-> std::expected<std::array<ExponentRange, 4>, Error> {
	auto ranges = std::array<ExponentRange, 4>{};
	for (auto index = std::size_t{0}; index < inputs.size(); ++index) {
		if (inputs[index].size() == 0 ||
		    !std::ranges::all_of(inputs[index].coeffs_dense(),
		                         [](auto value) { return finite(value); })) {
			return std::unexpected(Error::InvalidArgument);
		}
		if (!inputs[0]
		         .params()
		         .template compatible_with<polynomial::Basis::Laurent>(
								 inputs[index].params())) {
			return std::unexpected(Error::IncompatibleBasisParameters);
		}
		auto const [first, last] = inputs[index].allocated_range();
		ranges[index] = {first, last};
	}
	return ranges;
}

template <typename Buffer, LaurentCoefficientInput Input>
	requires std::same_as<std::remove_cv_t<std::ranges::range_value_t<Buffer>>,
                        LaurentCoefficientScalar<Input>>
auto load_time_buffer(Buffer& buffer,
                      Input const& input,
                      std::size_t fft_length) -> void {
	using Scalar = LaurentCoefficientScalar<Input>;
	std::ranges::fill(buffer, Scalar{});
	auto const [first, last] = input.allocated_range();
	(void)last;
	auto exponent = static_cast<std::int64_t>(first);
	std::ranges::for_each(input.coeffs_dense(), [&](Scalar value) {
		buffer[buffer_index(exponent, fft_length)] = value;
		++exponent;
	});
}

template <typename Buffer, typename Real>
	requires std::same_as<std::remove_cv_t<std::ranges::range_value_t<Buffer>>,
                        std::complex<Real>>
[[nodiscard]] auto extract_output(Buffer const& coefficients,
                                  ExponentRange raw_range,
                                  OutputWindow window,
                                  std::size_t fft_length,
                                  polynomial::BasisParams<Real> params)
		-> std::expected<
				polynomial::Polynomial<std::complex<Real>, polynomial::Basis::Laurent>,
				Error> {
	auto const count = coefficient_count({window.first, window.last});
	if (!count) {
		return std::unexpected(count.error());
	}
	try {
		using Laurent =
				polynomial::Polynomial<std::complex<Real>, polynomial::Basis::Laurent>;
		auto values = typename Laurent::Vec{static_cast<Eigen::Index>(*count)};
		for (auto index = std::size_t{0}; index < *count; ++index) {
			auto const exponent = static_cast<std::int64_t>(window.first) +
			                      static_cast<std::int64_t>(index);
			auto const source = exponent - static_cast<std::int64_t>(window.shift);
			auto const inside = source >= raw_range.first && source <= raw_range.last;
			values[static_cast<Eigen::Index>(index)] =
					inside ? coefficients[buffer_index(source, fft_length)]
								 : std::complex<Real>{};
		}
		if (!std::ranges::all_of(values,
		                         [](auto value) { return finite(value); })) {
			return std::unexpected(Error::InvalidArgument);
		}
		return Laurent::create(std::move(values), window.first, params);
	} catch (std::bad_alloc const&) {
		return std::unexpected(Error::AllocationFailure);
	} catch (std::length_error const&) {
		return std::unexpected(Error::ResourceOverflow);
	}
}

}  // namespace structured_convolution_detail

/**
 * Evaluate one statically described two-output SU(2) composition.
 *
 * The four input spectra are formed in-place in the lane buffers. A single
 * pointwise pass then replaces two spectra with the two outputs before two
 * in-place inverse transforms. Thus every successful call performs exactly
 * four forward and two inverse stock Eigen transforms without allocating FFT
 * scratch inside this kernel.
 */
template <StaticStructuredComposition Descriptor,
          LaurentCoefficientInput Input,
          typename Lane,
          typename Support,
          StructuredTransformObserver Observer>
	requires StructuredConvolutionLane<Lane,
                                     real_t<LaurentCoefficientScalar<Input>>> &&
           (std::same_as<std::remove_cvref_t<Support>, FullOutputSupport> ||
            std::same_as<std::remove_cvref_t<Support>, CroppedOutputSupport>)
[[nodiscard]] auto structured_convolution(Lane& lane,
                                          std::array<Input, 4> const& inputs,
                                          Support support,
                                          Observer& observer)
		-> std::expected<
				StructuredConvolutionResult<LaurentCoefficientScalar<Input>>,
				polynomial::PolynomialError> {
	namespace impl = structured_convolution_detail;
	using Complex = LaurentCoefficientScalar<Input>;
	using Real = real_t<Complex>;
	using Error = polynomial::PolynomialError;

	try {
		auto const input_ranges = impl::input_ranges(inputs);
		if (!input_ranges) {
			return std::unexpected(input_ranges.error());
		}
		auto const raw_ranges = impl::output_ranges<Descriptor>(*input_ranges);
		if (!raw_ranges) {
			return std::unexpected(raw_ranges.error());
		}
		auto const windows = impl::resolve_windows(*raw_ranges, support);
		if (!windows) {
			return std::unexpected(windows.error());
		}

		auto const first_count = impl::coefficient_count((*raw_ranges)[0]);
		auto const second_count = impl::coefficient_count((*raw_ranges)[1]);
		if (!first_count || !second_count) {
			return std::unexpected(Error::ExponentRangeOverflow);
		}
		auto const fft_length =
				checked_fft_length(std::max(*first_count, *second_count));
		if (!fft_length) {
			return std::unexpected(fft_length.error() == PlanFailure::InvalidSize
			                           ? Error::InvalidArgument
			                           : Error::ResourceOverflow);
		}
		auto const transform_size = static_cast<std::size_t>(*fft_length);
		auto resized = lane.resize_buffers(transform_size);
		if (!resized) {
			return std::unexpected(resized.error());
		}
		auto& buffers = lane.buffers();
		if (!std::ranges::all_of(buffers, [transform_size](auto const& buffer) {
					return buffer.size() == transform_size;
				})) {
			return std::unexpected(Error::InvalidArgument);
		}

		auto& fft = lane.fft();
		fft.ClearFlag(Eigen::FFT<Real>::HalfSpectrum);
		fft.SetFlag(Eigen::FFT<Real>::Unscaled);
		auto const signed_length = static_cast<Eigen::Index>(*fft_length);
		for (auto index = std::size_t{0}; index < buffers.size(); ++index) {
			impl::load_time_buffer(buffers[index], inputs[index], transform_size);
			fft.fwd(buffers[index].data(), buffers[index].data(), signed_length);
			observer.on_forward_transform();
		}

		auto sharp_phases =
				std::array<Complex, 4>{Complex{1}, Complex{1}, Complex{1}, Complex{1}};
		auto sharp_steps =
				std::array<Complex, 4>{Complex{1}, Complex{1}, Complex{1}, Complex{1}};
		[&]<std::size_t... Indices>(std::index_sequence<Indices...>) {
			((sharp_steps[Indices] =
			      impl::uses_sharp<Descriptor>(Indices)
			          ? impl::sharp_phase_step<Real>((*input_ranges)[Indices],
			                                         transform_size)
			          : Complex{1}),
			 ...);
		}(std::make_index_sequence<4>{});
		for (auto frequency = std::size_t{0}; frequency < transform_size;
		     ++frequency) {
			auto const spectra =
					std::array<Complex, 4>{buffers[0][frequency], buffers[1][frequency],
			                           buffers[2][frequency], buffers[3][frequency]};
			auto const first =
					impl::evaluate_output<Descriptor>(0U, spectra, sharp_phases);
			auto const second =
					impl::evaluate_output<Descriptor>(1U, spectra, sharp_phases);
			buffers[0][frequency] = first;
			buffers[1][frequency] = second;
			auto const next_frequency = frequency + 1U;
			if (next_frequency % 64U == 0U && next_frequency < transform_size) {
				[&]<std::size_t... Indices>(std::index_sequence<Indices...>) {
					((sharp_phases[Indices] =
					      impl::uses_sharp<Descriptor>(Indices)
					          ? impl::sharp_phase_at<Real>((*input_ranges)[Indices],
					                                       next_frequency, transform_size)
					          : Complex{1}),
					 ...);
				}(std::make_index_sequence<4>{});
			} else {
				std::ranges::transform(sharp_phases, sharp_steps, sharp_phases.begin(),
				                       std::multiplies<>{});
			}
		}

		for (auto output = std::size_t{0}; output < 2U; ++output) {
			fft.inv(buffers[output].data(), buffers[output].data(), signed_length);
			observer.on_inverse_transform();
		}
		auto const inverse_length = Real{1} / static_cast<Real>(transform_size);
		std::ranges::for_each(
				buffers | std::views::take(2), [inverse_length](auto& buffer) {
					std::ranges::transform(buffer, buffer.begin(),
			                           [inverse_length](Complex value) {
																	 return inverse_length * value;
																 });
				});

		auto first =
				impl::extract_output(buffers[0], (*raw_ranges)[0], (*windows)[0],
		                         transform_size, inputs[0].params());
		if (!first) {
			return std::unexpected(first.error());
		}
		auto second =
				impl::extract_output(buffers[1], (*raw_ranges)[1], (*windows)[1],
		                         transform_size, inputs[0].params());
		if (!second) {
			return std::unexpected(second.error());
		}
		return StructuredConvolutionResult<Complex>{
				.outputs = {std::move(*first), std::move(*second)},
				.evidence = {.fft_length = transform_size,
		                 .transforms = {.forward = 4U, .inverse = 2U}}};
	} catch (std::bad_alloc const&) {
		return std::unexpected(Error::AllocationFailure);
	} catch (std::length_error const&) {
		return std::unexpected(Error::ResourceOverflow);
	}
}

template <StaticStructuredComposition Descriptor,
          LaurentCoefficientInput Input,
          typename Lane,
          typename Support>
	requires StructuredConvolutionLane<Lane,
                                     real_t<LaurentCoefficientScalar<Input>>> &&
           (std::same_as<std::remove_cvref_t<Support>, FullOutputSupport> ||
            std::same_as<std::remove_cvref_t<Support>, CroppedOutputSupport>)
[[nodiscard]] auto structured_convolution(Lane& lane,
                                          std::array<Input, 4> const& inputs,
                                          Support support)
		-> std::expected<
				StructuredConvolutionResult<LaurentCoefficientScalar<Input>>,
				polynomial::PolynomialError> {
	auto observer = NullStructuredTransformObserver{};
	return structured_convolution<Descriptor>(lane, inputs, support, observer);
}

}  // namespace qsp_tools::nlft::details
