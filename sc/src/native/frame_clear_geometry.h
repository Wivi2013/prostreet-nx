#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace nfsps::native {

struct ClearRectangle {
  int32_t left, top, right, bottom;
};

 


inline bool GetClearRectangle(const std::array<std::array<float, 2>, 3>& positions,
                              const ClearRectangle& scissor, bool multisampled,
                              ClearRectangle& result) {
  result = {};
  for (const auto& position : positions) {
    for (float coordinate : position) {
      if (!std::isfinite(coordinate) || std::abs(coordinate) > 32768.0f) return false;
    }
  }

  const auto [left, right] = std::minmax({positions[0][0], positions[1][0], positions[2][0]});
  const auto [top, bottom] = std::minmax({positions[0][1], positions[1][1], positions[2][1]});
  if (left == right || top == bottom) return true;
  unsigned corners = 0;
  for (const auto& [x, y] : positions) {
    if ((x != left && x != right) || (y != top && y != bottom)) return false;
    const unsigned corner = 1u << ((x == right ? 1 : 0) + (y == bottom ? 2 : 0));
    if (corners & corner) return false;
    corners |= corner;
  }

   

  if (multisampled && (std::trunc(left) != left || std::trunc(right) != right ||
                       std::trunc(top) != top || std::trunc(bottom) != bottom)) return false;
  const auto edge = [](float value) { return int32_t(std::ceil(value - 0.5f)); };
  result = {std::max(scissor.left, edge(left)), std::max(scissor.top, edge(top)),
            std::min(scissor.right, edge(right)), std::min(scissor.bottom, edge(bottom))};
  if (result.left >= result.right || result.top >= result.bottom) result = {};
  return true;
}

}  
