 





















#include "rex/ui/switch_saltynx.h"

#if REX_PLATFORM_SWITCH

#include <switch.h>

#include <atomic>
#include <cstring>

#include <cstdio>

 




namespace rex::ui::switch_saltynx {
namespace {

constexpr uint32_t kMagicFps = 0x465053;           
constexpr uint32_t kMagicReverseNx = 0x5452584E;   
constexpr size_t kTamanoCompartido = 0x1000;       

 
struct ResolucionLlamadas {
  uint16_t ancho;
  uint16_t alto;
  uint16_t llamadas;
} __attribute__((packed));

 
struct BloqueFps {
  uint32_t magic;
  uint8_t fps;
  float fps_media;
  bool plugin_activo;
  uint8_t fps_bloqueados;
  uint8_t modo_fps;
  uint8_t zero_sync;
  uint8_t parche_aplicado;
  uint8_t api;
  uint32_t ticks[10];
  uint8_t buffers;
  uint8_t buffers_puestos;
  uint8_t buffers_activos;
  uint8_t buffers_activos_puestos;
  uint8_t display_sync;
  ResolucionLlamadas render[8];
  ResolucionLlamadas viewport[8];
  bool forzar_refresco_original;
  bool no_forzar_60_en_base;
  bool forzar_suspension;
  uint8_t refresco_actual;
  float lectura_por_segundo;
  uint8_t fps_bloqueados_base;
  uint64_t numero_fotograma;
  int8_t buffers_esperados;
} __attribute__((packed));

static_assert(sizeof(BloqueFps) == 174, "el overlay espera 174 bytes");

 
struct BloqueReverseNx {
  uint32_t magic;
  bool en_base;
  bool por_defecto;
  bool plugin_activo;
  uint8_t resoluciones;
  bool uso_ddr;
} __attribute__((packed));

static_assert(sizeof(BloqueReverseNx) == 9, "ReverseNX-RT usa 9 bytes");

 
constexpr uint8_t kApiVulkan = 3;

 
void Aviso(const char* texto) { std::fprintf(stderr, "%s\n", texto); }
void AvisoNum(const char* texto, long long numero) {
  std::fprintf(stderr, "%s 0x%llX (%lld)\n", texto, (unsigned long long)numero, numero);
}
void AvisoDos(const char* texto, long long a, long long b) {
  std::fprintf(stderr, "%s %lld / %lld\n", texto, a, b);
}

SharedMemory g_memoria{};
bool g_mapeada = false;
uint8_t* g_base = nullptr;    
size_t g_bytes = 0;
 



std::atomic<BloqueFps*> g_fps{nullptr};
uint64_t g_tick_previo = 0;    
unsigned g_tick_pos = 0;       
uint64_t g_fotogramas = 0;     
std::atomic<BloqueReverseNx*> g_reverse{nullptr};
std::atomic<bool> g_reverse_en_base{false};
std::atomic<bool> g_reverse_activo{false};
 
std::atomic<int> g_habilitado{1};
 



int g_intentos = 0;   

 






uint8_t g_ultimo_fps = 0;
float g_ultima_media = 0.0f;
uint16_t g_ultimo_ancho = 0;
uint16_t g_ultimo_alto = 0;
uint64_t g_ultimos_fotogramas = 0;

 



uint64_t g_tick_primer_intento = 0;
 
bool g_avisado_publicado = false;
bool g_avisado_conexion = false;
bool g_avisado_bloque = false;
bool g_avisado_sin_sitio = false;
bool g_avisado_reverse = false;
bool g_avisado_sin_memoria = false;

 




Result ReservarMemoria(Service* s, uint64_t tamano, uint64_t* desplazamiento) {
  return serviceDispatchInOut(s, 6, tamano, *desplazamiento, .in_send_pid = true);
}

Result PedirManejador(Service* s, Handle* salida) {
  return serviceDispatch(s, 7, .in_send_pid = true,
                         .out_handle_attrs = {SfOutHandleAttr_HipcCopy}, .out_handles = salida);
}

Result Terminar(Service* s) {
  const uint64_t cero = 0;
  return serviceDispatchIn(s, 0, cero, .in_send_pid = true);
}

 
void* BuscarMarcaEn(uint8_t* base, size_t bytes, uint32_t marca) {
  if (!base) {
    return nullptr;
  }
  for (size_t offset = 0; offset + sizeof(uint32_t) <= bytes; offset += 4) {
    uint32_t leido = 0;
    std::memcpy(&leido, base + offset, sizeof(leido));
    if (leido == marca) {
      return base + offset;
    }
  }
  return nullptr;
}

void* BuscarMarca(uint32_t marca) { return BuscarMarcaEn(g_base, g_bytes, marca); }

 




bool BloqueValido(const BloqueFps* bloque) { return bloque != nullptr && bloque->magic == kMagicFps; }

 





void SembrarBloque(BloqueFps* bloque) {
  bloque->plugin_activo = true;   
  bloque->api = kApiVulkan;
  bloque->fps = g_ultimo_fps;
  bloque->fps_media = g_ultima_media;
  bloque->numero_fotograma = g_ultimos_fotogramas;
  if (g_ultimo_ancho && g_ultimo_alto) {
     
    const uint16_t cuantas = g_ultimo_fps ? uint16_t(g_ultimo_fps) : uint16_t(1);
    const ResolucionLlamadas r = {g_ultimo_ancho, g_ultimo_alto, cuantas};
    bloque->render[0] = r;
    bloque->viewport[0] = r;
  }
   


  if (g_ultimo_fps != 0 && bloque->ticks[0] == 0) {
     

    const uint32_t por_fotograma = uint32_t(armGetSystemTickFreq() / g_ultimo_fps);
    for (unsigned i = 0; i < 10; ++i) {
      bloque->ticks[i] = por_fotograma;
    }
  }
}

 



void AvisarPublicado(const BloqueFps* bloque) {
  if (g_avisado_publicado) {
    return;
  }
  g_avisado_publicado = true;
  const uint64_t freq = armGetSystemTickFreq();
  const double segundos =
      freq ? double(armGetSystemTick() - g_tick_primer_intento) / double(freq) : 0.0;
  const unsigned desplazamiento =
      g_base ? unsigned(reinterpret_cast<const uint8_t*>(bloque) - static_cast<const uint8_t*>(g_base)) : 0u;
  std::fprintf(stderr,
               "[saltynx] PUBLICADO a los %.2f s del arranque: FPS=%u y RES=%ux%u en el desplazamiento 0x%X\n",
               segundos, unsigned(g_ultimo_fps), unsigned(g_ultimo_ancho), unsigned(g_ultimo_alto),
               desplazamiento);
}

 




bool Enganchar() {
  auto* bloque = static_cast<BloqueFps*>(BuscarMarca(kMagicFps));
  if (bloque) {
    g_fps.store(bloque, std::memory_order_release);
    SembrarBloque(bloque);
    AvisarPublicado(bloque);
  }
  if (!g_reverse.load(std::memory_order_acquire)) {
    if (auto* reverse = static_cast<BloqueReverseNx*>(BuscarMarca(kMagicReverseNx))) {
      g_reverse.store(reverse, std::memory_order_release);
    }
  }
  return bloque != nullptr;
}

 



bool BuscarMemoriaCompartidaPropia() {
  uint64_t direccion = 0;
  for (int regiones = 0; regiones < 4096; ++regiones) {
    MemoryInfo info{};
    u32 paginas = 0;
    if (R_FAILED(svcQueryMemory(&info, &paginas, direccion))) {
      return false;
    }
    if (info.size == 0) {
      return false;
    }
    if (info.type == MemType_SharedMem && (info.perm & Perm_R) != 0 && info.size >= kTamanoCompartido) {
      auto* base = reinterpret_cast<uint8_t*>(uintptr_t(info.addr));
      const size_t bytes = size_t(info.size) < 0x10000 ? size_t(info.size) : 0x10000;
      if (BuscarMarcaEn(base, bytes, kMagicFps) || BuscarMarcaEn(base, bytes, kMagicReverseNx)) {
        g_base = base;
        g_bytes = bytes;
        return true;
      }
    }
    const uint64_t siguiente = info.addr + info.size;
    if (siguiente <= direccion) {
      return false;
    }
    direccion = siguiente;
  }
  return false;
}

 








void Diagnostico(Result rc_saltysd) {
  if (rc_saltysd == 0) {
    Aviso("[saltynx] ni se ha intentado: el proceso no tiene sitio para otra sesion de puerto");
  } else {
    AvisoNum("[saltynx] no conecta con los puertos de SaltyNX. Ultimo error", rc_saltysd);
  }

   

  u64 titulo = 0;
  if (R_SUCCEEDED(svcGetInfo(&titulo, InfoType_ProgramId, CUR_PROCESS_HANDLE, 0))) {
    std::fprintf(stderr, "[saltynx] nuestro TID: %016llX (SaltyNX admite <= 01FFFFFFFFFFFFFF y sin 0x1F00)\n",
                 (unsigned long long)titulo);
  }

   
  static const char* const kDosPuertos[2] = {"InjectServ", "SaltySD"};
  for (const char* p : kDosPuertos) {
    Handle h = INVALID_HANDLE;
    const Result rc = svcConnectToNamedPort(&h, p);
    if (R_SUCCEEDED(rc)) {
      svcCloseHandle(h);
      Aviso(p[0] == 'I' ? "[saltynx] puerto InjectServ: SI conecta" : "[saltynx] puerto SaltySD: SI conecta");
    } else {
      AvisoNum(p[0] == 'I' ? "[saltynx] puerto InjectServ: error" : "[saltynx] puerto SaltySD: error", rc);
    }
  }

  Handle control = INVALID_HANDLE;
  const Result rc_sm = svcConnectToNamedPort(&control, "sm:");
  if (R_SUCCEEDED(rc_sm)) {
    svcCloseHandle(control);
    Aviso("[saltynx] control: 'sm:' SI da sesion nueva, asi que el limite es del puerto de SaltyNX");
  } else {
    AvisoNum("[saltynx] control: 'sm:' tampoco da sesion, asi que el limite es NUESTRO. Error", rc_sm);
  }

  u64 bruto = 0;
  Result rc_lim = svcGetInfo(&bruto, InfoType_ResourceLimit, INVALID_HANDLE, 0);
  if (R_FAILED(rc_lim)) {
    rc_lim = svcGetInfo(&bruto, InfoType_ResourceLimit, CUR_PROCESS_HANDLE, 0);
  }
  if (R_FAILED(rc_lim)) {
    AvisoNum("[saltynx] no se pueden leer los limites del proceso. Error", rc_lim);
    return;
  }
  const Handle limite = static_cast<Handle>(bruto);
  struct Recurso {
    const char* nombre;
    LimitableResource cual;
  };
  const Recurso kRecursos[] = {
      {"[saltynx] sesiones usadas / tope:", LimitableResource_Sessions},
      {"[saltynx] eventos usados / tope:", LimitableResource_Events},
      {"[saltynx] hilos usados / tope:", LimitableResource_Threads},
      {"[saltynx] memorias transferibles usadas / tope:", LimitableResource_TransferMemories},
  };
  for (const Recurso& r : kRecursos) {
    s64 ahora = 0;
    s64 tope = 0;
    if (R_SUCCEEDED(svcGetResourceLimitCurrentValue(&ahora, limite, r.cual)) &&
        R_SUCCEEDED(svcGetResourceLimitLimitValue(&tope, limite, r.cual))) {
      AvisoDos(r.nombre, (long long)ahora, (long long)tope);
    }
  }
  svcCloseHandle(limite);
}

 















Handle AbrirLimiteDeRecursos() {
  u64 bruto = 0;
  if (R_SUCCEEDED(svcGetInfo(&bruto, InfoType_ResourceLimit, INVALID_HANDLE, 0))) {
    return static_cast<Handle>(bruto);
  }
  if (R_SUCCEEDED(svcGetInfo(&bruto, InfoType_ResourceLimit, CUR_PROCESS_HANDLE, 0))) {
    return static_cast<Handle>(bruto);
  }
  return INVALID_HANDLE;
}

bool HaySitioParaUnaSesion(Handle limite) {
  s64 ahora = 0;
  s64 tope = 0;
  if (R_FAILED(svcGetResourceLimitCurrentValue(&ahora, limite, LimitableResource_Sessions)) ||
      R_FAILED(svcGetResourceLimitLimitValue(&tope, limite, LimitableResource_Sessions))) {
    return true;   
  }
  return ahora < tope;
}

 





bool HacerSitio(bool* sm_cerrado, bool permitir_soltar_sm) {
  *sm_cerrado = false;
  const Handle limite = AbrirLimiteDeRecursos();
  if (limite == INVALID_HANDLE) {
    return true;
  }
  bool sitio = HaySitioParaUnaSesion(limite);

  if (!sitio) {
    if (envIsSyscallHinted(0x7E)) {   
      s64 tope = 0;
      svcGetResourceLimitLimitValue(&tope, limite, LimitableResource_Sessions);
      const Result rc = svcSetResourceLimitLimitValue(limite, LimitableResource_Sessions,
                                                      static_cast<u64>(tope + 4));
      if (R_SUCCEEDED(rc)) {
        sitio = HaySitioParaUnaSesion(limite);
        AvisoDos("[saltynx] subido el tope de sesiones del proceso:", (long long)tope, (long long)(tope + 4));
      } else {
        AvisoNum("[saltynx] no deja subir el tope de sesiones. Error", rc);
      }
    } else {
      Aviso("[saltynx] el cargador no permite svcSetResourceLimitLimitValue (SVC 0x7E)");
    }
  }

  if (!sitio && permitir_soltar_sm) {
    smExit();   
    if (HaySitioParaUnaSesion(limite)) {
      *sm_cerrado = true;
      sitio = true;
      Aviso("[saltynx] soltado 'sm:' un momento para tener sitio");
    } else {
      smInitialize();   
      Aviso("[saltynx] ni soltando 'sm:' hay sitio para una sesion");
    }
  }

  svcCloseHandle(limite);
  return sitio;
}

 
struct DevolverSm {
  bool activo = false;
  ~DevolverSm() {
    if (activo) {
      smInitialize();
    }
  }
};

}   

void Iniciar() {
  if (!g_habilitado.load(std::memory_order_relaxed)) {
    return;
  }
  if (g_tick_primer_intento == 0) {
    g_tick_primer_intento = armGetSystemTick();
  }

   






  BloqueFps* ya = g_fps.load(std::memory_order_acquire);
  if (!BloqueValido(ya)) {
    g_fps.store(nullptr, std::memory_order_release);
  } else if (g_reverse.load(std::memory_order_acquire) != nullptr) {
    return;   
  }

   

  if (g_mapeada && Enganchar()) {
    return;
  }

   


  DevolverSm devolver;
   





  const bool soltar_sm = g_intentos >= 3 && (g_intentos < 15 || (g_intentos % 60) == 0);
  const bool con_sitio = HacerSitio(&devolver.activo, soltar_sm);
   


  const int vueltas = devolver.activo ? 1 : (g_intentos == 0 ? 20 : 2);
  bool listo = false;

   







  static const char* const kPuertos[2] = {"SaltySD", "InjectServ"};

  uint64_t desplazamiento = 0;
  bool reservada = false;
  uint64_t desplazamiento_nx = 0;
  bool reservada_nx = false;
  Result rc_puerto = 0;
  Result rc_manejador = 0;
  const char* nombre = nullptr;

  for (int i = 0; i < vueltas && !listo && con_sitio; ++i) {
    for (const char* candidato : kPuertos) {
      Handle puerto = INVALID_HANDLE;
      rc_puerto = svcConnectToNamedPort(&puerto, candidato);
      if (R_FAILED(rc_puerto)) {
        continue;
      }
      Service servicio{};
      servicio.session = puerto;

       





      bool tenemos_pagina = g_mapeada;
      if (!tenemos_pagina) {
        Handle memoria = INVALID_HANDLE;
        rc_manejador = PedirManejador(&servicio, &memoria);
        if (R_SUCCEEDED(rc_manejador)) {
          shmemLoadRemote(&g_memoria, memoria, kTamanoCompartido, Perm_Rw);
          if (R_SUCCEEDED(shmemMap(&g_memoria))) {
            g_base = static_cast<uint8_t*>(shmemGetAddr(&g_memoria));
            g_bytes = kTamanoCompartido;
            g_mapeada = true;
            tenemos_pagina = true;
          }
        }
      }
      if (tenemos_pagina) {
        listo = true;
        nombre = candidato;
        if (!BuscarMarca(kMagicFps)) {
          reservada = R_SUCCEEDED(ReservarMemoria(&servicio, sizeof(BloqueFps), &desplazamiento));
        }
        if (!BuscarMarca(kMagicReverseNx)) {
          reservada_nx = R_SUCCEEDED(ReservarMemoria(&servicio, sizeof(BloqueReverseNx), &desplazamiento_nx));
        }
      }

      Terminar(&servicio);   



      svcCloseHandle(puerto);
      if (listo) {
        break;
      }
    }
    if (!listo) {
      svcSleepThread(10 * 1000 * 1000);   
    }
  }

  if (devolver.activo) {   
    smInitialize();
    devolver.activo = false;
  }

  if (nombre && !g_avisado_conexion) {
    g_avisado_conexion = true;   
    Aviso(nombre[0] == 'S' ? "[saltynx] conectado por SaltySD" : "[saltynx] conectado por InjectServ");
  }
  if (!g_mapeada) {
    if (R_FAILED(rc_manejador) && !g_avisado_sin_memoria) {
       

      g_avisado_sin_memoria = true;
      AvisoNum("[saltynx] algun puerto conecta pero no da la memoria compartida; error", rc_manejador);
    }
     
    if (!BuscarMemoriaCompartidaPropia()) {
       

      ++g_intentos;
       

      if (g_intentos == 5 || g_intentos == 30) {
        Diagnostico(rc_puerto);
      } else if (g_intentos % 600 == 0) {
        AvisoNum("[saltynx] se sigue reintentando sin exito. Error", rc_puerto);
      }
      return;
    }
    g_mapeada = true;
    Aviso("[saltynx] sin sesion en los puertos, pero su memoria compartida ya estaba mapeada aqui");
  }

   

  auto* existente = static_cast<BloqueFps*>(BuscarMarca(kMagicFps));
  if (existente) {
    g_fps.store(existente, std::memory_order_release);
    if (!g_avisado_bloque) {
      g_avisado_bloque = true;
      Aviso("[saltynx] bloque de FPS ya presente: se escribe encima");
    }
  } else if (reservada) {
    auto* bloque = reinterpret_cast<BloqueFps*>(g_base + desplazamiento);
    std::memset(bloque, 0, sizeof(*bloque));
    bloque->magic = kMagicFps;
    g_fps.store(bloque, std::memory_order_release);
    AvisoNum("[saltynx] bloque de FPS creado en el desplazamiento", (long long)desplazamiento);
  } else if (!g_avisado_sin_sitio) {
    g_avisado_sin_sitio = true;
    Aviso("[saltynx] sin sitio para el bloque de FPS; se sigue intentando una vez por segundo");
  }
  if (BloqueFps* bloque = g_fps.load(std::memory_order_acquire)) {
     
    SembrarBloque(bloque);
    AvisarPublicado(bloque);
    g_intentos = 0;
  } else {
     

    ++g_intentos;
  }

   







  auto* reverse = static_cast<BloqueReverseNx*>(BuscarMarca(kMagicReverseNx));
  if (!reverse && reservada_nx) {
    reverse = reinterpret_cast<BloqueReverseNx*>(g_base + desplazamiento_nx);
    std::memset(reverse, 0, sizeof(*reverse));
    reverse->magic = kMagicReverseNx;
    reverse->por_defecto = true;   
    AvisoNum("[saltynx] bloque de Reverse-NX creado en el desplazamiento", (long long)desplazamiento_nx);
  } else if (!g_avisado_reverse) {
    g_avisado_reverse = true;   
    Aviso(reverse ? "[saltynx] bloque de Reverse-NX ya presente" : "[saltynx] sin sitio para el bloque de Reverse-NX");
  }
   
  if (reverse) {
    g_reverse.store(reverse, std::memory_order_release);
  }
}

void Actualizar(double fps_segundo, double fps_media, uint32_t ancho, uint32_t alto, uint64_t fotogramas) {
   

  const double tope = fps_segundo < 0.0 ? 0.0 : (fps_segundo > 255.0 ? 255.0 : fps_segundo);
  g_ultimo_fps = uint8_t(tope + 0.5);
  g_ultima_media = float(fps_media);
  if (ancho && alto) {
    g_ultimo_ancho = uint16_t(ancho);
    g_ultimo_alto = uint16_t(alto);
  }
  g_ultimos_fotogramas = fotogramas;

   






  BloqueFps* bloque = g_fps.load(std::memory_order_acquire);
   


  if (!g_habilitado.load(std::memory_order_relaxed)) {
    if (bloque) {
      bloque->plugin_activo = false;
      g_fps.store(nullptr, std::memory_order_release);
    }
    return;
  }
  if (!BloqueValido(bloque)) {
    Iniciar();
    bloque = g_fps.load(std::memory_order_acquire);
  }
  if (bloque) {
     

    SembrarBloque(bloque);
  }
  if (BloqueReverseNx* reverse = g_reverse.load(std::memory_order_acquire)) {
    g_reverse_activo.store(!reverse->por_defecto, std::memory_order_relaxed);
    g_reverse_en_base.store(reverse->en_base, std::memory_order_relaxed);
  }
}

 













void Latir(uint32_t ancho, uint32_t alto) {
  BloqueFps* bloque = g_fps.load(std::memory_order_acquire);
   

  if (!BloqueValido(bloque)) {
    if (bloque) {
      g_fps.store(nullptr, std::memory_order_release);
    }
    return;
  }
  bloque->plugin_activo = true;
  bloque->api = kApiVulkan;

   


  static const BloqueFps* ultimo_visto = nullptr;   
  if (ultimo_visto != bloque) {
    ultimo_visto = bloque;
    g_tick_previo = 0;
  }

  const uint64_t ahora = armGetSystemTick();
  if (g_tick_previo != 0) {
    const uint64_t salto = ahora - g_tick_previo;
    bloque->ticks[g_tick_pos] = uint32_t(salto > 0xFFFFFFFFull ? 0xFFFFFFFFull : salto);
    g_tick_pos = (g_tick_pos + 1) % 10;
    ++g_fotogramas;
    bloque->numero_fotograma = g_fotogramas;
  }
  g_tick_previo = ahora;

  if (ancho && alto) {
     

    const uint16_t cuantas = bloque->fps ? bloque->fps : uint16_t(1);
    const ResolucionLlamadas r = {uint16_t(ancho), uint16_t(alto), cuantas};
    bloque->render[0] = r;
    bloque->viewport[0] = r;
  }
}

void Habilitar(bool habilitado) { g_habilitado.store(habilitado ? 1 : 0, std::memory_order_relaxed); }

bool ModoBase(bool real) {
  BloqueReverseNx* reverse = g_reverse.load(std::memory_order_acquire);
  if (!reverse) {
    return real;
  }
   

  reverse->plugin_activo = true;
  if (reverse->por_defecto) {
    reverse->en_base = real;   
    return real;
  }
  return reverse->en_base;
}

EstadoReverseNx EstadoReverse() {
  const BloqueReverseNx* reverse = g_reverse.load(std::memory_order_acquire);
  if (!reverse) {
    return {false, false, false, false};
  }
  return {true, reverse->en_base, reverse->por_defecto, reverse->plugin_activo};
}

}   

 
extern "C" void RexSwitchSaltyNxHabilitar(int habilitado) {
  rex::ui::switch_saltynx::Habilitar(habilitado != 0);
}

#endif   
