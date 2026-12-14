#include <algorithm>
#include <cstdint>

#include <rex/cvar.h>
#include <rex/ppc.h>

REXCVAR_DEFINE_BOOL(nfsps_guest_fetch_fast, false, "Performance",
                    "Use the native texture fetch update for the guest draw worker")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

REX_EXTERN(__imp__sub_82874A38);

namespace {

uint32_t LoadBE32(const uint8_t* address) {
  return __builtin_bswap32(*reinterpret_cast<const volatile uint32_t*>(address));
}

uint64_t LoadBE64(const uint8_t* address) {
  return __builtin_bswap64(*reinterpret_cast<const volatile uint64_t*>(address));
}

void StoreBE32(uint8_t* address, uint32_t value) {
  *reinterpret_cast<volatile uint32_t*>(address) = __builtin_bswap32(value);
}

void StoreBE64(uint8_t* address, uint64_t value) {
  *reinterpret_cast<volatile uint64_t*>(address) = __builtin_bswap64(value);
}

 
bool IsDrawWorkerTextureUpdate(uint64_t return_address) {
  return return_address == 0x82A27D68 || return_address == 0x82A27E28 ||
         return_address == 0x82A284C4 || return_address == 0x82A28584;
}

constexpr uint32_t kDeviceBytes = 13516;
constexpr uint32_t kTextureBytes = 52;

bool IsSeparateResource(uint32_t resource, uint32_t size, uint32_t device) {
  return resource && (resource & 3) == 0 && resource <= UINT32_MAX - size &&
         (resource + size <= device || resource >= device + kDeviceBytes);
}

bool UpdateTextureFetch(PPCContext& ctx, uint8_t* base) {
  const uint32_t device = ctx.r3.u32;
  const uint32_t slot = ctx.r4.u32;
  const uint32_t texture = ctx.r5.u32;
  const uint32_t stack = ctx.r1.u32;
  if (device == 0 || (device & 7) || device > UINT32_MAX - kDeviceBytes ||
      ctx.r4.u64 >= 32 || !IsSeparateResource(texture, kTextureBytes, device) ||
      stack < 176 || (stack & 3)) {
    return false;
  }

  uint8_t* const dev = base + device;
  uint8_t* const binding = dev + (3134 + slot) * 4;
  const uint32_t old_texture = LoadBE32(binding);
  uint32_t release_value = 0;
  uint32_t old_flags = 0;
  if (old_texture) {
    if (!IsSeparateResource(old_texture, 12, device)) {
      return false;
    }
    release_value = LoadBE32(dev + 10908);
    if (release_value == 0) {
      const uint32_t release_mask = LoadBE32(dev + 10912);
      old_flags = LoadBE32(base + old_texture);
      if (release_mask & old_flags) {
         
        return false;
      }
    }
  }

  StoreBE32(base + stack - 176, stack);
  const uint32_t fetch_offset = (slot + 48) * 24;
  uint8_t* const fetch = dev + fetch_offset;
  const uint8_t* const resource = base + texture;
  const uint32_t src0 = LoadBE32(resource + 28);
  const uint32_t src1 = LoadBE32(resource + 32);
  const uint32_t src2 = LoadBE32(resource + 36);
  const uint32_t src3 = LoadBE32(resource + 40);
  const uint32_t src4 = LoadBE32(resource + 44);
  const uint32_t src5 = LoadBE32(resource + 48);

  const uint32_t min_mip = std::max((src4 >> 2) & 0xF, uint32_t(dev[11942 + slot]));
  const uint32_t max_mip = std::min((src4 >> 6) & 0xF, uint32_t(dev[11968 + slot]));
  const uint32_t old_word1 = LoadBE32(fetch + 4);
  const uint32_t old_word4 = LoadBE32(fetch + 16);
  const uint32_t word0 = (src0 & ~0x003FFC00u) | (LoadBE32(fetch) & 0x003FFC00u);
  const uint32_t word1 = (((src1 & 0x1FFFFFFFu) + (((src1 >> 20) + 512u) & 0x1000u)) & ~0x800u) |
                         (old_word1 & 0x800u);
  const uint32_t word3 = (src3 & ~0x7FF80000u) | (LoadBE32(fetch + 12) & 0x7FF80000u);
  const uint32_t word4 = (old_word4 & ~0x3FCu) | ((min_mip << 2) & 0x3Cu) | ((max_mip << 6) & 0x3C0u);
  const uint32_t word5 = ((src5 & 0x1FFFFE00u) + (((src5 >> 20) + 512u) & 0x1000u)) |
                         (LoadBE32(fetch + 20) & 0x1FFu);

   
  StoreBE32(fetch, word0);
  StoreBE32(fetch + 4, word1);
  StoreBE32(fetch + 8, src2);
  StoreBE32(fetch + 12, word3);
  StoreBE32(fetch + 16, word4);
  StoreBE32(fetch + 20, word5);
  const uint64_t dirty = LoadBE64(dev + 24) | ctx.r6.u64;
  StoreBE64(dev + 24, dirty);
  StoreBE32(binding, texture);
  if (release_value) {
    StoreBE32(base + old_texture + 8, release_value);
  }

   
  ctx.r12.u64 = ctx.lr;
  ctx.lr = 0x82874A40;
  ctx.r11.u64 = old_texture ? release_value : ctx.r3.u64 + fetch_offset;
  ctx.r4.u64 += ctx.r3.u64;
  ctx.r3.u64 = min_mip;
  ctx.r7.u64 = old_word1;
  ctx.r8.u64 = dirty;
  ctx.r9.u64 = max_mip;
  ctx.r10.u64 = (uint64_t(old_word4) << 32) | word4;
  if (old_texture && !release_value) {
    ctx.r10.u64 = old_flags;
  }
  return true;
}

}   

REX_EXTERN(sub_82874A38) {
  static const bool enabled = REXCVAR_GET(nfsps_guest_fetch_fast);
  if (enabled && IsDrawWorkerTextureUpdate(ctx.lr) && UpdateTextureFetch(ctx, base)) {
    return;
  }
  __imp__sub_82874A38(ctx, base);
}
