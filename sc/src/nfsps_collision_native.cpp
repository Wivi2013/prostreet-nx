 

























#include <algorithm>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>

#include <rex/ppc.h>

 

#ifndef NFSPS_COLLISION_TEST
#include <rex/cvar.h>
#include <rex/logging.h>

REXCVAR_DEFINE_INT32(nfsps_collision_native, 3, "Performance",
                     "Triangle-strip ground query sub_82703630 (main thread): 0 = recompiled, 1 = native "
                     "(bit-identical), 2 = validate every call, 3 = guarded (validate the first calls and 1 in 1024, "
                     "else native)");

REX_EXTERN(__imp__sub_82703630);
#endif

namespace {

#if REX_PLATFORM_WIN32 || (REX_PLATFORM_MAC && REX_ARCH_ARM64)
constexpr bool kPhysicalOffset = true;
#else
constexpr bool kPhysicalOffset = false;
#endif
inline uint8_t* Guest(uint8_t* base, uint32_t address) {
  return base + address + ((kPhysicalOffset && address >= 0xE0000000u) ? 0x1000u : 0u);
}
inline uint32_t Load32(uint8_t* base, uint32_t address) {
  uint32_t v;
  std::memcpy(&v, Guest(base, address), 4);
  return __builtin_bswap32(v);
}
inline uint16_t Load16(uint8_t* base, uint32_t address) {
  uint16_t v;
  std::memcpy(&v, Guest(base, address), 2);
  return __builtin_bswap16(v);
}
inline uint8_t Load8(uint8_t* base, uint32_t address) { return *Guest(base, address); }
inline float LoadF(uint8_t* base, uint32_t address) { return std::bit_cast<float>(Load32(base, address)); }
inline void Store32(uint8_t* base, uint32_t address, uint32_t v) {
  v = __builtin_bswap32(v);
  std::memcpy(Guest(base, address), &v, 4);
}
inline void StoreF(uint8_t* base, uint32_t address, float v) { Store32(base, address, std::bit_cast<uint32_t>(v)); }
inline bool Overlap(uint64_t a, uint64_t a_bytes, uint64_t b, uint64_t b_bytes) {
  return a < b + b_bytes && b < a + a_bytes;
}
inline bool Contiguous(uint32_t address, uint64_t bytes) {
  const uint64_t end = uint64_t(address) + bytes;
  return end <= (1ull << 32) && (!kPhysicalOffset || address >= 0xE0000000u || end <= 0xE0000000u);
}

constexpr uint32_t kScale = 0x82B5DD84u;       
constexpr uint32_t kEpsilon = 0x8206E8E4u;     
constexpr uint32_t kHeightPad = 0x82069C24u;   
constexpr uint32_t kTriangleBytes = 46;        

struct Triangle {
  float x0, y0, z0, x1, y1, z1, x2, y2, z2;
};

 
inline float Coordinate(uint8_t* base, uint32_t at, float scale, float origin) {
  const int16_t v = int16_t(Load16(base, at));
  return float(std::fma(double(float(double(v))), double(scale), double(origin)));
}
inline void Vertex(uint8_t* base, uint32_t record, const float* origin, float scale, float& x, float& y, float& z) {
  x = Coordinate(base, record + 0, scale, origin[0]);
  y = Coordinate(base, record + 2, scale, origin[1]);
  z = Coordinate(base, record + 4, scale, origin[2]);
}
inline void StoreFlags(uint8_t* base, uint32_t tri, uint32_t record) {
  std::memcpy(Guest(base, tri + 44), Guest(base, record + 6), 2);   
}

 
void FirstTriangle(uint8_t* base, uint32_t strip, const float* origin, float scale, uint32_t tri, Triangle& t) {
  Vertex(base, strip + 0, origin, scale, t.x0, t.y0, t.z0);
  Vertex(base, strip + 8, origin, scale, t.x1, t.y1, t.z1);
  Vertex(base, strip + 16, origin, scale, t.x2, t.y2, t.z2);
  StoreF(base, tri + 0, t.x0);
  StoreF(base, tri + 4, t.y0);
  StoreF(base, tri + 8, t.z0);
  Store32(base, tri + 12, 0);
  StoreF(base, tri + 16, t.x1);
  StoreF(base, tri + 20, t.y1);
  StoreF(base, tri + 24, t.z1);
  Store32(base, tri + 28, 0);
  StoreF(base, tri + 32, t.x2);
  StoreF(base, tri + 36, t.y2);
  StoreF(base, tri + 40, t.z2);
  StoreFlags(base, tri, strip + 16);
}

 
void NextTriangle(uint8_t* base, uint32_t strip, int32_t j, const float* origin, float scale, uint32_t tri,
                  Triangle& t) {
  const uint32_t record = strip + ((uint32_t(j + 2) << 3) & 0xFFFFFFF8u);
  t.x0 = t.x1, t.y0 = t.y1, t.z0 = t.z1;
  t.x1 = t.x2, t.y1 = t.y2, t.z1 = t.z2;
  Vertex(base, record, origin, scale, t.x2, t.y2, t.z2);
  StoreF(base, tri + 0, t.x0);
  StoreF(base, tri + 4, t.y0);
  StoreF(base, tri + 8, t.z0);
  StoreF(base, tri + 16, t.x1);
  StoreF(base, tri + 20, t.y1);
  StoreF(base, tri + 24, t.z1);
  StoreF(base, tri + 32, t.x2);
  StoreF(base, tri + 36, t.y2);
  StoreF(base, tri + 40, t.z2);
  StoreFlags(base, tri, record);
}

 



inline float Edge(float a, float b, float c, float d) {
  const float product = c * d;
  return float(std::fma(double(a), double(b), -double(product)));
}
inline float Edge0(const Triangle& t, float px, float pz) { return Edge(t.x0 - t.x1, pz - t.z1, px - t.x1, t.z0 - t.z1); }
inline float Edge1(const Triangle& t, float px, float pz) { return Edge(pz - t.z2, t.x1 - t.x2, t.z1 - t.z2, px - t.x2); }
inline float Edge2(const Triangle& t, float px, float pz) { return Edge(pz - t.z0, t.x2 - t.x0, t.z2 - t.z0, px - t.x0); }

 
bool InsideEither(const Triangle& t, float px, float pz, float eps) {
  const float e0 = Edge0(t, px, pz);
  const float e1 = Edge1(t, px, pz);
  if (e0 > eps) {
    if (e1 < eps) return false;
    return !(Edge2(t, px, pz) < eps);
  }
  if (e1 > eps) return false;
  return !(Edge2(t, px, pz) > eps);
}
 
bool InsideNegative(const Triangle& t, float px, float pz, float eps) {
  if (Edge0(t, px, pz) > eps) return false;
  if (Edge1(t, px, pz) > eps) return false;
  return !(Edge2(t, px, pz) > eps);
}
 
bool InsidePositive(const Triangle& t, float px, float pz, float eps) {
  if (Edge0(t, px, pz) < eps) return false;
  if (Edge1(t, px, pz) < eps) return false;
  return !(Edge2(t, px, pz) < eps);
}
 
inline float LowestY(const Triangle& t) {
  float low = t.y1;
  if (t.y0 < low) low = t.y0;
  float result = t.y2;
  if (low < result) result = low;
  return result;
}

uint32_t QueryNative(PPCContext& ctx, uint8_t* base) {
  ctx.fpscr.disableFlushMode();
  const uint32_t mask_address = ctx.r3.u32, point = ctx.r4.u32, origin_address = ctx.r5.u32, strip = ctx.r6.u32,
                 tri = ctx.r7.u32;
  if ((uint32_t(Load16(base, strip + 14)) & Load32(base, mask_address)) != 0) return 0;
  const int32_t count = int32_t(Load16(base, strip + 6)) - 2;
  const float origin[3] = {LoadF(base, origin_address), LoadF(base, origin_address + 4),
                           LoadF(base, origin_address + 8)};
  const float scale = LoadF(base, kScale);
  Triangle t;
  FirstTriangle(base, strip, origin, scale, tri, t);
  const uint32_t strip_flags = Load16(base, strip + 14);
  if (count <= 0) return 0;
  const float eps = LoadF(base, kEpsilon);
  const float px = LoadF(base, point), pz = LoadF(base, point + 8);
  if (strip_flags & 2) {
    const float pad = LoadF(base, kHeightPad);
    for (int32_t j = 0;;) {
      const uint32_t flags = Load8(base, tri + 45);
      if (!(flags & 8) && InsideEither(t, px, pz, eps) && (flags & Load32(base, mask_address)) == 0) {
        const float limit = LoadF(base, point + 4) + pad;
        if (LowestY(t) < limit) return 1;
      }
      if (++j >= count) return 0;
      NextTriangle(base, strip, j, origin, scale, tri, t);
    }
  }
   
  bool negative = (strip_flags & 1) != 0;
  for (int32_t j = 0;;) {
    const uint32_t flags = Load8(base, tri + 45);
    if (!(flags & 8)) {
      const bool inside = negative ? InsideNegative(t, px, pz, eps) : InsidePositive(t, px, pz, eps);
      if (inside && (flags & Load32(base, mask_address)) == 0) return 1;
    }
    negative = !negative;
    if (++j >= count) return 0;
    NextTriangle(base, strip, j, origin, scale, tri, t);
  }
}

}   

#ifndef NFSPS_COLLISION_TEST
namespace {

 

constexpr uint64_t kGuardCalls = 4096;
constexpr uint64_t kGuardEvery = 1024;

std::atomic<uint64_t> g_calls{0}, g_native{0}, g_validated{0}, g_differences{0}, g_fallbacks{0}, g_seen{0};
std::atomic<bool> g_disabled{false}, g_difference_logged{false};
std::atomic<int64_t> g_last_report_ms{0};

inline uint64_t Bump(std::atomic<uint64_t>& counter) {
  const uint64_t v = counter.load(std::memory_order_relaxed);
  counter.store(v + 1, std::memory_order_relaxed);
  return v;
}

void Report(int32_t mode) {
  using namespace std::chrono;
  const int64_t now = duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
  int64_t last = g_last_report_ms.load(std::memory_order_relaxed);
  if (last == 0) {
    g_last_report_ms.compare_exchange_strong(last, now, std::memory_order_relaxed);
    return;
  }
  if (now - last < 10000 || !g_last_report_ms.compare_exchange_strong(last, now, std::memory_order_relaxed)) return;
  REXLOG_INFO("[colision] sub_82703630 (nfsps_collision_native = {}): {} calls, {} native, {} validated, "
              "{} differences, {} to the recompiled code (shape){}",
              mode, g_calls.exchange(0), g_native.exchange(0), g_validated.exchange(0), g_differences.exchange(0),
              g_fallbacks.exchange(0),
              g_disabled.load(std::memory_order_relaxed) ? "; native DISABLED after a difference" : "");
}

bool Supported(PPCContext& ctx, uint8_t* base) {
  const uint32_t mask_address = ctx.r3.u32, point = ctx.r4.u32, origin = ctx.r5.u32, strip = ctx.r6.u32,
                 tri = ctx.r7.u32;
  if (!Contiguous(tri, kTriangleBytes) || !Contiguous(mask_address, 4) || !Contiguous(point, 12) ||
      !Contiguous(origin, 12) || !Contiguous(strip, 24)) {
    return false;
  }
  const uint64_t records = std::max<uint64_t>(3, Load16(base, strip + 6));
  const uint64_t strip_bytes = records * 8;
  return Contiguous(strip, strip_bytes) && !Overlap(tri, kTriangleBytes, strip, strip_bytes) &&
         !Overlap(tri, kTriangleBytes, mask_address, 4) && !Overlap(tri, kTriangleBytes, point, 12) &&
         !Overlap(tri, kTriangleBytes, origin, 12) && !Overlap(tri, kTriangleBytes, kScale, 4) &&
         !Overlap(tri, kTriangleBytes, kEpsilon, 4) && !Overlap(tri, kTriangleBytes, kHeightPad, 4);
}

}   

REX_EXTERN(sub_82703630) {
  const int32_t mode = REXCVAR_GET(nfsps_collision_native);
  if (mode < 1 || mode > 3) {
    __imp__sub_82703630(ctx, base);
    return;
  }
  if ((Bump(g_calls) & 1023) == 0) Report(mode);
  if (!Supported(ctx, base)) {
    Bump(g_fallbacks);
    __imp__sub_82703630(ctx, base);
    return;
  }
  bool validate = mode == 2;
  if (mode == 3) {
    if (g_disabled.load(std::memory_order_relaxed)) {
      __imp__sub_82703630(ctx, base);
      return;
    }
    const uint64_t n = Bump(g_seen);
    validate = n < kGuardCalls || (n % kGuardEvery) == 0;
  }
  if (!validate) {
    Bump(g_native);
    ctx.r3.u64 = QueryNative(ctx, base);
    return;
  }
  Bump(g_validated);
  const uint32_t tri = ctx.r7.u32;
  uint8_t before[kTriangleBytes], native[kTriangleBytes], after[kTriangleBytes];
  std::memcpy(before, Guest(base, tri), kTriangleBytes);
  PPCContext copy = ctx;
  const uint64_t native_r3 = QueryNative(copy, base);
  std::memcpy(native, Guest(base, tri), kTriangleBytes);
  std::memcpy(Guest(base, tri), before, kTriangleBytes);
  ctx.fpscr.setcsr(ctx.fpscr.csr);
  const uint32_t args[5] = {ctx.r3.u32, ctx.r4.u32, ctx.r5.u32, ctx.r6.u32, ctx.r7.u32};
  __imp__sub_82703630(ctx, base);
  std::memcpy(after, Guest(base, tri), kTriangleBytes);
  if (native_r3 == ctx.r3.u64 && std::memcmp(native, after, kTriangleBytes) == 0 &&
      copy.fpscr.csr == ctx.fpscr.csr) {
    return;
  }
  Bump(g_differences);
  if (mode == 3) g_disabled.store(true, std::memory_order_relaxed);
  if (!g_difference_logged.exchange(true, std::memory_order_relaxed)) {
    size_t first = 0;
    while (first < kTriangleBytes && native[first] == after[first]) ++first;
    REXLOG_WARN("[colision] sub_82703630: native result differs from the recompiled code (r3 {}/{}, first byte "
                "{} of {}, csr {:X}/{:X}; args {:08X} {:08X} {:08X} {:08X} {:08X}){}",
                native_r3, ctx.r3.u64, first, kTriangleBytes, copy.fpscr.csr, ctx.fpscr.csr, args[0], args[1],
                args[2], args[3], args[4], mode == 3 ? "; back to the recompiled code for the session" : "");
  }
}
#endif   
