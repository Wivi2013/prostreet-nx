#pragma once
 



#include <rex/thread.h>
#include <algorithm>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace nfsps::native {

class ParallelFor {
 public:
   
  using Part = void (*)(void* context, size_t begin, size_t end);

  explicit ParallelFor(uint32_t helpers) {
    for (uint32_t i = 0; i < helpers; ++i) {
      auto thread = rex::thread::Thread::Create({256 * 1024, false, 0}, [this]() { Helper(); });
      if (!thread) break;
      thread->set_name("NFSPS Helper " + std::to_string(i));
      threads_.push_back(std::move(thread));
    }
  }
  ~ParallelFor() {
    {
      std::lock_guard lock(mutex_);
      stop_ = true;
    }
    wake_.notify_all();
    for (auto& thread : threads_)
      rex::thread::Wait(thread.get(), false, std::chrono::milliseconds(1000));
  }
  ParallelFor(const ParallelFor&) = delete;
  ParallelFor& operator=(const ParallelFor&) = delete;

  uint32_t helpers() const { return uint32_t(threads_.size()); }
  uint64_t runs() const { return runs_; }
  uint64_t helper_parts() const { return helper_parts_; }

   

  void Run(size_t count, size_t min_part, size_t align, Part fn, void* context) {
    const size_t workers = threads_.size() + 1;
    align = std::max<size_t>(align, 1);
    size_t parts = std::min(workers, std::max<size_t>(1, count / std::max<size_t>(min_part, 1)));
    if (parts <= 1 || threads_.empty()) {
      if (count) fn(context, 0, count);
      return;
    }
    size_t step = (count + parts - 1) / parts;
    step = (step + align - 1) / align * align;
    parts = (count + step - 1) / step;
    {
      std::lock_guard lock(mutex_);
      fn_ = fn; context_ = context; count_ = count; step_ = step;
      parts_ = parts; next_ = 0; done_ = 0;
      ++generation_; ++runs_;
    }
    wake_.notify_all();
    std::unique_lock lock(mutex_);
    while (next_ < parts_) {
      const size_t part = next_++;
      lock.unlock();
      RunPart(part);
      lock.lock();
      ++done_;
    }
    finished_.wait(lock, [&] { return done_ == parts_; });
    fn_ = nullptr;
  }

 private:
  void RunPart(size_t part) {
    const size_t begin = part * step_;
    const size_t end = std::min(count_, begin + step_);
    if (begin < end) fn_(context_, begin, end);
  }
  void Helper() {
    std::unique_lock lock(mutex_);
    uint64_t seen = 0;
    for (;;) {
      wake_.wait(lock, [&] { return stop_ || (generation_ != seen && fn_ && next_ < parts_); });
      if (stop_) return;
      seen = generation_;
      while (fn_ && next_ < parts_) {
        const size_t part = next_++;
        ++helper_parts_;
        lock.unlock();
        RunPart(part);
        lock.lock();
        if (++done_ == parts_) finished_.notify_one();
      }
    }
  }

  std::vector<std::unique_ptr<rex::thread::Thread>> threads_;
  std::mutex mutex_;
  std::condition_variable wake_, finished_;
  Part fn_ = nullptr;
  void* context_ = nullptr;
  size_t count_ = 0, step_ = 0, parts_ = 0, next_ = 0, done_ = 0;
  uint64_t generation_ = 0, runs_ = 0, helper_parts_ = 0;
  bool stop_ = false;
};

}   
