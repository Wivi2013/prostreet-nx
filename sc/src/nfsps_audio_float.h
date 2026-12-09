 
#pragma once

#include <cstdint>

namespace nfsps_audio_float {

 
struct FilterResult {
  uint32_t out, in, end;
  float f[14];
};
FilterResult Filter(uint8_t* base, uint32_t state, uint32_t out, uint32_t in, uint32_t coefficients);

 
struct ResamplerResult {
  uint32_t pos, frac;
  float k;
};
ResamplerResult Resample(uint8_t* base, uint32_t n, uint32_t source, uint32_t destination, uint32_t pos,
                         uint32_t frac, uint32_t step);

 

struct IirBankResult {
  uint32_t r4, r5, r6, r7, r8, r9, r10, r11;
  float f[14];
};
IirBankResult IirBank(uint8_t* base, uint32_t obj, uint32_t r4, bool lanes);

 
struct SectionResult {
  uint32_t r6, r7, r8, r9, r10, r11;
  float f0, f12, f13;
};
SectionResult Section(uint8_t* base, uint32_t sp, int32_t n, uint32_t r6, uint32_t r9, uint32_t r10, float f1,
                      float f2, float f3, float f4, float f5);

 
struct AdpcmResult {
  uint32_t r3, r5, r6, r7, r10, r11;
  float f0, f10, f11, f12, f13;
};
AdpcmResult Adpcm(uint8_t* base, uint32_t state, uint32_t index, uint32_t r5);

}   
