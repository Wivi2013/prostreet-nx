#pragma once
#include <cstdint>
#include <cstddef>
namespace nfsps::native {
 
inline constexpr uint64_t kShaderAbiTag = 0x34A1BF2A9F6798A4ull;
inline constexpr uint32_t kFogVaryingLocation = 18;
 

inline constexpr uint64_t kFrameShaderAbiTag = 0x310A642DEB4BB5B7ull;
struct ShaderPushConstants { uint64_t vertex, pixel, shared; };
static_assert(sizeof(ShaderPushConstants) == 24);
}
