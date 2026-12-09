#pragma once
#include "capture_stream.h"
#include <atomic>
#include <condition_variable>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <rex/graphics/register_file.h>
#include <rex/graphics/pipeline/shader/shader.h>

namespace nfsps::native {
class FrameCapture {
 public:
  enum State : uint32_t { Idle, Armed, Recording, Pending, Writing, Complete, Failed };
  explicit FrameCapture(std::filesystem::path directory, bool probe);
  ~FrameCapture();
  bool Arm();
  void Packet(const uint8_t* ring, uint32_t capacity, uint32_t start, uint32_t dwords);
  void ShaderLoaded(rex::graphics::Shader* shader, uint32_t guest);
  void ShaderUnloaded(const rex::graphics::Shader* shader);
  void Swap(const rex::graphics::RegisterFile& regs, rex::graphics::Shader* vs,
            rex::graphics::Shader* ps, uint32_t frame, uint32_t ptr, uint32_t w, uint32_t h);
  void BeginProbe(const rex::graphics::RegisterFile& regs);
  void Draw(const rex::graphics::RegisterFile& regs, rex::graphics::Shader* vs,
            rex::graphics::Shader* ps, uint32_t primitive, uint32_t count,
            uint32_t index_base, uint32_t index_bytes, uint32_t index_format,
            uint32_t index_endian, bool major_explicit, uint8_t* physical_base);
  void Copy(const rex::graphics::RegisterFile& regs);
  void StopUnsupported(uint32_t reason);
  bool WaitForWriter();
  State state() const { return state_.load(std::memory_order_acquire); }
  size_t captured_bytes() const { return published_bytes_.load(std::memory_order_relaxed); }
 private:
  void Start(const rex::graphics::RegisterFile&, rex::graphics::Shader*, rex::graphics::Shader*,
             uint32_t, uint32_t, uint32_t, uint32_t);
  void Registers(const rex::graphics::RegisterFile& regs, bool initial);
  void Shader(rex::graphics::Shader* shader);
  void Memory(uint32_t kind, uint32_t address, size_t size, uint8_t* physical_base);
  void Finish();
  void Writer();
  std::filesystem::path directory_;
  const bool probe_;
  CaptureStream stream_;
  std::atomic<State> state_{Idle};
  std::atomic<size_t> published_bytes_{0};
  std::array<uint32_t, rex::graphics::RegisterFile::kRegisterCount> previous_{};
  std::vector<uint32_t> changed_;
  std::unordered_map<const rex::graphics::Shader*, uint32_t> shader_addresses_;
  std::unordered_set<uint64_t> shaders_seen_;
  std::unordered_set<uint64_t> memory_seen_;
  size_t memory_bytes_ = 0;
  std::array<uint8_t, 64 * 1024> memory_scratch_{};
  std::mutex mutex_;
  std::condition_variable ready_, finished_;
  std::optional<std::vector<uint8_t>> job_;
  bool stop_ = false;
  std::thread writer_;
};
void PublishCapture(FrameCapture* capture);
}   
