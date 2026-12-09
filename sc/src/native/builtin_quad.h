#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <span>
namespace nfsps::native {
 

inline bool CoversViewportAxis(uint32_t offset,uint32_t extent,float scale,
                               float shift,uint32_t draw_extent) {
  if(!extent||!draw_extent||!std::isfinite(scale)||!std::isfinite(shift))return false;
  const float lo=std::max(-1.0f,shift-std::abs(scale));
  const float hi=std::min(1.0f,shift+std::abs(scale));
  const float first=float(offset)+(lo+1.0f)*0.5f*float(extent);
  const float last=float(offset)+(hi+1.0f)*0.5f*float(extent);
  return first<0.5f && last>float(draw_extent)-0.5f;
}

 




inline bool IsBuiltinQuad(std::span<const uint32_t> current,
                          std::span<const uint8_t> reference,bool composite=false) {
  if(current.size()!=24||reference.size()!=96)return false;
   

  if(composite&&(current[12]!=0x05F80000||current[13]!=0x40253FC8||current[14]!=0x00000305))return false;
  for(uint32_t i=0;i<21;++i) {
    const auto* p=reference.data()+i*4;
    const uint32_t expected=uint32_t(p[0])<<24|uint32_t(p[1])<<16|uint32_t(p[2])<<8|p[3];
    uint32_t mask=~0u;
    if(i==9||i==12)mask=0xC00FFFFF;  
    else if(i==10||i==13)mask=0xC0C00000;  
    else if(i==11||i==14)mask=0x80000000;  
    const uint32_t actual=i==13&&composite?current[i]^0x40000000u:current[i];
    if((actual&mask)!=(expected&mask))return false;
  }
  return true;
}

 

inline bool CoversClipRectangle(std::span<const uint32_t> code,
                               const std::array<std::array<float, 3>, 4>& positions) {
  if (code.size() != 24 || code[9] != 0x25F81000 || code[10] != 0x00393A88 ||
      code[11] != 0x00000005) return false;
  unsigned seen = 0, previous = 0, first = 0;
  for (const auto& [x, y, z] : positions) {
    if ((x != -1.0f && x != 1.0f) || (y != -1.0f && y != 1.0f) || !(z >= 0.0f && z <= 1.0f)) {
      return false;
    }
    const unsigned corner = unsigned(x > 0.0f) | (unsigned(y > 0.0f) << 1);
    if ((seen & (1u << corner)) || (seen && (previous ^ corner) == 3)) return false;
    if (!seen) first = corner;
    seen |= 1u << corner;
    previous = corner;
  }
  return (previous ^ first) != 3;
}
}
