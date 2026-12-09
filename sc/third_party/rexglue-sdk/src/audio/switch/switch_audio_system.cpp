/**
 * @file        audio/switch/switch_audio_system.cpp
 * @brief       Audio output for Nintendo Switch through libnx audout
 *
 * @license     BSD 3-Clause License
 *              See LICENSE file in the project root for full license text.
 */

#include <rex/audio/switch/switch_audio_system.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <cstring>

#include <rex/assert.h>
#include <rex/audio/conversion.h>
#include <rex/audio/flags.h>
#include <rex/cvar.h>
#include <rex/logging.h>

#include <switch.h>

 
extern "C" void RexSwitchPerfAdd(unsigned id, u64 value);
extern "C" void RexSwitchPerfMax(unsigned id, u64 value);

REXCVAR_DEFINE_BOOL(audio_mute, false, "Audio", "Mute audio output");
REXCVAR_DEFINE_BOOL(audio_switch_bomba, true, "Audio",
                    "Pedir al juego una trama cada 5,333 ms (bomba de 187,5 Hz, como "
                    "MarathonRecomp-NX) en vez de 4 seguidas al consumir cada bufer de audout, que "
                    "dejaban sin paquete a la voz del servidor de audio del juego (audio robotico); "
                    "se lee al abrir el audio");
REXCVAR_DEFINE_INT32(audio_switch_tramas_en_cola, 10, "Audio",
                     "Con audio_switch_bomba: tramas del juego que se mantienen en cola antes de audout "
                     "(colchon; 10 = 53 ms, 6 hasta la build 105). Mas cola deja esperar al juego sin cortar la "
                     "salida, a cambio de latencia: nfsmw_audio_esperar_servidor_ms espera hasta 30 ms; se lee "
                     "al abrir el audio");
 







REXCVAR_DEFINE_BOOL(audio_switch_cadencia_360, true, "Audio",
                    "Pump like the Xbox 360: frame requests not yet served by the game count towards the queue "
                    "target, so a late game is never sent extra requests and never renders a catch-up burst. "
                    "false = previous pump (counts only delivered frames)");
 








REXCVAR_DEFINE_BOOL(audio_switch_saltar_silencio_insertado, false, "Audio",
                    "Do not queue an all-zero frame the game submits right after a frame with sound (its sound "
                    "engine was late and XAudio inserted silence; the next frame continues the sound): up to 3 in a "
                    "row, only with 5 or more frames queued. false = queue every frame");
REXCVAR_DEFINE_INT32(audio_switch_esperar_ms, 15, "Audio",
                     "Con audio_switch_bomba: si un cliente que estaba sonando no tiene las 4 tramas de un bufer "
                     "de audout, esperar como mucho N ms a que el juego las entregue en vez de mezclarlas como "
                     "silencio (cada trama que falta es un hueco de 5,33 ms: los chasquidos). audout aun tiene 2 "
                     "buferes (42,7 ms) en cola mientras se espera. 0 = no esperar; se lee al abrir el audio");

namespace rex::audio::nx {

namespace {

 


constexpr uint32_t kFramesPerBuffer = 4;
constexpr uint32_t kBufferCount = 3;
constexpr uint32_t kBufferSamples = kFramesPerBuffer * SwitchAudioDriver::kChannelSamples;
constexpr uint32_t kBufferBytes = kBufferSamples * 2 * sizeof(s16);
 
constexpr uint32_t kBufferAllocBytes = (kBufferBytes + 0xFFF) & ~0xFFFu;

 

constexpr int kOutputThreadPriority = 0x2B;
constexpr size_t kOutputThreadStack = 0x10000;
 
constexpr u64 kWaitTimeoutNs = 100'000'000;
 


constexpr u64 kPumpIntervalNs = 1'000'000'000ull * SwitchAudioDriver::kChannelSamples / 48000;
constexpr size_t kTargetQueuedFrames = 6;
constexpr size_t kMinQueuedFrames = 2;

}   

 

SwitchAudioDriver::SwitchAudioDriver(memory::Memory* memory, rex::thread::Semaphore* semaphore)
    : AudioDriver(memory), semaphore_(semaphore) {}

SwitchAudioDriver::~SwitchAudioDriver() {
  std::lock_guard<std::mutex> guard(frames_mutex_);
  while (!frames_unused_.empty()) {
    delete[] frames_unused_.top();
    frames_unused_.pop();
  }
  while (!frames_queued_.empty()) {
    delete[] frames_queued_.front();
    frames_queued_.pop();
  }
}

void SwitchAudioDriver::SubmitFrame(uint32_t frame_ptr) {
   

  const auto input_frame = memory_->TranslateVirtual<float*>(frame_ptr);
  float* output_frame;
  {
    std::lock_guard<std::mutex> guard(frames_mutex_);
    if (frames_unused_.empty()) {
      output_frame = new float[kFrameSamples];
    } else {
      output_frame = frames_unused_.top();
      frames_unused_.pop();
    }
  }
  std::memcpy(output_frame, input_frame, kFrameSamples * sizeof(float));
   
  bool zero = true;
  for (uint32_t i = 0; i < kFrameSamples; ++i) {
    if (std::bit_cast<uint32_t>(output_frame[i]) & 0xFFFFFF7Fu) {
      zero = false;
      break;
    }
  }
   
  uint32_t pending = pending_.load(std::memory_order_relaxed);
  while (pending && !pending_.compare_exchange_weak(pending, pending - 1, std::memory_order_relaxed)) {
  }
  const u64 now = armGetSystemTick();
  const bool skip_enabled = REXCVAR_GET(audio_switch_saltar_silencio_insertado);
  std::lock_guard<std::mutex> guard(frames_mutex_);
  constexpr uint32_t kMaxSkippedZeroFrames = 3;
  constexpr size_t kMinQueuedToSkip = 5;
  if (skip_enabled && zero && sound_before_ && skip_run_ < kMaxSkippedZeroFrames &&
      frames_queued_.size() >= kMinQueuedToSkip) {
    frames_unused_.push(output_frame);   
    ++skip_run_;
    skipped_.fetch_add(1, std::memory_order_relaxed);
  } else {
    frames_queued_.push(output_frame);
    sound_before_ = !zero;
    skip_run_ = 0;
  }
   
  burst_ = (last_submit_tick_ && now - last_submit_tick_ < armNsToTicks(1'000'000ull)) ? burst_ + 1 : 1;
  if (last_submit_tick_) {
    const uint32_t interval_us = uint32_t(std::min<u64>(armTicksToNs(now - last_submit_tick_) / 1000, UINT32_MAX));
    if (interval_us > max_interval_us_.load(std::memory_order_relaxed)) {
      max_interval_us_.store(interval_us, std::memory_order_relaxed);
    }
  }
  last_submit_tick_ = now;
  submitted_.fetch_add(1, std::memory_order_relaxed);
  if (zero) {
    zero_frames_.fetch_add(1, std::memory_order_relaxed);
    if (!last_zero_) zero_gaps_.fetch_add(1, std::memory_order_relaxed);
  }
  last_zero_ = zero;
  if (burst_ > max_burst_.load(std::memory_order_relaxed)) {
    max_burst_.store(burst_, std::memory_order_relaxed);
  }
}

bool SwitchAudioDriver::MixFrameInto(float* stereo_out, const StereoFold& fold, float gain,
                                     bool release) {
  float* frame;
  {
    std::lock_guard<std::mutex> guard(frames_mutex_);
    if (frames_queued_.empty()) {
      return false;
    }
    frame = frames_queued_.front();
    frames_queued_.pop();
  }
  std::array<float, kChannelSamples * 2> folded;
  conversion::sequential_6_BE_to_interleaved_2_LE(folded.data(), frame, kChannelSamples, fold,
                                                  gain);
  for (size_t i = 0; i < folded.size(); ++i) {
    stereo_out[i] += folded[i];
  }
  {
    std::lock_guard<std::mutex> guard(frames_mutex_);
    frames_unused_.push(frame);
  }
   

  if (release) {
    auto released = semaphore_->Release(1, nullptr);
    assert_true(released);
  }
  return true;
}

size_t SwitchAudioDriver::QueuedFrames() {
  std::lock_guard<std::mutex> guard(frames_mutex_);
  return frames_queued_.size();
}

void SwitchAudioDriver::RequestFrame() {
   
  if (semaphore_->Release(1, nullptr)) {
    pending_.fetch_add(1, std::memory_order_relaxed);
  }
}

void SwitchAudioDriver::NotePumpDepth(size_t queued, uint32_t pending) {
  const uint32_t q = uint32_t(std::min<size_t>(queued, UINT32_MAX));
  if (q > max_queued_.load(std::memory_order_relaxed)) max_queued_.store(q, std::memory_order_relaxed);
  if (pending > max_pending_.load(std::memory_order_relaxed)) max_pending_.store(pending, std::memory_order_relaxed);
}

void SwitchAudioDriver::TakeStats(uint32_t& max_queued, uint32_t& max_pending, uint32_t& max_burst) {
  max_queued = max_queued_.exchange(0, std::memory_order_relaxed);
  max_pending = max_pending_.exchange(0, std::memory_order_relaxed);
  max_burst = max_burst_.exchange(0, std::memory_order_relaxed);
}

void SwitchAudioDriver::TakeGameStats(uint32_t& submitted, uint32_t& zero, uint32_t& zero_gaps,
                                      uint32_t& longest_interval_us, uint32_t& skipped) {
  skipped = skipped_.exchange(0, std::memory_order_relaxed);
  submitted = submitted_.exchange(0, std::memory_order_relaxed);
  zero = zero_frames_.exchange(0, std::memory_order_relaxed);
  zero_gaps = zero_gaps_.exchange(0, std::memory_order_relaxed);
  longest_interval_us = max_interval_us_.exchange(0, std::memory_order_relaxed);
}

 

struct SwitchAudioSystem::Output {
  Thread thread{};
  bool thread_created = false;
  std::atomic<bool> running{false};
  bool pump = false;   
  bool cadencia_360 = false;   
  size_t tramas_en_cola = kTargetQueuedFrames;   
  u64 esperar_ticks = 0;                         
  u64 pump_interval = 0, pump_deadline = 0;      

  u64 waits = 0, waits_complete = 0, waits_timed_out = 0, waited_ticks = 0, worst_wait_ticks = 0;
  u64 frames_missing = 0, buffers_filled = 0, report_tick = 0;
  bool audout_initialized = false;
  bool audout_started = false;
  std::array<AudioOutBuffer, kBufferCount> buffers{};
  std::array<s16*, kBufferCount> samples{};
  std::array<float, kBufferSamples * 2> mix{};
};

std::unique_ptr<AudioSystem> SwitchAudioSystem::Create(
    runtime::FunctionDispatcher* function_dispatcher) {
  return std::make_unique<SwitchAudioSystem>(function_dispatcher);
}

SwitchAudioSystem::SwitchAudioSystem(runtime::FunctionDispatcher* function_dispatcher)
    : AudioSystem(function_dispatcher) {}

SwitchAudioSystem::~SwitchAudioSystem() {
  StopOutput();
}

X_STATUS SwitchAudioSystem::CreateDriver([[maybe_unused]] size_t index,
                                         rex::thread::Semaphore* semaphore,
                                         AudioDriver** out_driver) {
  assert_not_null(out_driver);
   

  if (!output_ && !StartOutput()) {
    return X_STATUS_UNSUCCESSFUL;
  }
  auto driver = new SwitchAudioDriver(memory_, semaphore);
  {
    std::lock_guard<std::mutex> guard(drivers_mutex_);
    drivers_.push_back(driver);
  }
  *out_driver = driver;
  return X_STATUS_SUCCESS;
}

void SwitchAudioSystem::DestroyDriver(AudioDriver* driver) {
  assert_not_null(driver);
  auto switch_driver = static_cast<SwitchAudioDriver*>(driver);
  {
    std::lock_guard<std::mutex> guard(drivers_mutex_);
    drivers_.erase(std::remove(drivers_.begin(), drivers_.end(), switch_driver), drivers_.end());
  }
  delete switch_driver;
}

bool SwitchAudioSystem::StartOutput() {
  auto output = std::make_unique<Output>();
  output->pump = REXCVAR_GET(audio_switch_bomba);
  output->cadencia_360 = output->pump && REXCVAR_GET(audio_switch_cadencia_360);
  output->tramas_en_cola = static_cast<size_t>(std::clamp(REXCVAR_GET(audio_switch_tramas_en_cola), 2, 32));
  const int32_t esperar_ms = std::clamp(REXCVAR_GET(audio_switch_esperar_ms), 0, 30);
  output->esperar_ticks = armNsToTicks(u64(esperar_ms) * 1'000'000ull);
  REXLOG_INFO("SwitchAudioSystem: bomba de 187,5 Hz {}, {} tramas en cola, espera a tramas tardias {} ms, cadencia "
              "360 {}",
              output->pump ? "activa" : "apagada", output->tramas_en_cola, output->pump ? esperar_ms : 0,
              output->cadencia_360 ? "SI (cuenta las peticiones sin servir)" : "no");

  Result rc = audoutInitialize();
  if (R_FAILED(rc)) {
    REXLOG_ERROR("SwitchAudioSystem: audoutInitialize failed: 0x{:08X}", rc);
    return false;
  }
  output->audout_initialized = true;
  REXLOG_INFO("SwitchAudioSystem: audout {} Hz, {} channels, PCM format {}",
              audoutGetSampleRate(), audoutGetChannelCount(), int(audoutGetPcmFormat()));
  if (audoutGetSampleRate() != 48000 || audoutGetChannelCount() != 2 ||
      audoutGetPcmFormat() != PcmFormat_Int16) {
    REXLOG_ERROR("SwitchAudioSystem: unexpected audout format");
    audoutExit();
    return false;
  }

  for (size_t i = 0; i < kBufferCount; ++i) {
    output->samples[i] = static_cast<s16*>(std::aligned_alloc(0x1000, kBufferAllocBytes));
    if (!output->samples[i]) {
      REXLOG_ERROR("SwitchAudioSystem: out of memory for audio buffers");
      output_ = std::move(output);
      StopOutput();
      return false;
    }
    std::memset(output->samples[i], 0, kBufferAllocBytes);
    AudioOutBuffer& buffer = output->buffers[i];
    buffer.next = nullptr;
    buffer.buffer = output->samples[i];
    buffer.buffer_size = kBufferAllocBytes;
    buffer.data_size = kBufferBytes;
    buffer.data_offset = 0;
  }

  rc = audoutStartAudioOut();
  if (R_FAILED(rc)) {
    REXLOG_ERROR("SwitchAudioSystem: audoutStartAudioOut failed: 0x{:08X}", rc);
    output_ = std::move(output);
    StopOutput();
    return false;
  }
  output->audout_started = true;

  output_ = std::move(output);
  output_->running = true;
  rc = threadCreate(
      &output_->thread,
      [](void* arg) { static_cast<SwitchAudioSystem*>(arg)->OutputThreadMain(); }, this, nullptr,
      kOutputThreadStack, kOutputThreadPriority, -2);
  if (R_FAILED(rc)) {
    REXLOG_ERROR("SwitchAudioSystem: threadCreate failed: 0x{:08X}", rc);
    output_->running = false;
    StopOutput();
    return false;
  }
  output_->thread_created = true;
  rc = threadStart(&output_->thread);
  if (R_FAILED(rc)) {
    REXLOG_ERROR("SwitchAudioSystem: threadStart failed: 0x{:08X}", rc);
    output_->running = false;
    StopOutput();
    return false;
  }
  return true;
}

void SwitchAudioSystem::StopOutput() {
  if (!output_) {
    return;
  }
  output_->running = false;
  if (output_->thread_created) {
    threadWaitForExit(&output_->thread);
    threadClose(&output_->thread);
  }
  if (output_->audout_started) {
    audoutStopAudioOut();
  }
  if (output_->audout_initialized) {
    audoutExit();
  }
  for (s16* samples : output_->samples) {
    std::free(samples);
  }
  output_.reset();
}

void SwitchAudioSystem::FillAndAppend(size_t buffer_index) {
  Output& output = *output_;
  output.mix.fill(0.0f);
   
  const StereoFold fold = GetStereoFold();
  const float gain = GetOutputGain();
  uint32_t frames_mixed = 0;
  uint32_t frames_missing = 0;
  {
    std::lock_guard<std::mutex> guard(drivers_mutex_);
    for (SwitchAudioDriver* driver : drivers_) {
      driver->streaming = true;
    }
    for (uint32_t frame = 0; frame < kFramesPerBuffer; ++frame) {
      float* out = output.mix.data() + frame * SwitchAudioDriver::kChannelSamples * 2;
      for (SwitchAudioDriver* driver : drivers_) {
         

        if (driver->MixFrameInto(out, fold, gain, !output.pump)) {
          ++frames_mixed;
        } else {
          ++frames_missing;
          driver->streaming = false;
        }
      }
    }
  }
  output.frames_missing += frames_missing;
  ++output.buffers_filled;
  s16* samples = output.samples[buffer_index];
  bool pcm_nonzero = false;
   
  float pico = 0.0f;
  uint32_t saturadas = 0;
  if (REXCVAR_GET(audio_mute)) {
    std::memset(samples, 0, kBufferBytes);
  } else {
    for (size_t i = 0; i < output.mix.size(); ++i) {
      const float value = std::isfinite(output.mix[i]) ? output.mix[i] : 0.0f;
      const float magnitud = std::fabs(value);
      pico = std::max(pico, magnitud);
      saturadas += magnitud > 1.0f ? 1 : 0;
      samples[i] = static_cast<s16>(std::lrint(std::clamp(value, -1.0f, 1.0f) * 32767.0f));
      pcm_nonzero |= samples[i] != 0;
    }
  }
  RexSwitchPerfAdd(21, saturadas);
  RexSwitchPerfAdd(22, pico >= 0.98f ? 1 : 0);
  RexSwitchPerfMax(23, static_cast<u64>(std::min(pico, 100.0f) * 10000.0f));
  output.buffers[buffer_index].data_size = kBufferBytes;
  output.buffers[buffer_index].data_offset = 0;
  Result rc = audoutAppendAudioOutBuffer(&output.buffers[buffer_index]);
  RexSwitchPerfAdd(24, frames_mixed);
  RexSwitchPerfAdd(25, frames_missing);
  if (R_SUCCEEDED(rc)) {
    RexSwitchPerfAdd(26, pcm_nonzero ? 1 : 0);
    RexSwitchPerfAdd(27, 1);
  }
  if (R_FAILED(rc)) {
    REXLOG_ERROR("SwitchAudioSystem: audoutAppendAudioOutBuffer failed: 0x{:08X}", rc);
  }
}

void SwitchAudioSystem::PumpTick() {
  std::lock_guard<std::mutex> guard(drivers_mutex_);
  for (SwitchAudioDriver* driver : drivers_) {
    const size_t queued = driver->QueuedFrames();
    if (output_->cadencia_360) {
      const uint32_t pending = driver->PendingRequests();
      driver->NotePumpDepth(queued, pending);
      const size_t ahead = queued + pending;
      if (ahead < output_->tramas_en_cola) {
        driver->RequestFrame();
      }
      if (ahead + 2 < output_->tramas_en_cola) {
        driver->RequestFrame();   
      }
      continue;
    }
    driver->NotePumpDepth(queued, driver->PendingRequests());
    if (queued <= output_->tramas_en_cola) {
      driver->RequestFrame();
    }
    if (queued < kMinQueuedFrames) {
      driver->RequestFrame();   
    }
  }
}

 






void SwitchAudioSystem::WaitForLateFrames() {
  Output& output = *output_;
  if (!output.pump || output.esperar_ticks == 0) {
    return;
  }
  const u64 start = armGetSystemTick();
  bool waited = false;
  for (;;) {
    bool late = false;
    {
      std::lock_guard<std::mutex> guard(drivers_mutex_);
      for (SwitchAudioDriver* driver : drivers_) {
        late |= driver->streaming && driver->QueuedFrames() < kFramesPerBuffer;
      }
    }
    const u64 now = armGetSystemTick();
    if (!late || now - start >= output.esperar_ticks) {
      if (waited) {
        const u64 ticks = now - start;
        ++output.waits;
        ++(late ? output.waits_timed_out : output.waits_complete);
        output.waited_ticks += ticks;
        output.worst_wait_ticks = std::max(output.worst_wait_ticks, ticks);
      }
      return;
    }
    waited = true;
    if (now >= output.pump_deadline) {
      PumpTick();
      output.pump_deadline += output.pump_interval;
      if (now >= output.pump_deadline) {
        output.pump_deadline = now + output.pump_interval;
      }
    }
    svcSleepThread(250'000);
  }
}

 
void SwitchAudioSystem::ReportOutput() {
  Output& output = *output_;
  const u64 now = armGetSystemTick();
  if (output.report_tick == 0) {
    output.report_tick = now;
    return;
  }
  if (now - output.report_tick < armNsToTicks(10'000'000'000ull)) {
    return;
  }
  uint32_t max_queued = 0, max_pending = 0, max_burst = 0;
  uint32_t submitted = 0, zero = 0, zero_gaps = 0, longest_us = 0, skipped = 0;
  {
    std::lock_guard<std::mutex> guard(drivers_mutex_);
    for (SwitchAudioDriver* driver : drivers_) {
      uint32_t q = 0, p = 0, r = 0;
      driver->TakeStats(q, p, r);
      max_queued = std::max(max_queued, q);
      max_pending = std::max(max_pending, p);
      max_burst = std::max(max_burst, r);
      uint32_t s = 0, z = 0, g = 0, l = 0, k = 0;
      driver->TakeGameStats(s, z, g, l, k);
      skipped += k;
      submitted += s;
      zero += z;
      zero_gaps += g;
      longest_us = std::max(longest_us, l);
    }
  }
  REXLOG_INFO("[audio-out] {} buffers: {} frames mixed as silence; {} waits for late frames ({} complete, {} timed "
              "out), {:.1f} ms waited in total, worst {:.2f} ms; pump: queue max {} frames, unserved requests max {}, "
              "longest burst {} frames; game: {} frames submitted, {} all zero ({} right after sound), longest "
              "interval between frames {:.1f} ms; {} inserted-silence frames skipped",
              output.buffers_filled, output.frames_missing, output.waits, output.waits_complete, output.waits_timed_out,
              double(armTicksToNs(output.waited_ticks)) / 1e6, double(armTicksToNs(output.worst_wait_ticks)) / 1e6,
              max_queued, max_pending, max_burst, submitted, zero, zero_gaps, double(longest_us) / 1000.0,
              skipped);
  output.report_tick = now;
  output.buffers_filled = output.frames_missing = output.waits = output.waits_complete = output.waits_timed_out = 0;
  output.waited_ticks = output.worst_wait_ticks = 0;
}

void SwitchAudioSystem::OutputThreadMain() {
  Output& output = *output_;
  for (size_t i = 0; i < kBufferCount; ++i) {
    FillAndAppend(i);
  }
  output.pump_interval = armNsToTicks(kPumpIntervalNs);
  output.pump_deadline = armGetSystemTick() + output.pump_interval;
  while (output.running.load(std::memory_order_relaxed)) {
    u64 timeout_ns = kWaitTimeoutNs;
    if (output.pump) {
      const u64 now = armGetSystemTick();
      if (now >= output.pump_deadline) {
        PumpTick();
        output.pump_deadline += output.pump_interval;
        if (now >= output.pump_deadline) {
          output.pump_deadline = now + output.pump_interval;   
        }
        continue;
      }
      timeout_ns = armTicksToNs(output.pump_deadline - now);   
    }
    AudioOutBuffer* released = nullptr;
    u32 released_count = 0;
    Result rc = audoutWaitPlayFinish(&released, &released_count, timeout_ns);
     

    while (R_SUCCEEDED(rc) && released && released_count) {
      const ptrdiff_t index = released - output.buffers.data();
      if (index >= 0 && index < ptrdiff_t(kBufferCount)) {
        WaitForLateFrames();
        FillAndAppend(size_t(index));
        ReportOutput();
      }
      released = nullptr;
      released_count = 0;
      rc = audoutGetReleasedAudioOutBuffer(&released, &released_count);
    }
  }
}

}   
