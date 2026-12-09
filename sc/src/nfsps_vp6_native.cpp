 




































#include "nfsps_vp6_native.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <memory>
#include <mutex>

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/platform.h>

extern "C" {
#include "libavcodec/avcodec.h"
}

REXCVAR_DEFINE_BOOL(nfsps_vp6_native, true, "Video",
                    "Decode the VP6 cutscenes with FFmpeg instead of the game's recompiled decoder (which plays the "
                    "6 Mbit/s attract movie at ~0.6x speed and cuts its sound). false = the game's decoder");

REX_EXTERN(__imp__sub_8283ACB0);
REX_EXTERN(sub_8283C4D0);   
REX_EXTERN(sub_8283C0D8);   

namespace {

constexpr uint32_t kPacket = 320, kPacketWord = 324, kBits = 328, kBytes = 332;
constexpr uint32_t kIntraFlag = 19338, kGoldenRefresh = 908, kBorderContext = 428;
constexpr uint32_t kWidth = 432, kHeight = 436, kYStride = 440, kCStride = 444;
constexpr uint32_t kYOffset = 504, kUOffset = 508, kVOffset = 512;
constexpr uint32_t kNext = 544, kGolden = 548, kCurrent = 552, kSpare = 556;
constexpr uint32_t kMaxPacket = 8u << 20;
constexpr size_t kMaxStreams = 4;
constexpr int64_t kReportUs = 10000000;

#if REX_PLATFORM_WIN32 || (REX_PLATFORM_MAC && REX_ARCH_ARM64)
constexpr bool kPhysicalOffset = true;
#else
constexpr bool kPhysicalOffset = false;
#endif

inline uint8_t* Guest(uint8_t* base, uint32_t address) {
  return base + address + (kPhysicalOffset && address >= 0xE0000000u ? 0x1000u : 0u);
}

 
inline bool Contiguous(uint32_t address, uint64_t bytes) {
  const uint64_t end = uint64_t(address) + bytes;
  if (address == 0 || end > 0x100000000ull) return false;
  return !kPhysicalOffset || address >= 0xE0000000u || end <= 0xE0000000ull;
}

inline uint32_t Load32(uint8_t* base, uint32_t address) {
  uint32_t v;
  std::memcpy(&v, Guest(base, address), 4);
  return __builtin_bswap32(v);
}

inline void Store32(uint8_t* base, uint32_t address, uint32_t value) {
  value = __builtin_bswap32(value);
  std::memcpy(Guest(base, address), &value, 4);
}

int64_t NowUs() {
  using namespace std::chrono;
  return duration_cast<microseconds>(steady_clock::now().time_since_epoch()).count();
}

struct Stream {
  uint32_t decoder = 0;
  AVCodecContext* codec = nullptr;
  AVPacket* packet = nullptr;
  AVFrame* frame = nullptr;
  bool game_only = false;   
  bool warned = false;
  uint64_t last_use = 0;
  std::mutex mutex;

  ~Stream() {
    if (frame) av_frame_free(&frame);
    if (packet) av_packet_free(&packet);
    if (codec) avcodec_free_context(&codec);
  }

  bool Open() {
    const AVCodec* vp6 = avcodec_find_decoder(AV_CODEC_ID_VP6);
    if (!vp6) return false;
    codec = avcodec_alloc_context3(vp6);
    if (!codec) return false;
    codec->thread_count = 1;
    if (avcodec_open2(codec, vp6, nullptr) < 0) return false;
    packet = av_packet_alloc();
    frame = av_frame_alloc();
    return packet && frame;
  }

   
  int Decode(const uint8_t* data, uint32_t bytes, bool key) {
    av_packet_unref(packet);
    if (av_new_packet(packet, int(bytes)) < 0) return AVERROR(ENOMEM);
    std::memcpy(packet->data, data, bytes);
    packet->flags = key ? AV_PKT_FLAG_KEY : 0;
    int r = avcodec_send_packet(codec, packet);
    if (r < 0) return r;
    return avcodec_receive_frame(codec, frame);
  }
};

std::mutex g_streams_mutex;
std::shared_ptr<Stream> g_streams[kMaxStreams];
uint64_t g_use_counter = 0;
bool g_no_decoder_logged = false;

 
std::shared_ptr<Stream> Acquire(uint32_t decoder, bool key) {
  std::lock_guard<std::mutex> lock(g_streams_mutex);
  for (auto& s : g_streams) {
    if (s && s->decoder == decoder) {
      s->last_use = ++g_use_counter;
      return s;
    }
  }
  if (!key) return nullptr;
  auto s = std::make_shared<Stream>();
  if (!s->Open()) {
    if (!g_no_decoder_logged) {
      g_no_decoder_logged = true;
      REXLOG_ERROR("[vp6] FFmpeg has no usable VP6 decoder: the game's decoder plays the movies");
    }
    return nullptr;
  }
  s->decoder = decoder;
  s->last_use = ++g_use_counter;
  auto* slot = &g_streams[0];
  for (auto& t : g_streams) {
    if (!t) {
      slot = &t;
      break;
    }
    if (t->last_use < (*slot)->last_use) slot = &t;
  }
  *slot = s;
  REXLOG_INFO("[vp6] game decoder 0x{:08X}: frames decoded with FFmpeg", decoder);
  return s;
}

struct Stats {
  std::atomic<uint64_t> frames{0}, keys{0}, decode_us{0}, decode_max_us{0}, copy_us{0};
  std::atomic<uint64_t> not_chunk{0}, not_started{0}, failed{0}, game_only{0}, header_failed{0};
  std::atomic<uint64_t> size_from_r5{0}, size_disagreed{0}, inter_rejected{0};
  std::atomic<int64_t> since_us{0};
};
Stats g_stats;

void Max(std::atomic<uint64_t>& a, uint64_t v) {
  uint64_t cur = a.load(std::memory_order_relaxed);
  while (v > cur && !a.compare_exchange_weak(cur, v, std::memory_order_relaxed)) {
  }
}

void Report(int64_t now) {
  int64_t since = g_stats.since_us.load(std::memory_order_relaxed);
  if (since == 0) {
    g_stats.since_us.compare_exchange_strong(since, now, std::memory_order_relaxed);
    return;
  }
  if (now - since < kReportUs || !g_stats.since_us.compare_exchange_strong(since, now, std::memory_order_relaxed)) {
    return;
  }
  const uint64_t frames = g_stats.frames.exchange(0, std::memory_order_relaxed);
  const uint64_t decode = g_stats.decode_us.exchange(0, std::memory_order_relaxed);
  const uint64_t copy = g_stats.copy_us.exchange(0, std::memory_order_relaxed);
  REXLOG_INFO("[vp6] {:.1f} s: {} frames with FFmpeg ({} key, {} sized by the demuxer without a chunk header, {} "
              "with r5 disagreeing with the chunk), decode mean {:.2f} ms max {:.2f} ms, copy + borders mean {:.2f} "
              "ms; {} inter frames FFmpeg rejected (picture kept); to the game's decoder: {} without a packet size, {} "
              "stream not started on a key frame, {} key frames FFmpeg could not take, {} until the next key frame; "
              "{} header failures",
              (now - since) / 1e6, frames, g_stats.keys.exchange(0, std::memory_order_relaxed),
              g_stats.size_from_r5.exchange(0, std::memory_order_relaxed),
              g_stats.size_disagreed.exchange(0, std::memory_order_relaxed),
              frames ? decode / 1e3 / double(frames) : 0.0,
              g_stats.decode_max_us.exchange(0, std::memory_order_relaxed) / 1e3,
              frames ? copy / 1e3 / double(frames) : 0.0,
              g_stats.inter_rejected.exchange(0, std::memory_order_relaxed),
              g_stats.not_chunk.exchange(0, std::memory_order_relaxed),
              g_stats.not_started.exchange(0, std::memory_order_relaxed),
              g_stats.failed.exchange(0, std::memory_order_relaxed),
              g_stats.game_only.exchange(0, std::memory_order_relaxed),
              g_stats.header_failed.exchange(0, std::memory_order_relaxed));
}

 
void CopyPlane(uint8_t* dst, uint32_t dst_stride, const uint8_t* src, int src_stride, uint32_t width,
               uint32_t height) {
  const uint8_t* s = src + ptrdiff_t(height - 1) * src_stride;
  for (uint32_t r = 0; r < height; ++r, dst += dst_stride, s -= src_stride) std::memcpy(dst, s, width);
}

}   

namespace nfsps_vp6 {

bool Decode(PPCContext& ctx, uint8_t* base) {
  if (!REXCVAR_GET(nfsps_vp6_native)) return false;
  const uint32_t decoder = ctx.r3.u32;
  const uint32_t packet = ctx.r4.u32;
  const uint32_t demuxer_size = ctx.r5.u32;   
  const int64_t start = NowUs();
  Report(start);
  if (packet == 0 || !Contiguous(decoder, kIntraFlag + 1)) {
    g_stats.not_chunk.fetch_add(1, std::memory_order_relaxed);
    return false;
  }

   
  uint32_t bytes = 0;
  if (packet >= 8 && Contiguous(packet - 8, 8)) {
    const uint8_t* chunk = Guest(base, packet - 8);
    const uint32_t chunk_size =
        uint32_t(chunk[4]) | (uint32_t(chunk[5]) << 8) | (uint32_t(chunk[6]) << 16) | (uint32_t(chunk[7]) << 24);
    if (chunk[0] == 'M' && chunk[1] == 'V' && chunk[2] == '0' && (chunk[3] == 'K' || chunk[3] == 'F') &&
        chunk_size >= 8 + 2 && chunk_size - 8 <= kMaxPacket) {
      bytes = chunk_size - 8;
    }
  }
  if (bytes != 0) {
    if (demuxer_size != bytes) {
      static std::atomic<bool> logged{false};
      g_stats.size_disagreed.fetch_add(1, std::memory_order_relaxed);
      if (!logged.exchange(true)) {
        REXLOG_WARN("[vp6] packet 0x{:08X}: the chunk says {} bytes, r5 {}; the chunk's size is used", packet, bytes,
                    demuxer_size);
      }
    }
  } else if (demuxer_size >= 2 && demuxer_size <= kMaxPacket) {
    bytes = demuxer_size;
    static std::atomic<bool> logged{false};
    if (!logged.exchange(true)) {
      REXLOG_INFO("[vp6] packet 0x{:08X} without a chunk header: {} bytes from the demuxer (r5)", packet, bytes);
    }
    g_stats.size_from_r5.fetch_add(1, std::memory_order_relaxed);
  }
  if (bytes == 0 || !Contiguous(packet, bytes)) {
    g_stats.not_chunk.fetch_add(1, std::memory_order_relaxed);
    return false;
  }
  const uint8_t* data = Guest(base, packet);
  const bool key = (data[0] & 0x80) == 0;

  const auto stream = Acquire(decoder, key);
  if (!stream) {
    g_stats.not_started.fetch_add(1, std::memory_order_relaxed);
    return false;
  }
  std::lock_guard<std::mutex> lock(stream->mutex);
  if (stream->game_only) {
    if (!key) {
      g_stats.game_only.fetch_add(1, std::memory_order_relaxed);
      return false;
    }
    stream->game_only = false;
  }

   
  uint32_t first;
  std::memcpy(&first, data, 4);
  Store32(base, decoder + kPacket, packet);
  Store32(base, decoder + kBits, 32);
  Store32(base, decoder + kBytes, 4);
  Store32(base, decoder + kPacketWord, __builtin_bswap32(first));
  ctx.r3.u64 = decoder;
  sub_8283C4D0(ctx, base);
  if (ctx.r3.u32 == 0) {
    g_stats.header_failed.fetch_add(1, std::memory_order_relaxed);
    ctx.r3.s64 = -1;
    return true;
  }

  const int r = stream->Decode(data, bytes, key);
  const int64_t decoded = NowUs();
  const uint32_t width = Load32(base, decoder + kWidth);
  const uint32_t height = Load32(base, decoder + kHeight);
  const uint32_t y_stride = Load32(base, decoder + kYStride);
  const uint32_t c_stride = Load32(base, decoder + kCStride);
  const uint32_t next = Load32(base, decoder + kNext);
  const uint32_t y_plane = next + Load32(base, decoder + kYOffset);
  const uint32_t u_plane = next + Load32(base, decoder + kUOffset);
  const uint32_t v_plane = next + Load32(base, decoder + kVOffset);
  const AVFrame* f = stream->frame;
  const bool fits = r >= 0 && f->format == AV_PIX_FMT_YUV420P && uint32_t(f->width) == width &&
                    uint32_t(f->height) == height && width >= 16 && height >= 16 && (width | height) % 2 == 0 &&
                    y_stride >= width + 96 && c_stride >= width / 2 + 48 && next != 0 &&
                    Contiguous(y_plane, uint64_t(height + 96) * y_stride) &&
                    Contiguous(u_plane, uint64_t(height / 2 + 48) * c_stride) &&
                    Contiguous(v_plane, uint64_t(height / 2 + 48) * c_stride);
  if (!fits) {
    if (!stream->warned) {
      stream->warned = true;
      REXLOG_WARN("[vp6] game decoder 0x{:08X}: FFmpeg {} ({}x{} format {}) for a {}x{} frame (strides {}/{}, {} bytes, "
                  "{}); {}",
                  decoder, r, r >= 0 ? f->width : 0, r >= 0 ? f->height : 0, r >= 0 ? f->format : -1, width, height,
                  y_stride, c_stride, bytes, key ? "key" : "inter",
                  key ? "the game's decoder takes over until the next key frame"
                      : "FFmpeg keeps the stream and the game the previous picture");
    }
    if (!key) {
       

      g_stats.inter_rejected.fetch_add(1, std::memory_order_relaxed);
      ctx.r3.s64 = -1;
      return true;
    }
     
    g_stats.failed.fetch_add(1, std::memory_order_relaxed);
    stream->game_only = true;
    ctx.r3.u64 = decoder;
    ctx.r4.u64 = packet;
    __imp__sub_8283ACB0(ctx, base);
    return true;
  }

  CopyPlane(Guest(base, y_plane + 48 * y_stride + 48), y_stride, f->data[0], f->linesize[0], width, height);
  CopyPlane(Guest(base, u_plane + 24 * c_stride + 24), c_stride, f->data[1], f->linesize[1], width / 2, height / 2);
  CopyPlane(Guest(base, v_plane + 24 * c_stride + 24), c_stride, f->data[2], f->linesize[2], width / 2, height / 2);

   
  const uint32_t spare = Load32(base, decoder + kSpare);
  const uint32_t current = Load32(base, decoder + kCurrent);
  Store32(base, decoder + kCurrent, next);
  Store32(base, decoder + kNext, spare != 0 ? spare : current);
  Store32(base, decoder + kSpare, 0);
  ctx.r3.u64 = Load32(base, decoder + kBorderContext);
  ctx.r4.u64 = next;
  sub_8283C0D8(ctx, base);
  if (*Guest(base, decoder + kIntraFlag) == 0 || Load32(base, decoder + kGoldenRefresh) != 0) {
    Store32(base, decoder + kSpare, Load32(base, decoder + kGolden));
    Store32(base, decoder + kGolden, next);
  }
  ctx.r3.s64 = 0;

  const int64_t end = NowUs();
  g_stats.frames.fetch_add(1, std::memory_order_relaxed);
  if (key) g_stats.keys.fetch_add(1, std::memory_order_relaxed);
  g_stats.decode_us.fetch_add(uint64_t(decoded - start), std::memory_order_relaxed);
  Max(g_stats.decode_max_us, uint64_t(decoded - start));
  g_stats.copy_us.fetch_add(uint64_t(end - decoded), std::memory_order_relaxed);
  return true;
}

}   
