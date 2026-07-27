#pragma once

#include "native_api.hpp"

#include <quest.h>

#include <concepts>
#include <cstdint>
#include <expected>
#include <functional>
#include <memory>
#include <span>
#include <variant>

namespace qsvt_tools::backend::quest::detail {

struct UnitaryCertificateAccess;

enum class NativePrimitive : std::uint8_t {
	pauli_x,
	pauli_y,
	pauli_z,
	phase_s,
	swap,
	phase_gadget,
	pauli_string,
	pauli_gadget,
};

struct NativePrimitiveCall final {
	NativePrimitive primitive{};
	std::span<int> targets;
	std::span<int> controls;
	std::span<int> states;
	double angle{};
	PauliStr pauli{};
};

struct NativeCompMatr1Call final {
	std::span<int> targets;
	std::span<int> controls;
	std::span<int> states;
	CompMatr1 matrix{};
};

struct NativeCompMatr2Call final {
	std::span<int> targets;
	std::span<int> controls;
	std::span<int> states;
	CompMatr2 matrix{};
};

struct NativeDiagMatr1Call final {
	int target{};
	std::span<int> controls;
	std::span<int> states;
	DiagMatr1 matrix{};
};

struct NativeDiagMatrCall final {
	std::span<int> targets;
	std::span<int> controls;
	std::span<int> states;
	std::reference_wrapper<DiagMatr const> matrix;
};

using NativeCall = std::variant<NativePrimitiveCall,
                                NativeCompMatr1Call,
                                NativeCompMatr2Call,
                                NativeDiagMatr1Call,
                                NativeDiagMatrCall>;

class QuestExecutionApi final {
 public:
	QuestExecutionApi() = default;
	QuestExecutionApi(QuestExecutionApi const&) = delete;
	auto operator=(QuestExecutionApi const&) -> QuestExecutionApi& = delete;
	QuestExecutionApi(QuestExecutionApi&&) = delete;
	auto operator=(QuestExecutionApi&&) -> QuestExecutionApi& = delete;

	[[nodiscard]] auto apply(Qureg, NativeCall const&)
			-> std::expected<void, NativeError>;

 private:
	[[nodiscard]] auto apply_dense(Qureg,
	                               std::span<int>,
	                               std::span<int>,
	                               std::span<int>,
	                               CompMatr const&)
			-> std::expected<void, NativeError>;

	friend class NativeExecutionRef;
};

template <class Api>
concept NativeExecutionApi =
		requires(Api& api, Qureg qureg, NativeCall const& call) {
			{
				api.apply(qureg, call)
			} -> std::same_as<std::expected<void, NativeError>>;
		};

class NativeExecutionRef final {
 private:
	template <class Api>
	static constexpr bool compatible_api =
			NativeExecutionApi<Api> && requires(Api& api,
	                                        Qureg qureg,
	                                        std::span<int> targets,
	                                        std::span<int> controls,
	                                        std::span<int> states,
	                                        CompMatr const& matrix) {
				{
					api.apply_dense(qureg, targets, controls, states, matrix)
				} -> std::same_as<std::expected<void, NativeError>>;
			};

 public:
	template <class Api>
		requires compatible_api<Api>
	explicit NativeExecutionRef(Api& api) noexcept
			: context_{std::addressof(api)},
				apply_{+[](void* context, Qureg qureg, NativeCall const& call) {
					return static_cast<Api*>(context)->apply(qureg, call);
				}},
				apply_dense_{+[](void* context,
	                       Qureg qureg,
	                       std::span<int> targets,
	                       std::span<int> controls,
	                       std::span<int> states,
	                       CompMatr const& matrix) {
					return static_cast<Api*>(context)->apply_dense(
							qureg, targets, controls, states, matrix);
				}} {}

	[[nodiscard]] auto apply(Qureg qureg, NativeCall const& call) const
			-> std::expected<void, NativeError> {
		return apply_(context_, qureg, call);
	}

 private:
	[[nodiscard]] auto apply_dense(Qureg qureg,
	                               std::span<int> targets,
	                               std::span<int> controls,
	                               std::span<int> states,
	                               CompMatr const& matrix) const
			-> std::expected<void, NativeError> {
		return apply_dense_(context_, qureg, targets, controls, states, matrix);
	}

	void* context_{};
	auto (*apply_)(void*, Qureg, NativeCall const&)
			-> std::expected<void, NativeError>{};
	auto (*apply_dense_)(void*,
	                     Qureg,
	                     std::span<int>,
	                     std::span<int>,
	                     std::span<int>,
	                     CompMatr const&) -> std::expected<void, NativeError>{};

	friend struct UnitaryCertificateAccess;
};

static_assert(NativeExecutionApi<QuestExecutionApi>);

}  // namespace qsvt_tools::backend::quest::detail
