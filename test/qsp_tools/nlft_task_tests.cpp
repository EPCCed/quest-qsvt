#include <spdlog/logger.h>
#include <spdlog/sinks/ostream_sink.h>
#include <spdlog/spdlog.h>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <atomic>
#include <cfenv>
#include <complex>
#include <cstddef>
#include <limits>
#include <memory>
#include <ranges>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#ifdef _OPENMP
#include <omp.h>
#endif

#if defined(_OPENMP) && __has_include(<omp-tools.h>)
#include <omp-tools.h>
#define QUEST_QSVT_NLFT_TASK_TEST_HAS_OMPT 1
#else
#define QUEST_QSVT_NLFT_TASK_TEST_HAS_OMPT 0
#endif

#include "nlft.hpp"
#include "nlft_task_test_access.hpp"
#include "qsp_solver.hpp"

namespace nlft = qsp_tools::nlft;
namespace task_fixture = qsp_tools::nlft::task_fixture;

#if QUEST_QSVT_NLFT_TASK_TEST_HAS_OMPT
namespace {

struct SessionEvidence {
	std::atomic_uint outer_regions{};
	std::atomic_int maximum_region_level{};
};

thread_local SessionEvidence* active_session_evidence{};
auto ompt_observation_available = std::atomic_bool{};

auto record_parallel_begin(ompt_data_t*,
                           ompt_frame_t const*,
                           ompt_data_t*,
                           unsigned int,
                           int,
                           void const*) -> void {
	auto* const evidence = active_session_evidence;
	if (evidence == nullptr) {
		return;
	}
	evidence->outer_regions.fetch_add(1U, std::memory_order_relaxed);
	auto const observed = omp_get_level() + 1;
	auto maximum = evidence->maximum_region_level.load(std::memory_order_relaxed);
	while (maximum < observed &&
	       !evidence->maximum_region_level.compare_exchange_weak(
						 maximum, observed, std::memory_order_relaxed)) {
	}
}

auto initialize_ompt(ompt_function_lookup_t lookup, int, ompt_data_t*) -> int {
	auto const set_callback =
			reinterpret_cast<ompt_set_callback_t>(lookup("ompt_set_callback"));
	if (set_callback == nullptr) {
		return 0;
	}
	auto const result =
			set_callback(ompt_callback_parallel_begin,
	                 reinterpret_cast<ompt_callback_t>(record_parallel_begin));
	auto const available = result == ompt_set_always;
	ompt_observation_available.store(available, std::memory_order_release);
	return available ? 1 : 0;
}

auto finalize_ompt(ompt_data_t*) -> void {
	ompt_observation_available.store(false, std::memory_order_release);
}

}  // namespace

extern "C" ompt_start_tool_result_t* ompt_start_tool(unsigned int,
                                                     char const*) {
	static auto result = ompt_start_tool_result_t{.initialize = initialize_ompt,
	                                              .finalize = finalize_ompt,
	                                              .tool_data = ompt_data_t{}};
	return &result;
}
#else
namespace {

struct SessionEvidence {
	std::atomic_uint outer_regions{};
	std::atomic_int maximum_region_level{};
};

}  // namespace
#endif

namespace {

using Scalar = std::complex<double>;
using ForwardResult = nlft::ForwardResult<Scalar>;
using InverseResult = nlft::InverseResult<Scalar>;
using TaskEvent = task_fixture::Event;
using TaskFailure = task_fixture::Failure;

constexpr auto task_coefficient_count = std::size_t{2049};

#ifdef _OPENMP
class ScopedOpenmpSettings final {
 public:
	explicit ScopedOpenmpSettings(int threads) noexcept
			: dynamic_{omp_get_dynamic()}, threads_{omp_get_max_threads()} {
		omp_set_dynamic(0);
		omp_set_num_threads(threads);
	}

	ScopedOpenmpSettings(ScopedOpenmpSettings const&) = delete;
	auto operator=(ScopedOpenmpSettings const&) -> ScopedOpenmpSettings& = delete;

	~ScopedOpenmpSettings() {
		omp_set_num_threads(threads_);
		omp_set_dynamic(dynamic_);
	}

 private:
	int dynamic_;
	int threads_;
};
#else
class ScopedOpenmpSettings final {
 public:
	explicit ScopedOpenmpSettings(int) noexcept {}
};
#endif

class ScopedRounding final {
 public:
	explicit ScopedRounding(int mode) : previous_{std::fegetround()} {
		REQUIRE(previous_ != -1);
		REQUIRE(std::fesetround(mode) == 0);
	}

	ScopedRounding(ScopedRounding const&) = delete;
	auto operator=(ScopedRounding const&) -> ScopedRounding& = delete;

	~ScopedRounding() { static_cast<void>(std::fesetround(previous_)); }

 private:
	int previous_;
};

class ScopedDefaultLogger final {
 public:
	explicit ScopedDefaultLogger(std::shared_ptr<spdlog::logger> replacement)
			: previous_{spdlog::default_logger()} {
		spdlog::set_default_logger(std::move(replacement));
	}

	ScopedDefaultLogger(ScopedDefaultLogger const&) = delete;
	auto operator=(ScopedDefaultLogger const&) -> ScopedDefaultLogger& = delete;

	~ScopedDefaultLogger() { spdlog::set_default_logger(std::move(previous_)); }

 private:
	std::shared_ptr<spdlog::logger> previous_;
};

class ScopedSessionEvidence final {
 public:
	explicit ScopedSessionEvidence(SessionEvidence& evidence) noexcept {
#if QUEST_QSVT_NLFT_TASK_TEST_HAS_OMPT
		active_session_evidence = &evidence;
#else
		static_cast<void>(evidence);
#endif
	}

	ScopedSessionEvidence(ScopedSessionEvidence const&) = delete;
	auto operator=(ScopedSessionEvidence const&)
			-> ScopedSessionEvidence& = delete;

	~ScopedSessionEvidence() {
#if QUEST_QSVT_NLFT_TASK_TEST_HAS_OMPT
		active_session_evidence = nullptr;
#endif
	}
};

[[nodiscard]] auto session_observation_available() noexcept -> bool {
#if QUEST_QSVT_NLFT_TASK_TEST_HAS_OMPT
	return ompt_observation_available.load(std::memory_order_acquire);
#else
	return false;
#endif
}

struct TaskEvidence {
	std::array<std::atomic_uint, 5> visits{};
	std::array<std::atomic_uint, 5> level_masks{};
	std::atomic_int unexpected_rounding{};
	std::atomic_int maximum_level{};
	std::atomic<TaskEvent> injected_event{TaskEvent::ForwardRecursion};
	std::array<std::atomic<TaskFailure>, 4> injected_failures{};
};

auto active_evidence = std::atomic<TaskEvidence*>{};

auto record_task(TaskEvent event, std::size_t index) noexcept -> TaskFailure {
	auto* const evidence = active_evidence.load(std::memory_order_acquire);
	if (evidence == nullptr) {
		return TaskFailure::None;
	}
	auto const slot = static_cast<std::size_t>(event);
	evidence->visits[slot].fetch_add(1U, std::memory_order_relaxed);
	if (std::fegetround() != FE_DOWNWARD) {
		evidence->unexpected_rounding.fetch_add(1, std::memory_order_relaxed);
	}
#ifdef _OPENMP
	auto observed = omp_get_level();
	if (observed >= 0 && observed < std::numeric_limits<unsigned>::digits) {
		evidence->level_masks[slot].fetch_or(1U << static_cast<unsigned>(observed),
		                                     std::memory_order_relaxed);
	}
	auto maximum = evidence->maximum_level.load(std::memory_order_relaxed);
	while (maximum < observed &&
	       !evidence->maximum_level.compare_exchange_weak(
						 maximum, observed, std::memory_order_relaxed)) {
	}
#endif
	if (evidence->injected_event.load(std::memory_order_relaxed) == event &&
	    index < evidence->injected_failures.size()) {
		return evidence->injected_failures[index].load(std::memory_order_relaxed);
	}
	return TaskFailure::None;
}

class ScopedTaskEvidence final {
 public:
	explicit ScopedTaskEvidence(TaskEvidence& evidence) : evidence_{evidence} {
		active_evidence.store(&evidence_, std::memory_order_release);
		task_fixture::set_hook(record_task);
	}

	ScopedTaskEvidence(ScopedTaskEvidence const&) = delete;
	auto operator=(ScopedTaskEvidence const&) -> ScopedTaskEvidence& = delete;

	~ScopedTaskEvidence() {
		task_fixture::set_hook(nullptr);
		active_evidence.store(nullptr, std::memory_order_release);
	}

 private:
	TaskEvidence& evidence_;
};

[[nodiscard]] auto make_gamma(std::size_t count) -> std::vector<Scalar> {
	auto gamma = std::vector<Scalar>(count);
	for (auto index = std::size_t{}; index < count; ++index) {
		auto const real = static_cast<double>((7 * index) % 19) - 9.0;
		auto const imaginary = static_cast<double>((11 * index) % 23) - 11.0;
		gamma[index] = Scalar{real * 1e-4, imaginary * 1e-4};
	}
	return gamma;
}

[[nodiscard]] auto forward_transform_serial(std::vector<Scalar> const& gamma,
                                            int offset = 0) -> ForwardResult {
	return task_fixture::forward<false>(gamma, offset);
}

[[nodiscard]] auto inverse_transform_serial(
		qsp_tools::polynomial::Laurent<Scalar> const& a,
		qsp_tools::polynomial::Laurent<Scalar> const& b) -> InverseResult {
	return task_fixture::inverse<false>(a, b);
}

auto check_polynomial_exact(auto const& actual, auto const& expected) -> void {
	REQUIRE(actual.offset() == expected.offset());
	REQUIRE(actual.size() == expected.size());
	CHECK(
			(actual.coeffs_dense().array() == expected.coeffs_dense().array()).all());
}

auto check_forward_exact(ForwardResult const& actual,
                         ForwardResult const& expected) -> void {
	REQUIRE(actual.has_value() == expected.has_value());
	if (!expected) {
		CHECK(actual.error() == expected.error());
		return;
	}
	check_polynomial_exact(actual->a_poly, expected->a_poly);
	check_polynomial_exact(actual->b_poly, expected->b_poly);
}

auto check_inverse_exact(InverseResult const& actual,
                         InverseResult const& expected) -> void {
	REQUIRE(actual.has_value() == expected.has_value());
	if (!expected) {
		CHECK(actual.error() == expected.error());
		return;
	}
	REQUIRE(actual->gamma.size() == expected->gamma.size());
	CHECK(actual->gamma == expected->gamma);
	check_polynomial_exact(actual->xi, expected->xi);
	check_polynomial_exact(actual->eta, expected->eta);
}

template <bool Tasking>
[[nodiscard]] auto forward_with_failures(
		std::vector<Scalar> const& gamma,
		TaskEvent event,
		std::array<TaskFailure, 4> const& failures) -> ForwardResult {
	auto evidence = TaskEvidence{};
	evidence.injected_event.store(event, std::memory_order_relaxed);
	for (auto index = std::size_t{}; index < failures.size(); ++index) {
		evidence.injected_failures[index].store(failures[index],
		                                        std::memory_order_relaxed);
	}
	auto observed = ScopedTaskEvidence{evidence};
	return task_fixture::forward<Tasking>(gamma);
}

template <bool Tasking>
[[nodiscard]] auto inverse_with_failures(
		qsp_tools::polynomial::Laurent<Scalar> const& a,
		qsp_tools::polynomial::Laurent<Scalar> const& b,
		TaskEvent event,
		std::array<TaskFailure, 4> const& failures) -> InverseResult {
	auto evidence = TaskEvidence{};
	evidence.injected_event.store(event, std::memory_order_relaxed);
	for (auto index = std::size_t{}; index < failures.size(); ++index) {
		evidence.injected_failures[index].store(failures[index],
		                                        std::memory_order_relaxed);
	}
	auto observed = ScopedTaskEvidence{evidence};
	return task_fixture::inverse<Tasking>(a, b);
}

[[nodiscard]] auto visit_count(TaskEvidence const& evidence, TaskEvent event)
		-> unsigned {
	return evidence.visits[static_cast<std::size_t>(event)].load(
			std::memory_order_relaxed);
}

[[nodiscard]] auto occurrence_count(std::string const& text,
                                    std::string const& needle) -> std::size_t {
	auto count = std::size_t{};
	auto position = std::size_t{};
	while ((position = text.find(needle, position)) != std::string::npos) {
		++count;
		position += needle.size();
	}
	return count;
}

}  // namespace

TEST_CASE("NLFT tasking preserves exact state with one, two, and four threads",
          "[unit][nlft][tasks][determinism]") {
	auto const gamma = make_gamma(task_coefficient_count);
	auto reference_forward =
			ForwardResult{std::unexpected(nlft::NLFTError::ResourceLimit)};
	auto reference_inverse =
			InverseResult{std::unexpected(nlft::NLFTError::ResourceLimit)};
	{
		auto rounding = ScopedRounding{FE_DOWNWARD};
		reference_forward = forward_transform_serial(gamma, -7);
		REQUIRE(reference_forward.has_value());
		reference_inverse = inverse_transform_serial(reference_forward->a_poly,
		                                             reference_forward->b_poly);
		REQUIRE(reference_inverse.has_value());
	}

	for (int const threads : {1, 2, 4}) {
		INFO("threads=" << threads);
		auto settings = ScopedOpenmpSettings{threads};
		auto rounding = ScopedRounding{FE_DOWNWARD};

		auto const forward = nlft::forward_transform(gamma, -7);
		REQUIRE(forward.has_value());
		auto const inverse =
				nlft::inverse_transform(forward->a_poly, forward->b_poly);
		REQUIRE(inverse.has_value());

		check_forward_exact(forward, reference_forward);
		check_inverse_exact(inverse, reference_inverse);
		CHECK(std::fegetround() == FE_DOWNWARD);
	}
}

TEST_CASE(
		"NLFT private task policy routes each operation through production "
		"capture",
		"[unit][nlft][tasks][fixture][routing]") {
	auto settings = ScopedOpenmpSettings{4};
	auto rounding = ScopedRounding{FE_DOWNWARD};
	auto evidence = TaskEvidence{};
	auto observed = ScopedTaskEvidence{evidence};
	task_fixture::reset_capture_delegations();

	auto const forward =
			task_fixture::forward<true>(make_gamma(task_coefficient_count));
	REQUIRE(forward.has_value());
	auto const inverse =
			task_fixture::inverse<true>(forward->a_poly, forward->b_poly);
	REQUIRE(inverse.has_value());

	CHECK(task_fixture::capture_delegation_count() == 14U);
	CHECK(visit_count(evidence, TaskEvent::ForwardRecursion) == 2U);
	CHECK(visit_count(evidence, TaskEvent::ForwardProduct) == 4U);
	CHECK(visit_count(evidence, TaskEvent::InverseInputProduct) == 4U);
	CHECK(visit_count(evidence, TaskEvent::InverseOutputProduct) == 4U);
	CHECK(evidence.unexpected_rounding.load(std::memory_order_relaxed) == 0);
	CHECK(std::fegetround() == FE_DOWNWARD);
}

TEST_CASE("NLFT retains serial recursion below the task cutoff",
          "[unit][nlft][tasks][cutoff]") {
	auto settings = ScopedOpenmpSettings{4};
	auto rounding = ScopedRounding{FE_DOWNWARD};
	auto evidence = TaskEvidence{};
	auto observed = ScopedTaskEvidence{evidence};

	auto const result = task_fixture::forward<true>(make_gamma(2048));

	REQUIRE(result.has_value());
	CHECK(visit_count(evidence, TaskEvent::ForwardRecursion) == 0U);
	CHECK(visit_count(evidence, TaskEvent::ForwardProduct) == 0U);
}

TEST_CASE("NLFT task failures preserve lexical errors and resource mapping",
          "[unit][nlft][tasks][error][resource]") {
	auto const gamma = make_gamma(task_coefficient_count);
	auto const forward = forward_transform_serial(gamma);
	REQUIRE(forward.has_value());
	auto const none = TaskFailure::None;
	using Failures = std::array<TaskFailure, 4>;
	struct FailureCase {
		TaskEvent event;
		Failures failures;
		nlft::NLFTError expected;
	};
	auto const forward_cases = std::array{
			FailureCase{
					TaskEvent::ForwardRecursion,
					{TaskFailure::InvalidInput, TaskFailure::BadAlloc, none, none},
					nlft::NLFTError::InvalidInput},
			FailureCase{TaskEvent::ForwardProduct,
	                {none, TaskFailure::BadAlloc, none, none},
	                nlft::NLFTError::ResourceLimit},
			FailureCase{TaskEvent::ForwardProduct,
	                {none, none, TaskFailure::LengthError, none},
	                nlft::NLFTError::ResourceLimit}};
	for (auto const& [event, failures, expected] : forward_cases) {
		auto const serial = forward_with_failures<false>(gamma, event, failures);
		REQUIRE_FALSE(serial.has_value());
		CHECK(serial.error() == expected);
		for (int const threads : {1, 2, 4}) {
			INFO("forward threads=" << threads);
			auto settings = ScopedOpenmpSettings{threads};
			check_forward_exact(forward_with_failures<true>(gamma, event, failures),
			                    serial);
		}
	}

	auto const inverse_cases = std::array{
			FailureCase{
					TaskEvent::InverseInputProduct,
					{TaskFailure::InvalidInput, TaskFailure::BadAlloc, none, none},
					nlft::NLFTError::InvalidInput},
			FailureCase{TaskEvent::InverseInputProduct,
	                {none, TaskFailure::BadAlloc, none, none},
	                nlft::NLFTError::ResourceLimit},
			FailureCase{TaskEvent::InverseOutputProduct,
	                {none, none, none, TaskFailure::LengthError},
	                nlft::NLFTError::ResourceLimit}};
	for (auto const& [event, failures, expected] : inverse_cases) {
		auto const serial = inverse_with_failures<false>(
				forward->a_poly, forward->b_poly, event, failures);
		REQUIRE_FALSE(serial.has_value());
		CHECK(serial.error() == expected);
		for (int const threads : {1, 2, 4}) {
			INFO("inverse threads=" << threads);
			auto settings = ScopedOpenmpSettings{threads};
			check_inverse_exact(
					inverse_with_failures<true>(forward->a_poly, forward->b_poly, event,
			                                failures),
					serial);
		}
	}
}

TEST_CASE("NLFT logs only the selected subtree failure after its task join",
          "[unit][nlft][tasks][error][logging]") {
	auto settings = ScopedOpenmpSettings{4};
	auto evidence = TaskEvidence{};
	evidence.injected_event.store(TaskEvent::ForwardRecursion);
	evidence.injected_failures[0].store(TaskFailure::InvalidInput);
	evidence.injected_failures[1].store(TaskFailure::BadAlloc);
	auto observed = ScopedTaskEvidence{evidence};
	auto captured = std::ostringstream{};
	auto sink = std::make_shared<spdlog::sinks::ostream_sink_mt>(captured);
	auto logger = std::make_shared<spdlog::logger>("nlft-task-capture", sink);
	logger->set_level(spdlog::level::trace);
	logger->flush_on(spdlog::level::trace);

	{
		auto scoped_logger = ScopedDefaultLogger{logger};
		auto const result =
				task_fixture::forward<true>(make_gamma(task_coefficient_count));
		REQUIRE_FALSE(result.has_value());
		CHECK(result.error() == nlft::NLFTError::InvalidInput);
	}

	auto const output = captured.str();
	CHECK(occurrence_count(output,
	                       "Forward NLFT task subtree failed after join") == 1U);
	CHECK(output.find("error 0") != std::string::npos);
}

TEST_CASE("NLFT complete public synthesis remains in one outer session",
          "[unit][nlft][tasks][solver][session][nested]") {
	using qsp_tools::polynomial::Monomial;
	using qsp_tools::solvers::NLFTSolver;
	auto settings = ScopedOpenmpSettings{4};
	auto solver = NLFTSolver<Scalar>{};
	auto const target = Monomial<Scalar>{
			{Scalar{0.1, 0.0}, Scalar{0.0, 0.0}, Scalar{0.025, 0.0}}};
	auto reflection_evidence = SessionEvidence{};
	auto reflection = std::optional<decltype(solver.solve_reflection(target))>{};
	{
		auto observed = ScopedSessionEvidence{reflection_evidence};
		reflection.emplace(solver.solve_reflection(target));
	}
	REQUIRE(reflection.has_value());
	REQUIRE(reflection->has_value());
	if (session_observation_available()) {
		CHECK(reflection_evidence.outer_regions.load(std::memory_order_relaxed) ==
		      1U);
		CHECK(reflection_evidence.maximum_region_level.load(
							std::memory_order_relaxed) == 1);
	}

	auto evidence = SessionEvidence{};

	auto result = std::optional<decltype(solver.synthesize_qsp(target))>{};
	{
		auto observed = ScopedSessionEvidence{evidence};
		result.emplace(solver.synthesize_qsp(target));
	}

	REQUIRE(result.has_value());
	REQUIRE(result->has_value());
	if (session_observation_available()) {
		CHECK(evidence.outer_regions.load(std::memory_order_relaxed) == 1U);
		CHECK(evidence.maximum_region_level.load(std::memory_order_relaxed) == 1);
	} else {
		WARN(
				"OMPT parallel-region observation unavailable; public synthesis "
				"behavior remains covered, but exact outer-region counting was "
				"skipped");
	}
}

TEST_CASE("NLFT concurrent public synthesis calls return exact results",
          "[unit][nlft][tasks][solver][session][concurrent]") {
	using qsp_tools::polynomial::Monomial;
	using qsp_tools::solvers::NLFTSolver;
	using Result = qsp_tools::solvers::QSPAngleSynthesisResult<double>;
	auto const target = Monomial<Scalar>{
			{Scalar{0.1, 0.0}, Scalar{0.0, 0.0}, Scalar{0.025, 0.0}}};
	auto const reference = NLFTSolver<Scalar>{}.synthesize_qsp(target);
	REQUIRE(reference.has_value());
	auto concurrent = std::array<std::optional<Result>, 2>{};
	auto evidence = std::array<SessionEvidence, 2>{};
	auto callers = std::array<std::jthread, 2>{};
	for (auto index = std::size_t{}; index < callers.size(); ++index) {
		callers[index] = std::jthread{[&, index] {
			auto settings = ScopedOpenmpSettings{4};
			auto observed = ScopedSessionEvidence{evidence[index]};
			concurrent[index].emplace(NLFTSolver<Scalar>{}.synthesize_qsp(target));
		}};
	}
	for (auto& caller : callers) {
		caller.join();
	}
	for (auto const& result : concurrent) {
		REQUIRE(result.has_value());
		REQUIRE(result->has_value());
		CHECK(std::ranges::equal(result->value().phases().values(),
		                         reference->phases().values()));
	}
	if (session_observation_available()) {
		for (auto const& observation : evidence) {
			CHECK(observation.outer_regions.load(std::memory_order_relaxed) == 1U);
			CHECK(observation.maximum_region_level.load(std::memory_order_relaxed) ==
			      1);
		}
	} else {
		WARN(
				"OMPT parallel-region observation unavailable; concurrent public "
				"synthesis behavior remains covered, but region ownership counting "
				"was skipped");
	}
}
