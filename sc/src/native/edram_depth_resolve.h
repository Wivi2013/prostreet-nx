#pragma once

#include <cstdint>

namespace nfsps::native {

struct DepthResolveRect {
  uint32_t x, y, width, height;
};

 
inline DepthResolveRect DepthRectInSamples(DepthResolveRect rect, uint32_t samples) {
  const uint32_t sx = samples == 4 ? 2 : 1;
  const uint32_t sy = samples >= 2 ? 2 : 1;
  return {rect.x * sx, rect.y * sy, rect.width * sx, rect.height * sy};
}

inline bool ProjectUniformDepthRect(DepthResolveRect cleared, uint32_t source_samples,
                                    DepthResolveRect requested, uint32_t requested_samples,
                                    DepthResolveRect& source_rect) {
  const auto known = DepthRectInSamples(cleared, source_samples);
  const auto needed = DepthRectInSamples(requested, requested_samples);
  if (needed.x < known.x || needed.y < known.y ||
      needed.x + needed.width > known.x + known.width ||
      needed.y + needed.height > known.y + known.height) {
    return false;
  }
  const auto scale = DepthRectInSamples({0, 0, 1, 1}, source_samples);
  if (needed.x % scale.width || needed.width % scale.width ||
      needed.y % scale.height || needed.height % scale.height) {
    return false;
  }
  source_rect = {needed.x / scale.width, needed.y / scale.height,
                 needed.width / scale.width, needed.height / scale.height};
  return true;
}

constexpr uint32_t PackDepthStencil(uint32_t depth, uint8_t stencil) {
  return (depth << 8) | stencil;
}

inline float DepthStencilUnorm(uint32_t packed) {
  return float(packed >> 8) / 16777215.0f;
}

}
