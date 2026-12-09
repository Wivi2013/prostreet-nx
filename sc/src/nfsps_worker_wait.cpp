 
#include <rex/platform.h>
#include <rex/ppc/context.h>
#include <rex/ppc/func.h>

#if REX_PLATFORM_SWITCH
#include <rex/cvar.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include "mwport/nfsmw_esperas_tiron.h"

#if defined(NFSPS_MWPORT)
REXCVAR_DECLARE(bool, nfsps_nativo_diag_entrega_anillo);
#endif
extern "C" void svcSleepThread(int64_t nanoseconds);

REXCVAR_DEFINE_BOOL(nfsps_worker_wait, true, "Performance",
                    "Sleep 100 us when the 8225CB90 worker has no pending work");
REXCVAR_DEFINE_BOOL(nfsps_graphics_wait_backoff, true, "Performance",
                    "Sleep 50 us on the 82853E70 graphics completion retry path");
REXCVAR_DEFINE_INT32(nfsps_frame_wait_sleep_us, 100, "Performance",
                     "Main thread waiting for the 8225CB90 worker in 8225CCC8: sleep this many us per poll "
                     "instead of spinning (0 = the game's spin)");
REXCVAR_DEFINE_INT32(nfsps_worker_queue_wait_us, 50, "Performance",
                     "8225CB90 worker with work flagged but its queue empty (its inner loop): sleep this many us "
                     "per empty poll instead of spinning (0 = the game's spin)");

namespace {
using Reloj = std::chrono::steady_clock;

Reloj::time_point InicioEsperaDiagnostica() {
#if defined(NFSPS_MWPORT)
  static const bool activo = REXCVAR_GET(nfsps_nativo_diag_entrega_anillo);
  if (activo) {
    return Reloj::now();
  }
#endif
  return {};
}

void TerminarEsperaDiagnostica(nfsmw::esperas::Tipo tipo, Reloj::time_point inicio) {
  if (inicio != Reloj::time_point{}) {
    const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(Reloj::now() - inicio).count();
    nfsmw::esperas::Sumar(tipo, uint64_t(ns));
  }
}

constexpr int64_t kWaitNs = 100000;
constexpr int64_t kGraphicsWaitNs = 50000;
std::atomic<uint64_t> attempts{0}, zero_polls{0}, waits{0};
std::atomic<uint64_t> graphics_waits{0};
std::atomic<uint64_t> frame_waits{0}, frame_sleeps{0};
std::atomic<uint64_t> queue_waits{0}, queue_sleeps{0}, queue_timeouts{0};

 



constexpr uint32_t kFrameWaitGate = 0x82BFD764, kFrameWaitFlag = 0x82BFD518;
uint32_t LoadGuest32(const uint8_t* base, uint32_t address) {
  return __builtin_bswap32(__atomic_load_n(reinterpret_cast<const uint32_t*>(base + address), __ATOMIC_ACQUIRE));
}

 




constexpr uint32_t kColaTrabajo = 0x82B1'D4FC;
constexpr uint32_t kRetornoBucleTrabajo = 0x8225'CC5C;
 
constexpr int64_t kColaEsperaMaximaNs = 2'000'000;
uint8_t LoadGuest8(const uint8_t* base, uint32_t address) {
  return __atomic_load_n(base + address, __ATOMIC_ACQUIRE);
}
bool ColaSigueVacia(const uint8_t* base) {
  return LoadGuest32(base, kColaTrabajo + 12) != 0 && LoadGuest8(base, kColaTrabajo + 8) == 0 &&
         LoadGuest32(base, kColaTrabajo + 0) == LoadGuest32(base, kColaTrabajo + 4);
}
}
#endif

REX_EXTERN(__imp__sub_8225CCC8);
REX_EXTERN(__imp__sub_825CCE60);

 



REX_EXTERN(sub_8225CCC8) {
#if REX_PLATFORM_SWITCH
  const int32_t sleep_us = REXCVAR_GET(nfsps_frame_wait_sleep_us);
  if (sleep_us > 0 && LoadGuest32(base, kFrameWaitGate) != 0 && LoadGuest32(base, kFrameWaitFlag) == 1) {
    frame_waits.fetch_add(1, std::memory_order_relaxed);
    const int64_t ns = int64_t(std::min(sleep_us, 10000)) * 1000;
    const auto inicio = InicioEsperaDiagnostica();
    do {
      frame_sleeps.fetch_add(1, std::memory_order_relaxed);
      svcSleepThread(ns);
    } while (LoadGuest32(base, kFrameWaitFlag) == 1);
    TerminarEsperaDiagnostica(nfsmw::esperas::kNfspsMainEsperaWorker, inicio);
  }
#endif
  __imp__sub_8225CCC8(ctx, base);
}

 



REX_EXTERN(sub_825CCE60) {
#if REX_PLATFORM_SWITCH
  static const int32_t sleep_us = REXCVAR_GET(nfsps_worker_queue_wait_us);
  if (sleep_us > 0 && ctx.r4.u32 == 0 && uint32_t(ctx.lr) == kRetornoBucleTrabajo && ColaSigueVacia(base)) {
    queue_waits.fetch_add(1, std::memory_order_relaxed);
    const int64_t ns = int64_t(std::min(sleep_us, 1000)) * 1000;
    int64_t esperado = 0;
    const auto inicio = InicioEsperaDiagnostica();
    do {
      if (esperado >= kColaEsperaMaximaNs) {
        queue_timeouts.fetch_add(1, std::memory_order_relaxed);
        break;
      }
      queue_sleeps.fetch_add(1, std::memory_order_relaxed);
      svcSleepThread(ns);
      esperado += ns;
    } while (ColaSigueVacia(base));
    TerminarEsperaDiagnostica(nfsmw::esperas::kNfspsWorkerColaVacia, inicio);
  }
#endif
  __imp__sub_825CCE60(ctx, base);
}

 

void nfsps_worker_poll_zero(PPCRegister& flag) {
#if REX_PLATFORM_SWITCH
  attempts.fetch_add(1, std::memory_order_relaxed);
  if (flag.u32 == 0) {
    zero_polls.fetch_add(1, std::memory_order_relaxed);
    if (REXCVAR_GET(nfsps_worker_wait)) {
      waits.fetch_add(1, std::memory_order_relaxed);
      svcSleepThread(kWaitNs);
    }
  }
#else
  (void)flag;
#endif
}

 

void nfsps_graphics_poll_backoff() {
#if REX_PLATFORM_SWITCH
  if (REXCVAR_GET(nfsps_graphics_wait_backoff)) {
    graphics_waits.fetch_add(1, std::memory_order_relaxed);
    const auto inicio = InicioEsperaDiagnostica();
    svcSleepThread(kGraphicsWaitNs);
    TerminarEsperaDiagnostica(nfsmw::esperas::kNfspsEsperaGraphics, inicio);
  }
#endif
}

#if REX_PLATFORM_SWITCH
 

extern "C" void RexSwitchPerfTitleReport(FILE* file, double seconds) {
  static uint64_t last_attempts = 0, last_zero = 0, last_waits = 0;
  static uint64_t last_graphics_waits = 0;
  const uint64_t a = attempts.load(std::memory_order_relaxed);
  const uint64_t z = zero_polls.load(std::memory_order_relaxed);
  const uint64_t w = waits.load(std::memory_order_relaxed);
  const uint64_t g = graphics_waits.load(std::memory_order_relaxed);
  const uint64_t da = a - last_attempts, dz = z - last_zero, dw = w - last_waits;
  const uint64_t dg = g - last_graphics_waits;
  last_attempts = a;
  last_zero = z;
  last_waits = w;
  last_graphics_waits = g;
  if (seconds < 1.0) return;  
  std::fprintf(file, "     nfsps_worker_wait: enabled=%d request_us=100 attempts=%llu zero=%llu "
                     "sleeps=%llu ready=%llu | interval attempts/s=%.1f zero/s=%.1f sleeps/s=%.1f\n",
      int(REXCVAR_GET(nfsps_worker_wait)), (unsigned long long)a, (unsigned long long)z,
      (unsigned long long)w, (unsigned long long)(a - z),
      double(da) / seconds, double(dz) / seconds, double(dw) / seconds);
  std::fprintf(file, "     nfsps_graphics_wait: enabled=%d request_us=50 sleeps=%llu interval sleeps/s=%.1f\n",
      int(REXCVAR_GET(nfsps_graphics_wait_backoff)), (unsigned long long)g, double(dg) / seconds);
  static uint64_t last_frame_waits = 0, last_frame_sleeps = 0;
  const uint64_t fw = frame_waits.load(std::memory_order_relaxed);
  const uint64_t fs = frame_sleeps.load(std::memory_order_relaxed);
  std::fprintf(file, "     nfsps_frame_wait: sleep_us=%d waits=%llu sleeps=%llu | interval waits/s=%.1f sleeps/s=%.1f\n",
      int(REXCVAR_GET(nfsps_frame_wait_sleep_us)), (unsigned long long)fw, (unsigned long long)fs,
      double(fw - last_frame_waits) / seconds, double(fs - last_frame_sleeps) / seconds);
  last_frame_waits = fw;
  last_frame_sleeps = fs;
  static uint64_t last_queue_waits = 0, last_queue_sleeps = 0, last_queue_timeouts = 0;
  const uint64_t qw = queue_waits.load(std::memory_order_relaxed);
  const uint64_t qs = queue_sleeps.load(std::memory_order_relaxed);
  const uint64_t qt = queue_timeouts.load(std::memory_order_relaxed);
  std::fprintf(file, "     nfsps_worker_queue_wait: sleep_us=%d waits=%llu sleeps=%llu timeouts=%llu | interval "
                     "waits/s=%.1f sleeps/s=%.1f timeouts/s=%.1f\n",
      int(REXCVAR_GET(nfsps_worker_queue_wait_us)), (unsigned long long)qw, (unsigned long long)qs,
      (unsigned long long)qt, double(qw - last_queue_waits) / seconds, double(qs - last_queue_sleeps) / seconds,
      double(qt - last_queue_timeouts) / seconds);
  last_queue_waits = qw;
  last_queue_sleeps = qs;
  last_queue_timeouts = qt;
}
#endif
