#include <catch2/catch_test_macros.hpp>

#include <hpx/manage_runtime.hpp>
#include <hpx/modules/async_local.hpp>
#include <hpx/modules/resource_partitioner.hpp>
#include <hpx/runtime_local/run_as_hpx_thread.hpp>

#include <array>
#include <barrier>
#include <cfenv>
#include <complex>
#include <cstddef>
#include <cstdlib>
#include <expected>
#include <iterator>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#if defined(__SSE__)
#include <xmmintrin.h>
#endif

#include <unsupported/Eigen/FFT>

#include <boost/multiprecision/cpp_dec_float.hpp>

#include "detail/graph_execution.hpp"
#include "detail/nlft_plan.hpp"
#include "nlft.hpp"

namespace graph = qsp_tools::detail::graph_execution;
namespace nlft = qsp_tools::nlft;
namespace nlft_detail = qsp_tools::nlft::details;
namespace nlft_graph = qsp_tools::nlft::details::nlft_graph_implementation;

namespace {

using Scalar = std::complex<double>;

template <typename Candidate>
concept ExecutorForwardInvocable = requires(Candidate value) {
	nlft::submit_forward_transform(hpx::execution::sequenced_executor{},
	                               std::vector<Candidate>{value}, 0,
	                               nlft::Options{});
};

template <typename Candidate>
concept SequencedForwardInvocable = requires(std::vector<Candidate> values) {
	nlft::forward_transform(values);
};

template <typename Candidate>
concept ExecutorInverseInvocable =
		requires(qsp_tools::polynomial::Laurent<Candidate> value) {
			nlft::submit_inverse_transform(hpx::execution::sequenced_executor{},
	                                   value, value, nlft::Options{});
		};

template <typename Candidate>
concept SequencedInverseInvocable =
		requires(qsp_tools::polynomial::Laurent<Candidate> value) {
			nlft::inverse_transform(value, value);
		};

using MultiprecisionReal = boost::multiprecision::cpp_dec_float_50;
using MultiprecisionScalar = std::complex<MultiprecisionReal>;

static_assert(ExecutorForwardInvocable<std::complex<float>>);
static_assert(ExecutorForwardInvocable<std::complex<double>>);
static_assert(ExecutorForwardInvocable<std::complex<long double>>);
static_assert(SequencedForwardInvocable<std::complex<float>>);
static_assert(SequencedForwardInvocable<std::complex<double>>);
static_assert(SequencedForwardInvocable<std::complex<long double>>);
static_assert(ExecutorInverseInvocable<std::complex<float>>);
static_assert(ExecutorInverseInvocable<std::complex<double>>);
static_assert(ExecutorInverseInvocable<std::complex<long double>>);
static_assert(SequencedInverseInvocable<std::complex<float>>);
static_assert(SequencedInverseInvocable<std::complex<double>>);
static_assert(SequencedInverseInvocable<std::complex<long double>>);
static_assert(!ExecutorForwardInvocable<std::complex<int>>);
static_assert(!ExecutorForwardInvocable<MultiprecisionScalar>);
static_assert(!SequencedForwardInvocable<MultiprecisionScalar>);
static_assert(!ExecutorInverseInvocable<MultiprecisionScalar>);
static_assert(!SequencedInverseInvocable<MultiprecisionScalar>);

struct TestLane final {
	TestLane() { fft_engine.SetFlag(Eigen::FFT<double>::Unscaled); }

	[[nodiscard]] auto fft() noexcept -> Eigen::FFT<double>& {
		return fft_engine;
	}
	[[nodiscard]] auto resize_buffers(std::size_t size)
			-> std::expected<void, qsp_tools::polynomial::PolynomialError> {
		std::ranges::for_each(storage,
		                      [size](auto& buffer) { buffer.resize(size); });
		return {};
	}
	[[nodiscard]] auto buffers() noexcept -> std::array<std::vector<Scalar>, 4>& {
		return storage;
	}

	Eigen::FFT<double> fft_engine;
	std::array<std::vector<Scalar>, 4> storage;
};

struct ObserverState final {
	std::mutex mutex;
	std::vector<graph::GraphEvent> events;
};

class RecordingObserver final {
 public:
	explicit RecordingObserver(std::shared_ptr<ObserverState> state) noexcept
			: state_{std::move(state)} {}

	auto operator()(graph::GraphEvent event) noexcept -> void {
		auto lock = std::scoped_lock{state_->mutex};
		state_->events.push_back(event);
	}

 private:
	std::shared_ptr<ObserverState> state_;
};

[[nodiscard]] auto snapshot(std::shared_ptr<ObserverState> const& state)
		-> std::vector<graph::GraphEvent> {
	auto lock = std::scoped_lock{state->mutex};
	return state->events;
}

[[nodiscard]] auto event_position(std::span<graph::GraphEvent const> events,
                                  graph::GraphEventKind kind,
                                  graph::NodeId subject,
                                  graph::SemanticNode semantic)
		-> std::optional<std::size_t> {
	auto const found = std::ranges::find_if(events, [&](auto const& event) {
		return event.kind == kind && event.subject == subject &&
		       event.semantic == semantic;
	});
	if (found == events.end()) {
		return std::nullopt;
	}
	return static_cast<std::size_t>(std::ranges::distance(events.begin(), found));
}

[[nodiscard]] constexpr auto nlft_node(std::size_t ordinal) noexcept
		-> graph::NodeId {
	return {.stage = graph::StageId::inverse_nlft, .index = ordinal};
}

[[nodiscard]] auto canonical_dependencies(
		std::vector<nlft_detail::Dependency> dependencies)
		-> std::vector<nlft_detail::Dependency> {
	std::ranges::sort(dependencies, [](auto const& left, auto const& right) {
		return std::pair{left.predecessor, left.successor} <
		       std::pair{right.predecessor, right.successor};
	});
	return dependencies;
}

class RuntimeOwner final {
 public:
	explicit RuntimeOwner(std::size_t workers) {
		auto parameters = hpx::init_params{};
		parameters.mode = hpx::runtime_mode::local;
		parameters.cfg = {"hpx.os_threads=" + std::to_string(workers),
		                  "hpx.scheduler=local-priority-fifo"};
#if !defined(__APPLE__)
		parameters.cfg.emplace_back("hpx.use_process_mask!=1");
#endif
		started_ = runtime_.start(0, nullptr, parameters);
	}

	RuntimeOwner(RuntimeOwner const&) = delete;
	auto operator=(RuntimeOwner const&) -> RuntimeOwner& = delete;
	~RuntimeOwner() {
		if (started_) {
			static_cast<void>(runtime_.stop());
		}
	}

	[[nodiscard]] auto started() const noexcept -> bool { return started_; }

 private:
	hpx::manage_runtime runtime_;
	bool started_{};
};

class FloatingEnvironmentOwner final {
 public:
	FloatingEnvironmentOwner() : valid_{std::fegetenv(&environment_) == 0} {
#if defined(__SSE__)
		mxcsr_ = _mm_getcsr();
#endif
	}
	FloatingEnvironmentOwner(FloatingEnvironmentOwner const&) = delete;
	auto operator=(FloatingEnvironmentOwner const&)
			-> FloatingEnvironmentOwner& = delete;
	~FloatingEnvironmentOwner() {
		if (valid_) {
			static_cast<void>(std::fesetenv(&environment_));
		}
#if defined(__SSE__)
		_mm_setcsr(mxcsr_);
#endif
	}

 private:
	std::fenv_t environment_{};
	bool valid_{};
#if defined(__SSE__)
	unsigned int mxcsr_{};
#endif
};

struct FenvObservation final {
	int rounding{};
	int flags{};
#if defined(__SSE__)
	unsigned int mxcsr{};
#endif
	auto operator==(FenvObservation const&) const -> bool = default;
};

[[nodiscard]] auto observe_fenv() noexcept -> FenvObservation {
	return {
			.rounding = std::fegetround(),
			.flags = std::fetestexcept(FE_ALL_EXCEPT),
#if defined(__SSE__)
			.mxcsr = _mm_getcsr(),
#endif
	};
}

struct FenvEventRecord final {
	graph::GraphEvent event;
	FenvObservation environment;
};

struct FenvEventState final {
	std::mutex mutex;
	std::vector<FenvEventRecord> records;
};

class FenvRecordingObserver final {
 public:
	explicit FenvRecordingObserver(std::shared_ptr<FenvEventState> state) noexcept
			: state_{std::move(state)} {}

	auto operator()(graph::GraphEvent event) noexcept -> void {
		auto const environment = observe_fenv();
		auto lock = std::scoped_lock{state_->mutex};
		state_->records.push_back({event, environment});
	}

 private:
	std::shared_ptr<FenvEventState> state_;
};

[[nodiscard]] auto snapshot(std::shared_ptr<FenvEventState> const& state)
		-> std::vector<FenvEventRecord> {
	auto lock = std::scoped_lock{state->mutex};
	return state->records;
}

[[nodiscard]] auto scheduled_worker_count() noexcept -> std::size_t {
	auto const* configured = std::getenv("QUEST_QSVT_NLFT_TEST_WORKERS");
	if (configured == nullptr) {
		return 1;
	}
	auto const value = std::string_view{configured};
	if (value == "1") {
		return 1;
	}
	if (value == "2") {
		return 2;
	}
	if (value == "4") {
		return 4;
	}
	return 0;
}

[[nodiscard]] auto initialize_worker_fenv(graph::ScheduledExecutor executor,
                                          std::size_t workers)
		-> std::vector<FenvObservation> {
	auto rendezvous =
			std::make_shared<std::barrier<>>(static_cast<std::ptrdiff_t>(workers));
	auto futures = std::vector<hpx::future<FenvObservation>>{};
	futures.reserve(workers);
	for (auto worker = std::size_t{}; worker < workers; ++worker) {
		static_cast<void>(worker);
		futures.push_back(hpx::async(executor, [rendezvous] {
			static_cast<void>(std::feclearexcept(FE_ALL_EXCEPT));
			static_cast<void>(std::fesetround(FE_UPWARD));
			static_cast<void>(std::feraiseexcept(FE_ALL_EXCEPT));
#if defined(__SSE__)
			constexpr auto flush_to_zero = 1U << 15U;
			constexpr auto sticky_status_flags = (1U << 6U) - 1U;
			_mm_setcsr(_mm_getcsr() | flush_to_zero | sticky_status_flags);
#endif
			auto const observed = observe_fenv();
			rendezvous->arrive_and_wait();
			return observed;
		}));
	}
	auto result = std::vector<FenvObservation>{};
	result.reserve(workers);
	std::ranges::transform(futures, std::back_inserter(result),
	                       [](auto& future) { return future.get(); });
	return result;
}

[[nodiscard]] auto observe_worker_fenv(graph::ScheduledExecutor executor,
                                       std::size_t workers)
		-> std::vector<FenvObservation> {
	auto rendezvous =
			std::make_shared<std::barrier<>>(static_cast<std::ptrdiff_t>(workers));
	auto futures = std::vector<hpx::future<FenvObservation>>{};
	futures.reserve(workers);
	for (auto worker = std::size_t{}; worker < workers; ++worker) {
		static_cast<void>(worker);
		futures.push_back(hpx::async(executor, [rendezvous] {
			auto const observed = observe_fenv();
			rendezvous->arrive_and_wait();
			return observed;
		}));
	}
	auto result = std::vector<FenvObservation>{};
	result.reserve(workers);
	std::ranges::transform(futures, std::back_inserter(result),
	                       [](auto& future) { return future.get(); });
	return result;
}

[[nodiscard]] auto input(std::size_t count) -> std::vector<Scalar> {
	auto values = std::vector<Scalar>(count);
	for (auto index = std::size_t{}; index < count; ++index) {
		auto const real = static_cast<double>((7U * index) % 19U) - 9.0;
		auto const imaginary = static_cast<double>((11U * index) % 23U) - 11.0;
		values[index] = Scalar{real * 1e-4, imaginary * 1e-4};
	}
	return values;
}

auto check_polynomial_exact(auto const& actual, auto const& expected) -> void {
	REQUIRE(actual.offset() == expected.offset());
	REQUIRE(actual.size() == expected.size());
	CHECK(
			(actual.coeffs_dense().array() == expected.coeffs_dense().array()).all());
}

auto check_forward_exact(auto const& actual, auto const& expected) -> void {
	REQUIRE(actual.has_value() == expected.has_value());
	if (!expected) {
		CHECK(actual.error() == expected.error());
		return;
	}
	check_polynomial_exact(actual->a, expected->a);
	check_polynomial_exact(actual->b, expected->b);
}

auto check_inverse_exact(auto const& actual, auto const& expected) -> void {
	REQUIRE(actual.has_value() == expected.has_value());
	if (!expected) {
		CHECK(actual.error() == expected.error());
		return;
	}
	CHECK(actual->reflection_coefficients == expected->reflection_coefficients);
	check_polynomial_exact(actual->xi, expected->xi);
	check_polynomial_exact(actual->eta, expected->eta);
}

[[nodiscard]] auto lifetime_safe_midpoint_inputs()
		-> std::expected<std::array<nlft_detail::LaurentCoefficientView<Scalar>, 4>,
                     nlft::Error> {
	using Laurent = qsp_tools::polynomial::Laurent<Scalar>;
	auto upper = nlft_detail::make_inverse_problem(
			Laurent{{Scalar{0.75, 0.0}, Scalar{0.125, -0.25}, Scalar{-0.5, 0.0}}, 0},
			Laurent{{Scalar{0.25, 0.125}, Scalar{-0.375, 0.0}, Scalar{0.0625, 0.0}},
	            0});
	auto whole = nlft_detail::make_inverse_problem(
			Laurent{{Scalar{0.5, 0.0}, Scalar{0.25, -0.125}, Scalar{-0.125, 0.25},
	             Scalar{0.0625, 0.0}, Scalar{-0.03125, 0.015625}},
	            0},
			Laurent{{Scalar{-0.125, 0.25}, Scalar{0.375, 0.0}, Scalar{0.125, -0.0625},
	             Scalar{-0.25, 0.125}, Scalar{0.015625, 0.0}},
	            0});
	if (!upper || !whole) {
		return std::unexpected(nlft::Error::InvalidInput);
	}
	return std::array{upper->a_star, upper->b, whole->a_star, whole->b};
}

}  // namespace

TEST_CASE(
		"NLFT inverse coefficient views retain backing and preserve exact support",
		"[unit][nlft][graph][view][lifetime][support]") {
	auto views = lifetime_safe_midpoint_inputs();
	REQUIRE(views.has_value());
	CHECK((*views)[0].allocated_range() == std::pair{0, 2});
	CHECK((*views)[2].allocated_range() == std::pair{0, 4});
	CHECK((*views)[0].coeffs_dense()[1] == Scalar{0.125, -0.25});
	CHECK((*views)[3].coeffs_dense()[4] == Scalar{0.015625, 0.0});
	CHECK((*views)[0].owns_lifetime());
	CHECK((*views)[1].owns_lifetime());
	CHECK((*views)[2].owns_lifetime());
	CHECK((*views)[3].owns_lifetime());

	auto const prefix = (*views)[2].prefix(3U);
	REQUIRE(prefix.has_value());
	CHECK(prefix->allocated_range() == std::pair{0, 2});
	CHECK(prefix->coeffs_dense().data() == (*views)[2].coeffs_dense().data());
	CHECK(prefix->params()
	          .template compatible_with<qsp_tools::polynomial::Basis::Laurent>(
								(*views)[2].params()));

	auto lane = TestLane{};
	auto const result =
			nlft_detail::structured_convolution<nlft_detail::InverseMidpoint>(
					lane, *views, nlft_detail::FullOutputSupport{});
	REQUIRE(result.has_value());
	CHECK(result->outputs[0].allocated_range() == std::pair{-2, 4});
	CHECK(result->outputs[1].allocated_range() == std::pair{0, 6});

	using Laurent = qsp_tools::polynomial::Laurent<Scalar>;
	auto const owned_inputs = std::array{
			Laurent{{Scalar{0.75, 0.0}, Scalar{0.125, -0.25}, Scalar{-0.5, 0.0}}, 0},
			Laurent{{Scalar{0.25, 0.125}, Scalar{-0.375, 0.0}, Scalar{0.0625, 0.0}},
	            0},
			Laurent{{Scalar{0.5, 0.0}, Scalar{0.25, -0.125}, Scalar{-0.125, 0.25},
	             Scalar{0.0625, 0.0}, Scalar{-0.03125, 0.015625}},
	            0},
			Laurent{{Scalar{-0.125, 0.25}, Scalar{0.375, 0.0}, Scalar{0.125, -0.0625},
	             Scalar{-0.25, 0.125}, Scalar{0.015625, 0.0}},
	            0}};
	auto owned_lane = TestLane{};
	auto const owned =
			nlft_detail::structured_convolution<nlft_detail::InverseMidpoint>(
					owned_lane, owned_inputs, nlft_detail::FullOutputSupport{});
	REQUIRE(owned.has_value());
	check_polynomial_exact(result->outputs[0], owned->outputs[0]);
	check_polynomial_exact(result->outputs[1], owned->outputs[1]);
}

TEST_CASE("Sequenced NLFT sources borrow existing coefficient storage",
          "[unit][nlft][graph][view][borrowed][allocation]") {
	using Laurent = qsp_tools::polynomial::Laurent<Scalar>;
	auto const gamma = input(9U);
	auto const coefficients = nlft_graph::borrow_reflection_coefficients(gamma);
	REQUIRE(coefficients != nullptr);
	CHECK(coefficients.get() == std::addressof(gamma));
	CHECK(coefficients.use_count() == 0);

	auto const displaced =
			Laurent{{Scalar{0.75, 0.0}, Scalar{0.125, -0.25}, Scalar{-0.5, 0.0}}, -7};
	auto const rebased =
			nlft_detail::LaurentCoefficientView<Scalar>::borrowed_rebased(displaced,
	                                                                  0);
	REQUIRE(rebased.has_value());
	CHECK_FALSE(rebased->owns_lifetime());
	CHECK(rebased->allocated_range() == std::pair{0, 2});
	CHECK(rebased->coeffs_dense().data() == displaced.coeffs_dense().data());
	CHECK(rebased->coeffs_dense()[1] == Scalar{0.125, -0.25});

	auto const tail = rebased->subview(1, 2U);
	REQUIRE(tail.has_value());
	CHECK(tail->allocated_range() == std::pair{1, 2});
	CHECK(tail->coeffs_dense().data() == displaced.coeffs_dense().data() + 1);
}

TEST_CASE("NLFT lane requests distinguish serial subtrees from single kernels",
          "[unit][nlft][graph][workspace][lane-request]") {
	auto const node = [](nlft_detail::NodeKind kind, std::size_t fft_length) {
		return nlft_detail::PlanNode{.kind = kind, .fft_length = fft_length};
	};

	for (auto const kind : {nlft_detail::NodeKind::ForwardSerial,
	                        nlft_detail::NodeKind::InverseSerial,
	                        nlft_detail::NodeKind::GammaSerial}) {
		auto const serial =
				nlft_detail::nlft_graph_implementation::lane_request(node(kind, 16U));
		CHECK(serial.maximum_transform_length == 16U);
		CHECK(serial.required_transform_lengths ==
		      std::vector<std::size_t>{2U, 4U, 8U, 16U});
	}

	for (auto const kind : {nlft_detail::NodeKind::ForwardMerge,
	                        nlft_detail::NodeKind::InverseMidpoint,
	                        nlft_detail::NodeKind::InverseOutput}) {
		auto const kernel =
				nlft_detail::nlft_graph_implementation::lane_request(node(kind, 16U));
		CHECK(kernel.maximum_transform_length == 16U);
		CHECK(kernel.required_transform_lengths == std::vector<std::size_t>{16U});
	}
}

TEST_CASE("NLFT plan index derives nested full-inverse endpoints",
          "[unit][nlft][graph][plan][endpoint]") {
	constexpr auto count = std::size_t{8106};
	auto const plan = nlft_detail::make_inverse_plan(
			count, -static_cast<int>(count - 1U), 0, sizeof(Scalar));
	REQUIRE(plan.has_value());
	auto const index = nlft_graph::PlanNodeIndex::create(plan->nodes());

	auto const root = index.full_inverse_endpoints(0, count);
	REQUIRE(root.has_value());
	CHECK(root->entry->ordinal == 0);
	CHECK(root->entry->kind == nlft_detail::NodeKind::InverseSerial);
	CHECK(root->terminal->kind == nlft_detail::NodeKind::InverseOutput);
	CHECK(root->terminal->coefficients ==
	      nlft_detail::CoefficientRange{.begin = 0, .count = count});

	auto const upper_count = count - count / 2U;
	auto const lower = index.full_inverse_endpoints(upper_count, count / 2U);
	REQUIRE(lower.has_value());
	CHECK(lower->entry->coefficients.begin == upper_count);
	CHECK(lower->terminal->kind == nlft_detail::NodeKind::InverseOutput);
	CHECK(
			lower->terminal->coefficients ==
			nlft_detail::CoefficientRange{.begin = upper_count, .count = count / 2U});
}

TEST_CASE("NLFT executor roots own their inputs and match sequenced results",
          "[unit][nlft][graph][executor][ownership][parity]") {
	auto const gamma = input(17);
	auto const expected_forward = nlft::forward_transform(gamma, -7);
	REQUIRE(expected_forward.has_value());
	auto const expected_inverse =
			nlft::inverse_transform(expected_forward->a, expected_forward->b);
	REQUIRE(expected_inverse.has_value());

	auto forward = nlft::submit_forward_transform(
			hpx::execution::sequenced_executor{}, std::vector<Scalar>{gamma}, -7,
			nlft::Options{});
	auto inverse = nlft::submit_inverse_transform(
			hpx::execution::sequenced_executor{},
			qsp_tools::polynomial::Laurent<Scalar>{expected_forward->a},
			qsp_tools::polynomial::Laurent<Scalar>{expected_forward->b},
			nlft::Options{});

	check_forward_exact(forward.get(), expected_forward);
	check_inverse_exact(inverse.get(), expected_inverse);
}

TEST_CASE(
		"Owned inverse input is conjugate-reflected without replacement storage",
		"[unit][nlft][graph][executor][ownership][inverse]") {
	auto source = qsp_tools::polynomial::Laurent<Scalar>{
			{Scalar{1.0, 2.0}, Scalar{3.0, 4.0}, Scalar{5.0, 6.0}}, -2};
	auto const storage = source.coeffs_dense().data();
	auto transformed = nlft_detail::conjugate_owned(std::move(source));
	REQUIRE(transformed.has_value());
	CHECK(transformed->coeffs_dense().data() == storage);
	CHECK(transformed->allocated_range() == std::pair{0, 2});
	check_polynomial_exact(
			*transformed,
			qsp_tools::polynomial::Laurent<Scalar>{
					{Scalar{5.0, -6.0}, Scalar{3.0, -4.0}, Scalar{1.0, -2.0}}, 0});
}

TEST_CASE("Owned forward roots admit vector capacity rather than logical size",
          "[unit][nlft][graph][executor][ownership][resource]") {
	constexpr auto count = std::size_t{17};
	auto default_coefficients = input(count);
	default_coefficients.reserve(1024);
	auto default_result =
			nlft::submit_forward_transform(hpx::execution::sequenced_executor{},
	                                   std::move(default_coefficients))
					.get();
	REQUIRE(default_result.has_value());

	auto coefficients = input(count);
	coefficients.reserve(1024);
	REQUIRE(coefficients.capacity() >= 1024);
	auto const plan = nlft_detail::make_forward_plan(count, 0, sizeof(Scalar));
	REQUIRE(plan.has_value());
	REQUIRE(coefficients.capacity() * sizeof(Scalar) >
	        plan->requested_workspace_bytes());
	auto exact_coefficients = input(count);
	exact_coefficients.reserve(1024);
	auto const exact_capacity_bytes =
			plan->requested_workspace_bytes() +
			(exact_coefficients.capacity() - count) * sizeof(Scalar);
	auto exact =
			nlft::submit_forward_transform(
					hpx::execution::sequenced_executor{}, std::move(exact_coefficients),
					0, nlft::Options{.max_resident_bytes = exact_capacity_bytes})
					.get();
	REQUIRE(exact.has_value());

	auto under_coefficients = input(count);
	under_coefficients.reserve(1024);
	auto const under_capacity_bytes =
			plan->requested_workspace_bytes() +
			(under_coefficients.capacity() - count) * sizeof(Scalar);
	auto one_under =
			nlft::submit_forward_transform(
					hpx::execution::sequenced_executor{}, std::move(under_coefficients),
					0, nlft::Options{.max_resident_bytes = under_capacity_bytes - 1U})
					.get();
	REQUIRE_FALSE(one_under.has_value());
	CHECK(one_under.error() == nlft::Error::ResourceLimit);

	auto result =
			nlft::submit_forward_transform(
					hpx::execution::sequenced_executor{}, std::move(coefficients), 0,
					nlft::Options{.max_resident_bytes =
	                          plan->requested_workspace_bytes()})
					.get();
	REQUIRE_FALSE(result.has_value());
	CHECK(result.error() == nlft::Error::ResourceLimit);
}

TEST_CASE("NLFT work and resident caps admit exactly and reject one unit under",
          "[unit][nlft][graph][resource][boundary]") {
	constexpr auto count = std::size_t{2049};
	auto const gamma = input(count);
	auto const plan = nlft_detail::make_forward_plan(count, 0, sizeof(Scalar));
	REQUIRE(plan.has_value());

	auto options =
			nlft::Options{.max_work = plan->work(),
	                  .max_resident_bytes = plan->requested_workspace_bytes()};
	auto exact =
			nlft::submit_forward_transform(hpx::execution::sequenced_executor{},
	                                   std::vector<Scalar>{gamma}, 0, options)
					.get();
	REQUIRE(exact.has_value());

	--options.max_work;
	auto work_under =
			nlft::submit_forward_transform(hpx::execution::sequenced_executor{},
	                                   std::vector<Scalar>{gamma}, 0, options)
					.get();
	REQUIRE_FALSE(work_under.has_value());
	CHECK(work_under.error() == nlft::Error::ResourceLimit);

	options.max_work = plan->work();
	--options.max_resident_bytes;
	auto resident_under =
			nlft::submit_forward_transform(hpx::execution::sequenced_executor{},
	                                   std::vector<Scalar>{gamma}, 0, options)
					.get();
	REQUIRE_FALSE(resident_under.has_value());
	CHECK(resident_under.error() == nlft::Error::ResourceLimit);
}

TEST_CASE("Workspace admission failures retain typed terminal evidence",
          "[unit][nlft][graph][workspace][failure][evidence]") {
	auto created =
			nlft_detail::NlftWorkspace<Scalar>::create({.max_resident_bytes = 0});
	REQUIRE(created.has_value());
	auto workspace =
			std::make_shared<nlft_detail::NlftWorkspace<Scalar>>(std::move(*created));
	auto observations = std::make_shared<ObserverState>();
	auto context = graph::make_graph_context(
			hpx::execution::sequenced_executor{},
			graph::RootDescriptor{.domain = 0x57464cU, .instance = 2}, 1, 1, {},
			RecordingObserver{observations});
	REQUIRE(context.has_value());

	auto invoked = false;
	auto const id = nlft_node(17);
	auto result =
			nlft_graph::submit_workspace_leaf(
					*context, workspace, id, graph::SemanticNode::nlft_forward,
					nlft_detail::NlftLaneRequest{.maximum_transform_length = 2,
	                                     .required_transform_lengths = {2}},
					[&invoked](nlft_detail::NlftWorkspace<Scalar>::LaneLease&)
							-> std::expected<int, nlft::Error> {
						invoked = true;
						return 7;
					})
					.get();
	REQUIRE_FALSE(result.has_value());
	REQUIRE(result.error().body_error() != nullptr);
	CHECK(*result.error().body_error() == nlft::Error::ResourceLimit);
	CHECK_FALSE(invoked);

	auto const events = snapshot(observations);
	CHECK(std::ranges::count_if(events, [&](auto const& event) {
					return event.kind == graph::GraphEventKind::task_submit &&
		             event.subject == id;
				}) == 1);
	CHECK(std::ranges::none_of(events, [&](auto const& event) {
		return event.kind == graph::GraphEventKind::task_start &&
		       event.subject == id;
	}));
	CHECK(std::ranges::count_if(events, [&](auto const& event) {
					return event.kind == graph::GraphEventKind::task_finish &&
		             event.subject == id &&
		             event.outcome == graph::GraphEventOutcome::body_failure;
				}) == 1);
	auto const telemetry = workspace->telemetry();
	CHECK(telemetry.active_leases == 0);
	CHECK(telemetry.leased_physical_bytes == 0);
	CHECK(telemetry.pending_requests == 0);
}

TEST_CASE("NLFT coefficient budgets drain queued lanes only after fenv restore",
          "[unit][nlft][graph][workspace][fenv][ordering]") {
	constexpr auto transform_length = std::size_t{2};
	constexpr auto lane_slots = 4U * transform_length;
	constexpr auto lane_bytes = lane_slots * sizeof(Scalar);
	auto environment_owner = FloatingEnvironmentOwner{};
	REQUIRE(std::feclearexcept(FE_ALL_EXCEPT) == 0);
	REQUIRE(std::fesetround(FE_DOWNWARD) == 0);
	auto context = graph::make_graph_context(
			hpx::execution::sequenced_executor{},
			graph::RootDescriptor{.domain = 0x46454eU, .instance = 1}, 1, 1,
			graph::GraphOptions{.transient_workspace_capacity = 0});
	REQUIRE(context.has_value());
	REQUIRE(std::fesetround(FE_UPWARD) == 0);

	auto created = nlft_detail::NlftWorkspace<Scalar>::create(
			{.max_resident_bytes = 2U * lane_bytes});
	REQUIRE(created.has_value());
	auto workspace =
			std::make_shared<nlft_detail::NlftWorkspace<Scalar>>(std::move(*created));
	auto queued_observation = std::optional<hpx::future<std::pair<int, bool>>>{};
	auto body_rounding = std::optional<int>{};
	auto const id = nlft_node(91);
	auto task = nlft_graph::submit_budgeted_workspace_leaf(
			*context, workspace, id, graph::SemanticNode::nlft_forward,
			nlft_detail::NlftLaneRequest{
					.maximum_transform_length = transform_length,
					.required_transform_lengths = {transform_length}},
			lane_slots,
			[&](nlft_detail::NlftWorkspace<Scalar>::LaneLease&,
	        std::shared_ptr<nlft_graph::CoefficientLease<Scalar>> const&)
					-> std::expected<int, nlft::Error> {
				body_rounding = std::fegetround();
				auto waiting = workspace->acquire(transform_length);
				queued_observation.emplace(hpx::dataflow(
						hpx::execution::sequenced_executor{},
						hpx::unwrapping([](auto admitted) {
							return std::pair{std::fegetround(), admitted.has_value()};
						}),
						std::move(waiting)));
				return 7;
			},
			nlft_graph::ResidentFinalizer<Scalar, int>{.retained_bytes = 0});
	auto result = task.get();
	REQUIRE(result.has_value());
	CHECK(result->value == 7);
	REQUIRE(body_rounding.has_value());
	CHECK(*body_rounding == FE_DOWNWARD);
	REQUIRE(queued_observation.has_value());
	auto const [continuation_rounding, admitted] = queued_observation->get();
	CHECK(admitted);
	CHECK(continuation_rounding == FE_UPWARD);
	CHECK(std::fegetround() == FE_UPWARD);
	result = std::unexpected(
			graph::IndexedFailure<nlft::Error>{id, nlft::Error::InvalidInput});
	auto const telemetry = workspace->telemetry();
	CHECK(telemetry.active_coefficient_leases == 0);
	CHECK(telemetry.active_leases == 0);
	CHECK(telemetry.pending_requests == 0);
}

TEST_CASE("Root sealing joins tracked work before publishing typed failure",
          "[unit][nlft][graph][root][lifetime][failure][evidence]") {
	using Result = std::expected<int, nlft::Error>;
	auto observations = std::make_shared<ObserverState>();
	auto context = graph::make_graph_context(
			hpx::execution::sequenced_executor{},
			graph::RootDescriptor{.domain = 0x534541U, .instance = 1}, 1, 1,
			graph::GraphOptions{.transient_workspace_capacity = 1},
			RecordingObserver{observations});
	REQUIRE(context.has_value());
	auto held = context->gate().acquire(1).get();
	REQUIRE(held.has_value());
	auto const root_id = nlft_node(31);
	auto const child_id = nlft_node(32);
	auto seal = nlft_graph::make_root_seal<Result>(*context, root_id);
	auto child_ran = false;
	auto child =
			graph::submit_leaf(*context, child_id, graph::SemanticNode::nlft_forward,
	                       1, [&child_ran]() noexcept -> Result {
													 child_ran = true;
													 return 1;
												 });
	auto root =
			nlft_graph::body_failure_task<int>(root_id, nlft::Error::InvalidInput);
	nlft_graph::bind_graph_root(*context, std::move(root), seal.state,
	                            std::move(seal.construction));
	CHECK_FALSE(seal.public_result.is_ready());
	CHECK_FALSE(child_ran);

	held->release();
	auto result = seal.public_result.get();
	REQUIRE_FALSE(result.has_value());
	CHECK(result.error() == nlft::Error::InvalidInput);
	CHECK(child_ran);
	CHECK(child.get().has_value());
	auto const events = snapshot(observations);
	auto const child_finish =
			event_position(events, graph::GraphEventKind::task_finish, child_id,
	                   graph::SemanticNode::nlft_forward);
	auto const graph_finish =
			event_position(events, graph::GraphEventKind::graph_finish, root_id,
	                   graph::SemanticNode::report_seal);
	REQUIRE(child_finish.has_value());
	REQUIRE(graph_finish.has_value());
	CHECK(*child_finish < *graph_finish);
	CHECK(std::ranges::count_if(events, [&](auto const& event) {
					return event.kind == graph::GraphEventKind::graph_finish &&
		             event.subject == root_id &&
		             event.outcome == graph::GraphEventOutcome::body_failure;
				}) == 1);
	CHECK(std::ranges::none_of(
			events | std::views::drop(*graph_finish + 1U), [](auto const& event) {
				return event.kind == graph::GraphEventKind::task_submit ||
		           event.kind == graph::GraphEventKind::task_start ||
		           event.kind == graph::GraphEventKind::task_finish;
			}));
}

TEST_CASE("Forward NLFT wires fork join merge and releases bounded workspace",
          "[unit][nlft][graph][topology][workspace][forward]") {
	constexpr auto count = std::size_t{2049};
	constexpr auto node_base = std::size_t{4096};
	auto plan = nlft_detail::make_forward_plan(count, 0, sizeof(Scalar));
	REQUIRE(plan.has_value());
	auto placement = nlft_graph::PlanNodePlacement::create(
			*plan, graph::StageId::reconstruction, node_base);
	REQUIRE(placement.has_value());
	auto const placed_node = [](std::size_t ordinal) {
		return graph::NodeId{.stage = graph::StageId::reconstruction,
		                     .index = node_base + ordinal};
	};
	auto state = std::make_shared<ObserverState>();
	auto context = graph::make_graph_context(
			hpx::execution::sequenced_executor{},
			graph::RootDescriptor{.domain = 0x465744U, .instance = count}, 1, 1,
			graph::GraphOptions{.transient_workspace_capacity = 0},
			RecordingObserver{state});
	REQUIRE(context.has_value());

	auto submitted = nlft_graph::submit_forward_graph(
			*context, std::move(*plan), input(count), 0, *placement);
	REQUIRE(submitted.has_value());
	auto completed =
			nlft_graph::project_graph_root(*context, std::move(submitted->root));
	REQUIRE(completed.get().has_value());

	auto const events = snapshot(state);
	auto const left_finish =
			event_position(events, graph::GraphEventKind::task_finish, placed_node(0),
			               graph::SemanticNode::nlft_forward);
	auto const right_finish =
			event_position(events, graph::GraphEventKind::task_finish, placed_node(1),
			               graph::SemanticNode::nlft_forward);
	auto const join_start =
			event_position(events, graph::GraphEventKind::task_start, placed_node(2),
			               graph::SemanticNode::nlft_forward_join);
	auto const join_finish =
			event_position(events, graph::GraphEventKind::task_finish, placed_node(2),
			               graph::SemanticNode::nlft_forward_join);
	auto const merge_start =
			event_position(events, graph::GraphEventKind::task_start, placed_node(3),
			               graph::SemanticNode::nlft_forward);
	REQUIRE(left_finish.has_value());
	REQUIRE(right_finish.has_value());
	REQUIRE(join_start.has_value());
	REQUIRE(join_finish.has_value());
	REQUIRE(merge_start.has_value());
	CHECK(*left_finish < *join_start);
	CHECK(*right_finish < *join_start);
	CHECK(*join_finish < *merge_start);

	auto const edge_count = [&events](auto const subject, auto const peer) {
		return std::ranges::count_if(events, [subject, peer](auto const& event) {
			return event.kind == graph::GraphEventKind::edge &&
			       event.subject == subject && event.peer == peer;
		});
	};
	CHECK(edge_count(placed_node(2), placed_node(0)) == 1);
	CHECK(edge_count(placed_node(2), placed_node(1)) == 1);
	CHECK(edge_count(placed_node(3), placed_node(2)) == 1);

	auto const telemetry = submitted->workspace->telemetry();
	CHECK(telemetry.resident_coefficients_bytes == 0);
	CHECK(telemetry.resident_coefficients_high_water_bytes > 0);
	CHECK(telemetry.active_coefficient_leases == 0);
	CHECK(telemetry.active_leases == 0);
	CHECK(telemetry.leased_physical_bytes == 0);
	CHECK(telemetry.pending_requests == 0);
	CHECK(telemetry.known_high_water_bytes > 0);
	CHECK(telemetry.known_high_water_bytes <=
	      submitted->plan.requested_workspace_bytes());
	CHECK(telemetry.known_resident_bytes <=
	      submitted->plan.admitted_workspace_bytes());
	CHECK(submitted->plan.requested_workspace_bytes() <=
	      24U * count * sizeof(Scalar));
}

TEST_CASE("NLFT plan node placement is checked and separates graph stages",
          "[unit][nlft][graph][topology][placement]") {
	constexpr auto count = std::size_t{2049};
	auto const plan = nlft_detail::make_forward_plan(count, 0, sizeof(Scalar));
	REQUIRE(plan.has_value());
	REQUIRE_FALSE(plan->nodes().empty());

	auto const inverse = nlft_graph::PlanNodePlacement::create(
			*plan, graph::StageId::inverse_nlft, 0);
	auto const reconstruction = nlft_graph::PlanNodePlacement::create(
			*plan, graph::StageId::reconstruction, 0);
	REQUIRE(inverse.has_value());
	REQUIRE(reconstruction.has_value());
	CHECK(nlft_graph::node_id(plan->nodes().front(), *inverse) !=
	      nlft_graph::node_id(plan->nodes().front(), *reconstruction));

	auto const overflow = nlft_graph::PlanNodePlacement::create(
			*plan, graph::StageId::reconstruction,
			std::numeric_limits<std::size_t>::max());
	REQUIRE_FALSE(overflow.has_value());
	CHECK(overflow.error() == nlft::Error::ResourceLimit);
}

TEST_CASE("Singleton forward root records live input and output coefficients",
          "[unit][nlft][graph][workspace][forward][singleton]") {
	constexpr auto count = std::size_t{1};
	constexpr auto planned_bytes = 24U * sizeof(Scalar);
	// The singleton leaf needs only its exact two-coefficient result while the
	// one-coefficient source remains live.
	constexpr auto admitted_peak_bytes = 3U * sizeof(Scalar);
	constexpr auto completed_output_bytes = 2U * sizeof(Scalar);
	auto plan = nlft_detail::make_forward_plan(count, 0, sizeof(Scalar));
	REQUIRE(plan.has_value());
	auto observations = std::make_shared<ObserverState>();
	auto context = graph::make_graph_context(
			hpx::execution::sequenced_executor{},
			graph::RootDescriptor{.domain = 0x534631U, .instance = count}, 1, 1,
			graph::GraphOptions{.transient_workspace_capacity = 0},
			RecordingObserver{observations});
	REQUIRE(context.has_value());

	auto submitted = nlft_graph::submit_forward_graph(*context, std::move(*plan),
	                                                  input(count), 0);
	REQUIRE(submitted.has_value());
	auto const ready = submitted->workspace->telemetry();
	CHECK(ready.resident_coefficients_bytes == completed_output_bytes);
	CHECK(ready.resident_coefficients_high_water_bytes == admitted_peak_bytes);
	CHECK(ready.known_resident_bytes == completed_output_bytes);
	CHECK(ready.known_high_water_bytes == admitted_peak_bytes);
	CHECK(ready.active_coefficient_leases == 1);
	auto completed =
			nlft_graph::project_graph_root(*context, std::move(submitted->root));
	REQUIRE(completed.get().has_value());

	CHECK(submitted->plan.requested_workspace_bytes() == planned_bytes);
	auto const telemetry = submitted->workspace->telemetry();
	CHECK(telemetry.resident_coefficients_bytes == 0);
	CHECK(telemetry.resident_coefficients_high_water_bytes ==
	      admitted_peak_bytes);
	CHECK(telemetry.known_resident_bytes == 0);
	CHECK(telemetry.known_high_water_bytes == admitted_peak_bytes);
	CHECK(telemetry.active_coefficient_leases == 0);
	CHECK(telemetry.active_leases == 0);
}

TEST_CASE("Singleton inverse root records inputs gamma and auxiliary output",
          "[unit][nlft][graph][workspace][inverse][singleton]") {
	constexpr auto count = std::size_t{1};
	constexpr auto planned_bytes = 36U * sizeof(Scalar);
	// The singleton auxiliary pair overlaps the 2N input and preallocated gamma.
	constexpr auto admitted_peak_bytes = 5U * sizeof(Scalar);
	constexpr auto completed_output_bytes = 3U * sizeof(Scalar);
	auto const forward = nlft::forward_transform(input(count));
	REQUIRE(forward.has_value());
	auto plan = nlft_detail::make_inverse_plan(
			count, forward->a.offset(), forward->b.offset(), sizeof(Scalar));
	REQUIRE(plan.has_value());
	auto observations = std::make_shared<ObserverState>();
	auto context = graph::make_graph_context(
			hpx::execution::sequenced_executor{},
			graph::RootDescriptor{.domain = 0x534931U, .instance = count}, 1, 1,
			graph::GraphOptions{.transient_workspace_capacity = 0},
			RecordingObserver{observations});
	REQUIRE(context.has_value());

	auto submitted = nlft_graph::submit_inverse_graph(
			*context, std::move(*plan),
			qsp_tools::polynomial::Laurent<Scalar>{forward->a},
			qsp_tools::polynomial::Laurent<Scalar>{forward->b});
	REQUIRE(submitted.has_value());
	auto const ready = submitted->workspace->telemetry();
	CHECK(ready.resident_coefficients_bytes == completed_output_bytes);
	CHECK(ready.resident_coefficients_high_water_bytes == admitted_peak_bytes);
	CHECK(ready.known_resident_bytes == completed_output_bytes);
	CHECK(ready.known_high_water_bytes == admitted_peak_bytes);
	CHECK(ready.active_coefficient_leases == 2);
	auto completed = nlft_graph::project_inverse_root(
			*context, std::move(submitted->root),
			std::move(submitted->reflection_coefficients));
	REQUIRE(completed.get().has_value());

	CHECK(submitted->plan.requested_workspace_bytes() == planned_bytes);
	auto const telemetry = submitted->workspace->telemetry();
	CHECK(telemetry.resident_coefficients_bytes == 0);
	CHECK(telemetry.resident_coefficients_high_water_bytes ==
	      admitted_peak_bytes);
	CHECK(telemetry.known_resident_bytes == 0);
	CHECK(telemetry.known_high_water_bytes == admitted_peak_bytes);
	CHECK(telemetry.active_coefficient_leases == 0);
	CHECK(telemetry.active_leases == 0);
}

TEST_CASE("Inverse NLFT executes Algorithm 1 edges in strict order",
          "[unit][nlft][graph][topology][workspace][inverse]") {
	constexpr auto count = std::size_t{2049};
	constexpr auto node_base = std::size_t{8192};
	auto const forward = nlft::forward_transform(input(count));
	REQUIRE(forward.has_value());
	auto plan = nlft_detail::make_inverse_plan(
			count, forward->a.offset(), forward->b.offset(), sizeof(Scalar));
	REQUIRE(plan.has_value());
	auto placement = nlft_graph::PlanNodePlacement::create(
			*plan, graph::StageId::inverse_nlft, node_base);
	REQUIRE(placement.has_value());
	auto const placed_node = [](std::size_t ordinal) {
		return graph::NodeId{.stage = graph::StageId::inverse_nlft,
		                     .index = node_base + ordinal};
	};
	auto state = std::make_shared<ObserverState>();
	auto context = graph::make_graph_context(
			hpx::execution::sequenced_executor{},
			graph::RootDescriptor{.domain = 0x494e56U, .instance = count}, 1, 1,
			graph::GraphOptions{.transient_workspace_capacity = 0},
			RecordingObserver{state});
	REQUIRE(context.has_value());

	auto submitted = nlft_graph::submit_inverse_graph(
			*context, std::move(*plan),
			qsp_tools::polynomial::Laurent<Scalar>{forward->a},
			qsp_tools::polynomial::Laurent<Scalar>{forward->b}, false, *placement);
	REQUIRE(submitted.has_value());
	REQUIRE(submitted->plan.nodes().size() == 5);
	auto const terminal = placed_node(submitted->plan.nodes().back().ordinal);
	CHECK(submitted->root.node == terminal);
	auto completed = nlft_graph::project_inverse_root(
			*context, std::move(submitted->root),
			std::move(submitted->reflection_coefficients));
	REQUIRE(completed.get().has_value());

	auto const events = snapshot(state);
	constexpr auto semantics =
			std::array{graph::SemanticNode::nlft_inverse_upper,
	               graph::SemanticNode::nlft_inverse_midpoint,
	               graph::SemanticNode::nlft_inverse_lower,
	               graph::SemanticNode::nlft_inverse_lower,
	               graph::SemanticNode::nlft_inverse_output};
	for (auto const dependency : submitted->plan.dependencies()) {
		CAPTURE(dependency.predecessor, dependency.successor);
		auto const predecessor_finish = event_position(
				events, graph::GraphEventKind::task_finish,
				placed_node(dependency.predecessor), semantics[dependency.predecessor]);
		auto const successor_start = event_position(
				events, graph::GraphEventKind::task_start,
				placed_node(dependency.successor), semantics[dependency.successor]);
		REQUIRE(predecessor_finish.has_value());
		REQUIRE(successor_start.has_value());
		CHECK(*predecessor_finish < *successor_start);
	}

	auto inverse_edges =
			events | std::views::filter([](auto const& event) {
				return event.kind == graph::GraphEventKind::edge &&
		           event.subject.stage == graph::StageId::inverse_nlft;
			});
	auto observed_dependencies = std::vector<nlft_detail::Dependency>{};
	std::ranges::transform(inverse_edges,
	                       std::back_inserter(observed_dependencies),
	                       [](auto const& event) {
													 return nlft_detail::Dependency{
															 .predecessor = event.peer.index - node_base,
															 .successor = event.subject.index - node_base};
												 });
	CHECK(canonical_dependencies(std::move(observed_dependencies)) ==
	      canonical_dependencies(std::vector<nlft_detail::Dependency>{
						submitted->plan.dependencies().begin(),
						submitted->plan.dependencies().end()}));
	CHECK(std::ranges::none_of(events, [](auto const& event) {
		return event.subject.stage == graph::StageId::preparation &&
		       (event.semantic == graph::SemanticNode::nlft_inverse_upper ||
		        event.semantic == graph::SemanticNode::nlft_inverse_midpoint ||
		        event.semantic == graph::SemanticNode::nlft_inverse_lower ||
		        event.semantic == graph::SemanticNode::nlft_inverse_output);
	}));
	auto const graph_finish = std::ranges::find_if(events, [](auto const& event) {
		return event.kind == graph::GraphEventKind::graph_finish;
	});
	REQUIRE(graph_finish != events.end());
	CHECK(graph_finish->subject == terminal);

	auto const telemetry = submitted->workspace->telemetry();
	CHECK(telemetry.resident_coefficients_bytes == 0);
	CHECK(telemetry.resident_coefficients_high_water_bytes > 0);
	CHECK(telemetry.active_coefficient_leases == 0);
	CHECK(telemetry.active_leases == 0);
	CHECK(telemetry.leased_physical_bytes == 0);
	CHECK(telemetry.pending_requests == 0);
	CHECK(telemetry.known_high_water_bytes > 0);
	CHECK(telemetry.known_high_water_bytes <=
	      submitted->plan.requested_workspace_bytes());
	CHECK(telemetry.known_resident_bytes <=
	      submitted->plan.admitted_workspace_bytes());
	CHECK(submitted->plan.requested_workspace_bytes() <=
	      36U * count * sizeof(Scalar));
}

TEST_CASE("Gamma execution omits only root Eq 40 and preserves reflection data",
          "[unit][nlft][graph][gamma][topology][workspace]") {
	constexpr auto count = std::size_t{4098};
	constexpr auto child_count = std::size_t{2049};
	auto const forward = nlft::forward_transform(input(count));
	REQUIRE(forward.has_value());
	auto const full = nlft::inverse_transform(forward->a, forward->b);
	REQUIRE(full.has_value());
	auto const full_plan = nlft_detail::make_inverse_plan(
			count, forward->a.offset(), forward->b.offset(), sizeof(Scalar));
	auto gamma_plan = nlft_detail::make_gamma_plan(
			count, forward->a.offset(), forward->b.offset(), sizeof(Scalar));
	REQUIRE(full_plan.has_value());
	REQUIRE(gamma_plan.has_value());

	auto const output_count = [](auto const& plan) {
		return std::ranges::count(plan.nodes(),
		                          nlft_detail::NodeKind::InverseOutput,
		                          &nlft_detail::PlanNode::kind);
	};
	CHECK(output_count(*full_plan) == output_count(*gamma_plan) + 1);
	CHECK(std::ranges::none_of(gamma_plan->nodes(), [](auto const& node) {
		return node.kind == nlft_detail::NodeKind::InverseOutput &&
		       node.coefficients == nlft_detail::CoefficientRange{0, count};
	}));
	CHECK(std::ranges::count_if(gamma_plan->nodes(), [](auto const& node) {
					return node.kind == nlft_detail::NodeKind::InverseOutput &&
		             (node.coefficients ==
		                  nlft_detail::CoefficientRange{0, child_count} ||
		              node.coefficients ==
		                  nlft_detail::CoefficientRange{child_count, child_count});
				}) == 2);

	auto const index = nlft_graph::PlanNodeIndex::create(gamma_plan->nodes());
	auto const lower = index.full_inverse_endpoints(child_count, child_count);
	REQUIRE(lower.has_value());
	REQUIRE(lower->terminal->kind == nlft_detail::NodeKind::InverseOutput);
	auto const terminal = nlft_graph::node_id(*lower->terminal);
	auto observations = std::make_shared<ObserverState>();
	auto context = graph::make_graph_context(
			hpx::execution::sequenced_executor{},
			graph::RootDescriptor{.domain = 0x47414dU, .instance = count}, 1, 1,
			graph::GraphOptions{.transient_workspace_capacity = 0},
			RecordingObserver{observations});
	REQUIRE(context.has_value());
	auto submitted = nlft_graph::submit_inverse_graph(
			*context, std::move(*gamma_plan),
			qsp_tools::polynomial::Laurent<Scalar>{forward->a},
			qsp_tools::polynomial::Laurent<Scalar>{forward->b}, true);
	REQUIRE(submitted.has_value());
	CHECK(submitted->root.node == terminal);
	auto actual = nlft_graph::project_inverse_root(
										*context, std::move(submitted->root),
										std::move(submitted->reflection_coefficients))
	                  .get();
	REQUIRE(actual.has_value());
	CHECK(actual->reflection_coefficients == full->reflection_coefficients);

	auto const events = snapshot(observations);
	auto graph_finishes =
			events | std::views::filter([](auto const& event) {
				return event.kind == graph::GraphEventKind::graph_finish;
			});
	REQUIRE(std::ranges::distance(graph_finishes) == 1);
	auto const& graph_finish = *graph_finishes.begin();
	CHECK(graph_finish.subject == terminal);
	CHECK(graph_finish.semantic == graph::SemanticNode::report_seal);
	CHECK(graph_finish.outcome == graph::GraphEventOutcome::success);
	auto const telemetry = submitted->workspace->telemetry();
	CHECK(telemetry.resident_coefficients_bytes == 0);
	CHECK(telemetry.resident_coefficients_high_water_bytes > 0);
	CHECK(telemetry.active_coefficient_leases == 0);
	CHECK(telemetry.active_leases == 0);
	CHECK(telemetry.leased_physical_bytes == 0);
	CHECK(telemetry.pending_requests == 0);
	CHECK(telemetry.known_high_water_bytes > 0);
	CHECK(telemetry.known_high_water_bytes <=
	      submitted->plan.requested_workspace_bytes());
	CHECK(telemetry.known_resident_bytes <=
	      submitted->plan.admitted_workspace_bytes());
	CHECK(context->gate().available() == context->gate().capacity());
}

TEST_CASE("Caller-owned HPX execution is deterministic and restores full fenv",
          "[unit][nlft][graph][scheduled][scheduled-parity][deadlock][fenv]") {
	REQUIRE(hpx::get_runtime_ptr() == nullptr);
	auto const workers = scheduled_worker_count();
	REQUIRE((workers == 1 || workers == 2 || workers == 4));
	auto environment_owner = FloatingEnvironmentOwner{};
	auto runtime = RuntimeOwner{workers};
	REQUIRE(runtime.started());
	auto executor = hpx::run_as_hpx_thread([] {
		auto& pool = hpx::resource::get_thread_pool("default");
		return graph::make_scheduled_executor(pool);
	});

	auto const initialized_worker_environments =
			initialize_worker_fenv(executor, workers);
	REQUIRE(initialized_worker_environments.size() == workers);
	REQUIRE(std::ranges::all_of(
			initialized_worker_environments, [&](auto const& observed) {
				return observed == initialized_worker_environments.front();
			}));
	REQUIRE(initialized_worker_environments.front().rounding == FE_UPWARD);
	REQUIRE((initialized_worker_environments.front().flags & FE_ALL_EXCEPT) ==
	        FE_ALL_EXCEPT);

	// Stock HPX may raise sticky arithmetic flags while retiring a recursive
	// future graph after its final callback. Saturating every status bit makes
	// the next-task state a non-clearing oracle for each numerical leaf to
	// restore.
	auto const worker_environments = observe_worker_fenv(executor, workers);
	REQUIRE(worker_environments.size() == workers);
	REQUIRE(std::ranges::all_of(worker_environments, [&](auto const& observed) {
		return observed == worker_environments.front();
	}));
	REQUIRE(worker_environments.front().rounding == FE_UPWARD);
	REQUIRE((worker_environments.front().flags & FE_ALL_EXCEPT) == FE_ALL_EXCEPT);
	{
		auto observations = std::make_shared<FenvEventState>();
		auto plan = nlft_detail::make_forward_plan(2049, 0, sizeof(Scalar), {});
		REQUIRE(plan.has_value());
		auto context = graph::make_graph_context(
				executor,
				graph::GraphDescriptor{.graph_id = graph::GraphId{0xF3A9U},
		                           .requested_workers = workers,
		                           .effective_workers = workers},
				graph::GraphOptions{.transient_workspace_capacity = 0},
				FenvRecordingObserver{observations});
		REQUIRE(context.has_value());
		auto submitted = nlft_graph::submit_forward_graph(
				*context, std::move(*plan), input(2049), 0);
		REQUIRE(submitted.has_value());
		auto completed =
				nlft_graph::project_graph_root(*context, std::move(submitted->root));
		REQUIRE(completed.get().has_value());
		for (auto const& record : snapshot(observations)) {
			if (record.event.kind != graph::GraphEventKind::task_start &&
			    record.event.kind != graph::GraphEventKind::task_finish &&
			    record.event.kind != graph::GraphEventKind::graph_finish) {
				continue;
			}
			CAPTURE(static_cast<int>(record.event.kind),
			        static_cast<int>(record.event.semantic),
			        record.event.subject.index);
			CHECK(record.environment.rounding ==
			      worker_environments.front().rounding);
			CHECK(record.environment.flags == worker_environments.front().flags);
#if defined(__SSE__)
			CHECK(record.environment.mxcsr == worker_environments.front().mxcsr);
#endif
		}
	}

	// The immutable plan is topological authority. A scheduled recursive lower
	// subtree may publish its edges after eager parent edges, so compare keyed
	// edge sets rather than observer arrival order.
	{
		constexpr auto nested_count = std::size_t{4097};
		auto const nested_forward = nlft::forward_transform(input(nested_count));
		REQUIRE(nested_forward.has_value());
		auto nested_plan = nlft_detail::make_inverse_plan(
				nested_count, nested_forward->a.offset(), nested_forward->b.offset(),
				sizeof(Scalar));
		REQUIRE(nested_plan.has_value());
		auto observations = std::make_shared<ObserverState>();
		auto context = graph::make_graph_context(
				executor,
				graph::RootDescriptor{
						.domain = 0x4e4553U, .instance = nested_count, .attempt = workers},
				workers, workers,
				graph::GraphOptions{.transient_workspace_capacity = 0},
				RecordingObserver{observations});
		REQUIRE(context.has_value());
		auto submitted = nlft_graph::submit_inverse_graph(
				*context, std::move(*nested_plan),
				qsp_tools::polynomial::Laurent<Scalar>{nested_forward->a},
				qsp_tools::polynomial::Laurent<Scalar>{nested_forward->b});
		REQUIRE(submitted.has_value());
		auto const terminal = submitted->root.node;
		auto completed = nlft_graph::project_inverse_root(
				*context, std::move(submitted->root),
				std::move(submitted->reflection_coefficients));
		REQUIRE(completed.get().has_value());

		auto const events = snapshot(observations);
		auto observed_dependencies = std::vector<nlft_detail::Dependency>{};
		std::ranges::transform(
				events | std::views::filter([](auto const& event) {
					return event.kind == graph::GraphEventKind::edge &&
			           event.subject.stage == graph::StageId::inverse_nlft;
				}),
				std::back_inserter(observed_dependencies), [](auto const& event) {
					return nlft_detail::Dependency{.predecessor = event.peer.index,
			                                   .successor = event.subject.index};
				});
		CHECK(canonical_dependencies(std::move(observed_dependencies)) ==
		      canonical_dependencies(std::vector<nlft_detail::Dependency>{
							submitted->plan.dependencies().begin(),
							submitted->plan.dependencies().end()}));
		CHECK(std::ranges::none_of(events, [](auto const& event) {
			return event.subject.stage == graph::StageId::preparation &&
			       (event.semantic == graph::SemanticNode::nlft_inverse_upper ||
			        event.semantic == graph::SemanticNode::nlft_inverse_midpoint ||
			        event.semantic == graph::SemanticNode::nlft_inverse_lower ||
			        event.semantic == graph::SemanticNode::nlft_inverse_output);
		}));
		auto graph_finishes =
				events | std::views::filter([](auto const& event) {
					return event.kind == graph::GraphEventKind::graph_finish;
				});
		REQUIRE(std::ranges::distance(graph_finishes) == 1);
		CHECK(graph_finishes.begin()->subject == terminal);
	}

	// 2,049 coefficients cross both frozen serial-work cutoffs, so every worker
	// count exercises recursive continuations rather than only a serial leaf.
	auto const gamma = input(2049);

	REQUIRE(std::feclearexcept(FE_ALL_EXCEPT) == 0);
	REQUIRE(std::fesetround(FE_DOWNWARD) == 0);
	REQUIRE(std::feraiseexcept(FE_INEXACT) == 0);
#if defined(__SSE__)
	constexpr auto flush_to_zero = 1U << 15U;
	_mm_setcsr(_mm_getcsr() & ~flush_to_zero);
#endif
	auto const caller_environment = observe_fenv();

	// The oracle and graph must run under the same non-default root environment.
	// Reinstall it after ordinary sequenced evaluation raises status flags.
	auto const expected = nlft::forward_transform(gamma, -3);
	REQUIRE(expected.has_value());
	auto const expected_inverse =
			nlft::inverse_transform(expected->a, expected->b);
	REQUIRE(expected_inverse.has_value());
	REQUIRE(std::feclearexcept(FE_ALL_EXCEPT) == 0);
	REQUIRE(std::fesetround(FE_DOWNWARD) == 0);
	REQUIRE(std::feraiseexcept(FE_INEXACT) == 0);
#if defined(__SSE__)
	_mm_setcsr(_mm_getcsr() & ~flush_to_zero);
#endif
	CHECK(observe_fenv() == caller_environment);

	auto first = nlft::submit_forward_transform(
			executor, std::vector<Scalar>{gamma}, -3, nlft::Options{});
	auto second = nlft::submit_forward_transform(
			executor, std::vector<Scalar>{gamma}, -3, nlft::Options{});
	CHECK(observe_fenv() == caller_environment);
	auto independent = hpx::async(executor, [] noexcept { return 42; });
	CHECK(independent.get() == 42);
	auto first_result = first.get();
	auto second_result = second.get();
	check_forward_exact(first_result, expected);
	check_forward_exact(second_result, expected);
	CHECK(observe_fenv() == caller_environment);
	auto const forward_worker_environments =
			observe_worker_fenv(executor, workers);
	for (auto const& observed : forward_worker_environments) {
		CHECK(observed.rounding == worker_environments.front().rounding);
		CHECK(observed.flags == worker_environments.front().flags);
#if defined(__SSE__)
		CHECK(observed.mxcsr == worker_environments.front().mxcsr);
#endif
	}

	auto inverse = nlft::submit_inverse_transform(
			executor, qsp_tools::polynomial::Laurent<Scalar>(first_result->a),
			qsp_tools::polynomial::Laurent<Scalar>(first_result->b), nlft::Options{});
	CHECK(observe_fenv() == caller_environment);
	check_inverse_exact(inverse.get(), expected_inverse);
	CHECK(observe_fenv() == caller_environment);
	auto const inverse_worker_environments =
			observe_worker_fenv(executor, workers);
	for (auto const& observed : inverse_worker_environments) {
		CHECK(observed.rounding == worker_environments.front().rounding);
		CHECK(observed.flags == worker_environments.front().flags);
#if defined(__SSE__)
		CHECK(observed.mxcsr == worker_environments.front().mxcsr);
#endif
	}
}
