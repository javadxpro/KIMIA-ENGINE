#include <kimia/JobSystem.h>

#include <algorithm>
#include <exception>
#include <stdexcept>
#include <utility>

namespace kimia {

thread_local const JobSystem* JobSystem::currentWorker_ = nullptr;

JobSystem::JobSystem(std::size_t workerCount, std::size_t queueCapacity)
    : workerCount_(workerCount), queueCapacity_(queueCapacity) {
  if (workerCount == 0U || workerCount > 64U || queueCapacity == 0U) {
    throw std::invalid_argument("invalid job system size");
  }
  workers_.reserve(workerCount);
  try {
    for (std::size_t i = 0; i < workerCount; ++i) workers_.emplace_back(&JobSystem::run, this);
  } catch (...) {
    {
      std::lock_guard<std::mutex> lock(mutex_);
      stopping_ = true;
    }
    ready_.notify_all();
    for (auto& worker : workers_) worker.join();
    throw;
  }
}

JobSystem::~JobSystem() {
  // Destruction on a pool worker cannot join safely or preserve object life.
  if (!shutdown()) std::terminate();
}

bool JobSystem::trySubmit(std::function<void()> job, std::future<void>& out) {
  if (!job) return false;
  std::packaged_task<void()> task(std::move(job));
  std::future<void> result = task.get_future();
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (stopping_ || queue_.size() >= queueCapacity_) return false;
    queue_.push_back(std::move(task));
  }
  // Wake workers first: destroying a caller's previous std::async future may
  // block, and that async task could be waiting for the newly enqueued job.
  ready_.notify_one();
  out = std::move(result);
  return true;
}

void JobSystem::parallelFor(std::size_t count, const std::function<void(std::size_t)>& function) {
  if (count == 0U) return;
  if (!function) throw std::invalid_argument("empty parallelFor callable");
  if (currentWorker_ != nullptr) {
    for (std::size_t i = 0; i < count; ++i) function(i);
    return;
  }
  const std::size_t chunks = std::min(count, workerCount_);
  std::vector<std::future<void>> futures(chunks);
  struct JoinOnExit {
    std::vector<std::future<void>>& futures;
    ~JoinOnExit() {
      for (auto& future : futures) if (future.valid()) future.wait();
    }
  } join{futures};
  std::exception_ptr failure;
  std::size_t begin = 0U;
  const std::size_t base = count / chunks;
  const std::size_t remainder = count % chunks;
  for (std::size_t chunk = 0; chunk < chunks; ++chunk) {
    const std::size_t end = begin + base + (chunk < remainder ? 1U : 0U);
    auto runChunk = [&function, begin, end] {
      for (std::size_t i = begin; i < end; ++i) function(i);
    };
    if (!trySubmit(runChunk, futures[chunk])) {
      try {
        runChunk();
      } catch (...) {
        if (!failure) failure = std::current_exception();
      }
    }
    begin = end;
  }
  for (auto& future : futures) {
    if (!future.valid()) continue;
    try {
      future.get();
    } catch (...) {
      if (!failure) failure = std::current_exception();
    }
  }
  if (failure) std::rethrow_exception(failure);
}

bool JobSystem::shutdown() {
  if (currentWorker_ != nullptr) return false;
  std::lock_guard<std::mutex> shutdownLock(shutdownMutex_);
  {
    std::lock_guard<std::mutex> lock(mutex_);
    stopping_ = true;
  }
  ready_.notify_all();
  for (auto& worker : workers_) {
    if (worker.joinable()) worker.join();
  }
  return true;
}

void JobSystem::run() {
  currentWorker_ = this;
  for (;;) {
    std::packaged_task<void()> job;
    {
      std::unique_lock<std::mutex> lock(mutex_);
      ready_.wait(lock, [this] { return stopping_ || !queue_.empty(); });
      if (queue_.empty()) break;
      job = std::move(queue_.front());
      queue_.pop_front();
    }
    job();  // packaged_task stores user exceptions in its future
  }
  currentWorker_ = nullptr;
}

}  // namespace kimia
