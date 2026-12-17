#include <kimia/JobSystem.h>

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
  // No pool lock is held while replacing a caller-owned future. In particular,
  // destroying a previous future produced by std::async may itself block.
  out = std::move(result);
  ready_.notify_one();
  return true;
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
