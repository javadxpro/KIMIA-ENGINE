#include <kimia/JobSystem.h>
#include <kimia_test.h>

#include <atomic>
#include <chrono>
#include <future>
#include <stdexcept>
#include <thread>
#include <vector>

namespace {
using namespace std::chrono_literals;
}

KIMIA_TEST(jobs_validation_and_future_exception) {
  bool badWorkers = false;
  bool badCapacity = false;
  bool tooMany = false;
  try { kimia::JobSystem pool(0, 1); } catch (const std::invalid_argument&) { badWorkers = true; }
  try { kimia::JobSystem pool(1, 0); } catch (const std::invalid_argument&) { badCapacity = true; }
  try { kimia::JobSystem pool(65, 1); } catch (const std::invalid_argument&) { tooMany = true; }
  KIMIA_REQUIRE(badWorkers && badCapacity && tooMany);
  kimia::JobSystem pool(2, 10);
  KIMIA_REQUIRE(pool.workerCount() == 2U && pool.queueCapacity() == 10U);
  std::future<void> future;
  KIMIA_REQUIRE(pool.trySubmit([] { throw std::runtime_error("job failure"); }, future));
  bool sawException = false;
  try { future.get(); } catch (const std::runtime_error&) { sawException = true; }
  KIMIA_REQUIRE(sawException);
  std::atomic<int> count{0};
  KIMIA_REQUIRE(pool.trySubmit([&] { ++count; }, future));
  future.get();
  KIMIA_REQUIRE(count == 1);
}

KIMIA_TEST(jobs_bounded_queue_rejection_and_drain) {
  std::promise<void> entered;
  std::promise<void> release;
  const auto gate = release.get_future().share();
  kimia::JobSystem pool(1, 1);
  std::future<void> first, second;
  const bool acceptedFirst = pool.trySubmit([&] { entered.set_value(); gate.wait_for(5s); }, first);
  const bool enteredInTime = entered.get_future().wait_for(5s) == std::future_status::ready;
  std::atomic<int> count{0};
  const bool acceptedSecond = pool.trySubmit([&] { ++count; }, second);
  std::promise<void> prior;
  prior.set_value();
  auto unchanged = prior.get_future();
  const bool acceptedThird = pool.trySubmit([&] { count += 100; }, unchanged);
  const bool acceptedEmpty = pool.trySubmit({}, unchanged);
  const bool preserved = unchanged.valid();
  release.set_value();
  KIMIA_REQUIRE(acceptedFirst && enteredInTime && acceptedSecond && !acceptedThird && !acceptedEmpty && preserved);
  unchanged.get();
  KIMIA_REQUIRE(pool.shutdown());
  first.get();
  second.get();
  KIMIA_REQUIRE(count == 1 && pool.shutdown());
  KIMIA_REQUIRE(!pool.trySubmit([] {}, unchanged) && !unchanged.valid());
}

KIMIA_TEST(jobs_destructor_drains_accepted_work) {
  std::atomic<int> finished{0};
  std::vector<std::future<void>> futures;
  {
    kimia::JobSystem pool(3, 100);
    for (int i = 0; i < 80; ++i) {
      std::future<void> future;
      KIMIA_REQUIRE(pool.trySubmit([&] { ++finished; }, future));
      futures.push_back(std::move(future));
    }
  }
  KIMIA_REQUIRE(finished == 80);
  for (auto& future : futures) future.get();
}

KIMIA_TEST(jobs_worker_shutdown_is_rejected_including_other_pool) {
  kimia::JobSystem other(1, 4);
  kimia::JobSystem pool(1, 4);
  std::atomic<bool> sameResult{true}, otherResult{true};
  std::future<void> future;
  KIMIA_REQUIRE(pool.trySubmit([&] { sameResult = pool.shutdown(); otherResult = other.shutdown(); }, future));
  future.get();
  KIMIA_REQUIRE(!sameResult && !otherResult);
  KIMIA_REQUIRE(pool.shutdown() && other.shutdown());
}

KIMIA_TEST(jobs_fifo_with_single_worker) {
  std::promise<void> entered, release;
  const auto gate = release.get_future().share();
  std::vector<int> order;
  kimia::JobSystem pool(1, 8);
  std::future<void> first;
  const bool firstAccepted = pool.trySubmit([&] { entered.set_value(); gate.wait_for(5s); }, first);
  const bool started = entered.get_future().wait_for(5s) == std::future_status::ready;
  std::vector<std::future<void>> futures(3);
  bool accepted = true;
  for (int i = 0; i < 3; ++i) {
    accepted = pool.trySubmit([&, i] { order.push_back(i); }, futures[static_cast<std::size_t>(i)]) && accepted;
  }
  release.set_value();
  KIMIA_REQUIRE(firstAccepted && started && accepted);
  first.get();
  for (auto& future : futures) future.get();
  KIMIA_REQUIRE(order == std::vector<int>({0, 1, 2}));
}

KIMIA_TEST(jobs_wakes_worker_before_replacing_async_future) {
  std::promise<void> done;
  auto signal = done.get_future();
  auto oldFuture = std::async(std::launch::async, [&] { signal.wait_for(5s); });
  kimia::JobSystem pool(1, 4);
  const auto start = std::chrono::steady_clock::now();
  const bool accepted = pool.trySubmit([&] { done.set_value(); }, oldFuture);
  const auto elapsed = std::chrono::steady_clock::now() - start;
  KIMIA_REQUIRE(accepted && elapsed < 4s);
  oldFuture.get();
}

KIMIA_TEST(jobs_parallel_for_covers_all_indices_and_empty_input) {
  kimia::JobSystem pool(4, 2);
  std::vector<int> values(101, 0);
  pool.parallelFor(values.size(), [&](std::size_t index) { values[index] += 1; });
  for (int value : values) KIMIA_REQUIRE(value == 1);
  pool.parallelFor(0, {});
  bool threw = false;
  try { pool.parallelFor(1, {}); } catch (const std::invalid_argument&) { threw = true; }
  KIMIA_REQUIRE(threw);
  KIMIA_REQUIRE(pool.shutdown());
  pool.parallelFor(values.size(), [&](std::size_t index) { values[index] += 1; });
  for (int value : values) KIMIA_REQUIRE(value == 2);
}

KIMIA_TEST(jobs_parallel_for_nested_worker_runs_inline_without_deadlock) {
  kimia::JobSystem pool(1, 4);
  kimia::JobSystem other(1, 4);
  std::atomic<int> done{0};
  std::future<void> future;
  KIMIA_REQUIRE(pool.trySubmit([&] {
    pool.parallelFor(7, [&](std::size_t) { ++done; });
    other.parallelFor(5, [&](std::size_t) { ++done; });
  }, future));
  KIMIA_REQUIRE(future.wait_for(5s) == std::future_status::ready);
  future.get();
  KIMIA_REQUIRE(done == 12);
}

KIMIA_TEST(jobs_parallel_for_queue_full_falls_back_to_caller) {
  std::promise<void> entered, release;
  const auto gate = release.get_future().share();
  kimia::JobSystem pool(1, 1);
  std::future<void> blocked, queued;
  const bool first = pool.trySubmit([&] { entered.set_value(); gate.wait_for(5s); }, blocked);
  const bool started = entered.get_future().wait_for(5s) == std::future_status::ready;
  const bool second = pool.trySubmit([] {}, queued);
  const auto caller = std::this_thread::get_id();
  std::atomic<bool> onCaller{true};
  std::atomic<int> completed{0};
  pool.parallelFor(3, [&](std::size_t) { if (std::this_thread::get_id() != caller) onCaller = false; ++completed; });
  release.set_value();
  KIMIA_REQUIRE(first && started && second && onCaller && completed == 3);
  blocked.get();
  queued.get();
}

KIMIA_TEST(jobs_parallel_for_waits_for_other_chunks_on_exception) {
  kimia::JobSystem pool(2, 4);
  std::atomic<int> secondChunk{0};
  bool caught = false;
  try {
    pool.parallelFor(8, [&](std::size_t index) {
      if (index == 0U) throw std::runtime_error("test exception");
      if (index >= 4U) ++secondChunk;
    });
  } catch (const std::runtime_error&) { caught = true; }
  KIMIA_REQUIRE(caught && secondChunk == 4);
}

KIMIA_TEST(jobs_multiple_producers_racing_shutdown) {
  for (int iteration = 0; iteration < 12; ++iteration) {
    kimia::JobSystem pool(3, 1024);
    std::atomic<int> accepted{0}, executed{0};
    std::future<void> initial;
    KIMIA_REQUIRE(pool.trySubmit([&] { ++executed; }, initial));
    ++accepted;
    std::promise<void> start;
    const auto gate = start.get_future().share();
    std::vector<std::thread> producers;
    for (int p = 0; p < 4; ++p) {
      producers.emplace_back([&] {
        gate.wait();
        for (int i = 0; i < 100; ++i) {
          std::future<void> result;
          if (pool.trySubmit([&] { ++executed; }, result)) ++accepted;
        }
      });
    }
    start.set_value();
    KIMIA_REQUIRE(pool.shutdown());
    for (auto& producer : producers) producer.join();
    KIMIA_REQUIRE(accepted == executed);
  }
}
