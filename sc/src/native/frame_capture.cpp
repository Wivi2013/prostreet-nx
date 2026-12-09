#include "frame_capture.h"
#include "original_shaders.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <system_error>
#include <rex/logging.h>

extern "C" void* RexGmShadowFor(uint64_t address);

namespace nfsps::native {
namespace {
std::mutex published_mutex;
FrameCapture* published = nullptr;
constexpr size_t kMemoryBudget = 4 * 1024 * 1024;
constexpr size_t kResourceLimit = 64 * 1024;
}

void PublishCapture(FrameCapture* capture) {
  std::lock_guard lock(published_mutex);
  published = capture;
}

FrameCapture::FrameCapture(std::filesystem::path directory, bool probe)
    : directory_(std::move(directory)), probe_(probe) {
  changed_.reserve(previous_.size() * 2 + 1);
  shaders_seen_.reserve(256);
  memory_seen_.reserve(4096);
  shader_addresses_.reserve(4096);
  writer_ = std::thread(&FrameCapture::Writer, this);
  PublishCapture(this);
}

FrameCapture::~FrameCapture() {
  {
    std::lock_guard lock(published_mutex);
    if (published == this) published = nullptr;
  }
  {
    std::lock_guard lock(mutex_);
    stop_ = true;
  }
  ready_.notify_one();
  if (writer_.joinable()) writer_.join();
}

bool FrameCapture::Arm() {
  State expected = Idle;
  if (!state_.compare_exchange_strong(expected, Armed)) return false;
  REXLOG_INFO("NFSPS GPU capture armed: next complete guest swap interval (one per launch)");
  return true;
}

void FrameCapture::Packet(const uint8_t* ring, uint32_t capacity, uint32_t start,
                          uint32_t dwords) {
  if (state() != Recording) return;
  if (!ring || start >= capacity || dwords > capacity / 4) {
    stream_.Mark(Truncated); return;
  }
  const uint32_t bytes = dwords * 4;
  const uint32_t first = std::min(bytes, capacity - start);
  const uint32_t meta[] = {capacity, start, dwords};
  stream_.Record(Event::Packet,
      {reinterpret_cast<const uint8_t*>(meta), sizeof(meta)},
      {ring + start, first}, {ring, bytes - first});
}

void FrameCapture::ShaderLoaded(rex::graphics::Shader* shader, uint32_t guest) {
  if (!shader) return;
  if (shader_addresses_.size() < 4096 || shader_addresses_.contains(shader))
    shader_addresses_[shader] = guest;
  if (state() == Recording) Shader(shader);
}

void FrameCapture::ShaderUnloaded(const rex::graphics::Shader* shader) {
  shader_addresses_.erase(shader);
}

void FrameCapture::Shader(rex::graphics::Shader* shader) {
  if (!shader) return;
  const uint64_t hash = shader->ucode_data_hash();
  const uint64_t key = hash ^ (uint64_t(shader->type()) << 63);
  if (shaders_seen_.contains(key)) return;
  if (shaders_seen_.size() >= 256) { stream_.Mark(Truncated); return; }
  shaders_seen_.insert(key);
  auto address = shader_addresses_.find(shader);
   
  const uint32_t meta[] = {uint32_t(shader->type()),
      address == shader_addresses_.end() ? 0u : address->second,
      uint32_t(hash), uint32_t(hash >> 32), uint32_t(shader->ucode_dword_count()), 1};
  stream_.Record(Event::Shader,
      {reinterpret_cast<const uint8_t*>(meta), sizeof(meta)},
      {reinterpret_cast<const uint8_t*>(shader->ucode_dwords()),
       shader->ucode_dword_count() * 4});
}

void FrameCapture::Registers(const rex::graphics::RegisterFile& regs, bool initial) {
  changed_.clear();
  changed_.push_back(initial ? 1u : 0u);
  for (uint32_t i = 0; i < previous_.size(); ++i) {
    if (initial || previous_[i] != regs.values[i]) {
      changed_.push_back(i); changed_.push_back(regs.values[i]);
      previous_[i] = regs.values[i];
    }
  }
  if (changed_.size() > 1) stream_.Words(Event::Registers, changed_);
}

void FrameCapture::Start(const rex::graphics::RegisterFile& regs,
    rex::graphics::Shader* vs, rex::graphics::Shader* ps,
    uint32_t frame, uint32_t ptr, uint32_t w, uint32_t h) {
  stream_.Begin(probe_ ? 1 : 0, frame, ptr, w, h);
  Registers(regs, true);
  AppendOriginalShaders(stream_);
  Shader(vs); Shader(ps);
  state_.store(Recording, std::memory_order_release);
}

void FrameCapture::Swap(const rex::graphics::RegisterFile& regs,
    rex::graphics::Shader* vs, rex::graphics::Shader* ps,
    uint32_t frame, uint32_t ptr, uint32_t w, uint32_t h) {
  if (state() == Armed) { Start(regs, vs, ps, frame, ptr, w, h); return; }
  if (state() != Recording) return;
  Registers(regs, false);
  const uint32_t words[] = {frame, ptr, w, h};
  stream_.Words(Event::Swap, words);
  Finish();
}

void FrameCapture::BeginProbe(const rex::graphics::RegisterFile& regs) {
  Start(regs, nullptr, nullptr, 0, 0, 0, 0);
}

void FrameCapture::Memory(uint32_t kind, uint32_t address, size_t requested,
                          uint8_t* physical_base) {
   

  address &= 0x1FFFFFFF;
  const size_t size = std::min({requested, kResourceLimit, size_t(0x20000000 - address)});
  if (!size) return;
  const uint64_t key = (uint64_t(address) << 32) | uint32_t(size);
  if (memory_seen_.contains(key)) return;
  if (memory_seen_.size() >= 4096 || size > kMemoryBudget - memory_bytes_) {
    stream_.Mark(MissingMemory); return;
  }
  memory_seen_.insert(key);
  size_t copied = 0;
  while (copied < size) {
    const uint64_t window = reinterpret_cast<uint64_t>(physical_base) + address + copied;
    const auto* shadow = static_cast<const uint8_t*>(RexGmShadowFor(window));
    if (!shadow) break;
    const size_t part = std::min(size - copied, size_t(4096 - (window & 4095)));
    std::memcpy(memory_scratch_.data() + copied, shadow, part);
    copied += part;
  }
  if (copied != requested) stream_.Mark(MissingMemory);
  const uint32_t meta[] = {kind, address, uint32_t(requested), uint32_t(copied)};
  stream_.Record(Event::Memory,
      {reinterpret_cast<const uint8_t*>(meta), sizeof(meta)}, {memory_scratch_.data(), copied});
  memory_bytes_ += copied;
}

void FrameCapture::Draw(const rex::graphics::RegisterFile& regs,
    rex::graphics::Shader* vs, rex::graphics::Shader* ps,
    uint32_t primitive, uint32_t count, uint32_t index_base, uint32_t index_bytes,
    uint32_t index_format, uint32_t index_endian, bool major_explicit, uint8_t* physical_base) {
  if (state() != Recording) return;
  Registers(regs, false); Shader(vs); Shader(ps);
  const uint64_t v = vs ? vs->ucode_data_hash() : 0;
  const uint64_t p = ps ? ps->ucode_data_hash() : 0;
  const uint32_t words[] = {primitive, count, index_base, index_bytes, index_format,
      index_endian, uint32_t(v), uint32_t(v >> 32), uint32_t(p), uint32_t(p >> 32),
      uint32_t(major_explicit)};
  stream_.Words(Event::Draw, words);
  Memory(0, index_base, index_bytes, physical_base);
  for (uint32_t group = 0; group < 32; ++group) {
     

    if (regs.GetTextureFetch(group).type == rex::graphics::xenos::FetchConstantType::kTexture)
      continue;
    for (uint32_t lane = 0; lane < 3; ++lane) {
      const auto fetch = regs.GetVertexFetch(group * 3 + lane);
      if (fetch.type == rex::graphics::xenos::FetchConstantType::kVertex)
        Memory(1, fetch.address << 2, size_t(fetch.size) << 2, physical_base);
    }
  }
}

void FrameCapture::Copy(const rex::graphics::RegisterFile& regs) {
  if (state() != Recording) return;
  Registers(regs, false);
  stream_.Words(Event::Resolve, {});
}

void FrameCapture::StopUnsupported(uint32_t reason) {
  if (state() != Recording) return;
  stream_.Mark(Unsupported);
  stream_.Words(Event::Unsupported, {&reason, 1});
  Finish();
}

void FrameCapture::Finish() {
  stream_.Finish();
  published_bytes_.store(stream_.size(), std::memory_order_relaxed);
  {
    std::lock_guard lock(mutex_);
    job_ = stream_.Take();
    state_.store(Pending, std::memory_order_release);
  }
  ready_.notify_one();
}

bool FrameCapture::WaitForWriter() {
  std::unique_lock lock(mutex_);
  return finished_.wait_for(lock, std::chrono::seconds(10), [this] {
    return state() == Complete || state() == Failed;
  }) && state() == Complete;
}

void FrameCapture::Writer() {
  std::unique_lock lock(mutex_);
  for (;;) {
    ready_.wait(lock, [this] { return stop_ || job_.has_value(); });
    if (!job_) return;
    auto bytes = std::move(*job_); job_.reset();
    state_.store(Writing, std::memory_order_release);
    lock.unlock();
    bool ok = false;
    std::filesystem::path target;
    try {
      std::filesystem::create_directories(directory_);
      for (uint32_t n = 1; n <= 9999; ++n) {
        char name[40]; std::snprintf(name, sizeof(name), "frame-%04u.npsgpu", n);
        target = directory_ / name;
        auto temporary = target; temporary += ".tmp";
        if (std::filesystem::exists(target) || std::filesystem::exists(temporary)) continue;
        if (FILE* file = std::fopen(temporary.string().c_str(), "wb")) {
          ok = std::fwrite(bytes.data(), 1, bytes.size(), file) == bytes.size();
          if (std::fflush(file)) ok = false;
          if (std::fclose(file)) ok = false;
          if (ok) std::filesystem::rename(temporary, target);
        }
        break;
      }
    } catch (const std::exception& e) {
      ok = false;
      REXLOG_ERROR("NFSPS GPU capture writer: {}", e.what());
    }
    if (ok) REXLOG_INFO("NFSPS GPU capture SAVED: {} ({} bytes)", target.string(), bytes.size());
    else REXLOG_ERROR("NFSPS GPU capture FAILED; inspect captures/*.tmp and SD free space");
    lock.lock();
    state_.store(ok ? Complete : Failed, std::memory_order_release);
    finished_.notify_all();
  }
}
}   

extern "C" void RexSwitchCaptureFrame() {
  std::lock_guard lock(nfsps::native::published_mutex);
  if (auto* capture = nfsps::native::published) capture->Arm();
}
