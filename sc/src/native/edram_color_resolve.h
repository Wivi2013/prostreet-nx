#pragma once

#include <cstddef>
#include <cstdint>

namespace nfsps::native {

 
constexpr bool ClearCoversColorTiles(uint32_t clear_pitch_tiles, uint32_t clear_sample_rows,
                                    uint32_t old_pitch_tiles, uint32_t old_sample_rows,
                                    uint32_t tile_height, uint32_t tiles_available) {
  const uint32_t cleared_tiles = clear_pitch_tiles * (clear_sample_rows / tile_height);
  const uint32_t old_tiles = old_pitch_tiles * ((old_sample_rows + tile_height - 1) / tile_height);
  return cleared_tiles >= old_tiles && cleared_tiles <= tiles_available;
}

 

inline bool SplitColorResolveRows(uint32_t overwritten_rows, uint32_t old_height,
                                  uint32_t resolve_height, uint32_t& overlay_height) {
  if (!overwritten_rows || (overwritten_rows & 1) ||
      overwritten_rows / 2 > resolve_height || resolve_height > old_height) {
    return false;
  }
  overlay_height = overwritten_rows / 2;
  return true;
}

inline void ResolveColorRows2x(uint8_t* rgba, uint32_t width, uint32_t height) {
  const size_t stride = size_t(width) * 4;
  for (uint32_t y = 0; y < height; ++y) {
    auto* output = rgba + size_t(y) * stride;
    const auto* first = rgba + size_t(y) * 2 * stride;
    const auto* second = first + stride;
    for (size_t x = 0; x < stride; ++x) {
      const unsigned sum = unsigned(first[x]) + second[x];
       
      output[x] = uint8_t((sum + ((sum >> 1) & 1)) >> 1);
    }
  }
}

}
