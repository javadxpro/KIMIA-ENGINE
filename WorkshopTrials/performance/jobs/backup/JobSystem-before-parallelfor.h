#pragma once

#include <condition_variable>
#include <cstddef>
#include <deque>
#include <functional>
#include <future>
#include <mutex>
#include <thread>
#include <vector>

namespace kimia {

// Explicitly owned, bounded FIFO worker pool for independent CPU jobs.
// No thread is started until constructed; it is not enabled by default.
// Each accepted job runs once and its future propagates its exception.
// The queue capacity counts waiting jobs, not jobs already executing.
//
// Submission never waits for queue space. trySubmit returns false when the
// queue is full, stopping, or the callable is empty, leaving out unchanged.
// Allocation/copy errors can still throw. The caller owns synchronization and
// lifetime of everything referenced by a job. Do not call graphics APIs on a
// worker unless that API/context explicitly permits it.
//
// shutdown drains accepted jobs and joins workers; it may block indefinitely
// if a job does not finish. It returns false without action from ANY JobSystem
// worker, to avoid worker self-join and cross-pool shutdown deadlocks. Never
// destroy a JobSystem from a JobSystem worker, or race destruction with calls.
// Jobs must not wait for jobs queued to the same saturated pool (or form
// cross-pool wait cycles); this pool does not implement work stealing or
// dependency scheduling. Execution/completion order is not deterministic.
class JobSystem final {
 public:
  // workerCount: 1..64; queueCapacity: >= 1. Invalid sizes throw
  // std::invalid_argument; failure to start threads joins those already started.
  explicit JobSystem(std::size_t workerCount, std::size_t queueCapacity);
  ~JobSystem();
  JobSystem(const JobSystem&) = delete;
  JobSystem& operator=(const JobSystem&) = delete;
  JobSystem(JobSystem&&) = delete;
  JobSystem& operator=(JobSystem&&) = delete;

  bool trySubmit(std::function<void()> job, std::future<void>& out);
  bool shutdown();
  std::size_t workerCount() const noexcept { return workerCount_; }
  std::size_t queueCapacity() const noexcept { return queueCapacity_; }

 private:
  void run();
  static thread_local const JobSystem* currentWorker_;

  const std::size_t workerCount_;
  const std::size_t queueCapacity_;
  std::mutex mutex_;
  std::condition_variable ready_;
  std::deque<std::packaged_task<void()>> queue_;
  bool stopping_ = false;
  std::mutex shutdownMutex_;
  std::vector<std::thread> workers_;
};

}  // namespace kimia
