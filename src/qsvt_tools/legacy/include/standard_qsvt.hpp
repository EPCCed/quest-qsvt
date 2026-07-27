//
// Created by Erich Essmann on 31/03/2025.
//
#pragma once

#include <circuit/ir_family.hpp>

#include "config/eigen.hpp"
#include "qsp_phase_convention.hpp"
#include "qsvt.hpp"

#include <quest.h>
#include <concepts>
#include <Eigen/Eigen>
#include <functional>
#include <optional>
#include <string_view>
#include <utility>

namespace qsvt_tools {

enum class QSVTApplyStatus : std::uint8_t {
	Success,
	CircuitBuildFailed,
	UnsupportedPostselection
};

[[nodiscard]] constexpr auto qsvt_apply_status_label(QSVTApplyStatus status)
		-> std::string_view {
	switch (status) {
		case QSVTApplyStatus::Success:
			return "success";
		case QSVTApplyStatus::CircuitBuildFailed:
			return "circuit-build-failed";
		case QSVTApplyStatus::UnsupportedPostselection:
			return "unsupported-postselection";
	}
	return "unknown";
}

template <typename T>
concept PublicPyQSPWxPhases =
		std::same_as<std::remove_cvref_t<T>,
                 qsp_tools::solvers::WxSymmetricPhases<double>> ||
		std::same_as<std::remove_cvref_t<T>,
                 qsp_tools::solvers::WxLaurentPhases<double>>;

namespace detail {

QSVTApplyStatus apply_qsvt_canonical_checked(
		Qureg& qureg,
		Eigen::MatrixXcd const& matrix,
		qsp_tools::solvers::CanonicalWxImagU00Phases<double> const& phases,
		GQSVTPostselection postselection,
		std::function<
				std::optional<block_encoding::BlockEncoding<Eigen::MatrixXcd>>(
						Eigen::MatrixXcd const&)> block_encoding_factory);

QSVTApplyStatus apply_qsvt_canonical_checked(
		Qureg& qureg,
		encoding::ProjectedUnitaryEncodingCircuit const& encoding,
		qsp_tools::solvers::CanonicalWxImagU00Phases<double> const& phases,
		GQSVTPostselection postselection);

[[nodiscard]] auto create_qsvt_canonical_circuit(
		Eigen::MatrixXcd const& matrix,
		qsp_tools::solvers::CanonicalWxImagU00Phases<double> const& phases,
		double hermiticity_tolerance,
		std::function<
				std::optional<block_encoding::BlockEncoding<Eigen::MatrixXcd>>(
						Eigen::MatrixXcd const&)> block_encoding_factory)
		-> circuit::CircuitBuildResult;

[[nodiscard]] auto create_qsvt_canonical_circuit(
		encoding::ProjectedUnitaryEncodingCircuit const& encoding,
		qsp_tools::solvers::CanonicalWxImagU00Phases<double> const& phases)
		-> circuit::CircuitBuildResult;

}  // namespace detail

/** Apply standard QSVT using an explicitly tagged py-qsp Wx convention. */
template <PublicPyQSPWxPhases Phases>
auto apply_qsvt_checked(
		Qureg& qureg,
		Eigen::MatrixXcd const& matrix,
		Phases const& phases,
		GQSVTPostselection postselection = GQSVTPostselection::None,
		std::function<
				std::optional<block_encoding::BlockEncoding<Eigen::MatrixXcd>>(
						Eigen::MatrixXcd const&)> block_encoding_factory = {})
		-> QSVTApplyStatus {
	return detail::apply_qsvt_canonical_checked(
			qureg, matrix, qsp_tools::solvers::lower_to_canonical(phases),
			postselection, std::move(block_encoding_factory));
}

template <PublicPyQSPWxPhases Phases>
auto apply_qsvt_checked(
		Qureg& qureg,
		encoding::ProjectedUnitaryEncodingCircuit const& encoding,
		Phases const& phases,
		GQSVTPostselection postselection = GQSVTPostselection::None)
		-> QSVTApplyStatus {
	return detail::apply_qsvt_canonical_checked(
			qureg, encoding, qsp_tools::solvers::lower_to_canonical(phases),
			postselection);
}

template <PublicPyQSPWxPhases Phases>
bool apply_qsvt(
		Qureg& qureg,
		Eigen::MatrixXcd const& matrix,
		Phases const& phases,
		GQSVTPostselection postselection = GQSVTPostselection::None,
		std::function<
				std::optional<block_encoding::BlockEncoding<Eigen::MatrixXcd>>(
						Eigen::MatrixXcd const&)> block_encoding_factory = {}) {
	return apply_qsvt_checked(qureg, matrix, phases, postselection,
	                          std::move(block_encoding_factory)) ==
	       QSVTApplyStatus::Success;
}

template <PublicPyQSPWxPhases Phases>
bool apply_qsvt(Qureg& qureg,
                encoding::ProjectedUnitaryEncodingCircuit const& encoding,
                Phases const& phases,
                GQSVTPostselection postselection = GQSVTPostselection::None) {
	return apply_qsvt_checked(qureg, encoding, phases, postselection) ==
	       QSVTApplyStatus::Success;
}

template <PublicPyQSPWxPhases Phases>
[[nodiscard]] auto create_qsvt_circuit(
		Eigen::MatrixXcd const& matrix,
		Phases const& phases,
		double hermiticity_tolerance = 1e-12,
		std::function<
				std::optional<block_encoding::BlockEncoding<Eigen::MatrixXcd>>(
						Eigen::MatrixXcd const&)> block_encoding_factory = {})
		-> circuit::CircuitBuildResult {
	return detail::create_qsvt_canonical_circuit(
			matrix, qsp_tools::solvers::lower_to_canonical(phases),
			hermiticity_tolerance, std::move(block_encoding_factory));
}

template <PublicPyQSPWxPhases Phases>
[[nodiscard]] auto create_qsvt_circuit(
		encoding::ProjectedUnitaryEncodingCircuit const& encoding,
		Phases const& phases) -> circuit::CircuitBuildResult {
	return detail::create_qsvt_canonical_circuit(
			encoding, qsp_tools::solvers::lower_to_canonical(phases));
}

}  // namespace qsvt_tools
