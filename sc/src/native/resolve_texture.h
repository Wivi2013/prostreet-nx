#pragma once

#include <rex/graphics/xenos.h>
#include <cstdint>
#include <cstring>
#include <span>

namespace nfsps::native {

struct ResolvedTextureLayout {
  uint32_t width, height;
  rex::graphics::xenos::Endian endian;
  bool swap_red_blue;

  bool Matches(const rex::graphics::xenos::xe_gpu_texture_fetch_t& fetch) const {
    namespace xenos = rex::graphics::xenos;
    constexpr uint32_t rgba = (1 << 3) | (2 << 6) | (3 << 9);
    constexpr uint32_t bgra = 2 | (1 << 3) | (3 << 9);
    return fetch.type == xenos::FetchConstantType::kTexture &&
        fetch.dimension == xenos::DataDimension::k2DOrStacked && fetch.tiled &&
        !fetch.stacked && !fetch.packed_mips && !fetch.mip_min_level &&
        !fetch.mip_max_level && !fetch.exp_adjust && !fetch.num_format &&
        fetch.sign_x == xenos::TextureSign::kUnsigned && fetch.sign_y == xenos::TextureSign::kUnsigned &&
        fetch.sign_z == xenos::TextureSign::kUnsigned && fetch.sign_w == xenos::TextureSign::kUnsigned &&
        fetch.format == xenos::TextureFormat::k_8_8_8_8 && fetch.endianness == endian &&
        (fetch.pitch << 5) == width && fetch.size_2d.width + 1u == width &&
        fetch.size_2d.height + 1u == height && fetch.swizzle == (swap_red_blue ? bgra : rgba);
  }
};

 

class ResolveMirrorComparison {
 public:
  explicit ResolveMirrorComparison(std::span<const uint8_t> expected) : remaining_(expected) {}

  static void Visit(void* context, const uint8_t* bytes, size_t size) {
    auto& self = *static_cast<ResolveMirrorComparison*>(context);
    if (!self.equal_) return;
    self.equal_ = size <= self.remaining_.size() &&
        std::memcmp(bytes, self.remaining_.data(), size) == 0;
    if (self.equal_) self.remaining_ = self.remaining_.subspan(size);
  }

  bool matches() const { return equal_ && remaining_.empty(); }

 private:
  std::span<const uint8_t> remaining_;
  bool equal_ = true;
};

}   
