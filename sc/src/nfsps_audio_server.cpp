 





























#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <mutex>

#include <rex/audio/audio_system.h>
#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/platform.h>
#include <rex/ppc.h>

REXCVAR_DEFINE_INT32(nfsps_audio_server_wait_ms, REX_PLATFORM_SWITCH != 0 ? 30 : 0, "Audio",
                     "Before each XAudio frame, if the sound engine's voice (RWAudioCore) has no packet and the "
                     "engine is running, wait at most N ms for it instead of rendering that frame as silence (the "
                     "race audio cuts); needs the driver cushion audio_switch_tramas_en_cola. 0 = do not wait "
                     "(default 30 on the Switch, 0 on the PC)");

REX_EXTERN(__imp__sub_827DECB8);
REX_EXTERN(__imp__sub_82A7C790);

namespace {

constexpr uint32_t kOffVoice = 64;
constexpr uint32_t kOffPackets = 12368;
constexpr uint32_t kPacketBytes = 88;
constexpr uint32_t kOffStates = 12544;
constexpr uint32_t kSubmitted = 2;
constexpr uint32_t kServerRunning = 0x82BAD0F6;
constexpr int64_t kServerStoppedUs = 300000;
constexpr int64_t kReportUs = 10000000;

inline uint8_t* Guest(uint8_t* base, uint32_t address) {
#if REX_PLATFORM_WIN32 || (REX_PLATFORM_MAC && REX_ARCH_ARM64)
  return base + address + (address >= 0xE0000000u ? 0x1000u : 0u);
#else
  return base + address;
#endif
}

inline uint32_t Load32(uint8_t* base, uint32_t address) {
  uint32_t v = 0;
  std::memcpy(&v, Guest(base, address), sizeof(v));
  return __builtin_bswap32(v);
}

int64_t NowUs() {
  using namespace std::chrono;
  return duration_cast<microseconds>(steady_clock::now().time_since_epoch()).count();
}

std::atomic<uint32_t> g_candidate{0};   
std::atomic<uint32_t> g_server{0};      
std::atomic<uint8_t*> g_base{nullptr};
std::atomic<bool> g_submitting{false};
std::atomic<uint64_t> g_deliveries{0};
std::atomic<int64_t> g_last_delivery_us{0};
std::mutex g_mutex;
std::condition_variable g_cv;

 
struct Stats {
  int64_t since_us = 0;
  uint64_t frames = 0, ready = 0, waits = 0, timeouts = 0, skipped_after_timeout = 0, stopped = 0;
  int64_t waited_us = 0, max_us = 0;
  uint64_t deliveries_before = 0;
};
Stats g_stats;
uint64_t g_deliveries_at_timeout = UINT64_MAX;

bool VoiceHasPacket(uint8_t* base, uint32_t obj) {
  if (g_submitting.load(std::memory_order_acquire)) return false;   
  return Load32(base, obj + kOffStates) == kSubmitted || Load32(base, obj + kOffStates + 4) == kSubmitted;
}

void Report(int64_t now) {
  Stats& s = g_stats;
  const uint64_t deliveries = g_deliveries.load(std::memory_order_relaxed);
  if (s.since_us == 0) {
    s.since_us = now;
    s.deliveries_before = deliveries;
    return;
  }
  if (now - s.since_us < kReportUs) return;
  REXLOG_INFO("[audio-server] {:.1f} s: {} frames, {} with the packet ready, {} waits ({} timed out, mean {:.2f} ms, "
              "max {:.2f} ms, {:.0f} ms in all), {} not waited after a timeout, {} with the server stopped; "
              "{} packets delivered",
              (now - s.since_us) / 1e6, s.frames, s.ready, s.waits, s.timeouts,
              s.waits ? s.waited_us / 1e3 / double(s.waits) : 0.0, s.max_us / 1e3, s.waited_us / 1e3,
              s.skipped_after_timeout, s.stopped, deliveries - s.deliveries_before);
  s = Stats{};
  s.since_us = now;
  s.deliveries_before = deliveries;
}

void WaitForServerPacket(size_t) {
  const int32_t max_ms = REXCVAR_GET(nfsps_audio_server_wait_ms);
  const uint32_t obj = g_server.load(std::memory_order_acquire);
  uint8_t* const base = g_base.load(std::memory_order_acquire);
  if (max_ms <= 0 || obj == 0 || base == nullptr) return;
  const int64_t start = NowUs();
  Report(start);
  Stats& s = g_stats;
  ++s.frames;
  if (VoiceHasPacket(base, obj)) {
    ++s.ready;
    return;
  }
  if (*Guest(base, kServerRunning) == 0 ||
      start - g_last_delivery_us.load(std::memory_order_relaxed) > kServerStoppedUs) {
    ++s.stopped;
    return;
  }
  if (g_deliveries.load(std::memory_order_relaxed) == g_deliveries_at_timeout) {
    ++s.skipped_after_timeout;
    return;
  }
  const int64_t limit = start + int64_t(std::min(max_ms, 100)) * 1000;
  bool timed_out = false;
  {
    std::unique_lock<std::mutex> lock(g_mutex);
    while (!VoiceHasPacket(base, obj)) {
      const int64_t now = NowUs();
      if (now >= limit) {
        timed_out = true;
        break;
      }
      g_cv.wait_for(lock, std::chrono::microseconds(std::min<int64_t>(1000, limit - now)));
    }
  }
  const int64_t waited = NowUs() - start;
  ++s.waits;
  s.waited_us += waited;
  s.max_us = std::max(s.max_us, waited);
  if (timed_out) {
    ++s.timeouts;
    g_deliveries_at_timeout = g_deliveries.load(std::memory_order_relaxed);
  }
}

}   

 
REX_EXTERN(sub_827DECB8) {
  const uint32_t obj = ctx.r3.u32;
  if (g_candidate.load(std::memory_order_relaxed) != obj) {
    g_candidate.store(obj, std::memory_order_relaxed);
  }
  __imp__sub_827DECB8(ctx, base);
}

 
REX_EXTERN(sub_82A7C790) {
  const uint32_t voice = ctx.r3.u32;
  const uint32_t packet = ctx.r4.u32;
  const uint32_t obj = g_candidate.load(std::memory_order_relaxed);
  const bool server = obj != 0 && voice != 0 && Load32(base, obj + kOffVoice) == voice &&
                      (packet == obj + kOffPackets || packet == obj + kOffPackets + kPacketBytes);
  if (!server) {
    __imp__sub_82A7C790(ctx, base);
    return;
  }
  g_submitting.store(true, std::memory_order_release);
  __imp__sub_82A7C790(ctx, base);
  g_submitting.store(false, std::memory_order_release);
  g_last_delivery_us.store(NowUs(), std::memory_order_relaxed);
  g_deliveries.fetch_add(1, std::memory_order_relaxed);
  if (g_server.load(std::memory_order_relaxed) != obj) {
    g_base.store(base, std::memory_order_release);
    g_server.store(obj, std::memory_order_release);
    static std::atomic<bool> registered{false};
    if (!registered.exchange(true)) {
      rex::audio::SetGanchoAntesDeTrama(&WaitForServerPacket);
    }
    REXLOG_INFO("[audio-server] sound engine server 0x{:08X} (voice 0x{:08X}): before each frame wait at most {} ms "
                "for its packet (0 = off)",
                obj, voice, REXCVAR_GET(nfsps_audio_server_wait_ms));
  }
  {
    std::lock_guard<std::mutex> lock(g_mutex);
  }
  g_cv.notify_all();
}
