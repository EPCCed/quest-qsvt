#pragma once

#include <circuit/ir_family.hpp>

#include "config/eigen.hpp"

#include <complex>
#include <cstddef>
#include <Eigen/Eigen>
#include <memory>
#include <variant>
#include <vector>

namespace qsvt_tools::circuit {

/** Identity-bearing immutable host matrix stored by circuit leaves. */
struct MatrixPayload {
	Eigen::MatrixXcd value;

	[[nodiscard]] auto bytes() const noexcept -> std::size_t {
		return static_cast<std::size_t>(value.size()) *
		       sizeof(std::complex<double>);
	}
};

using MatrixPayloadHandle = std::shared_ptr<MatrixPayload const>;

/** Coordinate subspace represented without a dense matrix. */
struct CoordinateProjector {
	std::size_t dimension = 0;
	std::vector<std::size_t> basis_indices{};
};

/** Projector represented by a shared isometry V, with P = VV^dagger. */
struct IsometryProjector {
	MatrixPayloadHandle isometry{};
};

/** Fallback projector represented directly by a shared dense matrix. */
struct DenseProjector {
	MatrixPayloadHandle projector{};
};

using ProjectorDescriptorValue =
		std::variant<CoordinateProjector, IsometryProjector, DenseProjector>;

struct ProjectorDescriptor {
	ProjectorDescriptorValue value;
};

using ProjectorDescriptorHandle = std::shared_ptr<ProjectorDescriptor const>;

}  // namespace qsvt_tools::circuit
