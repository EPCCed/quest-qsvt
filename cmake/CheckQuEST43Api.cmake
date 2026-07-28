include_guard(GLOBAL)

function(
	_quest_qsvt_check_quest43_group
	quest_target
	group
	source
)
	string(MAKE_C_IDENTIFIER "${group}" group_identifier)
	set(CMAKE_TRY_COMPILE_TARGET_TYPE EXECUTABLE)
	try_compile(
		probe_succeeded SOURCE_FROM_CONTENT
		"quest_qsvt_quest43_${group_identifier}_probe.cpp" "${source}"
		CMAKE_FLAGS "-DCMAKE_CXX_STANDARD=23" "-DCMAKE_CXX_STANDARD_REQUIRED=ON" "-DCMAKE_CXX_EXTENSIONS=OFF"
		LINK_LIBRARIES "${quest_target}"
		OUTPUT_VARIABLE probe_output NO_CACHE
	)
	if(NOT probe_succeeded)
		message(
			FATAL_ERROR
				"QuEST 4.3 API ${group} probe failed to compile and link against "
				"${quest_target}. The package version is not the compatibility "
				"authority; use the pinned API-complete development package.\n${probe_output}"
		)
	endif()
endfunction()

function(quest_qsvt_check_quest43_api quest_target)
	if(NOT TARGET "${quest_target}")
		message(FATAL_ERROR "QuEST 4.3 API compatibility check requires an existing target: ${quest_target}")
	endif()

	_quest_qsvt_check_quest43_group(
		"${quest_target}"
		"precision ABI"
		[=[
#include <quest.h>

#include <concepts>
#include <complex>
#include <utility>

static_assert(std::same_as<qreal, double>);
static_assert(std::same_as<qcomp, std::complex<double>>);
static_assert(std::same_as<qindex, long long>);
static_assert(std::same_as<decltype(std::declval<Qureg>().numQubits), int>);
static_assert(
		std::same_as<decltype(std::declval<Qureg>().isDensityMatrix), int>);
static_assert(std::same_as<decltype(std::declval<Qureg>().numAmps), qindex>);
static_assert(
		std::same_as<decltype(std::declval<Qureg>().isDistributed), int>);
static_assert(
		std::same_as<decltype(std::declval<Qureg>().numAmpsPerNode), qindex>);

int main() {
	return 0;
}
]=]
	)

	_quest_qsvt_check_quest43_group(
		"${quest_target}"
		"environment and register lifecycle"
		[=[
#include <quest.h>

#include <cstdlib>

template <class Pointer>
void require_symbol(Pointer pointer) {
	Pointer volatile retained = pointer;
	if (retained == nullptr) {
		std::abort();
	}
}

int main() {
	require_symbol(static_cast<void (*)()>(&initQuESTEnv));
	require_symbol(static_cast<void (*)()>(&finalizeQuESTEnv));
	require_symbol(static_cast<void (*)()>(&syncQuESTEnv));
	require_symbol(static_cast<int (*)()>(&isQuESTEnvInit));
	require_symbol(static_cast<QuESTEnv (*)()>(&getQuESTEnv));
	require_symbol(static_cast<qreal (*)()>(&getQuESTValidationEpsilon));
	require_symbol(static_cast<void (*)(qreal)>(&setQuESTValidationEpsilon));
	require_symbol(static_cast<Qureg (*)(int)>(&createQureg));
	require_symbol(static_cast<Qureg (*)(int)>(&createDensityQureg));
	require_symbol(static_cast<Qureg (*)(Qureg)>(&createCloneQureg));
	require_symbol(static_cast<void (*)(Qureg)>(&destroyQureg));
	require_symbol(static_cast<void (*)(Qureg)>(&syncQuregToGpu));
	require_symbol(static_cast<void (*)(Qureg)>(&syncQuregFromGpu));
	return 0;
}
]=]
	)

	_quest_qsvt_check_quest43_group(
		"${quest_target}"
		"matrix lifecycle"
		[=[
#include <quest.h>

#include <cstdlib>
#include <concepts>
#include <utility>

static_assert(std::same_as<decltype(std::declval<CompMatr>().numQubits), int>);
static_assert(std::same_as<decltype(std::declval<CompMatr>().numRows), qindex>);
static_assert(std::same_as<
		decltype(std::declval<CompMatr>().isApproxUnitary), int*>);
static_assert(std::same_as<decltype(std::declval<CompMatr>().cpuElems), qcomp**>);
static_assert(
		std::same_as<decltype(std::declval<CompMatr>().cpuElemsFlat), qcomp*>);
static_assert(std::same_as<decltype(std::declval<DiagMatr>().numQubits), int>);
static_assert(std::same_as<decltype(std::declval<DiagMatr>().numElems), qindex>);
static_assert(std::same_as<decltype(std::declval<DiagMatr>().cpuElems), qcomp*>);

template <class Pointer>
void require_symbol(Pointer pointer) {
	Pointer volatile retained = pointer;
	if (retained == nullptr) {
		std::abort();
	}
}

int main() {
	require_symbol(static_cast<CompMatr (*)(int)>(&createCompMatr));
	require_symbol(static_cast<void (*)(CompMatr)>(&syncCompMatr));
	require_symbol(static_cast<void (*)(CompMatr)>(&destroyCompMatr));
	require_symbol(static_cast<DiagMatr (*)(int)>(&createDiagMatr));
	require_symbol(static_cast<void (*)(DiagMatr)>(&syncDiagMatr));
	require_symbol(static_cast<void (*)(DiagMatr)>(&destroyDiagMatr));
	return 0;
}
]=]
	)

	_quest_qsvt_check_quest43_group(
		"${quest_target}"
		"fixed matrix applications"
		[=[
#include <quest.h>

#include <concepts>
#include <cstdlib>
#include <utility>

static_assert(std::same_as<decltype(std::declval<CompMatr1>().numQubits), int>);
static_assert(std::same_as<decltype(std::declval<CompMatr1>().numRows), qindex>);
static_assert(
		std::same_as<decltype(std::declval<CompMatr1>().elems), qcomp[2][2]>);
static_assert(std::same_as<decltype(std::declval<CompMatr2>().numQubits), int>);
static_assert(std::same_as<decltype(std::declval<CompMatr2>().numRows), qindex>);
static_assert(
		std::same_as<decltype(std::declval<CompMatr2>().elems), qcomp[4][4]>);
static_assert(std::same_as<decltype(std::declval<DiagMatr1>().numQubits), int>);
static_assert(std::same_as<decltype(std::declval<DiagMatr1>().numElems), qindex>);
static_assert(std::same_as<decltype(std::declval<DiagMatr1>().elems), qcomp[2]>);
static_assert(std::same_as<decltype(std::declval<DiagMatr2>().numQubits), int>);
static_assert(std::same_as<decltype(std::declval<DiagMatr2>().numElems), qindex>);
static_assert(std::same_as<decltype(std::declval<DiagMatr2>().elems), qcomp[4]>);

template <class Pointer>
void require_symbol(Pointer pointer) {
	Pointer volatile retained = pointer;
	if (retained == nullptr) {
		std::abort();
	}
}

int main() {
	using Dense1 = void(Qureg, int, CompMatr1);
	using Dense2 = void(Qureg, int, int, CompMatr2);
	using Diagonal1 = void(Qureg, int, DiagMatr1);
	using Diagonal2 = void(Qureg, int, int, DiagMatr2);
	using ControlledDense1 = void(Qureg, int*, int*, int, int, CompMatr1);
	using ControlledDense2 =
			void(Qureg, int*, int*, int, int, int, CompMatr2);
	using ControlledDiagonal1 = void(Qureg, int*, int*, int, int, DiagMatr1);
	using ControlledDiagonal2 =
			void(Qureg, int*, int*, int, int, int, DiagMatr2);

	require_symbol(static_cast<Dense1*>(&applyCompMatr1));
	require_symbol(static_cast<Dense2*>(&applyCompMatr2));
	require_symbol(static_cast<Diagonal1*>(&applyDiagMatr1));
	require_symbol(static_cast<Diagonal2*>(&applyDiagMatr2));
	require_symbol(static_cast<ControlledDense1*>(
			&applyMultiStateControlledCompMatr1));
	require_symbol(static_cast<ControlledDense2*>(
			&applyMultiStateControlledCompMatr2));
	require_symbol(static_cast<ControlledDiagonal1*>(
			&applyMultiStateControlledDiagMatr1));
	require_symbol(static_cast<ControlledDiagonal2*>(
			&applyMultiStateControlledDiagMatr2));
	return 0;
}
]=]
	)

	_quest_qsvt_check_quest43_group(
		"${quest_target}"
		"dynamic matrix applications"
		[=[
#include <quest.h>

#include <cstdlib>

template <class Pointer>
void require_symbol(Pointer pointer) {
	Pointer volatile retained = pointer;
	if (retained == nullptr) {
		std::abort();
	}
}

int main() {
	using Dense = void(Qureg, int*, int, CompMatr);
	using Diagonal = void(Qureg, int*, int, DiagMatr);
	using ControlledDense =
			void(Qureg, int*, int*, int, int*, int, CompMatr);
	using ControlledDiagonal =
			void(Qureg, int*, int*, int, int*, int, DiagMatr);

	require_symbol(static_cast<Dense*>(&applyCompMatr));
	require_symbol(static_cast<Diagonal*>(&applyDiagMatr));
	require_symbol(static_cast<ControlledDense*>(
			&applyMultiStateControlledCompMatr));
	require_symbol(static_cast<ControlledDiagonal*>(
			&applyMultiStateControlledDiagMatr));
	return 0;
}
]=]
	)

	_quest_qsvt_check_quest43_group(
		"${quest_target}"
		"transform projection and conditioning"
		[=[
#include <quest.h>

#include <cstdlib>

template <class Pointer>
void require_symbol(Pointer pointer) {
	Pointer volatile retained = pointer;
	if (retained == nullptr) {
		std::abort();
	}
}

int main() {
	using LeftDense = void(Qureg, int*, int, CompMatr);
	using LeftDiagonal = void(Qureg, int*, int, DiagMatr);
	using BasisProjector = void(Qureg, int*, int*, int);
	using Probability = qreal(Qureg);
	using WeightedSum = void(Qureg, qcomp*, Qureg*, int);

	require_symbol(static_cast<LeftDense*>(&leftapplyCompMatr));
	require_symbol(static_cast<LeftDiagonal*>(&leftapplyDiagMatr));
	require_symbol(static_cast<BasisProjector*>(&leftapplyMultiQubitProjector));
	require_symbol(static_cast<Probability*>(&calcTotalProb));
	require_symbol(static_cast<WeightedSum*>(&setQuregToWeightedSum));
	return 0;
}
]=]
	)

	_quest_qsvt_check_quest43_group(
		"${quest_target}"
		"named executor primitives"
		[=[
#include <quest.h>

#include <cstdlib>

template <class Pointer>
void require_symbol(Pointer pointer) {
	Pointer volatile retained = pointer;
	if (retained == nullptr) {
		std::abort();
	}
}

int main() {
	using OneTarget = void(Qureg, int);
	using ControlledOneTarget = void(Qureg, int*, int*, int, int);
	using TwoTarget = void(Qureg, int, int);
	using ControlledTwoTarget = void(Qureg, int*, int*, int, int, int);
	using MultiTargetRotation = void(Qureg, int*, int, qreal);
	using ControlledMultiTargetRotation =
			void(Qureg, int*, int*, int, int*, int, qreal);
	using PauliOperation = void(Qureg, PauliStr);
	using ControlledPauliOperation = void(Qureg, int*, int*, int, PauliStr);
	using PauliRotation = void(Qureg, PauliStr, qreal);
	using ControlledPauliRotation =
			void(Qureg, int*, int*, int, PauliStr, qreal);

	require_symbol(static_cast<OneTarget*>(&applyS));
	require_symbol(static_cast<OneTarget*>(&applyPauliX));
	require_symbol(static_cast<OneTarget*>(&applyPauliY));
	require_symbol(static_cast<OneTarget*>(&applyPauliZ));
	require_symbol(static_cast<ControlledOneTarget*>(&applyMultiStateControlledS));
	require_symbol(static_cast<ControlledOneTarget*>(
			&applyMultiStateControlledPauliX));
	require_symbol(static_cast<ControlledOneTarget*>(
			&applyMultiStateControlledPauliY));
	require_symbol(static_cast<ControlledOneTarget*>(
			&applyMultiStateControlledPauliZ));
	require_symbol(static_cast<TwoTarget*>(&applySwap));
	require_symbol(static_cast<ControlledTwoTarget*>(
			&applyMultiStateControlledSwap));
	require_symbol(static_cast<MultiTargetRotation*>(&applyPhaseGadget));
	require_symbol(static_cast<ControlledMultiTargetRotation*>(
			&applyMultiStateControlledPhaseGadget));
	require_symbol(static_cast<PauliOperation*>(&applyPauliStr));
	require_symbol(static_cast<ControlledPauliOperation*>(
			&applyMultiStateControlledPauliStr));
	require_symbol(static_cast<PauliRotation*>(&applyPauliGadget));
	require_symbol(static_cast<ControlledPauliRotation*>(
			&applyMultiStateControlledPauliGadget));
	return 0;
}
]=]
	)

	_quest_qsvt_check_quest43_group(
		"${quest_target}"
		"Pauli constructor"
		[=[
#include <quest.h>

#include <climits>
#include <concepts>
#include <cstdlib>
#include <limits>
#include <utility>

static_assert(std::numeric_limits<PAULI_MASK_TYPE>::is_integer);
static_assert(!std::numeric_limits<PAULI_MASK_TYPE>::is_signed);
static_assert(std::numeric_limits<PAULI_MASK_TYPE>::digits == 64);
static_assert(sizeof(PAULI_MASK_TYPE) * CHAR_BIT == 64);
static_assert(std::same_as<
		decltype(std::declval<PauliStr>().lowPaulis), PAULI_MASK_TYPE>);
static_assert(std::same_as<
		decltype(std::declval<PauliStr>().highPaulis), PAULI_MASK_TYPE>);

template <class Pointer>
void require_symbol(Pointer pointer) {
	Pointer volatile retained = pointer;
	if (retained == nullptr) {
		std::abort();
	}
}

int main() {
	require_symbol(static_cast<PauliStr (*)(char const*, int*, int)>(
			&getPauliStr));
	return 0;
}
]=]
	)

	_quest_qsvt_check_quest43_group(
		"${quest_target}"
		"seed APIs"
		[=[
#include <quest.h>

#include <cstdlib>

template <class Pointer>
void require_symbol(Pointer pointer) {
	Pointer volatile retained = pointer;
	if (retained == nullptr) {
		std::abort();
	}
}

int main() {
	require_symbol(static_cast<void (*)(unsigned*, int)>(&setQuESTSeeds));
	require_symbol(static_cast<void (*)()>(&setQuESTSeedsToDefault));
	require_symbol(static_cast<void (*)(unsigned*)>(&getQuESTSeeds));
	require_symbol(static_cast<int (*)()>(&getQuESTNumSeeds));
	return 0;
}
]=]
	)

	set(optional_probe_source
			[=[
#include <quest.h>

#include <cstdlib>

template <class Pointer>
void require_symbol(Pointer pointer) {
	Pointer volatile retained = pointer;
	if (retained == nullptr) {
		std::abort();
	}
}

int main() {
	require_symbol(static_cast<qindex (*)()>(&getQuESTGpuCacheSize));
	return 0;
}
]=]
	)
	set(CMAKE_TRY_COMPILE_TARGET_TYPE EXECUTABLE)
	try_compile(
		optional_probe_succeeded SOURCE_FROM_CONTENT
		quest_qsvt_quest43_gpu_cache_probe.cpp "${optional_probe_source}"
		CMAKE_FLAGS "-DCMAKE_CXX_STANDARD=23" "-DCMAKE_CXX_STANDARD_REQUIRED=ON" "-DCMAKE_CXX_EXTENSIONS=OFF"
		LINK_LIBRARIES "${quest_target}"
		OUTPUT_VARIABLE optional_probe_output NO_CACHE
	)
	set(QUEST_QSVT_QUEST43_GPU_CACHE_DIAGNOSTICS_AVAILABLE
			${optional_probe_succeeded}
			CACHE INTERNAL "Whether QuEST exposes optional GPU-cache diagnostics" FORCE
	)
	if(optional_probe_succeeded)
		message(STATUS "QuEST optional GPU-cache diagnostics are available")
	else()
		message(STATUS "QuEST optional GPU-cache diagnostics are unavailable: ${optional_probe_output}")
	endif()

	set(imported_location "")
	set(active_config "${CMAKE_TRY_COMPILE_CONFIGURATION}")
	if(NOT active_config)
		set(active_config "${CMAKE_BUILD_TYPE}")
	endif()
	string(TOUPPER "${active_config}" active_config)
	set(candidate_configs "${active_config}")
	if(active_config)
		get_target_property(mapped_configs "${quest_target}" "MAP_IMPORTED_CONFIG_${active_config}")
		if(mapped_configs)
			list(PREPEND candidate_configs ${mapped_configs})
		endif()
	endif()
	get_target_property(imported_configs "${quest_target}" IMPORTED_CONFIGURATIONS)
	if(imported_configs)
		list(APPEND candidate_configs ${imported_configs})
	endif()
	list(
		APPEND
		candidate_configs
		RELEASE
		RELWITHDEBINFO
		MINSIZEREL
		DEBUG
	)
	list(REMOVE_DUPLICATES candidate_configs)
	foreach(config IN LISTS candidate_configs)
		if(NOT config)
			continue()
		endif()
		string(TOUPPER "${config}" config)
		get_target_property(candidate_location "${quest_target}" "IMPORTED_LOCATION_${config}")
		if(candidate_location
			 AND NOT
					 candidate_location
					 MATCHES
					 "-NOTFOUND$"
		)
			set(imported_location "${candidate_location}")
			break()
		endif()
	endforeach()
	if(NOT imported_location)
		get_target_property(candidate_location "${quest_target}" IMPORTED_LOCATION)
		if(candidate_location
			 AND NOT
					 candidate_location
					 MATCHES
					 "-NOTFOUND$"
		)
			set(imported_location "${candidate_location}")
		endif()
	endif()
	if(NOT imported_location)
		set(imported_location "target ${quest_target}")
	endif()
	message(STATUS "QuEST 4.3 API compatibility probe compiled and linked: ${imported_location}")
endfunction()
