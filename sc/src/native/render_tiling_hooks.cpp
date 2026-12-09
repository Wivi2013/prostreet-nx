 

























#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/ppc.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>

REXCVAR_DEFINE_BOOL(nfsps_render_single_tile, true, "GPU",
                    "Draw the scene in one 1280x736 pass without MSAA (game AA mode 2) "
                    "instead of 3 predicated tiles with 4x MSAA. Needs a restart.");

REXCVAR_DEFINE_INT32(nfsps_cubemap_faces_per_frame, 1, "GPU",
                     "Faces of the car reflection cube (views 41-46) redrawn per frame, rotating so every "
                     "face is refreshed (0-5); -1 or 6 = game behaviour (all six every frame)");

REXCVAR_DEFINE_INT32(nfsps_shadow_update_every, 2, "GPU",
                     "Run the game's shadow-map pass (82263AA0) on 1 of every N calls; the other frames keep "
                     "the previous map (1 = game behaviour, 1-4; split screen always runs it)");

 
extern std::atomic<uint32_t> rex_guest_vdswap_count;

REX_EXTERN(__imp__sub_82271910);
REX_EXTERN(__imp__sub_82276BB0);
REX_EXTERN(__imp__sub_822846E0);
REX_EXTERN(__imp__sub_8225CA98);
REX_EXTERN(__imp__sub_82260588);
REX_EXTERN(__imp__sub_8228B910);
REX_EXTERN(__imp__sub_82284F70);
REX_EXTERN(__imp__sub_82263AA0);

namespace {
constexpr uint32_t kRenderer = 0x82BFD644;       
constexpr uint32_t kDevice = 0x82BFD760;         
constexpr uint32_t kDeviceFlagByte = 0x82BFD3EA;   
constexpr uint32_t kDeviceField = 11844;
constexpr uint32_t kDeviceFieldMask = 0x3F800000;
constexpr uint32_t kDeviceFieldMode2 = 0x05000000;
constexpr uint32_t kModes = 6, kSingle = 2;
constexpr uint32_t kTiles = 4, kWidth = 28, kHeight = 52, kMsaa = 76, kRectsA = 100, kRectsB = 484;

std::atomic<bool> g_table_equalized{false};
std::atomic<uint32_t> g_requested{0};   
std::atomic<uint32_t> g_force_logs{0};

uint32_t Read32(const uint8_t* base, uint32_t a) {
  const uint8_t* p = base + a;
  return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | p[3];
}
void Write32(uint8_t* base, uint32_t a, uint32_t v) {
  uint8_t* p = base + a;
  p[0] = uint8_t(v >> 24); p[1] = uint8_t(v >> 16); p[2] = uint8_t(v >> 8); p[3] = uint8_t(v);
}
bool Enabled() { return REXCVAR_GET(nfsps_render_single_tile); }
bool Forcing() { return Enabled() && g_table_equalized.load(std::memory_order_acquire); }

 

uint32_t ForceSingle(uint8_t* base, const char* where) {
  if (!Forcing()) return 0;
  const uint32_t obj = Read32(base, kRenderer);
  if (!obj) return 0;
  const uint32_t mode = Read32(base, obj);
  if (mode < 3 || mode >= kModes) return 0;
  Write32(base, obj, kSingle);
  g_requested.store(mode, std::memory_order_relaxed);
  if (g_force_logs.fetch_add(1, std::memory_order_relaxed) < 16)
    REXLOG_INFO("[tiling] {}: game chose AA mode {} ({} tiles); using mode 2 (1 pass, 1x)", where, mode,
                mode == 3 ? 2 : mode == 4 ? 3 : 4);
  return mode;
}

 






constexpr uint32_t kViews = 0x83045580, kViewBytes = 112, kViewId = 8, kViewActive = 12;
constexpr uint32_t kFirstFace = 41, kFaces = 6;
 
bool g_cube_layout_checked = false, g_cube_layout_ok = false, g_cube_modified = false;
uint32_t g_cube_game_mask = 0, g_cube_written_mask = 0, g_cube_frame = ~0u;
std::atomic<uint32_t> g_cube_logs{0};

uint32_t FaceActive(uint32_t face) { return kViews + (kFirstFace + face) * kViewBytes + kViewActive; }
uint32_t ReadFaceMask(const uint8_t* base) {
  uint32_t mask = 0;
  for (uint32_t f = 0; f < kFaces; ++f)
    if (base[FaceActive(f)]) mask |= 1u << f;
  return mask;
}
void WriteFaceMask(uint8_t* base, uint32_t mask) {
  for (uint32_t f = 0; f < kFaces; ++f) base[FaceActive(f)] = (mask >> f) & 1;
}

 
void LimitCubeFaces(uint8_t* base) {
  if (!g_cube_layout_checked) {
    g_cube_layout_checked = true;
    g_cube_layout_ok = true;
    for (uint32_t f = 0; f < kFaces; ++f)
      if (Read32(base, kViews + (kFirstFace + f) * kViewBytes + kViewId) != kFirstFace + f) g_cube_layout_ok = false;
    if (g_cube_layout_ok)
      REXLOG_INFO("[cubemap] views 41-46 found at {:08X}; faces per frame: {}", kViews + kFirstFace * kViewBytes,
                  REXCVAR_GET(nfsps_cubemap_faces_per_frame));
    else
      REXLOG_WARN("[cubemap] view ids at {:08X} are not 41-46; reflection cube left as is",
                  kViews + kFirstFace * kViewBytes);
  }
  if (!g_cube_layout_ok) return;
  const int32_t k = REXCVAR_GET(nfsps_cubemap_faces_per_frame);
  const uint32_t current = ReadFaceMask(base);
   
  if (!g_cube_modified || current != g_cube_written_mask) g_cube_game_mask = current;
  if (k < 0 || k >= int32_t(kFaces)) {
    if (g_cube_modified) {
      WriteFaceMask(base, g_cube_game_mask);
      g_cube_modified = false;
    }
    return;
  }
  const uint32_t frame = rex_guest_vdswap_count.load(std::memory_order_relaxed);
  if (g_cube_modified && frame == g_cube_frame && current == g_cube_written_mask) return;   
  uint32_t faces[kFaces], n = 0;
  for (uint32_t f = 0; f < kFaces; ++f)
    if (g_cube_game_mask & (1u << f)) faces[n++] = f;
  uint32_t mask = 0;
  if (n) {
    const uint32_t take = std::min<uint32_t>(uint32_t(k), n);
    const uint32_t start = uint32_t((uint64_t(frame) * take) % n);
    for (uint32_t i = 0; i < take; ++i) mask |= 1u << faces[(start + i) % n];
  }
  WriteFaceMask(base, mask);
  g_cube_written_mask = mask;
  g_cube_modified = true;
  g_cube_frame = frame;
  if (g_cube_logs.fetch_add(1, std::memory_order_relaxed) < 12)
    REXLOG_INFO("[cubemap] frame {}: game faces {:02X}, drawing {:02X}", frame, g_cube_game_mask, mask);
}
}   

 
REX_EXTERN(sub_82271910) {
  const uint32_t obj = ctx.r3.u32;
  if (Enabled() && obj) {
    auto row = [&](uint32_t m) {
      return std::array<uint32_t, 4>{Read32(base, obj + kTiles + 4 * m), Read32(base, obj + kWidth + 4 * m),
                                     Read32(base, obj + kHeight + 4 * m), Read32(base, obj + kMsaa + 4 * m)};
    };
    const auto single = row(kSingle);
    if (single[0] == 1 && single[1] == 1280 && single[2] == 736 && single[3] == 0) {
      for (uint32_t m = 3; m < kModes; ++m) {
        const auto old = row(m);
        Write32(base, obj + kTiles + 4 * m, single[0]);
        Write32(base, obj + kWidth + 4 * m, single[1]);
        Write32(base, obj + kHeight + 4 * m, single[2]);
        Write32(base, obj + kMsaa + 4 * m, single[3]);
        std::memmove(base + obj + kRectsA + 64 * m, base + obj + kRectsA + 64 * kSingle, 64);
        std::memmove(base + obj + kRectsB + 64 * m, base + obj + kRectsB + 64 * kSingle, 64);
        REXLOG_INFO("[tiling] AA mode {}: {} tile(s) {}x{} MSAA {} -> 1 tile 1280x736 MSAA 0", m, old[0], old[1],
                    old[2], old[3]);
      }
      g_table_equalized.store(true, std::memory_order_release);
    } else {
      REXLOG_WARN("[tiling] AA mode 2 is not 1 tile 1280x736 1x ({} tiles {}x{} MSAA {}); tiling left as is",
                  single[0], single[1], single[2], single[3]);
    }
  }
  __imp__sub_82271910(ctx, base);
}

 
REX_EXTERN(sub_82276BB0) {
  const uint32_t desc = ctx.r5.u32;
  static std::atomic<uint32_t> logs{0};
  if (desc && logs.fetch_add(1, std::memory_order_relaxed) < 48)
    REXLOG_INFO("[tiling] set registered: {}x{} MSAA {} tiling {} tiles {}", Read32(base, desc + 8),
                Read32(base, desc + 12), Read32(base, desc + 36), base[desc + 41], Read32(base, desc + 204));
  __imp__sub_82276BB0(ctx, base);
}

 
REX_EXTERN(sub_822846E0) {
  __imp__sub_822846E0(ctx, base);
  if (!ForceSingle(base, "video mode")) g_requested.store(0, std::memory_order_relaxed);
}

 


REX_EXTERN(sub_8225CA98) {
  __imp__sub_8225CA98(ctx, base);
  if (!ForceSingle(base, "mode switch")) {
    g_requested.store(0, std::memory_order_relaxed);   
    return;
  }
  const uint32_t device = Read32(base, kDevice);
  if (!device || base[kDeviceFlagByte]) return;
  const uint32_t old = Read32(base, device + kDeviceField);
  const uint32_t now = (old & ~kDeviceFieldMask) | kDeviceFieldMode2;
  Write32(base, device + kDeviceField, now);
  static std::atomic<uint32_t> logs{0};
  if (logs.fetch_add(1, std::memory_order_relaxed) < 8)
    REXLOG_INFO("[tiling] device+11844 {:08X} -> {:08X} (game's mode-2 value)", old, now);
}

 
REX_EXTERN(sub_82260588) {
  ForceSingle(base, "scene bind");
  __imp__sub_82260588(ctx, base);
}

 






std::atomic<uint64_t> g_shadow_calls{0}, g_shadow_skips{0};
REX_EXTERN(sub_82263AA0) {
  const int32_t every = std::clamp(REXCVAR_GET(nfsps_shadow_update_every), 1, 4);
  const uint64_t call = g_shadow_calls.fetch_add(1, std::memory_order_relaxed);
  if (every > 1 && ctx.r4.u8 == 0 && call % uint64_t(every) != 0) {
    const uint64_t skips = g_shadow_skips.fetch_add(1, std::memory_order_relaxed) + 1;
    if (skips <= 4 || skips % 1000 == 0)
      REXLOG_INFO("[shadow] pass skipped: {} of {} calls (update every {})", skips, call + 1, every);
    return;
  }
  __imp__sub_82263AA0(ctx, base);
}

 

REX_EXTERN(sub_82284F70) {
  __imp__sub_82284F70(ctx, base);
  LimitCubeFaces(base);
}

 

REX_EXTERN(sub_8228B910) {
  const uint32_t requested = g_requested.load(std::memory_order_relaxed);
  const uint32_t obj = Read32(base, kRenderer);
  const bool swap = Forcing() && requested && obj && Read32(base, obj) == kSingle;
  if (swap) Write32(base, obj, requested);
  __imp__sub_8228B910(ctx, base);
  if (swap) Write32(base, obj, kSingle);
}
