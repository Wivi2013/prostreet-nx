 




















#include "nfsps_audio_float.h"

#include <bit>
#include <cmath>
#include <cstring>

#if defined(__aarch64__) && !defined(NFSPS_AUDIO_FLOAT_PORTABLE_LANES)
#include <arm_neon.h>
#define NFSPS_AUDIO_FLOAT_NEON 1
#else
#define NFSPS_AUDIO_FLOAT_NEON 0
#endif

namespace nfsps_audio_float {
namespace {

 

#if defined(_WIN32) || (defined(__APPLE__) && defined(__aarch64__))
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
inline uint32_t Load16(uint8_t* base, uint32_t address) {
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

constexpr uint32_t kFilterConstant = 0x820EFD48;
constexpr uint32_t kResamplerConstant = 0x820EFD5C;
constexpr uint32_t kIirBankSamples = 256;
constexpr uint32_t kAdpcmTableA = 0x82AFD788;
constexpr uint32_t kAdpcmTableB = 0x82AFD798;
constexpr uint32_t kAdpcmSamples = 0x82AFD7A8;

 
#if NFSPS_AUDIO_FLOAT_NEON
using V4 = float32x4_t;
inline V4 Dup(float a) { return vdupq_n_f32(a); }
inline V4 FromArray(const float* a) { return vld1q_f32(a); }
inline void ToArray(float* a, V4 v) { vst1q_f32(a, v); }
inline V4 Mul(V4 a, V4 b) { return vmulq_f32(a, b); }
inline V4 Sub(V4 a, V4 b) { return vsubq_f32(a, b); }
inline V4 Add(V4 a, V4 b) { return vaddq_f32(a, b); }
inline V4 Fma(V4 a, V4 b, V4 c) { return vfmaq_f32(c, a, b); }   
#else
struct V4 {
  float v[4];
};
inline V4 Dup(float a) { return {{a, a, a, a}}; }
inline V4 FromArray(const float* a) { return {{a[0], a[1], a[2], a[3]}}; }
inline void ToArray(float* a, V4 x) { std::memcpy(a, x.v, 16); }
inline V4 Mul(V4 a, V4 b) { return {{a.v[0] * b.v[0], a.v[1] * b.v[1], a.v[2] * b.v[2], a.v[3] * b.v[3]}}; }
inline V4 Sub(V4 a, V4 b) { return {{a.v[0] - b.v[0], a.v[1] - b.v[1], a.v[2] - b.v[2], a.v[3] - b.v[3]}}; }
inline V4 Add(V4 a, V4 b) { return {{a.v[0] + b.v[0], a.v[1] + b.v[1], a.v[2] + b.v[2], a.v[3] + b.v[3]}}; }
inline V4 Fma(V4 a, V4 b, V4 c) {
  return {{std::fmaf(a.v[0], b.v[0], c.v[0]), std::fmaf(a.v[1], b.v[1], c.v[1]), std::fmaf(a.v[2], b.v[2], c.v[2]),
           std::fmaf(a.v[3], b.v[3], c.v[3])}};
}
#endif

 
struct IirChannel {
  float f0, f2, f4, f6, f7, f8, f9, f10, f11, f12, f13;
};

}   

 


FilterResult Filter(uint8_t* base, uint32_t state, uint32_t out, uint32_t in, uint32_t coefficients) {
  const uint32_t end = in + 1024;
  float f0 = LoadF(base, coefficients + 0);
  float f13 = LoadF(base, coefficients + 4);
  float f12 = LoadF(base, coefficients + 8);
  float f11 = LoadF(base, coefficients + 12);
  float f10 = LoadF(base, coefficients + 16);
  float f30 = LoadF(base, state + 0);
  float f28 = LoadF(base, state + 4);
  float f1 = LoadF(base, state + 8);
  float f31 = LoadF(base, state + 12);
  const float f9 = LoadF(base, kFilterConstant);
  float f2, f3, f4, f5, f6, f7, f8, f24, f25, f26, f27, f29;
  do {
    f8 = LoadF(base, in + 0);
    f27 = (f8 * f12);
    f7 = LoadF(base, in + 4);
    f26 = (f7 * f12);
    f5 = LoadF(base, in + 12);
    f25 = (f7 * f11);
    f6 = LoadF(base, in + 8);
    f24 = (f6 * f11);
    f4 = LoadF(base, in + 16);
    f3 = LoadF(base, in + 20);
    f2 = LoadF(base, in + 24);
    f29 = LoadF(base, in + 28);
    in += 32;
    f28 = std::fmaf(f28, f10, f27);
    f26 = std::fmaf(f8, f11, f26);
    f27 = (f5 * f11);
    f8 = std::fmaf(f8, f10, f25);
    f7 = std::fmaf(f7, f10, f24);
    f25 = (f4 * f11);
    f28 = std::fmaf(f30, f11, f28);
    f30 = std::fmaf(f30, f10, f26);
    f27 = std::fmaf(f6, f10, f27);
    f8 = std::fmaf(f6, f12, f8);
    f7 = std::fmaf(f5, f12, f7);
    f5 = std::fmaf(f5, f10, f25);
    f6 = (f28 + f9);
    f30 = (f30 + f9);
    f28 = std::fmaf(f4, f12, f27);
    f27 = (f8 + f9);
    f26 = (f7 + f9);
    f5 = std::fmaf(f3, f12, f5);
    f8 = -std::fmaf(f1, f0, -f6);
    f28 = (f28 + f9);
    f5 = (f5 + f9);
    f8 = -std::fmaf(f31, f13, -f8);
    StoreF(base, out + 0, f8);
    f7 = -std::fmaf(f8, f0, -f30);
    f30 = (f3 * f11);
    f7 = -std::fmaf(f1, f13, -f7);
    StoreF(base, out + 4, f7);
    f4 = std::fmaf(f4, f10, f30);
    f30 = f29;
    f6 = -std::fmaf(f7, f0, -f27);
    f6 = -std::fmaf(f8, f13, -f6);
    StoreF(base, out + 8, f6);
    f1 = -std::fmaf(f6, f0, -f26);
    f1 = -std::fmaf(f7, f13, -f1);
    StoreF(base, out + 12, f1);
    f7 = std::fmaf(f2, f12, f4);
    f31 = -std::fmaf(f1, f0, -f28);
    f28 = (f2 * f11);
    f7 = (f7 + f9);
    f31 = -std::fmaf(f6, f13, -f31);
    StoreF(base, out + 16, f31);
    f8 = std::fmaf(f3, f10, f28);
    f28 = f2;
    f6 = -std::fmaf(f31, f0, -f5);
    f5 = std::fmaf(f29, f12, f8);
    f8 = -std::fmaf(f1, f13, -f6);
    StoreF(base, out + 20, f8);
    f6 = (f5 + f9);
    f7 = -std::fmaf(f8, f0, -f7);
    f7 = -std::fmaf(f31, f13, -f7);
    StoreF(base, out + 24, f7);
    f31 = f7;
    f7 = -std::fmaf(f7, f0, -f6);
    f1 = -std::fmaf(f8, f13, -f7);
    StoreF(base, out + 28, f1);
    out += 32;
  } while (in < end);
  StoreF(base, state + 0, f30);
  StoreF(base, state + 4, f28);
  StoreF(base, state + 8, f1);
  StoreF(base, state + 12, f31);
  return {out, in, end, {f0, f1, f2, f3, f4, f5, f6, f7, f8, f9, f10, f11, f12, f13}};
}

 
ResamplerResult Resample(uint8_t* base, uint32_t n, uint32_t source, uint32_t destination, uint32_t pos,
                         uint32_t frac, uint32_t step) {
  const float k = LoadF(base, kResamplerConstant);
  for (uint32_t i = 0; i < n; ++i) {
    const uint32_t address = (pos << 2) + source;
    const float s0 = LoadF(base, address);
    const float s1 = LoadF(base, address + 4);
     
    const float d = s1 - s0;
    const float t = float(int32_t(frac)) * k;
    StoreF(base, destination + i * 4, std::fmaf(d, t, s0));
    const uint32_t acc = frac + step;
    pos += (acc >> 16) & 0xFFFF;
    frac = acc & 0xFFFF;
  }
  return {pos, frac, k};
}

 
IirBankResult IirBank(uint8_t* base, uint32_t obj, uint32_t r4, bool lanes) {
  const uint32_t r29 = r4 + 0x3000C;
  const uint32_t r28 = r4 + 0x30010;
  const uint32_t count = Load32(base, obj + 40);
  const uint32_t in_state = Load16(base, obj + 44) + obj;
  const uint32_t out_state = Load16(base, obj + 46) + obj;
  const uint32_t r7 = Load32(base, r29);
  const uint32_t r6 = Load32(base, r28);
   
  const uint32_t stride_in = Load16(base, r7 + 14);
  const uint32_t stride_out = Load16(base, r6 + 14);
  const uint32_t in_samples = Load32(base, r7 + 4);
  const uint32_t out_samples = Load32(base, r6 + 4);
  const float k = LoadF(base, kFilterConstant);
  const float c0 = LoadF(base, obj + 0), c1 = LoadF(base, obj + 4), c2 = LoadF(base, obj + 8),
              c3 = LoadF(base, obj + 12), c4 = LoadF(base, obj + 16), c6 = LoadF(base, obj + 24),
              c7 = LoadF(base, obj + 28), c8 = LoadF(base, obj + 32), c9 = LoadF(base, obj + 36);
  const auto out_of = [&](uint32_t ch) { return ((stride_out * ch) << 2) + out_samples; };
  const auto in_of = [&](uint32_t ch) { return ((stride_in * ch) << 2) + in_samples; };
  const auto load_channel = [&](uint32_t ch) {
    const uint32_t r11 = in_state + 8 + 20 * ch;
    const uint32_t r10 = out_state + 12 + 20 * ch;
    IirChannel c{};
    c.f11 = LoadF(base, r11 - 8);
    c.f12 = LoadF(base, r11 - 4);
    c.f13 = LoadF(base, r11);
    c.f0 = LoadF(base, r11 + 4);
    c.f8 = LoadF(base, r10 - 8);
    c.f9 = LoadF(base, r10 - 4);
    c.f10 = LoadF(base, r10);
    c.f7 = LoadF(base, r10 + 4);
    return c;
  };
  const auto store_channel = [&](uint32_t ch, const IirChannel& c) {
    const uint32_t r11 = in_state + 8 + 20 * ch;
    const uint32_t r10 = out_state + 12 + 20 * ch;
    StoreF(base, r11 - 8, c.f11);
    StoreF(base, r11 - 4, c.f12);
    StoreF(base, r11, c.f13);
    StoreF(base, r11 + 4, c.f0);
    StoreF(base, r11 + 8, c.f6);
    StoreF(base, r10 - 8, c.f8);
    StoreF(base, r10 - 4, c.f9);
    StoreF(base, r10, c.f10);
    StoreF(base, r10 + 4, c.f7);
  };
  IirChannel last{};
  uint32_t ch = 0;
  if (lanes) {
    const V4 vc0 = Dup(c0), vc1 = Dup(c1), vc2 = Dup(c2), vc3 = Dup(c3), vc4 = Dup(c4), vc6 = Dup(c6),
             vc7 = Dup(c7), vc8 = Dup(c8), vc9 = Dup(c9), vk = Dup(k);
    for (; ch < count; ch += 4) {
      const uint32_t m = count - ch < 4 ? count - ch : 4;
      IirChannel s[4];
      uint32_t in[4], out[4];
      for (uint32_t l = 0; l < 4; ++l) {
        const uint32_t c = ch + (l < m ? l : 0);   
        s[l] = load_channel(c);
        in[l] = in_of(c);
        out[l] = out_of(c);
      }
#define NFSPS_LANES(field) \
  V4 field;                \
  {                        \
    float t[4] = {s[0].field, s[1].field, s[2].field, s[3].field}; \
    field = FromArray(t);  \
  }
      NFSPS_LANES(f0) NFSPS_LANES(f2) NFSPS_LANES(f4) NFSPS_LANES(f6) NFSPS_LANES(f7) NFSPS_LANES(f8)
      NFSPS_LANES(f9) NFSPS_LANES(f10) NFSPS_LANES(f11) NFSPS_LANES(f12) NFSPS_LANES(f13)
#undef NFSPS_LANES
      for (uint32_t n = 0; n < kIirBankSamples; ++n) {
        float x[4];
        for (uint32_t l = 0; l < 4; ++l) x[l] = LoadF(base, in[l] + n * 4);
        f6 = f0;
        f0 = f13;
        f13 = f12;
        f12 = f11;
        f11 = FromArray(x);
        f2 = Mul(vc7, f9);
        const V4 f27 = f7, f30 = f10;
        f7 = f10;
        f10 = f9;
        f9 = f8;
        f4 = Mul(vc1, f12);
        f8 = Fma(vc6, f8, f2);
        f4 = Fma(vc0, f11, f4);
        f8 = Fma(vc8, f30, f8);
        f4 = Fma(f13, vc2, f4);
        f8 = Fma(vc9, f27, f8);
        f4 = Fma(vc3, f0, f4);
        f4 = Fma(f6, vc4, f4);
        f8 = Sub(f4, f8);
        f8 = Add(f8, vk);
        float y[4];
        ToArray(y, f8);
        for (uint32_t l = 0; l < m; ++l) StoreF(base, out[l] + n * 4, y[l]);
      }
      float a0[4], a2[4], a4[4], a6[4], a7[4], a8[4], a9[4], a10[4], a11[4], a12[4], a13[4];
      ToArray(a0, f0), ToArray(a2, f2), ToArray(a4, f4), ToArray(a6, f6), ToArray(a7, f7), ToArray(a8, f8);
      ToArray(a9, f9), ToArray(a10, f10), ToArray(a11, f11), ToArray(a12, f12), ToArray(a13, f13);
      for (uint32_t l = 0; l < m; ++l) {
        const IirChannel c{a0[l], a2[l], a4[l], a6[l], a7[l], a8[l], a9[l], a10[l], a11[l], a12[l], a13[l]};
        store_channel(ch + l, c);
        last = c;
      }
    }
  } else {
    for (; ch < count; ++ch) {
      IirChannel c = load_channel(ch);
      const uint32_t in = in_of(ch), out = out_of(ch);
      for (uint32_t n = 0; n < kIirBankSamples; ++n) {
        c.f6 = c.f0;
        c.f0 = c.f13;
        c.f13 = c.f12;
        c.f12 = c.f11;
        c.f11 = LoadF(base, in + n * 4);
        c.f2 = c7 * c.f9;
        const float f27 = c.f7, f30 = c.f10;
        c.f7 = c.f10;
        c.f10 = c.f9;
        c.f9 = c.f8;
        c.f4 = c1 * c.f12;
        c.f8 = std::fmaf(c6, c.f8, c.f2);
        c.f4 = std::fmaf(c0, c.f11, c.f4);
        c.f8 = std::fmaf(c8, f30, c.f8);
        c.f4 = std::fmaf(c.f13, c2, c.f4);
        c.f8 = std::fmaf(c9, f27, c.f8);
        c.f4 = std::fmaf(c3, c.f0, c.f4);
        c.f4 = std::fmaf(c.f6, c4, c.f4);
        c.f8 = c.f4 - c.f8;
        c.f8 = c.f8 + k;
        StoreF(base, out + n * 4, c.f8);
      }
      store_channel(ch, c);
      last = c;
    }
  }
  IirBankResult r{};
  r.r4 = 0;
  r.r6 = r6;
  r.r7 = r7;
  r.r8 = count;
  r.r9 = count;   
  r.r10 = out_state + 12 + 20 * count;
  r.r11 = in_state + 8 + 20 * count;
  {
     
    const uint32_t lc = count - 1;
    r.r5 = in_of(lc) - out_of(lc);
  }
  const float f[14] = {last.f0, c2, last.f2, c0, last.f4, k, last.f6, last.f7, last.f8, last.f9, last.f10, last.f11,
                       last.f12, last.f13};
  std::memcpy(r.f, f, sizeof(f));
  return r;
}

 
SectionResult Section(uint8_t* base, uint32_t sp, int32_t n, uint32_t r6, uint32_t r9, uint32_t r10, float f1,
                      float f2, float f3, float f4, float f5) {
  uint32_t r11 = Load32(base, sp + 100);
  float f0 = f5, f12 = 0, f13 = 0;
  uint32_t r7, r8;
  if (r11 == 0) {
    r8 = Load32(base, sp + 92);
    r10 += 4;
    r11 = Load32(base, sp + 84);
    r7 = r9 - r8;
    r8 = r8 - r11;
    r9 = uint32_t(n);
    do {
      r6 = r8 + r11;
      f13 = LoadF(base, r10);
      --r9;
      f12 = LoadF(base, r6 + r7);
      f0 = -std::fmaf(f0, f1, -f12);
      f0 = -std::fmaf(f13, f2, -f0);
      StoreF(base, r11, f0);
      f0 = LoadF(base, r10 - 4);
      f13 = LoadF(base, r10);
      r10 += 4;
      f0 = std::fmaf(f0, f3, f13);
      f0 = f0 * f4;
      StoreF(base, r8 + r11, f0);
      f0 = LoadF(base, r11);
      r11 += 4;
    } while (r9 != 0);
  } else {
    r11 = Load32(base, sp + 92);
    r10 += 4;
    r7 = r9 - r11;
    r9 = Load32(base, sp + 84);
    r8 = r9 - r11;
    r9 = uint32_t(n);
    do {
      f13 = LoadF(base, r11 + r7);
      --r9;
      f0 = -std::fmaf(f0, f1, -f13);
      f12 = LoadF(base, r10);
      f0 = -std::fmaf(f12, f2, -f0);
      StoreF(base, r8 + r11, f0);
      f13 = LoadF(base, r10);
      f0 = LoadF(base, r10 - 4);
      r10 += 4;
      f0 = std::fmaf(f0, f3, f13);
      f13 = LoadF(base, r11);
      f0 = std::fmaf(f0, f4, f13);
      StoreF(base, r11, f0);
      f0 = LoadF(base, r8 + r11);
      r11 += 4;
    } while (r9 != 0);
     
  }
  return {r6, r7, r8, r9, r10, r11, f0, f12, f13};
}

 
AdpcmResult Adpcm(uint8_t* base, uint32_t state, uint32_t index, uint32_t r5_in) {
  Store32(base, state + 208, index);
  const uint32_t block = (r5_in & 0xFF) == 0 ? Load32(base, state + 200) + index * 19
                                             : (index - Load32(base, state + 152)) * 19 + state;
  const auto seed = [&](uint32_t low, uint32_t high) {
    const uint32_t v = (Load8(base, block + low) & 0xF0) + (uint32_t(int32_t(int8_t(Load8(base, block + high)))) << 8);
    return float(int32_t(v));   
  };
  StoreF(base, state + 212, seed(0, 1));
  StoreF(base, state + 216, seed(2, 3));
  const uint32_t b0 = Load8(base, block + 0);
  const uint32_t b2 = Load8(base, block + 2);
  const uint32_t filter = (b0 << 2) & 0x3C;
  const uint32_t shift = (b2 << 4) & 0xF0;
  const float f12 = LoadF(base, filter + kAdpcmTableA);
  const float f11 = LoadF(base, filter + kAdpcmTableB);
  uint32_t out = state + 220;
  uint32_t r5 = 0, r11 = 0;
  float f0 = 0, f10 = 0, f13 = 0;
  for (uint32_t i = 0; i < 15; ++i) {
    const uint32_t byte = Load8(base, block + 4 + i);
    f13 = LoadF(base, out - 8);
    f0 = LoadF(base, out - 4);
    r5 = ((byte >> 4) + shift) << 2;
    r11 = ((byte & 0xF) + shift) << 2;
    f10 = LoadF(base, r5 + kAdpcmSamples);
    f13 = std::fmaf(f13, f11, f10);
    f13 = std::fmaf(f0, f12, f13);
    StoreF(base, out, f13);
    f10 = LoadF(base, r11 + kAdpcmSamples);
    f13 = std::fmaf(f13, f12, f10);
    f0 = std::fmaf(f0, f11, f13);
    StoreF(base, out + 4, f0);
    out += 8;
  }
  return {b2, r5, block + 4, shift, out, r11, f0, f10, f11, f12, f13};
}

}   
