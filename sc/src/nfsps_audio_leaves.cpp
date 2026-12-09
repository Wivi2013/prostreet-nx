 



































#include <algorithm>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

#if defined(__aarch64__)
#include <arm_neon.h>
#endif

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/ppc.h>
#include <rex/system/xthread.h>
#include <rex/thread.h>

#include "nfsps_audio_float.h"

#if REX_PLATFORM_SWITCH
extern "C" uint32_t svcSetThreadPriority(uint32_t handle, uint32_t priority);
#endif

 





REXCVAR_DEFINE_INT32(nfsps_audio_core_priority, 0x2D, "Audio",
                     "Horizon priority of the game's sound engine thread RWAudioCore (0x1C-0x3A); 0 = leave it at the "
                     "guest priority 0x3B");

REXCVAR_DEFINE_INT32(nfsps_audio_resampler_native, 3, "Audio",
                     "Sound engine linear resampler sub_827E7A40: 0 = recompiled, 1 = native (bit-identical), "
                     "2 = validate every call, 3 = guarded (validate the first calls and 1 in 1024, else native)");
REXCVAR_DEFINE_INT32(nfsps_audio_filter_native, 3, "Audio",
                     "Sound engine IIR filter sub_827FAC88: 0 = recompiled, 1 = native (bit-identical), "
                     "2 = validate every call, 3 = guarded (validate the first calls and 1 in 1024, else native)");
REXCVAR_DEFINE_INT32(nfsps_audio_gain_native, 3, "Audio",
                     "Sound engine gain sub_827F51B8 (dst = src * g): 0 = recompiled, 1 = native (bit-identical), "
                     "2 = validate every call, 3 = guarded (validate the first calls and 1 in 1024, else native)");
REXCVAR_DEFINE_INT32(nfsps_audio_mix_native, 3, "Audio",
                     "Sound engine gain-scaled mix sub_827FB878 (dst += src * g): 0 = recompiled, 1 = native "
                     "(bit-identical), 2 = validate every call, 3 = guarded (validate the first calls and 1 in "
                     "1024, else native)");
REXCVAR_DEFINE_INT32(nfsps_audio_iirbank_native, 3, "Audio",
                     "Sound engine per-channel IIR bank sub_827F2080: 0 = recompiled, 1 = native (bit-identical), "
                     "2 = validate every call, 3 = guarded (validate the first calls and 1 in 1024, else native)");
REXCVAR_DEFINE_INT32(nfsps_audio_section_native, 3, "Audio",
                     "Sound engine filter section sub_827F2888: 0 = recompiled, 1 = native (bit-identical), "
                     "2 = validate every call, 3 = guarded (validate the first calls and 1 in 1024, else native)");
REXCVAR_DEFINE_INT32(nfsps_audio_adpcm_native, 3, "Audio",
                     "Sound engine EA-XA ADPCM block decoder sub_82816538: 0 = recompiled, 1 = native "
                     "(bit-identical), 2 = validate every call, 3 = guarded (validate the first calls and 1 in "
                     "1024, else native)");

REXCVAR_DEFINE_INT32(nfsps_audio_ramp_native, 3, "Audio",
                     "Sound engine gain ramp sub_827F53B8 (256 samples, 64 ramped then 192 flat): 0 = recompiled, "
                     "1 = native (bit-identical), 2 = validate every call, 3 = guarded (validate the first calls and "
                     "1 in 1024, else native)");
REXCVAR_DEFINE_INT32(nfsps_audio_fetch_native, 3, "Audio",
                     "Sound engine ADPCM stream fetch + linear resample sub_82816C28: 0 = recompiled, 1 = native "
                     "(bit-identical), 2 = validate every call, 3 = guarded (validate the first calls and 1 in "
                     "1024, else native)");
REXCVAR_DEFINE_INT32(nfsps_audio_lanestep_native, 3, "Audio",
                     "Sound engine per-lane filter step sub_827F1A38 (NEON, 4 samples at a time): 0 = recompiled, "
                     "1 = native (bit-identical), 2 = validate every call, 3 = guarded (validate the first calls and "
                     "1 in 1024, else native)");
REXCVAR_DEFINE_BOOL(nfsps_memcpy_native, true, "Audio",
                    "Game memcpy sub_82A641D8 (90 call sites, every thread) as a host memcpy for non-overlapping "
                    "ranges; false = recompiled");

REXCVAR_DEFINE_BOOL(nfsps_audio_float, true, "Audio",
                    "Resampler, filter, IIR bank, filter section and ADPCM leaves in single precision (faster; the last "
                    "bit of a fused multiply-add can differ from the recompiled code, the guard accepts -102 dB). "
                    "false = the bit-identical double versions");

REX_EXTERN(__imp__sub_827E7A40);
REX_EXTERN(__imp__sub_827FAC88);
REX_EXTERN(__imp__sub_827F51B8);
REX_EXTERN(__imp__sub_827FB878);
REX_EXTERN(__imp__sub_827F2080);
REX_EXTERN(__imp__sub_827F2888);
REX_EXTERN(__imp__sub_82816538);
REX_EXTERN(__imp__sub_827F53B8);
REX_EXTERN(__imp__sub_82816C28);
REX_EXTERN(__imp__sub_82A641D8);
REX_EXTERN(__imp__sub_827F1A38);
REX_EXTERN(sub_82816538);   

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
inline uint32_t Load8(uint8_t* base, uint32_t address) { return *Guest(base, address); }
inline uint16_t Load16(uint8_t* base, uint32_t address) {
  uint16_t v;
  std::memcpy(&v, Guest(base, address), 2);
  return __builtin_bswap16(v);
}
inline void Store32(uint8_t* base, uint32_t address, uint32_t v) {
  v = __builtin_bswap32(v);
  std::memcpy(Guest(base, address), &v, 4);
}
inline float LoadF(uint8_t* base, uint32_t address) { return std::bit_cast<float>(Load32(base, address)); }
inline void StoreF(uint8_t* base, uint32_t address, float v) { Store32(base, address, std::bit_cast<uint32_t>(v)); }
 
inline simde__m128 LoadVector(uint8_t* base, uint32_t address) {
  return simde_mm_castsi128_ps(
      simde_mm_shuffle_epi8(simde_mm_load_si128(reinterpret_cast<simde__m128i*>(Guest(base, address & ~0xFu))),
                            simde_mm_load_si128(reinterpret_cast<simde__m128i*>(VectorMaskL))));
}
inline void StoreVector(uint8_t* base, uint32_t address, simde__m128 v) {
  simde_mm_store_si128(reinterpret_cast<simde__m128i*>(Guest(base, address & ~0xFu)),
                       simde_mm_shuffle_epi8(simde_mm_castps_si128(v),
                                             simde_mm_load_si128(reinterpret_cast<simde__m128i*>(VectorMaskL))));
}
inline bool Overlap(uint64_t a, uint64_t a_bytes, uint64_t b, uint64_t b_bytes) {
  return a < b + b_bytes && b < a + a_bytes;
}
 

inline bool Contiguous(uint32_t address, uint64_t bytes) {
  const uint64_t end = uint64_t(address) + bytes;
  return end <= (1ull << 32) && (!kPhysicalOffset || address >= 0xE0000000u || end <= 0xE0000000u);
}

 



#if defined(__aarch64__)
using V4 = float32x4_t;
inline V4 Ld(const uint8_t* p) { return vreinterpretq_f32_u8(vrev32q_u8(vld1q_u8(p))); }
inline void St(uint8_t* p, V4 v) { vst1q_u8(p, vrev32q_u8(vreinterpretq_u8_f32(v))); }
inline V4 Splat(float x) { return vdupq_n_f32(x); }
inline V4 Make(float e0, float e1, float e2, float e3) {   
  const float v[4] = {e0, e1, e2, e3};
  return vld1q_f32(v);
}
inline V4 Mul(V4 a, V4 b) { return vmulq_f32(a, b); }
inline V4 Fma(V4 a, V4 b, V4 c) { return vfmaq_f32(c, a, b); }
#else
using V4 = simde__m128;   
inline V4 Ld(const uint8_t* p) {
  return simde_mm_castsi128_ps(simde_mm_shuffle_epi8(simde_mm_loadu_si128(reinterpret_cast<const simde__m128i*>(p)),
                                                     simde_mm_load_si128(reinterpret_cast<simde__m128i*>(VectorMaskL))));
}
inline void St(uint8_t* p, V4 v) {
  simde_mm_storeu_si128(reinterpret_cast<simde__m128i*>(p),
                        simde_mm_shuffle_epi8(simde_mm_castps_si128(v),
                                              simde_mm_load_si128(reinterpret_cast<simde__m128i*>(VectorMaskL))));
}
inline V4 Splat(float x) { return simde_mm_set1_ps(x); }
inline V4 Make(float e0, float e1, float e2, float e3) { return simde_mm_set_ps(e0, e1, e2, e3); }
inline V4 Mul(V4 a, V4 b) { return simde_mm_mul_ps(a, b); }
inline V4 Fma(V4 a, V4 b, V4 c) { return simde_mm_add_ps(simde_mm_mul_ps(a, b), c); }
#endif

 

constexpr uint64_t kGuardCalls = 4096;
constexpr uint64_t kGuardEvery = 1024;

struct Leaf {
  const char* function;
  const char* cvar;
  std::atomic<uint64_t> calls{0}, native{0}, validated{0}, differences{0}, fallbacks{0}, seen{0}, tolerated{0};
  std::atomic<bool> disabled{false}, difference_logged{false};
  std::atomic<int64_t> last_report_ms{0};
};
Leaf g_resampler{"sub_827E7A40 resampler", "nfsps_audio_resampler_native"};
Leaf g_filter{"sub_827FAC88 filter", "nfsps_audio_filter_native"};
Leaf g_gain{"sub_827F51B8 gain", "nfsps_audio_gain_native"};
Leaf g_mix{"sub_827FB878 mix", "nfsps_audio_mix_native"};
Leaf g_iirbank{"sub_827F2080 IIR bank", "nfsps_audio_iirbank_native"};
Leaf g_section{"sub_827F2888 filter section", "nfsps_audio_section_native"};
Leaf g_adpcm{"sub_82816538 ADPCM block", "nfsps_audio_adpcm_native"};
Leaf g_ramp{"sub_827F53B8 gain ramp", "nfsps_audio_ramp_native"};
Leaf g_fetch{"sub_82816C28 ADPCM fetch + resample", "nfsps_audio_fetch_native"};
Leaf g_copy{"sub_82A641D8 memcpy", "nfsps_memcpy_native"};
Leaf g_lanestep{"sub_827F1A38 per-lane filter step", "nfsps_audio_lanestep_native"};

 

inline uint64_t Bump(std::atomic<uint64_t>& counter) {
  const uint64_t v = counter.load(std::memory_order_relaxed);
  counter.store(v + 1, std::memory_order_relaxed);
  return v;
}

void Report(Leaf& leaf, int32_t mode) {
  using namespace std::chrono;
  const int64_t now = duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
  int64_t last = leaf.last_report_ms.load(std::memory_order_relaxed);
  if (last == 0) {
    leaf.last_report_ms.compare_exchange_strong(last, now, std::memory_order_relaxed);
    return;
  }
  if (now - last < 10000 || !leaf.last_report_ms.compare_exchange_strong(last, now, std::memory_order_relaxed)) {
    return;
  }
  REXLOG_INFO("[audio] {} ({} = {}): {} calls, {} native, {} validated, {} differences, {} within tolerance "
              "(float), {} to the recompiled code (shape){}",
              leaf.function, leaf.cvar, mode, leaf.calls.exchange(0), leaf.native.exchange(0),
              leaf.validated.exchange(0), leaf.differences.exchange(0), leaf.tolerated.exchange(0),
              leaf.fallbacks.exchange(0),
              leaf.disabled.load(std::memory_order_relaxed) ? "; native DISABLED after a difference" : "");
}

 
void RaiseAudioCorePriority() {
#if REX_PLATFORM_SWITCH
  thread_local bool done = false;
  if (done) return;
  const int32_t priority = REXCVAR_GET(nfsps_audio_core_priority);
  if (priority == 0) {
    done = true;
    return;
  }
   


  rex::system::XThread* thread = rex::system::XThread::GetCurrentThread();
  rex::thread::Thread* host = thread ? thread->thread() : nullptr;
  if (!host || host->name().empty()) return;
  done = true;
  if (!host->name().starts_with("RWAudioCore")) return;
  if (priority < 0x1C || priority > 0x3A) {
    REXLOG_WARN("[audio] nfsps_audio_core_priority = {:#x} outside 0x1C-0x3A: ignored", priority);
    return;
  }
  const uint32_t result = svcSetThreadPriority(0xFFFF8000u, uint32_t(priority));   
  REXLOG_INFO("[audio] sound engine thread '{}' to priority {:#x}: {}", host->name(), priority,
              result == 0 ? "yes" : "FAILED");
#endif
}

struct Range {
  uint32_t address, bytes;
  bool floats = false;   
};

thread_local std::vector<uint8_t> t_before, t_native, t_after;
 

thread_local int t_validating = 0;

void Snapshot(uint8_t* base, const Range* ranges, size_t count, std::vector<uint8_t>& out) {
  size_t total = 0;
  for (size_t i = 0; i < count; ++i) total += ranges[i].bytes;
  out.resize(total);
  size_t at = 0;
  for (size_t i = 0; i < count; ++i) {
    std::memcpy(out.data() + at, Guest(base, ranges[i].address), ranges[i].bytes);
    at += ranges[i].bytes;
  }
}
 

bool WithinTolerance(const Range* ranges, size_t count) {
  size_t at = 0;
  for (size_t i = 0; i < count; ++i) {
    const uint32_t bytes = ranges[i].bytes;
    const uint8_t* a = t_native.data() + at;
    const uint8_t* b = t_after.data() + at;
    at += bytes;
    if (!ranges[i].floats || (bytes & 3) != 0) {
      if (std::memcmp(a, b, bytes) != 0) return false;
      continue;
    }
    const auto value = [](const uint8_t* p) {
      uint32_t v;
      std::memcpy(&v, p, 4);
      return std::bit_cast<float>(__builtin_bswap32(v));
    };
    float peak = 0.0f;
    for (uint32_t k = 0; k < bytes; k += 4) {
      const float v = std::fabs(value(b + k));
      if (std::isfinite(v)) peak = std::max(peak, v);
    }
    const float limit = peak * 0x1p-17f;
    for (uint32_t k = 0; k < bytes; k += 4) {
      if (std::memcmp(a + k, b + k, 4) == 0) continue;
      const float x = value(a + k), y = value(b + k);
      if (!std::isfinite(x) || !std::isfinite(y) || std::fabs(x - y) > limit) return false;
    }
  }
  return true;
}

 


template <typename Native, typename Original>
void Run(Leaf& leaf, int32_t mode, bool supported, PPCContext& ctx, uint8_t* base, const Range* writes,
         size_t write_count, Native native, Original original, bool tolerant = false) {
  if (mode < 1 || mode > 3) {
    original(ctx, base);
    return;
  }
  RaiseAudioCorePriority();
   
  if ((Bump(leaf.calls) & 255) == 0) Report(leaf, mode);
  if (!supported) {
    Bump(leaf.fallbacks);
    original(ctx, base);
    return;
  }
  bool validate = mode == 2;
  if (mode == 3) {
    if (leaf.disabled.load(std::memory_order_relaxed)) {
      original(ctx, base);
      return;
    }
    const uint64_t n = Bump(leaf.seen);
    validate = n < kGuardCalls || (n % kGuardEvery) == 0;
  }
  if (!validate || t_validating != 0) {
    Bump(leaf.native);
    native(ctx, base);
    return;
  }
  Bump(leaf.validated);
  ++t_validating;
  Snapshot(base, writes, write_count, t_before);
  PPCContext copy = ctx;
  native(copy, base);
  Snapshot(base, writes, write_count, t_native);
   
  {
    size_t total = t_before.size(), at = total;
    for (size_t i = write_count; i-- > 0;) {
      at -= writes[i].bytes;
      std::memcpy(Guest(base, writes[i].address), t_before.data() + at, writes[i].bytes);
    }
  }
   
  ctx.fpscr.setcsr(ctx.fpscr.csr);
  original(ctx, base);
  Snapshot(base, writes, write_count, t_after);
  --t_validating;
  const bool same = t_native == t_after && copy.r3.u64 == ctx.r3.u64 && copy.fpscr.csr == ctx.fpscr.csr;
  if (same) return;
  if (tolerant && copy.r3.u64 == ctx.r3.u64 && copy.fpscr.csr == ctx.fpscr.csr && t_native.size() == t_after.size() &&
      WithinTolerance(writes, write_count)) {
    Bump(leaf.tolerated);
    return;
  }
  Bump(leaf.differences);
  if (mode == 3) leaf.disabled.store(true, std::memory_order_relaxed);
  if (!leaf.difference_logged.exchange(true, std::memory_order_relaxed)) {
    size_t first = 0;
    while (first < t_native.size() && first < t_after.size() && t_native[first] == t_after[first]) ++first;
    REXLOG_WARN("[audio] {}: native result differs from the recompiled code (first byte {} of {}, r3 {:X}/{:X}, "
                "csr {:X}/{:X}; args r3 {:08X} r4 {:08X} r5 {:08X} r6 {:08X}){}",
                leaf.function, first, t_after.size(), copy.r3.u64, ctx.r3.u64, copy.fpscr.csr, ctx.fpscr.csr,
                uint32_t(ctx.r3.u32), uint32_t(ctx.r4.u32), uint32_t(ctx.r5.u32), uint32_t(ctx.r6.u32),
                mode == 3 ? "; this leaf goes back to the recompiled code for the session" : "");
  }
}

 













constexpr uint32_t kResamplerConstant = 0x820EFD5C;   
constexpr uint32_t kMaxSamples = 1u << 20;

 
inline float Interpolate(float s0, float s1, uint32_t frac, float k) {
  const double d = double(float(double(s1) - double(s0)));
  const double t = double(float(double(float(double(int64_t(frac)))) * double(k)));
  return float(double(float(std::fma(d, t, double(s0)))));
}

void ResamplerNative(PPCContext& ctx, uint8_t* base) {
  const uint32_t n = ctx.r4.u32;
  const uint32_t source = ctx.r5.u32;
  const uint32_t destination = ctx.r6.u32;
  uint32_t pos = Load32(base, ctx.r7.u32);
  uint32_t frac = Load16(base, ctx.r8.u32);
  const uint32_t step = ctx.r9.u32;
  ctx.fpscr.disableFlushMode();   
  const float k = LoadF(base, kResamplerConstant);
  for (uint32_t i = 0; i < n; ++i) {
    const uint32_t address = (pos << 2) + source;
    StoreF(base, destination + i * 4, Interpolate(LoadF(base, address), LoadF(base, address + 4), frac, k));
    const uint32_t acc = frac + step;
    pos += (acc >> 16) & 0xFFFF;
    frac = acc & 0xFFFF;
  }
  Store32(base, ctx.r7.u32, pos);
  Store32(base, ctx.r8.u32, frac << 16);
   

  ctx.r3.u64 = uint32_t(destination + n * 4);
  ctx.r10.u64 = pos;
  ctx.r11.u64 = uint64_t(frac) << 16;
  ctx.f0.f64 = double(k);
}

 








constexpr uint32_t kFilterConstant = 0x820EFD48;

void FilterNative(PPCContext& ctx, uint8_t* base) {
  const uint32_t state = ctx.r3.u32;
  uint32_t out = ctx.r4.u32;
  uint32_t in = ctx.r5.u32;
  const uint32_t coefficients = ctx.r6.u32;
  const uint32_t end = in + 1024;
  ctx.fpscr.disableFlushMode();
  double f0 = double(LoadF(base, coefficients + 0));
  double f13 = double(LoadF(base, coefficients + 4));
  double f12 = double(LoadF(base, coefficients + 8));
  double f11 = double(LoadF(base, coefficients + 12));
  double f10 = double(LoadF(base, coefficients + 16));
  double f30 = double(LoadF(base, state + 0));
  double f28 = double(LoadF(base, state + 4));
  double f1 = double(LoadF(base, state + 8));
  double f31 = double(LoadF(base, state + 12));
  const double f9 = double(LoadF(base, kFilterConstant));
  double f2, f3, f4, f5, f6, f7, f8, f24, f25, f26, f27, f29;
  do {
    f8 = double(LoadF(base, in + 0));
    f27 = double(float(f8 * f12));
    f7 = double(LoadF(base, in + 4));
    f26 = double(float(f7 * f12));
    f5 = double(LoadF(base, in + 12));
    f25 = double(float(f7 * f11));
    f6 = double(LoadF(base, in + 8));
    f24 = double(float(f6 * f11));
    f4 = double(LoadF(base, in + 16));
    f3 = double(LoadF(base, in + 20));
    f2 = double(LoadF(base, in + 24));
    f29 = double(LoadF(base, in + 28));
    in += 32;
    f28 = double(float(std::fma(f28, f10, f27)));
    f26 = double(float(std::fma(f8, f11, f26)));
    f27 = double(float(f5 * f11));
    f8 = double(float(std::fma(f8, f10, f25)));
    f7 = double(float(std::fma(f7, f10, f24)));
    f25 = double(float(f4 * f11));
    f28 = double(float(std::fma(f30, f11, f28)));
    f30 = double(float(std::fma(f30, f10, f26)));
    f27 = double(float(std::fma(f6, f10, f27)));
    f8 = double(float(std::fma(f6, f12, f8)));
    f7 = double(float(std::fma(f5, f12, f7)));
    f5 = double(float(std::fma(f5, f10, f25)));
    f6 = double(float(f28 + f9));
    f30 = double(float(f30 + f9));
    f28 = double(float(std::fma(f4, f12, f27)));
    f27 = double(float(f8 + f9));
    f26 = double(float(f7 + f9));
    f5 = double(float(std::fma(f3, f12, f5)));
    f8 = double(float(-std::fma(f1, f0, -f6)));
    f28 = double(float(f28 + f9));
    f5 = double(float(f5 + f9));
    f8 = double(float(-std::fma(f31, f13, -f8)));
    StoreF(base, out + 0, float(f8));
    f7 = double(float(-std::fma(f8, f0, -f30)));
    f30 = double(float(f3 * f11));
    f7 = double(float(-std::fma(f1, f13, -f7)));
    StoreF(base, out + 4, float(f7));
    f4 = double(float(std::fma(f4, f10, f30)));
    f30 = f29;
    f6 = double(float(-std::fma(f7, f0, -f27)));
    f6 = double(float(-std::fma(f8, f13, -f6)));
    StoreF(base, out + 8, float(f6));
    f1 = double(float(-std::fma(f6, f0, -f26)));
    f1 = double(float(-std::fma(f7, f13, -f1)));
    StoreF(base, out + 12, float(f1));
    f7 = double(float(std::fma(f2, f12, f4)));
    f31 = double(float(-std::fma(f1, f0, -f28)));
    f28 = double(float(f2 * f11));
    f7 = double(float(f7 + f9));
    f31 = double(float(-std::fma(f6, f13, -f31)));
    StoreF(base, out + 16, float(f31));
    f8 = double(float(std::fma(f3, f10, f28)));
    f28 = f2;
    f6 = double(float(-std::fma(f31, f0, -f5)));
    f5 = double(float(std::fma(f29, f12, f8)));
    f8 = double(float(-std::fma(f1, f13, -f6)));
    StoreF(base, out + 20, float(f8));
    f6 = double(float(f5 + f9));
    f7 = double(float(-std::fma(f8, f0, -f7)));
    f7 = double(float(-std::fma(f31, f13, -f7)));
    StoreF(base, out + 24, float(f7));
    f31 = f7;
    f7 = double(float(-std::fma(f7, f0, -f6)));
    f1 = double(float(-std::fma(f8, f13, -f7)));
    StoreF(base, out + 28, float(f1));
    out += 32;
  } while (in < end);
  StoreF(base, state + 0, float(f30));
  StoreF(base, state + 4, float(f28));
  StoreF(base, state + 8, float(f1));
  StoreF(base, state + 12, float(f31));
  ctx.r4.u64 = out;
  ctx.r5.u64 = in;
  ctx.r10.s64 = -2112946176;   
  ctx.r11.u64 = end;
  ctx.f0.f64 = f0;
  ctx.f1.f64 = f1;
  ctx.f2.f64 = f2;
  ctx.f3.f64 = f3;
  ctx.f4.f64 = f4;
  ctx.f5.f64 = f5;
  ctx.f6.f64 = f6;
  ctx.f7.f64 = f7;
  ctx.f8.f64 = f8;
  ctx.f9.f64 = f9;
  ctx.f10.f64 = f10;
  ctx.f11.f64 = f11;
  ctx.f12.f64 = f12;
  ctx.f13.f64 = f13;
}

 















bool GainShape(PPCContext& ctx) {
  const int32_t n = ctx.r6.s32;
  if (n <= 0 || n > int32_t(kMaxSamples)) return false;
  const uint64_t bytes = uint64_t(n) * 4;
  return Contiguous(ctx.r3.u32, bytes) && Contiguous(ctx.r4.u32, bytes);
}

void GainNative(PPCContext& ctx, uint8_t* base) {
  const uint32_t dst = ctx.r3.u32;
  const uint32_t src = ctx.r4.u32;
  const uint32_t n = ctx.r6.u32;
  const double g = ctx.f1.f64;
  if (((dst | src) & 0x7F) == 0 && (n & 0x3F) == 0) {
    const uint32_t sp = ctx.r1.u32;
    ctx.fpscr.disableFlushMode();
    for (uint32_t k = 0; k < 4; ++k) StoreF(base, sp - 160 + k * 4, float(g));
    const V4 vg = Splat(float(g));
    ctx.fpscr.enableFlushMode();
    uint8_t* const d = Guest(base, dst);
    const uint8_t* const s = Guest(base, src);
    for (uint32_t offset = 0; offset < n * 4; offset += 128) {
      V4 v[8];
      for (uint32_t j = 0; j < 8; ++j) v[j] = Ld(s + offset + j * 16);
      for (uint32_t j = 0; j < 8; ++j) St(d + offset + j * 16, Mul(vg, v[j]));
    }
    ctx.r3.u64 = uint64_t(dst) + uint64_t(n) * 4;
    return;
  }
  ctx.fpscr.disableFlushMode();
  double f0 = 0;
  for (uint32_t i = 0; i < n; ++i) {
    f0 = double(LoadF(base, src + i * 4));
    f0 = double(float(f0 * g));
    StoreF(base, dst + i * 4, float(f0));
  }
  ctx.f0.f64 = f0;
}

void MixNative(PPCContext& ctx, uint8_t* base) {
  const uint32_t dst = ctx.r3.u32;
  const uint32_t src = ctx.r4.u32;
  const uint32_t n = ctx.r6.u32;
  const double g = ctx.f1.f64;
  if (((dst | src) & 0x7F) == 0 && (n & 0x3F) == 0) {
    const uint32_t sp = ctx.r1.u32;
    ctx.fpscr.disableFlushMode();
    for (uint32_t k = 0; k < 4; ++k) StoreF(base, sp - 32 + k * 4, float(g));
    const V4 vg = Splat(float(g));
    ctx.fpscr.enableFlushMode();
    uint8_t* const d = Guest(base, dst);
    const uint8_t* const s = Guest(base, src);
    for (uint32_t offset = 0; offset < n * 4; offset += 128) {
       
      V4 v[8], w[8];
      for (uint32_t j = 0; j < 8; ++j) v[j] = Ld(s + offset + j * 16);
      for (uint32_t j = 0; j < 8; ++j) w[j] = Ld(d + offset + j * 16);
      for (uint32_t j = 0; j < 8; ++j) St(d + offset + j * 16, Fma(vg, v[j], w[j]));
    }
    ctx.r3.u64 = uint64_t(dst) + uint64_t(n) * 4 - 128;
    return;
  }
  ctx.fpscr.disableFlushMode();
  double f0 = 0, f13 = 0;
  for (uint32_t i = 0; i < n; ++i) {
    f0 = double(LoadF(base, dst + i * 4));
    f13 = double(LoadF(base, src + i * 4));
    f0 = double(float(std::fma(f13, g, f0)));
    StoreF(base, dst + i * 4, float(f0));
  }
  ctx.f0.f64 = f0;
  ctx.f13.f64 = f13;
}

 











constexpr uint32_t kIirBankSamples = 256;
constexpr uint32_t kIirBankMaxChannels = 16;

void IirBankNative(PPCContext& ctx, uint8_t* base) {
  const uint32_t obj = ctx.r3.u32;
  const uint32_t r29 = ctx.r4.u32 + 0x3000C;
  const uint32_t r28 = ctx.r4.u32 + 0x30010;
  const uint32_t count = Load32(base, obj + 40);
  const uint32_t in_state = Load16(base, obj + 44) + obj;
  const uint32_t out_state = Load16(base, obj + 46) + obj;
  const uint32_t r7 = Load32(base, r29);
  const uint32_t r6 = Load32(base, r28);
  uint32_t r8 = 0, r9 = 0, r10 = 0, r11 = 0, r5 = 0, r4 = 0;
  double f0 = ctx.f0.f64, f1 = ctx.f1.f64, f2 = ctx.f2.f64, f3 = ctx.f3.f64, f4 = ctx.f4.f64, f5 = ctx.f5.f64,
         f6 = ctx.f6.f64, f7 = ctx.f7.f64, f8 = ctx.f8.f64, f9 = ctx.f9.f64, f10 = ctx.f10.f64, f11 = ctx.f11.f64,
         f12 = ctx.f12.f64, f13 = ctx.f13.f64;
  if (count != 0) {
    r11 = in_state + 8;
    const uint32_t r30 = out_state - in_state;
    r10 = out_state + 12;
    ctx.fpscr.disableFlushMode();
    f5 = double(LoadF(base, kFilterConstant));
    uint32_t channels;
    do {
      const uint32_t stride_in = Load16(base, r7 + 14);
      f11 = double(LoadF(base, r11 - 8));
      const uint32_t stride_out = Load16(base, r6 + 14);
      f12 = double(LoadF(base, r11 - 4));
      const uint32_t in_samples = Load32(base, r7 + 4);
      const uint32_t out_samples = Load32(base, r6 + 4);
      f13 = double(LoadF(base, r11));
      f0 = double(LoadF(base, r11 + 4));
      f8 = double(LoadF(base, r10 - 8));
      f9 = double(LoadF(base, r30 + r11));
      f10 = double(LoadF(base, r10));
      f7 = double(LoadF(base, r10 + 4));
      r9 = ((stride_out * r8) << 2) + out_samples;
      r5 = ((stride_in * r8) << 2) + in_samples - r9;
      const double c0 = double(LoadF(base, obj + 0)), c1 = double(LoadF(base, obj + 4)),
                   c2 = double(LoadF(base, obj + 8)), c3 = double(LoadF(base, obj + 12)),
                   c4 = double(LoadF(base, obj + 16)), c6 = double(LoadF(base, obj + 24)),
                   c7 = double(LoadF(base, obj + 28)), c8 = double(LoadF(base, obj + 32)),
                   c9 = double(LoadF(base, obj + 36));
      for (uint32_t n = 0; n < kIirBankSamples; ++n) {
        f6 = f0;
        f0 = f13;
        f13 = f12;
        f12 = f11;
        f11 = double(LoadF(base, r5 + r9));
        f2 = double(float(c7 * f9));
        const double f27 = f7, f30 = f10;
        f7 = f10;
        f10 = f9;
        f9 = f8;
        f4 = double(float(c1 * f12));
        f8 = double(float(std::fma(c6, f8, f2)));
        f4 = double(float(std::fma(c0, f11, f4)));
        f8 = double(float(std::fma(c8, f30, f8)));
        f4 = double(float(std::fma(f13, c2, f4)));
        f8 = double(float(std::fma(c9, f27, f8)));
        f4 = double(float(std::fma(c3, f0, f4)));
        f4 = double(float(std::fma(f6, c4, f4)));
        f8 = double(float(f4 - f8));
        f8 = double(float(f8 + f5));
        StoreF(base, r9, float(f8));
        r9 += 4;
      }
      f3 = c0;
      f1 = c2;
      StoreF(base, r11 - 8, float(f11));
      ++r8;
      StoreF(base, r11 - 4, float(f12));
      StoreF(base, r11, float(f13));
      StoreF(base, r11 + 4, float(f0));
      StoreF(base, r11 + 8, float(f6));
      r11 += 20;
      StoreF(base, r10 - 8, float(f8));
      StoreF(base, r10 - 4, float(f9));
      StoreF(base, r10, float(f10));
      StoreF(base, r10 + 4, float(f7));
      channels = Load32(base, obj + 40);
      r10 += 20;
      r9 = channels;
    } while (r8 < channels);
  } else {
    r9 = in_state;
    r5 = out_state;
    r10 = Load16(base, obj + 44);
    r11 = Load16(base, obj + 46);
    r4 = ctx.r4.u32;
  }
  Store32(base, r28, r7);
  Store32(base, r29, r6);
   
  ctx.r4.u64 = r4;
  ctx.r5.u64 = r5;
  ctx.r6.u64 = r6;
  ctx.r7.u64 = r7;
  ctx.r8.u64 = r8;
  ctx.r9.u64 = r9;
  ctx.r10.u64 = r10;
  ctx.r11.u64 = r11;
  ctx.r12.s64 = ctx.r1.s64 - 48;
  ctx.f0.f64 = f0;
  ctx.f1.f64 = f1;
  ctx.f2.f64 = f2;
  ctx.f3.f64 = f3;
  ctx.f4.f64 = f4;
  ctx.f5.f64 = f5;
  ctx.f6.f64 = f6;
  ctx.f7.f64 = f7;
  ctx.f8.f64 = f8;
  ctx.f9.f64 = f9;
  ctx.f10.f64 = f10;
  ctx.f11.f64 = f11;
  ctx.f12.f64 = f12;
  ctx.f13.f64 = f13;
}

 
bool IirBankShape(PPCContext& ctx, uint8_t* base, std::vector<Range>& writes) {
  writes.clear();
  const uint32_t obj = ctx.r3.u32;
  if (obj > 0xFFFFFF00u || ctx.r4.u32 > 0xFFFC0000u) return false;
  const uint32_t r29 = ctx.r4.u32 + 0x3000C;
  const uint32_t r28 = ctx.r4.u32 + 0x30010;
  const uint32_t count = Load32(base, obj + 40);
  if (count > kIirBankMaxChannels) return false;
  writes.push_back({r28, 4});
  writes.push_back({r29, 4});
  if (count == 0) return true;
  const uint64_t in_state = uint64_t(Load16(base, obj + 44)) + obj;
  const uint64_t out_state = uint64_t(Load16(base, obj + 46)) + obj;
  if (in_state + 20 * count > (1ull << 32) || out_state + 4 + 20 * count > (1ull << 32)) return false;
  writes.push_back({uint32_t(in_state), 20 * count});
  writes.push_back({uint32_t(out_state + 4), 20 * count});
  const uint32_t r6 = Load32(base, r28);
  if (r6 > 0xFFFFFFF0u) return false;
  const uint32_t stride_out = Load16(base, r6 + 14);
  const uint32_t out_samples = Load32(base, r6 + 4);
  for (uint32_t ch = 0; ch < count; ++ch) {
    const uint32_t start = ((stride_out * ch) << 2) + out_samples;
    if (uint64_t(start) + kIirBankSamples * 4 > (1ull << 32)) return false;
     
    if (Overlap(start, kIirBankSamples * 4, obj, 48) || Overlap(start, kIirBankSamples * 4, r6, 16) ||
        Overlap(start, kIirBankSamples * 4, Load32(base, r29), 16) ||
        Overlap(start, kIirBankSamples * 4, r28, 4) || Overlap(start, kIirBankSamples * 4, r29, 4)) {
      return false;
    }
    writes.push_back({start, kIirBankSamples * 4});
  }
  return true;
}

 







void SectionNative(PPCContext& ctx, uint8_t* base) {
  const uint32_t sp = ctx.r1.u32;
  uint32_t r11 = Load32(base, sp + 100);
  ctx.fpscr.disableFlushMode();
  double f0 = ctx.f5.f64, f12 = ctx.f12.f64, f13 = ctx.f13.f64;
  const double f1 = ctx.f1.f64, f2 = ctx.f2.f64, f3 = ctx.f3.f64, f4 = ctx.f4.f64;
  const int32_t n = ctx.r3.s32;
  uint32_t r6 = ctx.r6.u32, r7 = ctx.r7.u32, r8 = ctx.r8.u32, r9 = ctx.r9.u32, r10 = ctx.r10.u32;
  if (r11 == 0) {
    if (n > 0) {
      r8 = Load32(base, sp + 92);
      r10 += 4;
      r11 = Load32(base, sp + 84);
      r7 = r9 - r8;
      r8 = r8 - r11;
      r9 = uint32_t(n);
      do {
        r6 = r8 + r11;
        f13 = double(LoadF(base, r10));
        --r9;
        f12 = double(LoadF(base, r6 + r7));
        f0 = double(float(-std::fma(f0, f1, -f12)));
        f0 = double(float(-std::fma(f13, f2, -f0)));
        StoreF(base, r11, float(f0));
        f0 = double(LoadF(base, r10 - 4));
        f13 = double(LoadF(base, r10));
        r10 += 4;
        f0 = double(float(std::fma(f0, f3, f13)));
        f0 = double(float(f0 * f4));
        StoreF(base, r8 + r11, float(f0));
        f0 = double(LoadF(base, r11));
        r11 += 4;
      } while (r9 != 0);
    }
  } else if (n > 0) {
    r11 = Load32(base, sp + 92);
    r10 += 4;
    r7 = r9 - r11;
    r9 = Load32(base, sp + 84);
    r8 = r9 - r11;
    r9 = uint32_t(n);
    do {
      f13 = double(LoadF(base, r11 + r7));
      --r9;
      f0 = double(float(-std::fma(f0, f1, -f13)));
      f12 = double(LoadF(base, r10));
      f0 = double(float(-std::fma(f12, f2, -f0)));
      StoreF(base, r8 + r11, float(f0));
      f13 = double(LoadF(base, r10));
      f0 = double(LoadF(base, r10 - 4));
      r10 += 4;
      f0 = double(float(std::fma(f0, f3, f13)));
      f13 = double(LoadF(base, r11));
      f0 = double(float(std::fma(f0, f4, f13)));
      StoreF(base, r11, float(f0));
      f0 = double(LoadF(base, r8 + r11));
      r11 += 4;
    } while (r9 != 0);
  }
  ctx.r6.u64 = r6;
  ctx.r7.u64 = r7;
  ctx.r8.u64 = r8;
  ctx.r9.u64 = r9;
  ctx.r10.u64 = r10;
  ctx.r11.u64 = r11;
  ctx.f0.f64 = f0;
  ctx.f1.f64 = f0;
  ctx.f12.f64 = f12;
  ctx.f13.f64 = f13;
}

 









constexpr uint32_t kAdpcmTableA = 0x82AFD788;    
constexpr uint32_t kAdpcmTableB = 0x82AFD798;    
constexpr uint32_t kAdpcmSamples = 0x82AFD7A8;   

void AdpcmNative(PPCContext& ctx, uint8_t* base) {
  const uint32_t state = ctx.r3.u32;
  const uint32_t index = ctx.r4.u32;
  Store32(base, state + 208, index);
  const uint32_t block = (ctx.r5.u32 & 0xFF) == 0 ? Load32(base, state + 200) + index * 19
                                                   : (index - Load32(base, state + 152)) * 19 + state;
  const auto seed = [&](uint32_t low, uint32_t high) {
    const uint32_t v = (Load8(base, block + low) & 0xF0) + (uint32_t(int32_t(int8_t(Load8(base, block + high)))) << 8);
    return float(double(int64_t(int32_t(v))));
  };
  ctx.fpscr.disableFlushMode();
  StoreF(base, state + 212, seed(0, 1));
  StoreF(base, state + 216, seed(2, 3));
  const uint32_t b0 = Load8(base, block + 0);
  const uint32_t b2 = Load8(base, block + 2);
  const uint32_t filter = (b0 << 2) & 0x3C;
  const uint32_t shift = (b2 << 4) & 0xF0;
  const double f12 = double(LoadF(base, filter + kAdpcmTableA));
  const double f11 = double(LoadF(base, filter + kAdpcmTableB));
  uint32_t out = state + 220;
  uint32_t r5 = 0, r11 = 0;
  double f0 = 0, f10 = 0, f13 = 0;
  for (uint32_t i = 0; i < 15; ++i) {
    const uint32_t byte = Load8(base, block + 4 + i);
    f13 = double(LoadF(base, out - 8));
    f0 = double(LoadF(base, out - 4));
    r5 = ((byte >> 4) + shift) << 2;
    r11 = ((byte & 0xF) + shift) << 2;
    f10 = double(LoadF(base, r5 + kAdpcmSamples));
    f13 = double(float(std::fma(f13, f11, f10)));
    f13 = double(float(std::fma(f0, f12, f13)));
    StoreF(base, out, float(f13));
    f10 = double(LoadF(base, r11 + kAdpcmSamples));
    f13 = double(float(std::fma(f13, f12, f10)));
    f0 = double(float(std::fma(f0, f11, f13)));
    StoreF(base, out + 4, float(f0));
    out += 8;
  }
  ctx.r3.u64 = b2;
  ctx.r4.s64 = int64_t(int32_t(kAdpcmTableB));   
  ctx.r5.u64 = r5;
  ctx.r6.u64 = block + 4;
  ctx.r7.u64 = shift;
  ctx.r8.u64 = 15;
  ctx.r9.s64 = int64_t(int32_t(kAdpcmSamples));
  ctx.r10.u64 = out;
  ctx.r11.u64 = r11;
  ctx.f0.f64 = f0;
  ctx.f10.f64 = f10;
  ctx.f11.f64 = f11;
  ctx.f12.f64 = f12;
  ctx.f13.f64 = f13;
}

 



void FilterFloatNative(PPCContext& ctx, uint8_t* base) {
  ctx.fpscr.disableFlushMode();
  const auto r = nfsps_audio_float::Filter(base, ctx.r3.u32, ctx.r4.u32, ctx.r5.u32, ctx.r6.u32);
  ctx.r4.u64 = r.out;
  ctx.r5.u64 = r.in;
  ctx.r10.s64 = -2112946176;   
  ctx.r11.u64 = r.end;
  ctx.f0.f64 = r.f[0];
  ctx.f1.f64 = r.f[1];
  ctx.f2.f64 = r.f[2];
  ctx.f3.f64 = r.f[3];
  ctx.f4.f64 = r.f[4];
  ctx.f5.f64 = r.f[5];
  ctx.f6.f64 = r.f[6];
  ctx.f7.f64 = r.f[7];
  ctx.f8.f64 = r.f[8];
  ctx.f9.f64 = r.f[9];
  ctx.f10.f64 = r.f[10];
  ctx.f11.f64 = r.f[11];
  ctx.f12.f64 = r.f[12];
  ctx.f13.f64 = r.f[13];
}

void ResamplerFloatNative(PPCContext& ctx, uint8_t* base) {
  const uint32_t n = ctx.r4.u32;
  const uint32_t destination = ctx.r6.u32;
  ctx.fpscr.disableFlushMode();
  const auto r = nfsps_audio_float::Resample(base, n, ctx.r5.u32, destination, Load32(base, ctx.r7.u32),
                                             Load16(base, ctx.r8.u32), ctx.r9.u32);
  Store32(base, ctx.r7.u32, r.pos);
  Store32(base, ctx.r8.u32, r.frac << 16);
  ctx.r3.u64 = uint32_t(destination + n * 4);
  ctx.r10.u64 = r.pos;
  ctx.r11.u64 = uint64_t(r.frac) << 16;
  ctx.f0.f64 = r.k;
}

 


bool IirBankLanesOk(PPCContext& ctx, uint8_t* base, const std::vector<Range>& writes) {
  const uint32_t obj = ctx.r3.u32;
  const uint32_t count = Load32(base, obj + 40);
  if (count < 2 || writes.size() != 4 + count) return false;
  const uint32_t r7 = Load32(base, ctx.r4.u32 + 0x3000C);
  if (r7 > 0xFFFFFFF0u) return false;
  const uint32_t stride_in = Load16(base, r7 + 14);
  const uint32_t in_samples = Load32(base, r7 + 4);
  constexpr uint32_t kBytes = kIirBankSamples * 4;
  for (uint32_t i = 0; i < count; ++i) {
    const uint32_t in_i = ((stride_in * i) << 2) + in_samples;
    const uint32_t out_i = writes[4 + i].address;
    if (uint64_t(in_i) + kBytes > (1ull << 32)) return false;
     
    if (in_i != out_i && Overlap(in_i, kBytes, out_i, kBytes)) return false;
    for (const Range* s : {&writes[2], &writes[3]}) {
      if (Overlap(in_i, kBytes, s->address, s->bytes) || Overlap(out_i, kBytes, s->address, s->bytes)) return false;
    }
    for (uint32_t j = 0; j < count; ++j) {
      if (j == i) continue;
      const uint32_t in_j = ((stride_in * j) << 2) + in_samples;
      if (Overlap(out_i, kBytes, in_j, kBytes) || Overlap(out_i, kBytes, writes[4 + j].address, kBytes)) {
        return false;
      }
    }
  }
  return true;
}

void IirBankFloatNative(PPCContext& ctx, uint8_t* base, bool lanes) {
  if (Load32(base, ctx.r3.u32 + 40) == 0) {
    IirBankNative(ctx, base);   
    return;
  }
  ctx.fpscr.disableFlushMode();
  const auto r = nfsps_audio_float::IirBank(base, ctx.r3.u32, ctx.r4.u32, lanes);
  Store32(base, ctx.r4.u32 + 0x30010, r.r7);
  Store32(base, ctx.r4.u32 + 0x3000C, r.r6);
  ctx.r4.u64 = r.r4;
  ctx.r5.u64 = r.r5;
  ctx.r6.u64 = r.r6;
  ctx.r7.u64 = r.r7;
  ctx.r8.u64 = r.r8;
  ctx.r9.u64 = r.r9;
  ctx.r10.u64 = r.r10;
  ctx.r11.u64 = r.r11;
  ctx.r12.s64 = ctx.r1.s64 - 48;
  ctx.f0.f64 = r.f[0];
  ctx.f1.f64 = r.f[1];
  ctx.f2.f64 = r.f[2];
  ctx.f3.f64 = r.f[3];
  ctx.f4.f64 = r.f[4];
  ctx.f5.f64 = r.f[5];
  ctx.f6.f64 = r.f[6];
  ctx.f7.f64 = r.f[7];
  ctx.f8.f64 = r.f[8];
  ctx.f9.f64 = r.f[9];
  ctx.f10.f64 = r.f[10];
  ctx.f11.f64 = r.f[11];
  ctx.f12.f64 = r.f[12];
  ctx.f13.f64 = r.f[13];
}

inline bool IsFloat(double v) { return double(float(v)) == v; }

void SectionFloatNative(PPCContext& ctx, uint8_t* base) {
   

  if (ctx.r3.s32 <= 0 || !IsFloat(ctx.f1.f64) || !IsFloat(ctx.f2.f64) || !IsFloat(ctx.f3.f64) ||
      !IsFloat(ctx.f4.f64) || !IsFloat(ctx.f5.f64)) {
    SectionNative(ctx, base);
    return;
  }
  ctx.fpscr.disableFlushMode();
  const auto r = nfsps_audio_float::Section(base, ctx.r1.u32, ctx.r3.s32, ctx.r6.u32, ctx.r9.u32, ctx.r10.u32,
                                            float(ctx.f1.f64), float(ctx.f2.f64), float(ctx.f3.f64),
                                            float(ctx.f4.f64), float(ctx.f5.f64));
  ctx.r6.u64 = r.r6;
  ctx.r7.u64 = r.r7;
  ctx.r8.u64 = r.r8;
  ctx.r9.u64 = r.r9;
  ctx.r10.u64 = r.r10;
  ctx.r11.u64 = r.r11;
  ctx.f0.f64 = r.f0;
  ctx.f1.f64 = r.f0;
  ctx.f12.f64 = r.f12;
  ctx.f13.f64 = r.f13;
}

void AdpcmFloatNative(PPCContext& ctx, uint8_t* base) {
  ctx.fpscr.disableFlushMode();
  const auto r = nfsps_audio_float::Adpcm(base, ctx.r3.u32, ctx.r4.u32, ctx.r5.u32);
  ctx.r3.u64 = r.r3;
  ctx.r4.s64 = int64_t(int32_t(kAdpcmTableB));   
  ctx.r5.u64 = r.r5;
  ctx.r6.u64 = r.r6;
  ctx.r7.u64 = r.r7;
  ctx.r8.u64 = 15;
  ctx.r9.s64 = int64_t(int32_t(kAdpcmSamples));
  ctx.r10.u64 = r.r10;
  ctx.r11.u64 = r.r11;
  ctx.f0.f64 = r.f0;
  ctx.f10.f64 = r.f10;
  ctx.f11.f64 = r.f11;
  ctx.f12.f64 = r.f12;
  ctx.f13.f64 = r.f13;
}


 















constexpr uint32_t kRampA = 0x82035AF4;         
constexpr uint32_t kRampB = 0x820712EC;         
constexpr uint32_t kRampC = 0x8206E520;         
constexpr uint32_t kRampD = 0x8206E020;         
constexpr uint32_t kRampVectors = 0x820D9F50;   
constexpr uint32_t kRampResult = 0x820D9F60;    

bool RampShape(PPCContext& ctx) {
  const uint32_t dst = ctx.r3.u32, src = ctx.r4.u32, stack = ctx.r1.u32 - 128;
  return (dst & 0x7F) == 0 && (src & 0xF) == 0 && Contiguous(dst, 1024) && Contiguous(src, 1024) &&
         (src == dst || !Overlap(src, 1024, dst, 1024)) && ctx.r1.u32 >= 128 && !Overlap(stack, 32, dst, 1024) &&
         !Overlap(stack, 32, src, 1024);
}

void RampNative(PPCContext& ctx, uint8_t* base) {
  const uint32_t sp = ctx.r1.u32;
  const double f1 = ctx.f1.f64, f2 = ctx.f2.f64;
  ctx.fpscr.disableFlushMode();
  const double f11 = double(float(std::fma(f2, double(LoadF(base, kRampA)), f1)));
  const double f0 = double(float(f2 * double(LoadF(base, kRampB))));
  const double f13 = double(LoadF(base, kRampC));
  const double f12 = double(LoadF(base, kRampD));
  for (uint32_t k = 0; k < 4; ++k) StoreF(base, sp - 128 + k * 4, float(f0));
  const double f0b = double(float(std::fma(f2, f13, f1)));
  const double f10 = double(float(f1 + f2));
  const double f0c = double(float(std::fma(f2, f12, f1)));
  StoreF(base, sp - 112, float(f1));
  StoreF(base, sp - 108, float(f10));
  StoreF(base, sp - 104, float(f0b));
  StoreF(base, sp - 100, float(f0c));
  V4 ramp = Make(float(f1), float(f10), float(f0b), float(f0c));
  const V4 slope = Splat(float(f0));
  V4 c[8];   
  for (uint32_t j = 0; j < 8; ++j) c[j] = Ld(Guest(base, kRampVectors + j * 16));
  uint8_t* const d = Guest(base, ctx.r3.u32);
  const uint8_t* const s = Guest(base, ctx.r4.u32);
  ctx.fpscr.enableFlushMode();
  for (uint32_t offset = 0; offset < 256; offset += 128) {
    V4 x[8];
    for (uint32_t j = 0; j < 8; ++j) x[j] = Ld(s + offset + j * 16);
    V4 g[8];
    g[0] = ramp;
    for (uint32_t j = 1; j < 8; ++j) g[j] = Fma(c[j - 1], slope, ramp);
    ramp = Fma(c[7], slope, ramp);
    for (uint32_t j = 0; j < 8; ++j) St(d + offset + j * 16, Mul(g[j], x[j]));
  }
  ctx.fpscr.disableFlushModeUnconditional();
  for (uint32_t k = 0; k < 4; ++k) StoreF(base, sp - 112 + k * 4, float(f11));
  const V4 flat = Splat(float(f11));
  ctx.fpscr.enableFlushMode();
  for (uint32_t offset = 256; offset < 1024; offset += 128) {
    V4 x[8];
    for (uint32_t j = 0; j < 8; ++j) x[j] = Ld(s + offset + j * 16);
    for (uint32_t j = 0; j < 8; ++j) St(d + offset + j * 16, Mul(flat, x[j]));
  }
  ctx.r3.s64 = int64_t(int32_t(kRampResult));
  ctx.f0.f64 = f0c;
  ctx.f10.f64 = f10;
  ctx.f11.f64 = f11;
  ctx.f12.f64 = f12;
  ctx.f13.f64 = f13;
}

 


















constexpr uint32_t kFetchScale = 0x820EFCB0;     
constexpr uint32_t kFetchStepK = 0x8206FB8C;     
constexpr uint32_t kFetchInitial = 0x8206E804;   

bool FetchShape(PPCContext& ctx, uint8_t* base) {
  const uint32_t obj = ctx.r3.u32, pos = ctx.r4.u32;
  const int32_t n = ctx.r5.s32, m = ctx.r6.s32;
  if (obj > 0xFFFFFE00u || n < 1 || n >= 32768 || m < 1 || m > int32_t(kMaxSamples) || int32_t(pos) < 0) return false;
  if (int32_t(pos + uint32_t(n) - 1) >= int32_t(Load32(base, obj + 184))) return false;   
  return Contiguous(ctx.r7.u32, uint64_t(m) * 4) && (n == m || Contiguous(ctx.r8.u32, uint64_t(n + 1) * 4));
}

void FetchNative(PPCContext& ctx, uint8_t* base) {
  const uint64_t obj64 = ctx.r3.u64;
  const uint32_t obj = ctx.r3.u32, pos = ctx.r4.u32;
  const int32_t n = ctx.r5.s32, m = ctx.r6.s32;
  const uint32_t out = ctx.r7.u32, scratch = ctx.r8.u32;
  const uint64_t a5 = ctx.r9.u64, a6 = ctx.r10.u64;
  const uint64_t sp = ctx.r1.u64;
  const auto decode = [&](int64_t index) {
    ctx.r3.u64 = obj64;
    ctx.r4.s64 = index;
    ctx.r5.u64 = a5;
    ctx.r6.u64 = a6;
    ctx.r1.u64 = uint32_t(sp - 176);
    sub_82816538(ctx, base);
    ctx.r1.u64 = sp;
  };
  if ((int32_t(pos) >> 5) != int32_t(Load32(base, obj + 208))) decode(int32_t(pos) >> 5);
  uint32_t write = out;
  ctx.fpscr.disableFlushMode();
  if (n != m) {
    StoreF(base, scratch, LoadF(base, obj + 164));
    write = scratch + 4;
  }
  const float scale = LoadF(base, kFetchScale);
  float last = LoadF(base, kFetchInitial);
  uint32_t k = pos & 31;
  for (int32_t i = 0; i < n; ++i) {
     
    last = LoadF(base, obj + 212 + k * 4) * scale;
    StoreF(base, write + uint32_t(i) * 4, last);
    if (++k == 32) {
      decode(int64_t(uint64_t(Load32(base, obj + 208))) + 1);
      ctx.fpscr.disableFlushMode();
      k = 0;
    }
  }
  if (n != m) {
    const uint32_t step = uint32_t(int32_t(uint32_t(n) << 16) / m);
    const float stepk = LoadF(base, kFetchStepK);
    uint32_t acc = step;
    for (int32_t i = 0; i < m - 1; ++i) {
      const uint32_t at = scratch + ((acc >> 16) & 0xFFFF) * 4;
      const float t = float(acc & 0xFFFF) * stepk;   
      const float t1 = LoadF(base, at + 4);
      const float t0 = LoadF(base, at);
      StoreF(base, out + uint32_t(i) * 4, float(std::fma(double(t), double(t1 - t0), double(t0))));
      acc += step;
    }
    StoreF(base, out + uint32_t(m - 1) * 4, LoadF(base, scratch + uint32_t(n) * 4));
  }
  StoreF(base, obj + 164, last);
  ctx.r3.s64 = 1;
}

 

















struct LaneStep {
  uint32_t in, a, b, c, n;
  bool accumulate;
  double f1, f2;
};

LaneStep LaneStepArgs(PPCContext& ctx, uint8_t* base) {
  const uint32_t s = ctx.r7.u32;
  LaneStep l;
  l.in = Load32(base, s + 0);
  l.a = Load32(base, s + 4);
  l.b = Load32(base, s + 16);
  l.c = Load32(base, s + 20);
  l.n = ctx.r4.s32 > 0 ? ctx.r4.u32 : 0;
  l.accumulate = ctx.r5.u32 != 0;
  l.f1 = double(LoadF(base, ctx.r3.u32 + 16));
  l.f2 = double(LoadF(base, ctx.r3.u32 + 20));
  return l;
}

bool LaneStepShape(PPCContext& ctx, uint8_t* base) {
  if (ctx.r4.s32 > int32_t(kMaxSamples) || ctx.r7.u32 > 0xFFFFFFE8u || ctx.r3.u32 > 0xFFFFFFE8u) return false;
  const LaneStep l = LaneStepArgs(ctx, base);
  const uint64_t bytes = uint64_t(l.n) * 4;
  const uint32_t p[4] = {l.in, l.a, l.b, l.c};
  for (int i = 0; i < 4; ++i) {
    if (!Contiguous(p[i], bytes)) return false;
    for (int j = 0; j < i; ++j)
      if (p[i] != p[j] && Overlap(p[i], bytes, p[j], bytes)) return false;
  }
  return true;
}

void LaneStepNative(PPCContext& ctx, uint8_t* base) {
  const LaneStep l = LaneStepArgs(ctx, base);
  ctx.fpscr.disableFlushMode();
  const double k = double(LoadF(base, kFilterConstant));
  const double f1 = l.f1, f2 = l.f2;
  uint32_t i = 0;
#if defined(__aarch64__)
  {
    uint8_t* const pa = Guest(base, l.a);
    uint8_t* const pb = Guest(base, l.b);
    uint8_t* const pc = Guest(base, l.c);
    const uint8_t* const pi = Guest(base, l.in);
    const float32x4_t vk = vdupq_n_f32(float(k)), vf2 = vdupq_n_f32(float(f2));
    const float64x2_t d1 = vdupq_n_f64(f1), d2 = vdupq_n_f64(f2);
     
    const auto fused = [](float32x4_t x, float64x2_t dy, float32x4_t z) {
      const float64x2_t lo = vfmaq_f64(vcvt_f64_f32(vget_low_f32(z)), vcvt_f64_f32(vget_low_f32(x)), dy);
      const float64x2_t hi = vfmaq_f64(vcvt_high_f64_f32(z), vcvt_high_f64_f32(x), dy);
      return vcvt_high_f32_f64(vcvt_f32_f64(lo), hi);
    };
    for (; i + 4 <= l.n; i += 4) {
      const uint32_t o = i * 4;
      const float32x4_t a = vsubq_f32(vaddq_f32(Ld(pa + o), vk), vk);
      St(pa + o, a);
       
      const float32x4_t t = vnegq_f32(fused(a, d1, vnegq_f32(Ld(pi + o))));
      St(pb + o, vsubq_f32(vaddq_f32(t, vk), vk));
      const float32x4_t u = fused(Ld(pb + o), d1, Ld(pa + o));
      St(pc + o, l.accumulate ? fused(u, d2, Ld(pc + o)) : vmulq_f32(u, vf2));
    }
  }
#endif
   
  for (; i < l.n; ++i) {
    const uint32_t o = i * 4;
    double f13 = double(LoadF(base, l.a + o));
    f13 = double(float(f13 + k));
    f13 = double(float(f13 - k));
    StoreF(base, l.a + o, float(f13));
    double f12 = double(LoadF(base, l.in + o));
    f13 = double(float(-std::fma(f1, f13, -f12)));
    f13 = double(float(f13 + k));
    f13 = double(float(f13 - k));
    StoreF(base, l.b + o, float(f13));
    f12 = double(LoadF(base, l.a + o));
    f13 = double(float(std::fma(f13, f1, f12)));
    if (l.accumulate) {
      f13 = double(float(std::fma(f13, f2, double(LoadF(base, l.c + o)))));
    } else {
      f13 = double(float(f13 * f2));
    }
    StoreF(base, l.c + o, float(f13));
  }
   

  ctx.r3.s64 = ctx.r4.s64 - int64_t(l.n);
  ctx.f0.f64 = k;
  ctx.f1.f64 = f1;
  ctx.f2.f64 = f2;
}

}   

REX_EXTERN(sub_827E7A40) {
  const int32_t mode = REXCVAR_GET(nfsps_audio_resampler_native);
  const uint32_t n = ctx.r4.u32;
  const uint32_t destination = ctx.r6.u32;
  const uint32_t pos_address = ctx.r7.u32;
  const uint32_t frac_address = ctx.r8.u32;
  const uint32_t step = ctx.r9.u32;
  bool supported = false;
  if (mode >= 1 && mode <= 3 && n <= kMaxSamples && step < (1u << 28)) {
    const uint32_t pos = Load32(base, pos_address);
    const uint32_t frac = Load16(base, frac_address);
     
    const uint64_t last = uint64_t(pos) + ((uint64_t(frac) + uint64_t(n) * step) >> 16);
    const uint64_t read_start = uint64_t(uint32_t(pos << 2) + ctx.r5.u32);
    const uint64_t bytes = uint64_t(n) * 4;
    supported = last < (1u << 30) && uint64_t(destination) + bytes <= (1ull << 32) &&
                read_start + (last - pos + 2) * 4 <= (1ull << 32) &&
                !Overlap(destination, bytes, read_start, (last - pos + 2) * 4) &&
                !Overlap(destination, bytes, pos_address, 4) && !Overlap(destination, bytes, frac_address, 4) &&
                !Overlap(pos_address, 4, frac_address, 4) && uint64_t(pos_address) + 4 <= (1ull << 32) &&
                uint64_t(frac_address) + 4 <= (1ull << 32);
  }
  const Range writes[] = {{destination, n * 4, true}, {pos_address, 4}, {frac_address, 4}};
  const bool single = REXCVAR_GET(nfsps_audio_float);
  Run(g_resampler, mode, supported, ctx, base, writes, 3, single ? ResamplerFloatNative : ResamplerNative,
      [](PPCContext& c, uint8_t* b) { __imp__sub_827E7A40(c, b); }, single);
}

REX_EXTERN(sub_827FAC88) {
  const int32_t mode = REXCVAR_GET(nfsps_audio_filter_native);
  const uint32_t in = ctx.r5.u32;
  const uint32_t out = ctx.r4.u32;
  const uint32_t state = ctx.r3.u32;
  const bool supported = in < 0xFFFFFC00u && out <= 0xFFFFFC00u && state <= 0xFFFFFFF0u;
  const Range writes[] = {{out, 1024, true}, {state, 16, true}};
  const bool single = REXCVAR_GET(nfsps_audio_float);
  Run(g_filter, mode, supported, ctx, base, writes, 2, single ? FilterFloatNative : FilterNative,
      [](PPCContext& c, uint8_t* b) { __imp__sub_827FAC88(c, b); }, single);
}

REX_EXTERN(sub_827F51B8) {
  const int32_t mode = REXCVAR_GET(nfsps_audio_gain_native);
  const bool supported = GainShape(ctx);
  const Range writes[] = {{ctx.r3.u32, supported ? ctx.r6.u32 * 4 : 0}};
  Run(g_gain, mode, supported, ctx, base, writes, 1, GainNative,
      [](PPCContext& c, uint8_t* b) { __imp__sub_827F51B8(c, b); });
}

REX_EXTERN(sub_827FB878) {
  const int32_t mode = REXCVAR_GET(nfsps_audio_mix_native);
  const bool supported = GainShape(ctx);
  const Range writes[] = {{ctx.r3.u32, supported ? ctx.r6.u32 * 4 : 0}};
  Run(g_mix, mode, supported, ctx, base, writes, 1, MixNative,
      [](PPCContext& c, uint8_t* b) { __imp__sub_827FB878(c, b); });
}

REX_EXTERN(sub_827F2080) {
  const int32_t mode = REXCVAR_GET(nfsps_audio_iirbank_native);
  thread_local std::vector<Range> writes;
  const bool supported = mode >= 1 && mode <= 3 && IirBankShape(ctx, base, writes);
  const bool single = supported && REXCVAR_GET(nfsps_audio_float);
  if (!single) {
    Run(g_iirbank, mode, supported, ctx, base, writes.data(), supported ? writes.size() : 0, IirBankNative,
        [](PPCContext& c, uint8_t* b) { __imp__sub_827F2080(c, b); });
    return;
  }
  const bool lanes = IirBankLanesOk(ctx, base, writes);
   
  for (size_t i = 2; i < writes.size(); ++i) writes[i].floats = true;
  if (lanes) {
    Run(g_iirbank, mode, supported, ctx, base, writes.data(), writes.size(),
        [](PPCContext& c, uint8_t* b) { IirBankFloatNative(c, b, true); },
        [](PPCContext& c, uint8_t* b) { __imp__sub_827F2080(c, b); }, true);
  } else {
    Run(g_iirbank, mode, supported, ctx, base, writes.data(), writes.size(),
        [](PPCContext& c, uint8_t* b) { IirBankFloatNative(c, b, false); },
        [](PPCContext& c, uint8_t* b) { __imp__sub_827F2080(c, b); }, true);
  }
}

REX_EXTERN(sub_827F2888) {
  const int32_t mode = REXCVAR_GET(nfsps_audio_section_native);
  const int32_t n = ctx.r3.s32;
  bool supported = false;
  Range writes[2] = {};
  if (mode >= 1 && mode <= 3 && n <= int32_t(kMaxSamples) && ctx.r1.u32 <= 0xFFFFFF00u) {
    const uint32_t bytes = n > 0 ? uint32_t(n) * 4 : 0;
    const uint32_t a = Load32(base, ctx.r1.u32 + 84);
    const uint32_t b = Load32(base, ctx.r1.u32 + 92);
     
    supported = uint64_t(a) + bytes <= (1ull << 32) && uint64_t(b) + bytes <= (1ull << 32) &&
                !Overlap(a, bytes, ctx.r1.u32 + 84, 20) && !Overlap(b, bytes, ctx.r1.u32 + 84, 20);
    writes[0] = {a, bytes, true};
    writes[1] = {b, bytes, true};
  }
  const bool single = REXCVAR_GET(nfsps_audio_float);
  Run(g_section, mode, supported, ctx, base, writes, 2, single ? SectionFloatNative : SectionNative,
      [](PPCContext& c, uint8_t* b) { __imp__sub_827F2888(c, b); }, single);
}

REX_EXTERN(sub_82816538) {
  const int32_t mode = REXCVAR_GET(nfsps_audio_adpcm_native);
  const bool supported = ctx.r3.u32 <= 0xFFFFFE00u;
  const Range writes[] = {{ctx.r3.u32 + 208, 4}, {ctx.r3.u32 + 212, 128, true}};
  const bool single = REXCVAR_GET(nfsps_audio_float);
  Run(g_adpcm, mode, supported, ctx, base, writes, 2, single ? AdpcmFloatNative : AdpcmNative,
      [](PPCContext& c, uint8_t* b) { __imp__sub_82816538(c, b); }, single);
}

REX_EXTERN(sub_827F53B8) {
  const int32_t mode = REXCVAR_GET(nfsps_audio_ramp_native);
  const bool supported = mode >= 1 && mode <= 3 && RampShape(ctx);
  const Range writes[] = {{ctx.r3.u32, supported ? 1024u : 0u}, {ctx.r1.u32 - 128, supported ? 32u : 0u}};
  Run(g_ramp, mode, supported, ctx, base, writes, 2, RampNative,
      [](PPCContext& c, uint8_t* b) { __imp__sub_827F53B8(c, b); });
}

REX_EXTERN(sub_82816C28) {
  const int32_t mode = REXCVAR_GET(nfsps_audio_fetch_native);
  const bool supported = mode >= 1 && mode <= 3 && FetchShape(ctx, base);
  Range writes[5] = {};
  if (supported) {
    const uint32_t obj = ctx.r3.u32;
    const uint32_t n = ctx.r5.u32, m = ctx.r6.u32;
    writes[0] = {obj + 164, 4};
    writes[1] = {obj + 208, 4};
    writes[2] = {obj + 212, 128};
    writes[3] = {ctx.r7.u32, m * 4};
    writes[4] = {ctx.r8.u32, n != m ? (n + 1) * 4 : 0u};
  }
  Run(g_fetch, mode, supported, ctx, base, writes, 5, FetchNative,
      [](PPCContext& c, uint8_t* b) { __imp__sub_82816C28(c, b); });
}

REX_EXTERN(sub_827F1A38) {
  const int32_t mode = REXCVAR_GET(nfsps_audio_lanestep_native);
   
  if (mode < 1 || mode > 3 || ctx.r7.u32 > 0xFFFFFFE8u || Load32(base, ctx.r7.u32 + 8) != 0) {
    __imp__sub_827F1A38(ctx, base);
    return;
  }
  const bool supported = LaneStepShape(ctx, base);
  Range writes[3] = {};
  if (supported) {
    const LaneStep l = LaneStepArgs(ctx, base);
    writes[0] = {l.a, l.n * 4};
    writes[1] = {l.b, l.n * 4};
    writes[2] = {l.c, l.n * 4};
  }
  Run(g_lanestep, mode, supported, ctx, base, writes, 3, LaneStepNative,
      [](PPCContext& c, uint8_t* b) { __imp__sub_827F1A38(c, b); });
}

 




constexpr uint32_t kCopyStep = 0x82AF9510;

REX_EXTERN(sub_82A641D8) {
  const uint32_t dst = ctx.r3.u32, src = ctx.r4.u32, n = ctx.r5.u32;
  const bool native = REXCVAR_GET(nfsps_memcpy_native);
  if (native) {
    if ((Bump(g_copy.calls) & 255) == 0) Report(g_copy, 1);
    if (n != 0 && Contiguous(dst, n) && Contiguous(src, n) && !Overlap(dst, n, src, n) &&
        Load32(base, kCopyStep) == 1) {
      Bump(g_copy.native);
      std::memcpy(Guest(base, dst), Guest(base, src), n);
      return;
    }
    Bump(g_copy.fallbacks);
  }
  __imp__sub_82A641D8(ctx, base);
}
