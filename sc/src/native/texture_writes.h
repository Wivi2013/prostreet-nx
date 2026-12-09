#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace nfsps::native {

struct TextureByteRange {
  uint32_t begin = 0;
  uint32_t end = 0;
};

 












class TextureWrites {
 public:
  static constexpr uint32_t kPhysicalSize = 0x20000000;
  static constexpr uint32_t kPageShift = 12;
  static constexpr uint32_t kBlockShift = 16;
  static constexpr uint32_t kPagesPerBlock = 1u << (kBlockShift - kPageShift);

   
  void SetPaged(bool paged) {
    if (paged == paged_) return;
    paged_ = paged;
    if (paged_) {
      pages_.assign(kPhysicalSize >> kPageShift, 0);
      blocks_.assign(kPhysicalSize >> kBlockShift, 0);
      paged_since_ = position_;
    } else {
      pages_ = {};
      blocks_ = {};
    }
  }
  bool paged() const { return paged_; }

  bool Record(uint32_t address, uint32_t bytes) {
    if (!bytes || address >= kPhysicalSize || bytes > kPhysicalSize - address) return false;
    writes_[position_++ % writes_.size()] = {address, address + bytes};
    if (paged_) {
       

      const uint64_t stamp = position_;
      const uint32_t first = address >> kPageShift, last = (address + bytes - 1) >> kPageShift;
      for (uint32_t page = first; page <= last; ++page) pages_[page] = stamp;
      for (uint32_t block = first / kPagesPerBlock; block <= last / kPagesPerBlock; ++block)
        blocks_[block] = stamp;
    }
    return true;
  }

  uint64_t position() const { return position_; }

  bool Unchanged(uint64_t position, std::span<const TextureByteRange> texture) const {
    ++queries_;
    if (position > position_) {++failed_history_; return false;}
    if (position == position_) return true;
    if (paged_) {
      if (position < paged_since_) {++failed_history_; return false;}
      for (const auto& range : texture) {
        if (range.end <= range.begin) continue;
        const uint32_t first = range.begin >> kPageShift;
        const uint32_t last = (std::min(range.end, kPhysicalSize) - 1) >> kPageShift;
        for (uint32_t block = first / kPagesPerBlock; block <= last / kPagesPerBlock; ++block) {
          if (blocks_[block] <= position) continue;
          const uint32_t begin = std::max(first, block * kPagesPerBlock);
          const uint32_t end = std::min(last, block * kPagesPerBlock + kPagesPerBlock - 1);
          for (uint32_t page = begin; page <= end; ++page)
            if (pages_[page] > position) {++failed_overlap_; return false;}
        }
      }
      return true;
    }
    if (position_ - position > writes_.size()) {++failed_history_; return false;}
    for (; position < position_; ++position) {
      const auto& write = writes_[position % writes_.size()];
      for (const auto& range : texture) {
        if (write.begin < range.end && range.begin < write.end) {++failed_overlap_; return false;}
      }
    }
    return true;
  }

   


  uint64_t queries() const { return queries_; }
  uint64_t failed_overlap() const { return failed_overlap_; }
  uint64_t failed_history() const { return failed_history_; }

 private:
  std::array<TextureByteRange, 128> writes_{};
  uint64_t position_ = 0;
  bool paged_ = false;
  uint64_t paged_since_ = 0;
  std::vector<uint64_t> pages_;    
  std::vector<uint64_t> blocks_;   
  mutable uint64_t queries_ = 0, failed_overlap_ = 0, failed_history_ = 0;
};

}   
