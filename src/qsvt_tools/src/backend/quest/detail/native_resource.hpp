#pragma once

#include "native_api.hpp"

#include <cassert>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <utility>

namespace qsvt_tools::backend::quest::detail {

// Binding preconditions: the Api object remains at a stable address and
// outlives every bound owner; the native environment stays continuously active
// from successful creation through destruction; callers externally synchronize
// native operations, owner movement, environment finalization, validation, and
// error-handler changes; and every engaged handle remains valid and
// uncorrupted.
template <NativeCompMatrApi Api>
class UniqueNativeCompMatr final {
 public:
	[[nodiscard]] static auto create(Api& api, std::uint32_t qubits)
			-> std::expected<UniqueNativeCompMatr, NativeError> {
		if (!api.environment_active()) {
			return std::unexpected(NativeError{
					.code = NativeErrorCode::environment_inactive,
					.operation = NativeOperation::create,
					.resource = NativeResourceKind::dense,
					.attempt_ordinal = std::nullopt,
			});
		}
		auto matrix = api.create_comp_matrix(qubits);
		if (!matrix) {
			return std::unexpected(matrix.error());
		}
		auto const* flag_identity = api.comp_unitary_flag_identity(*matrix);
		return UniqueNativeCompMatr{api, std::move(*matrix), flag_identity};
	}

	~UniqueNativeCompMatr() noexcept { reset(); }

	UniqueNativeCompMatr(UniqueNativeCompMatr&& other) noexcept
			: api_{std::exchange(other.api_, nullptr)},
				matrix_{std::move(other.matrix_)},
				flag_identity_{std::exchange(other.flag_identity_, nullptr)} {
		other.matrix_.reset();
	}

	auto operator=(UniqueNativeCompMatr&& other) noexcept
			-> UniqueNativeCompMatr& {
		if (this == std::addressof(other)) {
			return *this;
		}
		reset();
		api_ = std::exchange(other.api_, nullptr);
		matrix_ = std::move(other.matrix_);
		flag_identity_ = std::exchange(other.flag_identity_, nullptr);
		other.matrix_.reset();
		return *this;
	}

	UniqueNativeCompMatr(UniqueNativeCompMatr const&) = delete;
	auto operator=(UniqueNativeCompMatr const&) -> UniqueNativeCompMatr& = delete;

	[[nodiscard]] auto get() noexcept -> typename Api::CompMatrix& {
		assert(matrix_.has_value());
		return *matrix_;
	}
	[[nodiscard]] auto get() const noexcept -> typename Api::CompMatrix const& {
		assert(matrix_.has_value());
		return *matrix_;
	}
	[[nodiscard]] auto unitary_flag_identity() const noexcept -> void const* {
		return flag_identity_;
	}

 private:
	explicit UniqueNativeCompMatr(Api& api,
	                              typename Api::CompMatrix&& matrix,
	                              void const* flag_identity) noexcept
			: api_{std::addressof(api)},
				matrix_{std::in_place, std::move(matrix)},
				flag_identity_{flag_identity} {}

	void reset() noexcept {
		if (matrix_) {
			assert(api_ != nullptr);
			api_->destroy_comp(*matrix_);
			matrix_.reset();
		}
		api_ = nullptr;
		flag_identity_ = nullptr;
	}

	Api* api_{};
	std::optional<typename Api::CompMatrix> matrix_{};
	void const* flag_identity_{};
};

template <NativeDiagMatrApi Api>
class UniqueNativeDiagMatr final {
 public:
	[[nodiscard]] static auto create(Api& api, std::uint32_t qubits)
			-> std::expected<UniqueNativeDiagMatr, NativeError> {
		if (!api.environment_active()) {
			return std::unexpected(NativeError{
					.code = NativeErrorCode::environment_inactive,
					.operation = NativeOperation::create,
					.resource = NativeResourceKind::diagonal,
					.attempt_ordinal = std::nullopt,
			});
		}
		auto matrix = api.create_diag_matrix(qubits);
		if (!matrix) {
			return std::unexpected(matrix.error());
		}
		return UniqueNativeDiagMatr{api, std::move(*matrix)};
	}

	~UniqueNativeDiagMatr() noexcept { reset(); }

	UniqueNativeDiagMatr(UniqueNativeDiagMatr&& other) noexcept
			: api_{std::exchange(other.api_, nullptr)},
				matrix_{std::move(other.matrix_)} {
		other.matrix_.reset();
	}

	auto operator=(UniqueNativeDiagMatr&& other) noexcept
			-> UniqueNativeDiagMatr& {
		if (this == std::addressof(other)) {
			return *this;
		}
		reset();
		api_ = std::exchange(other.api_, nullptr);
		matrix_ = std::move(other.matrix_);
		other.matrix_.reset();
		return *this;
	}

	UniqueNativeDiagMatr(UniqueNativeDiagMatr const&) = delete;
	auto operator=(UniqueNativeDiagMatr const&) -> UniqueNativeDiagMatr& = delete;

	[[nodiscard]] auto get() noexcept -> typename Api::DiagMatrix& {
		assert(matrix_.has_value());
		return *matrix_;
	}
	[[nodiscard]] auto get() const noexcept -> typename Api::DiagMatrix const& {
		assert(matrix_.has_value());
		return *matrix_;
	}

 private:
	explicit UniqueNativeDiagMatr(Api& api,
	                              typename Api::DiagMatrix&& matrix) noexcept
			: api_{std::addressof(api)}, matrix_{std::in_place, std::move(matrix)} {}

	void reset() noexcept {
		if (matrix_) {
			assert(api_ != nullptr);
			api_->destroy_diag(*matrix_);
			matrix_.reset();
		}
		api_ = nullptr;
	}

	Api* api_{};
	std::optional<typename Api::DiagMatrix> matrix_{};
};

}  // namespace qsvt_tools::backend::quest::detail
