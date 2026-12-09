 
#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/memory/utils.h>
#include <rex/ppc.h>

#include "nfsps_vp6_native.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <mutex>
#include <unordered_map>

REXCVAR_DEFINE_STRING(nfsps_vp6_capture_dir, "", "Diagnostics",
                     "Capture at most three original 1280x720 VP6 YUV frames");

REX_EXTERN(__imp__sub_8283ACB0);
REX_EXTERN(__imp__sub_8283AC10);

 
extern std::atomic<uint32_t> rex_guest_movie_frames;

namespace {
struct Stream {
  uint32_t frame = 0;
  std::array<uint8_t, 32> packet_prefix{};
  uint32_t captured_frame = 0;
};
std::mutex capture_mutex;
std::unordered_map<uint32_t, Stream> streams;
unsigned captures = 0;

 
bool Readable(uint8_t* base, uint32_t address, uint64_t size) {
  if (!address || !size || uint64_t(address) + size > 0x100000000ull) return false;
  const auto page_size = rex::memory::page_size();
  const auto begin = reinterpret_cast<uintptr_t>(base + address);
  const auto end = begin + size;
  for (auto page = begin & ~(page_size - 1); page < end; page += page_size) {
    size_t length = 0;
    rex::memory::PageAccess access{};
    if (!rex::memory::QueryProtect(reinterpret_cast<void*>(page), length, access) ||
        !(static_cast<unsigned>(access) &
          static_cast<unsigned>(rex::memory::PageAccess::kReadOnly))) return false;
  }
  return true;
}

uint32_t ReadBE(uint8_t* base, uint32_t address) {
  const auto* p = base + address;
  return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) |
         (uint32_t(p[2]) << 8) | p[3];
}

void Capture(uint8_t* base, uint32_t decoder, uint32_t descriptor,
             const std::string& directory) {
  std::lock_guard lock(capture_mutex);
  if (captures >= 3 || !Readable(base, descriptor, 40)) return;
  const auto found = streams.find(decoder);
  if (found == streams.end()) return;
  auto& stream = found->second;
  const auto frame = stream.frame;
  if ((frame != 1 && frame != 2 && frame != 90) || stream.captured_frame == frame) return;
  std::array<uint32_t, 10> d{};
  for (unsigned i = 0; i < d.size(); ++i) d[i] = ReadBE(base, descriptor + i * 4);
   
  if (d[0] != 1280 || d[1] != 720 || d[3] != 640 || d[4] != 360 ||
      d[2] < 1280 || d[2] > 8192 || d[5] < 640 || d[5] > 4096) {
    REXLOG_WARN("VP6 capture rejected descriptor {:08X}: {}x{}, strides {}/{}",
                descriptor, d[0], d[1], d[2], d[5]);
    stream.captured_frame = frame;
    return;
  }
  for (unsigned plane = 0; plane < 3; ++plane) {
    const auto width = plane ? d[3] : d[0];
    const auto height = plane ? d[4] : d[1];
    const auto stride = plane ? d[5] : d[2];
    if (!Readable(base, d[6 + plane], uint64_t(height - 1) * stride + width)) return;
  }
  try {
    const auto stem = std::to_string(decoder) + "-frame-" + std::to_string(frame);
    std::filesystem::create_directories(directory);
    std::ofstream pixels(std::filesystem::path(directory) / (stem + ".yuv"), std::ios::binary);
    for (unsigned plane = 0; plane < 3; ++plane) {
      const auto width = plane ? d[3] : d[0];
      const auto height = plane ? d[4] : d[1];
      const auto stride = plane ? d[5] : d[2];
      for (unsigned row = 0; row < height; ++row)
        pixels.write(reinterpret_cast<char*>(base + d[6 + plane] + row * stride), width);
    }
    pixels.close();
    std::ofstream metadata(std::filesystem::path(directory) / (stem + ".txt"));
    metadata << "decoder=" << decoder << "\nframe=" << frame << "\ndescriptor=" << descriptor;
    for (unsigned i = 0; i < d.size(); ++i) metadata << "\nfield" << i << '=' << d[i];
    metadata << "\npacket_prefix=" << std::hex << std::setfill('0');
    for (auto byte : stream.packet_prefix) metadata << std::setw(2) << unsigned(byte);
    metadata << '\n';
    metadata.close();
    stream.captured_frame = frame;
    if (pixels && metadata) {
      ++captures;
      REXLOG_INFO("VP6 captured {} (1280x720 YUV420P before GPU upload)", stem);
    } else {
      REXLOG_ERROR("VP6 capture could not write {}", stem);
    }
  } catch (const std::exception& e) {
    stream.captured_frame = frame;
    REXLOG_ERROR("VP6 capture failed: {}", e.what());
  }
}
}   

REX_EXTERN(sub_8283ACB0) {
  const auto directory = REXCVAR_GET(nfsps_vp6_capture_dir);
  if (!directory.empty()) {
    std::lock_guard lock(capture_mutex);
    if (captures < 3) {
      auto& stream = streams[ctx.r3.u32];
      ++stream.frame;
      if (Readable(base, ctx.r4.u32, stream.packet_prefix.size()))
        std::memcpy(stream.packet_prefix.data(), base + ctx.r4.u32, stream.packet_prefix.size());
    }
  }
   
  if (nfsps_vp6::Decode(ctx, base)) return;
  __imp__sub_8283ACB0(ctx, base);
}

REX_EXTERN(sub_8283AC10) {
  const auto decoder = ctx.r3.u32;
  const auto descriptor = ctx.r4.u32;
  __imp__sub_8283AC10(ctx, base);
  rex_guest_movie_frames.fetch_add(1, std::memory_order_relaxed);
  const auto directory = REXCVAR_GET(nfsps_vp6_capture_dir);
  if (!directory.empty()) Capture(base, decoder, descriptor, directory);
}
