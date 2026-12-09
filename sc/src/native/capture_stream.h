 

#pragma once
#include <array>
#include <algorithm>
#include <bit>
#include <cstdint>
#include <cstring>
#include <span>
#include <vector>

namespace nfsps::native {
enum class Event : uint32_t {
  Begin = 1, Registers = 2, Packet = 3, Shader = 4, Draw = 5,
  Resolve = 6, Swap = 7, Memory = 8, Unsupported = 9, End = 10,
  OriginalShader = 11, IdentityStats = 12,
};
enum CaptureFlag : uint32_t { Truncated = 1, Unsupported = 2, MissingMemory = 4, MissingIdentity = 8 };

class CaptureStream {
 public:
  static constexpr size_t kLimit = 16 * 1024 * 1024;
  explicit CaptureStream(size_t limit = kLimit) : limit_(std::clamp(limit, size_t(256), kLimit)) {
    bytes_.reserve(limit_);
  }
  void Begin(uint32_t backend, uint32_t frame, uint32_t ptr, uint32_t w, uint32_t h) {
    static_assert(std::endian::native == std::endian::little);
    bytes_.clear(); records_ = flags_ = 0; open_ = true;
    const uint8_t magic[] = {'N','P','S','G','P','U','0','1'};
    bytes_.insert(bytes_.end(), std::begin(magic), std::end(magic));
    for (uint32_t x : {1u, 0x45410822u, backend, 0u, 0u, 0u}) AppendWord(x);
    const uint32_t words[] = {frame, ptr, w, h};
    Words(Event::Begin, words);
  }
  bool Record(Event kind, std::span<const uint8_t> prefix,
              std::span<const uint8_t> first = {}, std::span<const uint8_t> second = {}) {
    if (!open_ || (flags_ & Truncated)) return false;
    if (bytes_.size() > limit_ - 136) { flags_ |= Truncated; return false; }
    const size_t available = limit_ - bytes_.size() - 128 - 8;
    if (prefix.size() > available || first.size() > available - prefix.size() ||
        second.size() > available - prefix.size() - first.size()) {
      flags_ |= Truncated; return false;
    }
    const size_t n = prefix.size() + first.size() + second.size();
    AppendWord(uint32_t(kind)); AppendWord(uint32_t(n));
    for (auto part : {prefix, first, second}) bytes_.insert(bytes_.end(), part.begin(), part.end());
    ++records_;
    return true;
  }
  bool Words(Event kind, std::span<const uint32_t> words) {
    return Record(kind, {reinterpret_cast<const uint8_t*>(words.data()), words.size_bytes()});
  }
  void Mark(uint32_t flags) { flags_ |= flags; }
  void Finish() {
    if (!open_) return;
    open_ = false;
    const uint32_t final[] = {flags_, records_};
     
    AppendWord(uint32_t(Event::End)); AppendWord(sizeof(final));
    for (auto word : final) AppendWord(word);
    ++records_;
    std::memcpy(bytes_.data() + 20, &flags_, 4);
    std::memcpy(bytes_.data() + 24, &records_, 4);
  }
  size_t size() const { return bytes_.size(); }
  uint32_t flags() const { return flags_; }
  uint32_t records() const { return records_; }
  std::vector<uint8_t> Take() { return std::move(bytes_); }
 private:
  void AppendWord(uint32_t x) {
    const auto* p = reinterpret_cast<const uint8_t*>(&x);
    bytes_.insert(bytes_.end(), p, p + 4);
  }
  size_t limit_;
  uint32_t records_ = 0, flags_ = 0;
  bool open_ = false;
  std::vector<uint8_t> bytes_;
};
}   
