#include "nfsps_vp6_native.h"

#include <atomic>

extern std::atomic<uint32_t> rex_guest_movie_frames;
REX_EXTERN(__imp__sub_8285D410);
REX_EXTERN(__imp__sub_8285D370);

REX_EXTERN(sub_8285D410) {
  if (nfsps_vp6::Decode(ctx, base)) return;
  __imp__sub_8285D410(ctx, base);
}

REX_EXTERN(sub_8285D370) {
  __imp__sub_8285D370(ctx, base);
  rex_guest_movie_frames.fetch_add(1, std::memory_order_relaxed);
}
