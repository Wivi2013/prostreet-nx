/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2025 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 */

#version 460

 








layout(local_size_x = 32, local_size_y = 32, local_size_z = 1) in;

layout(push_constant) uniform ResolveDownscaleConstants {
  uint xe_downscale_scale_x;            
  uint xe_downscale_scale_y;            
  uint xe_downscale_pixel_size_log2;    
  uint xe_downscale_tile_count;         
  uint xe_downscale_source_offset_bytes;    





  uint xe_downscale_half_pixel_offset;
};

 
layout(std430, set = 0, binding = 0) readonly buffer SourceBuffer {
  uint data[];
} xe_resolve_source;

 
layout(std430, set = 0, binding = 1) writeonly buffer DestBuffer {
  uint data[];
} xe_resolve_dest;

 
shared uint gs_tile_data[32 * 32];

void main() {
  uint tile_index = gl_WorkGroupID.x;

   
  if (tile_index >= xe_downscale_tile_count) {
    return;
  }

  uint row = gl_LocalInvocationID.y;
  uint column = gl_LocalInvocationID.x;
  uint pixel_index = row * 32u + column;   

  uint pixel_size = 1u << xe_downscale_pixel_size_log2;
  uint tile_size_1x = 32u * 32u * pixel_size;
  uint scale_xy = xe_downscale_scale_x * xe_downscale_scale_y;
  uint tile_size_scaled = tile_size_1x * scale_xy;

   




  uint block_sample_offset = 0u;
  if (xe_downscale_half_pixel_offset != 0u && scale_xy > 1u) {
    uint offset_x = xe_downscale_scale_x >> 1u;
    uint offset_y = xe_downscale_scale_y >> 1u;
    block_sample_offset = offset_x + offset_y * xe_downscale_scale_x;
  }

   


  uint src_byte_offset = xe_downscale_source_offset_bytes +
                         tile_index * tile_size_scaled +
                         pixel_index * pixel_size * scale_xy +
                         block_sample_offset * pixel_size;
  uint src_offset = src_byte_offset >> 2u;

   
  uint dst_byte_offset = tile_index * tile_size_1x +
                         pixel_index * pixel_size;
  uint dst_offset = dst_byte_offset >> 2u;

   
  switch (xe_downscale_pixel_size_log2) {
    case 0u: {   

      uint src_word = xe_resolve_source.data[src_offset];
      uint byte_val = (src_word >> ((src_byte_offset & 3u) * 8u)) & 0xFFu;

       
      uint pack_index = pixel_index >> 2u;    
      uint byte_pos = pixel_index & 3u;       

       
      uint contribution = byte_val << (byte_pos * 8u);
      if (byte_pos == 0u) {
        gs_tile_data[pack_index] = contribution;
      }
      barrier();
      if (byte_pos != 0u) {
        atomicOr(gs_tile_data[pack_index], contribution);
      }
      barrier();

       
      if (byte_pos == 0u) {
        xe_resolve_dest.data[tile_index * (32u * 32u / 4u) + pack_index] =
            gs_tile_data[pack_index];
      }
      break;
    }
    case 1u: {   

      uint src_word = xe_resolve_source.data[src_offset];
      uint short_val = (src_word >> ((src_byte_offset & 2u) * 8u)) & 0xFFFFu;

       
      uint pack_index = pixel_index >> 1u;    
      uint short_pos = pixel_index & 1u;      

       
      uint contribution = short_val << (short_pos * 16u);
      if (short_pos == 0u) {
        gs_tile_data[pack_index] = contribution;
      }
      barrier();
      if (short_pos != 0u) {
        atomicOr(gs_tile_data[pack_index], contribution);
      }
      barrier();

       
      if (short_pos == 0u) {
        xe_resolve_dest.data[tile_index * (32u * 32u * 2u / 4u) + pack_index] =
            gs_tile_data[pack_index];
      }
      break;
    }
    case 2u: {   
      xe_resolve_dest.data[dst_offset] = xe_resolve_source.data[src_offset];
      break;
    }
    case 3u: {   
      xe_resolve_dest.data[dst_offset] = xe_resolve_source.data[src_offset];
      xe_resolve_dest.data[dst_offset + 1u] =
          xe_resolve_source.data[src_offset + 1u];
      break;
    }
  }
}
