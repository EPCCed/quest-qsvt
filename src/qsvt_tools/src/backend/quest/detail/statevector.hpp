#pragma once

#include "native_api.hpp"

#include <cstdint>
#include <expected>
#include <utility>

namespace qsvt_tools::backend::quest::detail {

/** Move-only statevector owner using the injectable source-private native API.
 */
template <NativeStatevectorApi Api>
class UniqueStatevector final {
 public:
	[[nodiscard]] static auto create(Api& api, std::uint32_t qubits)
			-> std::expected<UniqueStatevector, NativeError> {
		auto created = api.create_statevector(qubits);
		if (!created) {
			return std::unexpected(created.error());
		}
		return UniqueStatevector{api, *created};
	}

	~UniqueStatevector() { reset(); }

	UniqueStatevector(UniqueStatevector&& other) noexcept
			: api_{std::exchange(other.api_, nullptr)}, value_{other.value_} {}

	auto operator=(UniqueStatevector&& other) noexcept -> UniqueStatevector& {
		if (this != &other) {
			reset();
			api_ = std::exchange(other.api_, nullptr);
			value_ = other.value_;
		}
		return *this;
	}

	UniqueStatevector(UniqueStatevector const&) = delete;
	auto operator=(UniqueStatevector const&) -> UniqueStatevector& = delete;

	[[nodiscard]] auto get() noexcept -> Qureg& { return value_; }
	[[nodiscard]] auto get() const noexcept -> Qureg const& { return value_; }
	[[nodiscard]] auto valid() const noexcept -> bool { return api_ != nullptr; }

 private:
	UniqueStatevector(Api& api, Qureg value) noexcept
			: api_{&api}, value_{value} {}

	void reset() noexcept {
		if (api_ != nullptr) {
			api_->destroy_statevector(value_);
			api_ = nullptr;
		}
	}

	Api* api_{};
	Qureg value_{};
};

}  // namespace qsvt_tools::backend::quest::detail
