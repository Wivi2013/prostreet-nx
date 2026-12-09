#pragma once
 







#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace nfsps::native::texture_detile {

struct Level {
  const uint8_t* source=nullptr;    
  size_t source_bytes=0;
  uint8_t* destination=nullptr;     
  uint32_t bw=0,bh=0,d=1,layers=1;  
  uint32_t ox=0,oy=0,oz=0;          
  uint32_t block_bytes=0,block_log=0;
  uint32_t row_pitch_bytes=0;
  uint64_t array_slice_stride_bytes=0;
  uint32_t z_slice_stride_block_rows=0;
  bool tiled=false;
};

 

inline void CopyRun(uint8_t* destination,const uint8_t* source,size_t bytes) {
  switch(bytes) {
    case 4:std::memcpy(destination,source,4);return;
    case 8:std::memcpy(destination,source,8);return;
    case 16:std::memcpy(destination,source,16);return;
    case 32:std::memcpy(destination,source,32);return;
    default:std::memcpy(destination,source,bytes);return;
  }
}

constexpr uint32_t TiledRunBlocks(uint32_t block_log) {
  return block_log>=4?1u:std::min(8u,16u>>block_log);
}

 

template<class TiledOffset2D>
bool CopyLevel(const Level& c,TiledOffset2D tiled_offset_2d,uint64_t* calls=nullptr) {
  const uint32_t pitch=c.block_bytes?c.row_pitch_bytes/c.block_bytes:0;
  const uint32_t run=TiledRunBlocks(c.block_log);
  const size_t row_bytes=size_t(c.bw)*c.block_bytes;
  for(uint32_t layer=0;layer<c.layers;++layer)for(uint32_t z=0;z<c.d;++z)for(uint32_t y=0;y<c.bh;++y) {
    const uint32_t by=y+c.oy,bz=z+c.oz;
    const uint64_t slice=uint64_t(layer)*c.array_slice_stride_bytes;
    uint8_t* out=c.destination+((size_t(layer)*c.d+z)*c.bh+y)*row_bytes;
    if(!c.tiled) {
      if(!c.bw)continue;
      const uint64_t from=slice+(uint64_t(bz)*c.z_slice_stride_block_rows+by)*c.row_pitch_bytes+
          uint64_t(c.ox)*c.block_bytes;
      if(from>c.source_bytes||row_bytes>c.source_bytes-from)return false;
      std::memcpy(out,c.source+from,row_bytes);
      if(calls)++*calls;
      continue;
    }
    for(uint32_t x=0;x<c.bw;) {
      const uint32_t bx=x+c.ox;
      const uint32_t count=std::min(run-(bx&(run-1)),c.bw-x);
      const uint64_t from=slice+uint32_t(tiled_offset_2d(int32_t(bx),int32_t(by),pitch,c.block_log));
      const size_t bytes=size_t(count)*c.block_bytes;
      if(from>c.source_bytes||bytes>c.source_bytes-from)return false;
      CopyRun(out+size_t(x)*c.block_bytes,c.source+from,bytes);
      if(calls)++*calls;
      x+=count;
    }
  }
  return true;
}

}   
