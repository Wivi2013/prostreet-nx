/**
******************************************************************************
* Xenia : Xbox 360 Emulator Research Project                                 *
******************************************************************************
* Copyright 2021 Ben Vanik. All rights reserved.                             *
* Released under the BSD license - see LICENSE in the root for more details. *
******************************************************************************
*
* @modified    Tom Clay, 2026 - Adapted for ReXGlue runtime
*/

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <fstream>
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <system_error>
#include <thread>
#include <vector>

#include <rex/audio/xma/context.h>
#include <rex/audio/xma/decoder.h>
#include <rex/audio/xma/helpers.h>
#include <rex/cvar.h>
#include <rex/dbg.h>
#include <rex/logging.h>
#include <rex/memory/ring_buffer.h>
#include <rex/platform.h>
#include <rex/stream.h>
#include <rex/cvar.h>
#include <rex/filesystem.h>

#if REX_PLATFORM_SWITCH
#include <arm_neon.h>
#endif

extern "C" {
#if REX_COMPILER_MSVC
#pragma warning(push)
#pragma warning(disable : 4101 4244 5033)
#endif
#include "libavcodec/avcodec.h"
#include "libavutil/error.h"
#if REX_COMPILER_MSVC
#pragma warning(pop)
#endif
}   

 


REXCVAR_DEFINE_INT32(audio_volcado_xma_s, 0, "Audio",
                     "Diagnostico: segundos de cada contexto XMA que se guardan en "
                     "xma_<contexto>_tramas/salida_<hz>.wav junto al ejecutable; 0 = nada");
REXCVAR_DEFINE_INT32(audio_volcado_xma_desde_s, 0, "Audio",
                     "Diagnostico: segundos desde el primer audio XMA antes de empezar a volcar");
REXCVAR_DEFINE_INT32(audio_volcado_xma_contextos, 12, "Audio",
                     "Diagnostico: contextos XMA que se vuelcan como mucho");
REXCVAR_DEFINE_INT32(audio_volcado_xma_mb, 32, "Audio",
                     "Diagnostico: megas como mucho de audio XMA acumulado sin escribir");
REXCVAR_DEFINE_INT32(audio_volcado_xma_min_s, 2, "Audio",
                     "Diagnostico: segundos minimos de un sonido XMA que se guardan cuando termina");

namespace {

 

struct VolcadoXma {
  uint32_t frecuencia = 0;
  uint32_t canales = 0;
  std::vector<int16_t> muestras;
  bool escrito = false;
  uint32_t secuencia = 0;   
};

std::mutex volcado_xma_mutex;
std::map<std::pair<uint32_t, int>, VolcadoXma> volcados_xma;   
uint32_t ficheros_volcados_xma = 0;
uint32_t secuencia_volcados_xma = 0;
uint32_t anotados_xma = 0;
size_t muestras_acumuladas_xma = 0;   


std::set<uint32_t> contextos_volcados_xma;
bool volcado_xma_con_reloj = false;
std::chrono::steady_clock::time_point volcado_xma_inicio;

 

void EscribirVolcadoXmaEnHilo(uint32_t contexto, int tipo, const VolcadoXma& v) {
  const std::string numero = std::to_string(contexto);
  const auto ruta = rex::filesystem::GetExecutableFolder() /
                    ("xma_" + std::string(numero.size() < 3 ? 3 - numero.size() : 0, '0') + numero + "_" +
                     std::to_string(v.secuencia) + (tipo ? "_salida_" : "_tramas_") +
                     std::to_string(v.frecuencia) + ".wav");
  std::ofstream fichero(ruta, std::ios::binary | std::ios::trunc);
  if (!fichero) {
    return;
  }
  const uint32_t bytes = uint32_t(v.muestras.size() * 2);
  const auto u32 = [&](uint32_t x) { fichero.write(reinterpret_cast<const char*>(&x), 4); };
  const auto u16 = [&](uint16_t x) { fichero.write(reinterpret_cast<const char*>(&x), 2); };
  fichero.write("RIFF", 4);
  u32(36 + bytes);
  fichero.write("WAVEfmt ", 8);
  u32(16);
  u16(1);   
  u16(uint16_t(v.canales));
  u32(v.frecuencia);
  u32(v.frecuencia * v.canales * 2);
  u16(uint16_t(v.canales * 2));
  u16(16);
  fichero.write("data", 4);
  u32(bytes);
  fichero.write(reinterpret_cast<const char*>(v.muestras.data()), bytes);
  REXAPU_INFO("XMA: volcado {} del contexto {}: {} muestras a {} Hz, {} canales",
              tipo ? "de salida" : "de tramas", contexto, v.muestras.size() / v.canales,
              v.frecuencia, v.canales);
}

 



class EscritorVolcados {
 public:
  static void Encolar(std::function<void()> trabajo) {
    static EscritorVolcados* const escritor = Crear();   
    if (!escritor) {
      trabajo();
      return;
    }
    {
      std::lock_guard<std::mutex> cerrojo(escritor->mutex_);
      escritor->cola_.push_back(std::move(trabajo));
    }
    escritor->aviso_.notify_one();
  }

 private:
  EscritorVolcados() : hilo_([this]() { Bucle(); }) {}

  static EscritorVolcados* Crear() {
    try {
      return new EscritorVolcados();
    } catch (const std::system_error&) {
      return nullptr;
    }
  }

  void Bucle() {
    for (;;) {
      std::function<void()> trabajo;
      {
        std::unique_lock<std::mutex> cerrojo(mutex_);
        aviso_.wait(cerrojo, [this]() { return !cola_.empty(); });
        trabajo = std::move(cola_.front());
        cola_.pop_front();
      }
      trabajo();
    }
  }

  std::mutex mutex_;
  std::condition_variable aviso_;
  std::deque<std::function<void()>> cola_;
  std::thread hilo_;   
};

void EscribirVolcadoXma(uint32_t contexto, int tipo, VolcadoXma& v) {
  VolcadoXma copia;
  copia.frecuencia = v.frecuencia;
  copia.canales = v.canales;
  copia.secuencia = v.secuencia;
  copia.muestras = std::move(v.muestras);
  EscritorVolcados::Encolar([contexto, tipo, copia = std::move(copia)]() {
    EscribirVolcadoXmaEnHilo(contexto, tipo, copia);
  });
}

void VolcarXma(uint32_t contexto, int tipo, uint32_t frecuencia, uint32_t canales, const uint8_t* be,
               size_t bytes) {
  const int32_t segundos = REXCVAR_GET(audio_volcado_xma_s);
  if (segundos <= 0 || !frecuencia || !canales) {
    return;
  }
  std::lock_guard<std::mutex> cerrojo(volcado_xma_mutex);
  if (!volcado_xma_con_reloj) {
    volcado_xma_con_reloj = true;
    volcado_xma_inicio = std::chrono::steady_clock::now();
  }
  if (std::chrono::steady_clock::now() - volcado_xma_inicio <
      std::chrono::seconds(std::max(REXCVAR_GET(audio_volcado_xma_desde_s), 0))) {
    return;
  }
  if (ficheros_volcados_xma >= 2 * uint32_t(std::max(REXCVAR_GET(audio_volcado_xma_contextos), 0))) {
    return;
  }
  if (const auto escrito = volcados_xma.find({contexto, tipo});
      escrito != volcados_xma.end() && escrito->second.escrito) {
    return;
  }
  if (!contextos_volcados_xma.count(contexto)) {
    if (contextos_volcados_xma.size() >=
        size_t(std::max(REXCVAR_GET(audio_volcado_xma_contextos), 0))) {
      return;
    }
    contextos_volcados_xma.insert(contexto);
  }
  VolcadoXma& v = volcados_xma[{contexto, tipo}];
  if (!v.muestras.empty() && (v.frecuencia != frecuencia || v.canales != canales)) {
     
    muestras_acumuladas_xma -= v.muestras.size();
    v.muestras = std::vector<int16_t>();
  }
  if (v.muestras.empty() && tipo == 0 && anotados_xma < 64) {
    ++anotados_xma;
    REXAPU_INFO("XMA: contexto {} con audio a {} Hz, {} canales", contexto, frecuencia, canales);
  }
  if (v.muestras.empty()) {
    v.secuencia = ++secuencia_volcados_xma;
  }
  v.frecuencia = frecuencia;
  v.canales = canales;
  const size_t tope = size_t(std::max(REXCVAR_GET(audio_volcado_xma_mb), 1)) * (1024 * 1024 / 2);
  if (muestras_acumuladas_xma + bytes / 2 > tope) {
     
    muestras_acumuladas_xma -= v.muestras.size();
    v.muestras = std::vector<int16_t>();
    return;
  }
  muestras_acumuladas_xma += bytes / 2;
  for (size_t i = 0; i + 1 < bytes; i += 2) {
    v.muestras.push_back(int16_t(uint16_t((uint16_t(be[i]) << 8) | be[i + 1])));
  }
  if (v.muestras.size() >= size_t(segundos) * frecuencia * canales) {
    ++ficheros_volcados_xma;
    v.escrito = true;
    muestras_acumuladas_xma -= v.muestras.size();
    EscribirVolcadoXma(contexto, tipo, v);   
    v.muestras = std::vector<int16_t>();
    const auto otro = volcados_xma.find({contexto, 1 - tipo});
    if (otro == volcados_xma.end() || otro->second.escrito) {
      contextos_volcados_xma.erase(contexto);   
    }
  }
}

 
void ReiniciarVolcadoXma(uint32_t contexto) {
  if (REXCVAR_GET(audio_volcado_xma_s) <= 0) {
    return;
  }
  std::lock_guard<std::mutex> cerrojo(volcado_xma_mutex);
  for (int tipo = 0; tipo < 2; ++tipo) {
    const auto it = volcados_xma.find({contexto, tipo});
    if (it != volcados_xma.end() && !it->second.escrito) {
      VolcadoXma& v = it->second;
      muestras_acumuladas_xma -= v.muestras.size();
       
      const size_t minimo = size_t(std::max(REXCVAR_GET(audio_volcado_xma_min_s), 1)) *
                            std::max<uint32_t>(v.frecuencia, 1) * std::max<uint32_t>(v.canales, 1);
      if (v.frecuencia && v.muestras.size() >= minimo &&
          ficheros_volcados_xma < 2 * uint32_t(std::max(REXCVAR_GET(audio_volcado_xma_contextos), 0))) {
        ++ficheros_volcados_xma;
        EscribirVolcadoXma(contexto, tipo, v);
      }
      volcados_xma.erase(it);
    }
  }
  contextos_volcados_xma.erase(contexto);   
}

}   

namespace rex::audio {

using stream::BitStream;

const uint32_t XmaContext::kBitsPerPacketHeader;
const uint32_t XmaContext::kOutputMaxSizeBytes;

XmaContext::XmaContext()
    : work_completion_event_(rex::thread::Event::CreateAutoResetEvent(false)) {}

XmaContext::~XmaContext() {
  if (av_context_) {
    avcodec_free_context(&av_context_);
  }
  if (av_frame_) {
    av_frame_free(&av_frame_);
  }
}

int XmaContext::Setup(uint32_t id, memory::Memory* memory, uint32_t guest_ptr) {
  id_ = id;
  memory_ = memory;
  guest_ptr_ = guest_ptr;

   
  av_packet_ = av_packet_alloc();
  assert_not_null(av_packet_);
  av_packet_->buf = av_buffer_alloc(128 * 1024);

   
  av_codec_ = avcodec_find_decoder(AV_CODEC_ID_XMAFRAMES);
  if (!av_codec_) {
    REXAPU_ERROR("XmaContext {}: Codec not found", id);
    return 1;
  }

  av_context_ = avcodec_alloc_context3(av_codec_);
  if (!av_context_) {
    REXAPU_ERROR("XmaContext {}: Couldn't allocate context", id);
    return 1;
  }

   
  av_context_->channels = 0;
  av_context_->sample_rate = 0;

  av_frame_ = av_frame_alloc();
  if (!av_frame_) {
    REXAPU_ERROR("XmaContext {}: Couldn't allocate frame", id);
    return 1;
  }

   
  return 0;
}

 










void XmaContext::AnotarProduccion(bool produjo, uint8_t motivo, const XMA_CONTEXT_DATA& data) {
  static std::atomic<uint32_t> lineas{0};
  const auto ahora = std::chrono::steady_clock::now();
  if (!produjo) {
    if (!en_silencio_) {
      en_silencio_ = true;
      silencio_desde_ = ahora;
      silencio_pasadas_ = 0;
    }
    ++silencio_pasadas_;
    silencio_motivo_ = motivo;
    return;
  }
  if (!en_silencio_) {
    return;
  }
  en_silencio_ = false;
  const double ms = std::chrono::duration<double, std::milli>(ahora - silencio_desde_).count();
  if (ms >= 50.0 && lineas.fetch_add(1, std::memory_order_relaxed) < 200) {
    REXLOG_INFO("[xma] silencio: el contexto {} estuvo {:.0f} ms sin producir y vuelve a sonar ({} pasadas vacias, "
                "ultimo motivo {}: 1 solo vaciar, 2 sin entrada, 3 sin avance, 4 error; entradas {}{}, bufer actual {}, "
                "bucles {})",
                id_, ms, silencio_pasadas_, silencio_motivo_, uint32_t(data.input_buffer_0_valid),
                uint32_t(data.input_buffer_1_valid), uint32_t(data.current_buffer), uint32_t(data.loop_count));
  }
}

bool XmaContext::Work() {
  if (!is_allocated() || !is_enabled()) {
    return false;
  }

  std::lock_guard<std::mutex> lock(lock_);
   




  if (!is_allocated() || !is_enabled_.exchange(false, std::memory_order_acq_rel)) {
    return false;
  }

  auto context_ptr = memory()->TranslateVirtual(guest_ptr());
  XMA_CONTEXT_DATA data(context_ptr);
  const XMA_CONTEXT_DATA initial_data = data;

  if (!data.output_buffer_valid) {
    return true;
  }

   
  if (!data.output_buffer_block_count ||
      data.output_buffer_read_offset >= data.output_buffer_block_count ||
      data.output_buffer_write_offset >= data.output_buffer_block_count) {
    data.error_status = 4;
    data.output_buffer_valid = 0;
    StoreContextMerged(data, initial_data, context_ptr);
    return true;
  }

  memory::RingBuffer output_rb = PrepareOutputRingBuffer(&data);
  uint32_t output_bytes_written = 0;

   
  if (data.IsConsumeOnlyContext()) {
    if (current_frame_remaining_subframes_ == 0) {
      return true;
    }
     

    while (current_frame_remaining_subframes_) {
      const uint32_t written = Consume(&output_rb, &data);
      if (!written) {
        break;
      }
      output_bytes_written += written;
    }
    data.output_buffer_write_offset = output_rb.write_offset() / kOutputBytesPerBlock;
    if (output_bytes_written && output_rb.empty()) {
      data.output_buffer_valid = 0;
    }
    StoreContextMerged(data, initial_data, context_ptr);
    AnotarProduccion(output_bytes_written != 0, 1, data);   
    return true;
  }

   

  const uint32_t effective_sdc = std::max(static_cast<uint32_t>(1), data.subframe_decode_count);
  const int32_t minimum_subframe_decode_count =
      static_cast<int32_t>(effective_sdc) + data.output_buffer_padding;

  if (minimum_subframe_decode_count > remaining_subframe_blocks_in_output_buffer_) {
    StoreContextMerged(data, initial_data, context_ptr);
    AnotarProduccion(true, 0, data);   
    return true;
  }

  uint8_t motivo_silencio = 0;   
  while (remaining_subframe_blocks_in_output_buffer_ >= minimum_subframe_decode_count) {
    const uint32_t previous_offset = data.input_buffer_read_offset;
    const uint32_t previous_buffer = data.current_buffer;
    const auto previous_valid = data.input_buffer_0_valid | (data.input_buffer_1_valid << 1);
    const uint32_t previous_loop_count = data.loop_count;
    const uint8_t previous_subframes = current_frame_remaining_subframes_;
    Decode(&data);
    const uint32_t written = Consume(&output_rb, &data);
    output_bytes_written += written;

     


    if ((!data.IsAnyInputBufferValid() && !current_frame_remaining_subframes_) ||
        data.error_status == 4) {
      motivo_silencio = data.error_status == 4 ? 4 : 2;
      break;
    }
     


    if (!written && previous_offset == data.input_buffer_read_offset &&
        previous_buffer == data.current_buffer &&
        previous_valid == (data.input_buffer_0_valid | (data.input_buffer_1_valid << 1)) &&
        previous_loop_count == data.loop_count &&
        previous_subframes == current_frame_remaining_subframes_) {
      motivo_silencio = 3;
      break;
    }
  }

  data.output_buffer_write_offset = output_rb.write_offset() / kOutputBytesPerBlock;

   
  if (output_bytes_written && output_rb.empty()) {
    data.output_buffer_valid = 0;
  }

  StoreContextMerged(data, initial_data, context_ptr);
  AnotarProduccion(output_bytes_written != 0, motivo_silencio, data);   
  return true;
}

 









REXCVAR_DEFINE_BOOL(audio_xma_kick_sin_cerrojo, true, "Audio",
                    "XMAEnableContext marca el contexto sin esperar al cerrojo del contexto (que tiene el hilo XMA "
                    "Decoder mientras lo descodifica). false = como antes");

void XmaContext::Enable() {
  if (REXCVAR_GET(audio_xma_kick_sin_cerrojo)) {
    set_is_enabled(true);
    return;
  }
  std::lock_guard<std::mutex> lock(lock_);
  set_is_enabled(true);
}

bool XmaContext::Block(bool poll) {
  if (!lock_.try_lock()) {
    if (poll) {
      return false;
    }
    lock_.lock();
  }
  lock_.unlock();
  return true;
}

void XmaContext::Clear() {
  std::lock_guard<std::mutex> lock(lock_);
  REXAPU_NOISY_DEBUG("XmaContext: reset context {}", id());

  auto context_ptr = memory()->TranslateVirtual(guest_ptr());
  XMA_CONTEXT_DATA data(context_ptr);
  ClearLocked(&data);
  data.Store(context_ptr);
}

void XmaContext::ClearLocked(XMA_CONTEXT_DATA* data) {
  data->input_buffer_0_valid = 0;
  data->input_buffer_1_valid = 0;
  data->output_buffer_valid = 0;

  data->input_buffer_read_offset = kBitsPerPacketHeader;
  data->output_buffer_read_offset = 0;
  data->output_buffer_write_offset = 0;

  ResetDecoderState();
}

 








REXCVAR_DEFINE_BOOL(audio_xma_reinicio_rapido, true, "Audio",
                    "XMA: al reiniciar un contexto con el mismo formato, restaura el estado del descodificador recien "
                    "abierto en vez de cerrar y reabrir FFmpeg (comprobado contra una apertura real). false = reabrir");

namespace {
constexpr uint64_t kReiniciosAComprobar = 128;
std::atomic<bool> g_reinicio_rapido_valido{true};
std::atomic<uint64_t> g_reinicios_rapidos{0}, g_reaperturas{0}, g_reinicios_comprobados{0};
}   

void XmaContext::GuardarEstadoAbierto() {
  const int bytes = av_codec_ ? av_codec_->priv_data_size : 0;
  if (bytes > 0 && av_context_ && av_context_->priv_data) {
    estado_abierto_.resize(size_t(bytes));
    std::memcpy(estado_abierto_.data(), av_context_->priv_data, size_t(bytes));
  } else {
    estado_abierto_.clear();
  }
}

bool XmaContext::ComprobarReinicio(bool decoded, int sample_rate, uint32_t channels) {
  AVCodecContext* nuevo = avcodec_alloc_context3(av_codec_);
  AVFrame* marco = av_frame_alloc();
  if (!nuevo || !marco) {
    avcodec_free_context(&nuevo);
    av_frame_free(&marco);
    return decoded;
  }
  nuevo->sample_rate = sample_rate;
  nuevo->channels = static_cast<int>(channels);
  nuevo->flags2 |= AV_CODEC_FLAG2_SKIP_MANUAL;
  if (avcodec_open2(nuevo, av_codec_, NULL) < 0) {
    avcodec_free_context(&nuevo);
    av_frame_free(&marco);
    return decoded;
  }
  const bool decoded_nuevo = DecodePacket(nuevo, av_packet_, marco);
  bool igual = decoded == decoded_nuevo;
  if (igual && decoded) {
    igual = av_frame_->nb_samples == marco->nb_samples && av_frame_->format == marco->format &&
            av_frame_->format == AV_SAMPLE_FMT_FLTP;
    for (uint32_t c = 0; igual && c < channels; ++c) {
      igual = std::memcmp(av_frame_->data[c], marco->data[c], size_t(marco->nb_samples) * sizeof(float)) == 0;
    }
  }
  const uint64_t n = g_reinicios_comprobados.fetch_add(1, std::memory_order_relaxed) + 1;
  if (!igual) {
    g_reinicio_rapido_valido.store(false, std::memory_order_relaxed);
    REXAPU_ERROR("XmaContext {}: reinicio rapido (audio_xma_reinicio_rapido) NO coincide con una apertura real "
                 "(descodificado {} / {}, {} Hz, {} canales). Se APAGA; este contexto pasa a la apertura real.",
                 id(), decoded, decoded_nuevo, sample_rate, channels);
     
    avcodec_free_context(&av_context_);
    av_context_ = nuevo;
    av_frame_unref(av_frame_);
    av_frame_move_ref(av_frame_, marco);
    av_frame_free(&marco);
    estado_abierto_.clear();
    return decoded_nuevo;
  }
  if (n == kReiniciosAComprobar) {
    REXAPU_INFO("XmaContext: reinicio rapido (audio_xma_reinicio_rapido): {} reinicios comprobados contra una "
                "apertura real, todos iguales",
                n);
  }
  avcodec_free_context(&nuevo);
  av_frame_free(&marco);
  return decoded;
}

void XmaContext::ResetDecoderState() {
  ReiniciarVolcadoXma(id());   






  if (av_context_) {
    if (REXCVAR_GET(audio_xma_reinicio_rapido) && !estado_abierto_.empty() &&
        g_reinicio_rapido_valido.load(std::memory_order_relaxed)) {
      reinicio_pendiente_ = true;   
    } else {
      av_context_->sample_rate = 0;
      av_context_->channels = 0;
    }
  }
  raw_frame_.fill(0);
  en_silencio_ = false;   
  current_frame_remaining_subframes_ = 0;
  loop_frame_output_limit_ = 0;
  loop_start_skip_pending_ = false;
}

void XmaContext::Disable() {
  std::lock_guard<std::mutex> lock(lock_);
  set_is_enabled(false);
}

void XmaContext::Release() {
  std::lock_guard<std::mutex> lock(lock_);
  assert_true(is_allocated());

  set_is_allocated(false);
  ResetDecoderState();
  auto context_ptr = memory()->TranslateVirtual(guest_ptr());
  std::memset(context_ptr, 0, sizeof(XMA_CONTEXT_DATA));
}

void XmaContext::SwapInputBuffer(XMA_CONTEXT_DATA* data) {
  if (data->current_buffer == 0) {
    data->input_buffer_0_valid = 0;
  } else {
    data->input_buffer_1_valid = 0;
  }
  data->current_buffer ^= 1;
  data->input_buffer_read_offset = kBitsPerPacketHeader;
}

void XmaContext::UpdateLoopStatus(XMA_CONTEXT_DATA* data) {
  if (data->loop_count == 0) {
    return;
  }

  const uint32_t loop_start = std::max(kBitsPerPacketHeader, data->loop_start);
  const uint32_t loop_end = std::max(kBitsPerPacketHeader, data->loop_end);

  if (data->input_buffer_read_offset != loop_end) {
    return;
  }

  data->input_buffer_read_offset = loop_start;
  loop_start_skip_pending_ = true;

  if (data->loop_count < 255) {
    data->loop_count--;
  }
}

int XmaContext::GetSampleRate(int id) {
  return kIdToSampleRate[std::min(id, 3)];
}

int16_t XmaContext::GetPacketNumber(size_t size, size_t bit_offset) {
  if (bit_offset < kBitsPerPacketHeader) {
    assert_always();
    return -1;
  }
  if (bit_offset >= (size << 3)) {
    assert_always();
    return -1;
  }
  size_t byte_offset = bit_offset >> 3;
  size_t packet_number = byte_offset / kBytesPerPacket;
  return static_cast<int16_t>(packet_number);
}

uint32_t XmaContext::GetCurrentInputBufferSize(XMA_CONTEXT_DATA* data) {
  return data->GetCurrentInputBufferPacketCount() * kBytesPerPacket;
}

uint8_t* XmaContext::GetCurrentInputBuffer(XMA_CONTEXT_DATA* data) {
  return memory()->TranslatePhysical(data->GetCurrentInputBufferAddress());
}

uint32_t XmaContext::GetAmountOfBitsToRead(uint32_t remaining_stream_bits, uint32_t frame_size) {
  return std::min(remaining_stream_bits, frame_size);
}

const uint8_t* XmaContext::GetNextPacket(XMA_CONTEXT_DATA* data, uint32_t next_packet_index,
                                         uint32_t current_input_packet_count) {
  uint8_t buffer_index = data->current_buffer;
  if (next_packet_index >= current_input_packet_count) {
    buffer_index ^= 1;
    next_packet_index -= current_input_packet_count;
  }

  if (!data->IsInputBufferValid(buffer_index) ||
      next_packet_index >= data->GetInputBufferPacketCount(buffer_index)) {
    return nullptr;
  }

  const uint32_t next_buffer_address = data->GetInputBufferAddress(buffer_index);
  if (!next_buffer_address) {
    REXAPU_ERROR("XmaContext {}: Buffer marked valid but has null pointer!", id());
    return nullptr;
  }

   

  return memory()->TranslatePhysical(next_buffer_address) + next_packet_index * kBytesPerPacket;
}

uint32_t XmaContext::GetNextPacketReadOffset(uint8_t* buffer, uint32_t next_packet_index,
                                             uint32_t current_input_packet_count) {
  while (next_packet_index < current_input_packet_count) {
    uint8_t* next_packet = buffer + (next_packet_index * kBytesPerPacket);
    const uint32_t packet_frame_offset = xma::GetPacketFrameOffset(next_packet);

     


    if (packet_frame_offset < kBitsPerPacket) {
      return (next_packet_index * kBitsPerPacket) + packet_frame_offset;
    }
    next_packet_index++;
  }

   
  return UINT32_MAX;
}

void XmaContext::AdvanceInputPacket(XMA_CONTEXT_DATA* data, uint32_t next_packet_index) {
   

  for (unsigned buffer = 0; buffer < 2; ++buffer) {
    if (!data->IsCurrentInputBufferValid()) {
      return;
    }
    const uint32_t count = data->GetCurrentInputBufferPacketCount();
    if (!data->GetCurrentInputBufferAddress()) {
      data->error_status = 4;
      return;
    }
    if (next_packet_index < count) {
      const uint32_t offset = GetNextPacketReadOffset(
          GetCurrentInputBuffer(data), next_packet_index, count);
      if (offset != UINT32_MAX) {
        data->input_buffer_read_offset = offset;
        return;
      }
      next_packet_index = 0;
    } else {
      next_packet_index -= count;
    }
    SwapInputBuffer(data);
  }
}

memory::RingBuffer XmaContext::PrepareOutputRingBuffer(XMA_CONTEXT_DATA* data) {
  const uint32_t output_capacity = data->output_buffer_block_count * kOutputBytesPerBlock;
  const uint32_t output_read_offset = data->output_buffer_read_offset * kOutputBytesPerBlock;
  const uint32_t output_write_offset = data->output_buffer_write_offset * kOutputBytesPerBlock;

  if (output_capacity > kOutputMaxSizeBytes) {
    REXAPU_WARN(
        "XmaContext {}: Output buffer exceeds expected size! "
        "(Actual: {} Max: {})",
        id(), output_capacity, kOutputMaxSizeBytes);
  }

  uint8_t* output_buffer = memory()->TranslatePhysical(data->output_buffer_ptr);

  memory::RingBuffer output_rb(output_buffer, output_capacity);
  output_rb.set_read_offset(output_read_offset);
  output_rb.set_write_offset(output_write_offset);
  remaining_subframe_blocks_in_output_buffer_ =
      static_cast<int32_t>(output_rb.write_count()) / kOutputBytesPerBlock;

  return output_rb;
}

kPacketInfo XmaContext::GetPacketInfo(uint8_t* packet, uint32_t frame_offset) {
  kPacketInfo packet_info = {};

  const uint32_t first_frame_offset = xma::GetPacketFrameOffset(packet);
  BitStream stream(packet, kBitsPerPacket);
  stream.SetOffset(first_frame_offset);

  if (frame_offset < first_frame_offset) {
    packet_info.current_frame_ = 0;
    packet_info.current_frame_size_ = first_frame_offset - frame_offset;
  }

  while (true) {
    if (stream.BitsRemaining() < kBitsPerFrameHeader) {
       


      if (stream.BitsRemaining()) {
        if (stream.offset_bits() == frame_offset) {
          packet_info.current_frame_ = packet_info.frame_count_;
        }
        packet_info.frame_count_++;
      }
      break;
    }

    const uint64_t frame_size = stream.Peek(kBitsPerFrameHeader);
    if (frame_size == 0 || frame_size == xma::kMaxFrameLength) {
      break;
    }

    if (stream.offset_bits() == frame_offset) {
      packet_info.current_frame_ = packet_info.frame_count_;
      packet_info.current_frame_size_ = static_cast<uint32_t>(frame_size);
    }

    packet_info.frame_count_++;

    if (frame_size > stream.BitsRemaining()) {
      break;
    }

    stream.Advance(frame_size - 1);

    if (stream.Read(1) == 0) {
      break;
    }
  }

  if (xma::IsPacketXma2Type(packet)) {
    const uint8_t xma2_frame_count = xma::GetPacketFrameCount(packet);
    if (xma2_frame_count > packet_info.frame_count_) {
      if (packet_info.current_frame_size_ == 0) {
        packet_info.current_frame_ = packet_info.frame_count_;
      }
      packet_info.frame_count_ = xma2_frame_count;
    }
  }
  return packet_info;
}

void XmaContext::StoreContextMerged(const XMA_CONTEXT_DATA& data,
                                    const XMA_CONTEXT_DATA& initial_data, uint8_t* context_ptr) {
  XMA_CONTEXT_DATA fresh(context_ptr);

  fresh.loop_count = data.loop_count;
  fresh.output_buffer_write_offset = data.output_buffer_write_offset;
  if (initial_data.input_buffer_0_valid && !data.input_buffer_0_valid) {
    fresh.input_buffer_0_valid = 0;
  }
  if (initial_data.input_buffer_1_valid && !data.input_buffer_1_valid) {
    fresh.input_buffer_1_valid = 0;
  }

  if (initial_data.output_buffer_valid && !data.output_buffer_valid) {
    fresh.output_buffer_valid = 0;
  }

  fresh.input_buffer_read_offset = data.input_buffer_read_offset;
  fresh.error_status = data.error_status;
  fresh.current_buffer = data.current_buffer;
  fresh.output_buffer_read_offset = data.output_buffer_read_offset;

  fresh.Store(context_ptr);
}

uint32_t XmaContext::Consume(memory::RingBuffer* output_rb, const XMA_CONTEXT_DATA* data) {
  if (!current_frame_remaining_subframes_) {
    return 0;
  }

  if (loop_frame_output_limit_ > 0) {
    const uint8_t total_subframes = (kBytesPerFrameChannel / kOutputBytesPerBlock)
                                    << data->is_stereo;
    const uint8_t consumed = total_subframes - current_frame_remaining_subframes_;
    if (consumed >= loop_frame_output_limit_) {
      remaining_subframe_blocks_in_output_buffer_ -= data->output_buffer_padding;
      current_frame_remaining_subframes_ = 0;
      loop_frame_output_limit_ = 0;
      return 0;
    }
  }

  const uint8_t effective_sdc = std::max(static_cast<uint32_t>(1), data->subframe_decode_count);
  int8_t subframes_to_write = std::min(static_cast<int8_t>(current_frame_remaining_subframes_),
                                       static_cast<int8_t>(effective_sdc));

  if (loop_frame_output_limit_ > 0) {
    const uint8_t total_subframes = (kBytesPerFrameChannel / kOutputBytesPerBlock)
                                    << data->is_stereo;
    const uint8_t consumed = total_subframes - current_frame_remaining_subframes_;
    const int8_t remaining_until_limit = static_cast<int8_t>(loop_frame_output_limit_ - consumed);
    if (subframes_to_write > remaining_until_limit) {
      subframes_to_write = remaining_until_limit;
    }
  }

   

  if (remaining_subframe_blocks_in_output_buffer_ < subframes_to_write ||
      output_rb->write_count() < uint32_t(subframes_to_write) * kOutputBytesPerBlock) {
    return 0;
  }

  const int8_t raw_frame_read_offset =
      ((kBytesPerFrameChannel / kOutputBytesPerBlock) << data->is_stereo) -
      current_frame_remaining_subframes_;

  const uint32_t written = static_cast<uint32_t>(output_rb->Write(
      raw_frame_.data() + (kOutputBytesPerBlock * raw_frame_read_offset),
      subframes_to_write * kOutputBytesPerBlock));
   
  VolcarXma(id(), 1, GetSampleRate(data->sample_rate), data->is_stereo ? 2 : 1,
            raw_frame_.data() + (kOutputBytesPerBlock * raw_frame_read_offset), written);

  const int8_t headroom = (current_frame_remaining_subframes_ - subframes_to_write == 0)
                              ? data->output_buffer_padding
                              : 0;

  remaining_subframe_blocks_in_output_buffer_ -= subframes_to_write + headroom;
  current_frame_remaining_subframes_ -= subframes_to_write;
  return written;
}

int XmaContext::PrepareDecoder(int sample_rate, bool is_two_channel) {
  sample_rate = GetSampleRate(sample_rate);

  uint32_t channels = is_two_channel ? 2 : 1;
  if (av_context_->sample_rate == sample_rate && av_context_->channels == static_cast<int>(channels) &&
      reinicio_pendiente_) {
    reinicio_pendiente_ = false;
    if (g_reinicio_rapido_valido.load(std::memory_order_relaxed) && !estado_abierto_.empty()) {
      avcodec_flush_buffers(av_context_);
      std::memcpy(av_context_->priv_data, estado_abierto_.data(), estado_abierto_.size());
      const uint64_t n = g_reinicios_rapidos.fetch_add(1, std::memory_order_relaxed) + 1;
      comprobar_reinicio_ = n <= kReiniciosAComprobar || (n % 4096) == 0;
      if (n == 1 || (n % 50000) == 0) {
        REXAPU_INFO("XmaContext: reinicio rapido (audio_xma_reinicio_rapido): {} reinicios sin reabrir FFmpeg, {} "
                    "reaperturas, {} comprobados",
                    n, g_reaperturas.load(std::memory_order_relaxed),
                    g_reinicios_comprobados.load(std::memory_order_relaxed));
      }
      return 1;
    }
     
    av_context_->sample_rate = 0;
  }
  reinicio_pendiente_ = false;
  if (av_context_->sample_rate != sample_rate ||
      av_context_->channels != static_cast<int>(channels)) {
    REXAPU_NOISY_DEBUG("XmaContext {}: Codec reinit: rate {} -> {}, channels {} -> {}", id(),
                       av_context_->sample_rate, sample_rate, av_context_->channels, channels);
    avcodec_free_context(&av_context_);
    av_context_ = avcodec_alloc_context3(av_codec_);

    av_context_->sample_rate = sample_rate;
    av_context_->channels = channels;
    av_context_->flags2 |= AV_CODEC_FLAG2_SKIP_MANUAL;

    if (avcodec_open2(av_context_, av_codec_, NULL) < 0) {
      REXAPU_ERROR("XmaContext: Failed to reopen FFmpeg context");
      estado_abierto_.clear();
      return -1;
    }
    g_reaperturas.fetch_add(1, std::memory_order_relaxed);
    if (REXCVAR_GET(audio_xma_reinicio_rapido)) {
      GuardarEstadoAbierto();
    }
    return 1;
  }
  return 0;
}

void XmaContext::PreparePacket(uint32_t frame_size, uint32_t frame_padding) {
  av_packet_->data = xma_frame_.data();
  av_packet_->size = static_cast<int>(1 + ((frame_padding + frame_size) / 8) +
                                      (((frame_padding + frame_size) % 8) ? 1 : 0));

  auto padding_end = av_packet_->size * 8 - (8 + frame_padding + frame_size);
  assert_true(padding_end < 8);
  xma_frame_[0] = ((frame_padding & 7) << 5) | ((padding_end & 7) << 2);
}

bool XmaContext::DecodePacket(AVCodecContext* av_context, const AVPacket* av_packet,
                              AVFrame* av_frame) {
  auto ret = avcodec_send_packet(av_context, av_packet);
  if (ret < 0) {
    char errbuf[AV_ERROR_MAX_STRING_SIZE];
    av_strerror(ret, errbuf, sizeof(errbuf));
    REXAPU_ERROR("XmaContext {}: Error sending packet for decoding: {} ({})", id(), errbuf, ret);
    return false;
  }
  ret = avcodec_receive_frame(av_context, av_frame);

  if (ret == AVERROR(EAGAIN)) {
    return false;
  }
  if (ret < 0) {
    char errbuf[AV_ERROR_MAX_STRING_SIZE];
    av_strerror(ret, errbuf, sizeof(errbuf));
    REXAPU_ERROR("XmaContext {}: Error during decoding: {} ({})", id(), errbuf, ret);
    return false;
  }
  return true;
}

void XmaContext::Decode(XMA_CONTEXT_DATA* data) {
  SCOPE_profile_cpu_f("apu");

  if (!data->IsAnyInputBufferValid()) {
    return;
  }

  if (current_frame_remaining_subframes_ > 0) {
    return;
  }

  if (!data->IsCurrentInputBufferValid()) {
    SwapInputBuffer(data);
    if (!data->IsCurrentInputBufferValid()) {
      return;
    }
  }

  uint8_t* current_input_buffer = GetCurrentInputBuffer(data);

  input_buffer_.fill(0);

   

  bool is_loop_end_frame = false;
  if (data->loop_count > 0) {
    const uint32_t loop_end = std::max(kBitsPerPacketHeader, data->loop_end);
    is_loop_end_frame = (data->input_buffer_read_offset == loop_end);
  }

  if (!data->output_buffer_block_count) {
    REXAPU_ERROR("XmaContext {}: Error - Received 0 for output_buffer_block_count!", id());
    return;
  }

  if (data->input_buffer_read_offset < kBitsPerPacketHeader) {
    data->input_buffer_read_offset = kBitsPerPacketHeader;
  }

  const uint32_t current_input_size = GetCurrentInputBufferSize(data);
  const uint32_t current_input_packet_count = current_input_size / kBytesPerPacket;

  const int16_t packet_index = GetPacketNumber(current_input_size, data->input_buffer_read_offset);

  if (packet_index == -1) {
    REXAPU_ERROR("XmaContext {}: Invalid packet index. Input read offset: {}", id(),
                 static_cast<uint32_t>(data->input_buffer_read_offset));
     

    data->error_status = 4;
    return;
  }

  uint8_t* packet = current_input_buffer + (packet_index * kBytesPerPacket);
  const uint32_t packet_first_frame_offset = xma::GetPacketFrameOffset(packet);
  uint32_t relative_offset = data->input_buffer_read_offset % kBitsPerPacket;

  if (relative_offset < packet_first_frame_offset) {
    data->input_buffer_read_offset = (packet_index * kBitsPerPacket) + packet_first_frame_offset;
    relative_offset = packet_first_frame_offset;
  }

  const uint8_t skip_count = xma::GetPacketSkipCount(packet);

   
  if (skip_count == 0xFF) {
    AdvanceInputPacket(data, packet_index + 1);
    return;
  }

  kPacketInfo packet_info = GetPacketInfo(packet, relative_offset);
  const uint32_t packet_to_skip = skip_count + 1;
  const uint32_t next_packet_index = packet_index + packet_to_skip;

   
  if (packet_info.current_frame_size_ == 0) {
    const uint8_t* next_packet = GetNextPacket(data, next_packet_index, current_input_packet_count);
    if (!next_packet) {
       

      if (kBitsPerPacket - relative_offset < kBitsPerFrameHeader &&
          next_packet_index >= current_input_packet_count &&
          !data->IsInputBufferValid(data->current_buffer ^ 1)) {
        return;
      }
      SwapInputBuffer(data);
      return;
    }
    std::memcpy(input_buffer_.data(), packet + kBytesPerPacketHeader, kBytesPerPacketData);
    std::memcpy(input_buffer_.data() + kBytesPerPacketData, next_packet + kBytesPerPacketHeader,
                kBytesPerPacketData);

    BitStream combined(input_buffer_.data(), (kBitsPerPacket - kBitsPerPacketHeader) * 2);
    combined.SetOffset(relative_offset - kBitsPerPacketHeader);

    uint64_t frame_size = combined.Peek(kBitsPerFrameHeader);
    if (frame_size == xma::kMaxFrameLength) {
      data->error_status = 4;
      return;
    }
    packet_info.current_frame_size_ = static_cast<uint32_t>(frame_size);
  }

  BitStream stream(current_input_buffer, (packet_index + 1) * kBitsPerPacket);
  stream.SetOffset(data->input_buffer_read_offset);

  const uint64_t bits_to_copy = GetAmountOfBitsToRead(static_cast<uint32_t>(stream.BitsRemaining()),
                                                      packet_info.current_frame_size_);

  if (bits_to_copy == 0) {
    REXAPU_ERROR("XmaContext {}: There are no bits to copy!", id());
    SwapInputBuffer(data);
    return;
  }

  if (packet_info.isLastFrameInPacket()) {
    if (stream.BitsRemaining() < packet_info.current_frame_size_) {
      const uint8_t* next_packet =
          GetNextPacket(data, next_packet_index, current_input_packet_count);
      if (!next_packet) {
        if (next_packet_index >= current_input_packet_count &&
            !data->IsInputBufferValid(data->current_buffer ^ 1)) {
          return;
        }
        data->error_status = 4;
        return;
      }
      std::memcpy(input_buffer_.data() + kBytesPerPacketData, next_packet + kBytesPerPacketHeader,
                  kBytesPerPacketData);
    }
  }

  std::memcpy(input_buffer_.data(), packet + kBytesPerPacketHeader, kBytesPerPacketData);

  stream = BitStream(input_buffer_.data(), (kBitsPerPacket - kBitsPerPacketHeader) * 2);
  stream.SetOffset(relative_offset - kBitsPerPacketHeader);

  xma_frame_.fill(0);

  const uint32_t padding_start =
      static_cast<uint8_t>(stream.Copy(xma_frame_.data() + 1, packet_info.current_frame_size_));

  raw_frame_.fill(0);

  if (PrepareDecoder(data->sample_rate, bool(data->is_stereo)) < 0) {
    data->error_status = 4;
    return;
  }
  PreparePacket(packet_info.current_frame_size_, padding_start);
  bool decoded = DecodePacket(av_context_, av_packet_, av_frame_);
  if (comprobar_reinicio_) {
    comprobar_reinicio_ = false;
    decoded = ComprobarReinicio(decoded, GetSampleRate(data->sample_rate), data->is_stereo ? 2u : 1u);
  }
  if (decoded) {
    ConvertFrame(reinterpret_cast<const uint8_t**>(&av_frame_->data), bool(data->is_stereo),
                 raw_frame_.data());
     
    VolcarXma(id(), 0, GetSampleRate(data->sample_rate), data->is_stereo ? 2 : 1, raw_frame_.data(),
              size_t(kBytesPerFrameChannel) << data->is_stereo);

     



    current_frame_remaining_subframes_ = 4 << data->is_stereo;
    loop_frame_output_limit_ =
        is_loop_end_frame ? static_cast<uint8_t>((data->loop_subframe_end + 1) << data->is_stereo)
                          : 0;
    const uint8_t decoded_start_skip =
        loop_start_skip_pending_ ? static_cast<uint8_t>(data->loop_subframe_skip << data->is_stereo)
                                 : 0;
    loop_start_skip_pending_ = false;
    current_frame_remaining_subframes_ -=
        std::min(decoded_start_skip, current_frame_remaining_subframes_);
  }

   
  if (is_loop_end_frame) {
    UpdateLoopStatus(data);
    return;
  }

  if (!packet_info.isLastFrameInPacket()) {
    const uint32_t next_frame_offset =
        (data->input_buffer_read_offset + bits_to_copy) % kBitsPerPacket;
    data->input_buffer_read_offset = (packet_index * kBitsPerPacket) + next_frame_offset;
    return;
  }

  AdvanceInputPacket(data, next_packet_index);
}

void XmaContext::ConvertFrame(const uint8_t** samples, bool is_two_channel,
                              uint8_t* output_buffer) {
   



  constexpr float scale = (1 << 15) - 1;
  auto out = reinterpret_cast<int16_t*>(output_buffer);

   


#if REX_ARCH_AMD64
  static_assert(kSamplesPerFrame % 8 == 0);
  const auto in_channel_0 = reinterpret_cast<const float*>(samples[0]);
  const __m128 scale_mm = _mm_set1_ps(scale);
  if (is_two_channel) {
    const auto in_channel_1 = reinterpret_cast<const float*>(samples[1]);
    const __m128i shufmask = _mm_set_epi8(14, 15, 6, 7, 12, 13, 4, 5, 10, 11, 2, 3, 8, 9, 0, 1);
    for (uint32_t i = 0; i < kSamplesPerFrame; i += 4) {
       
      __m128 in_mm0 = _mm_loadu_ps(&in_channel_0[i]);
      __m128 in_mm1 = _mm_loadu_ps(&in_channel_1[i]);
       
      in_mm0 = _mm_mul_ps(in_mm0, scale_mm);
      in_mm1 = _mm_mul_ps(in_mm1, scale_mm);
       
      __m128i out_mm0 = _mm_cvtps_epi32(in_mm0);
      __m128i out_mm1 = _mm_cvtps_epi32(in_mm1);
       
      __m128i out_mm = _mm_packs_epi32(out_mm0, out_mm1);
       
      out_mm = _mm_shuffle_epi8(out_mm, shufmask);
       
      _mm_storeu_si128(reinterpret_cast<__m128i*>(&out[i * 2]), out_mm);
    }
  } else {
    const __m128i shufmask = _mm_set_epi8(14, 15, 12, 13, 10, 11, 8, 9, 6, 7, 4, 5, 2, 3, 0, 1);
    for (uint32_t i = 0; i < kSamplesPerFrame; i += 8) {
       

      __m128 in_mm0 = _mm_loadu_ps(&in_channel_0[i]);
      __m128 in_mm1 = _mm_loadu_ps(&in_channel_0[i + 4]);
       
      in_mm0 = _mm_mul_ps(in_mm0, scale_mm);
      in_mm1 = _mm_mul_ps(in_mm1, scale_mm);
       
      __m128i out_mm0 = _mm_cvtps_epi32(in_mm0);
      __m128i out_mm1 = _mm_cvtps_epi32(in_mm1);
       
      __m128i out_mm = _mm_packs_epi32(out_mm0, out_mm1);
       
      out_mm = _mm_shuffle_epi8(out_mm, shufmask);
       
      _mm_storeu_si128(reinterpret_cast<__m128i*>(&out[i]), out_mm);
    }
  }
#elif REX_PLATFORM_SWITCH
  static_assert(kSamplesPerFrame % 8 == 0);
  const auto* left = reinterpret_cast<const float*>(samples[0]);
  const auto minimum = vdupq_n_f32(-1.0f);
  const auto maximum = vdupq_n_f32(1.0f);
  const auto gain = vdupq_n_f32(scale);
  const auto convert_four = [=](const float* input) {
    const auto lanes = vld1q_f32(input);

    const auto bounded = vminq_f32(vbslq_f32(vcgtq_f32(lanes, minimum), lanes, minimum), maximum);
    return vmovn_s32(vcvtq_s32_f32(vmulq_f32(bounded, gain)));
  };
  const auto convert_eight = [=](const float* input) {
    const auto pcm = vcombine_s16(convert_four(input), convert_four(input + 4));
    return vreinterpretq_s16_u8(vrev16q_u8(vreinterpretq_u8_s16(pcm)));
  };

  if (is_two_channel) {
    const auto* right = reinterpret_cast<const float*>(samples[1]);
    for (uint32_t i = 0; i < kSamplesPerFrame; i += 8) {
      const int16x8x2_t pcm = {{convert_eight(left + i), convert_eight(right + i)}};
      vst2q_s16(out + i * 2, pcm);
    }
  } else {
    for (uint32_t i = 0; i < kSamplesPerFrame; i += 8) {
      vst1q_s16(out + i, convert_eight(left + i));
    }
  }
#else
  uint32_t o = 0;
  for (uint32_t i = 0; i < kSamplesPerFrame; i++) {
    for (uint32_t j = 0; j <= uint32_t(is_two_channel); j++) {
       
      auto in = reinterpret_cast<const float*>(samples[j]);

       
      float scaled_sample = rex::clamp_float(in[i], -1.0f, 1.0f) * scale;

       
      auto sample = static_cast<int16_t>(scaled_sample);
      out[o++] = rex::byte_swap(sample);
    }
  }
#endif
}

}   
