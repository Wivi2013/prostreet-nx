 









































#include "rex/ui/switch_sysclk.h"

#if REX_PLATFORM_SWITCH

#include <switch.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>

 

namespace rex::ui::switch_sysclk {
namespace {

constexpr unsigned kModulos = 3;    
constexpr unsigned kPerfiles = 5;   
constexpr unsigned kPerfilSobremesa = 4;
constexpr unsigned kPerfilPortatil = 0;
constexpr unsigned kPerfilCargando = 1;
constexpr unsigned kPerfilUsb = 2;
constexpr unsigned kPerfilOficial = 3;

 





constexpr uint32_t kPortatilDeSerieHz[kModulos] = {0u, 307200000u, 1331200000u};
constexpr uint64_t kPerfilGlobal = 0xA111111111111111ull;   

constexpr uint32_t kOrdenPerfiles = 5;    
constexpr uint32_t kOrdenOverride = 8;    
constexpr const char* kNombres[] = {"sys:clk", "hoc:clk", "hocclk", "sysclk", "clk:sys", "sys:oc"};

 
struct ListaPerfiles {
  uint32_t mhz[kPerfiles][kModulos];
};

 
struct ArgsOverride {
  uint32_t modulo;
  uint32_t hz;
};

void Aviso(const char* texto) { std::fprintf(stderr, "%s\n", texto); }
void AvisoNum(const char* texto, long long numero) {
  std::fprintf(stderr, "%s 0x%llX (%lld)\n", texto, (unsigned long long)numero, numero);
}

Service g_servicio{};
bool g_abierto = false;
int g_intentos = 0;
bool g_aplicado = false;              
bool g_aplicado_sobremesa = false;    
bool g_puesto[kModulos] = {false, false, false};   
std::atomic<int> g_habilitado{0};   
Mutex g_cerrojo;
bool g_cpu_inicial = false;
uint32_t g_cpu_anterior_hz = 0;
bool g_finalizando = false;
struct Cerrojo {
  Cerrojo() { mutexLock(&g_cerrojo); }
  ~Cerrojo() { mutexUnlock(&g_cerrojo); }
};

Result PedirPerfiles(uint64_t tid, ListaPerfiles* salida) {
  return serviceDispatchIn(&g_servicio, kOrdenPerfiles, tid,
                           .buffer_attrs = {SfBufferAttr_HipcMapAlias | SfBufferAttr_Out},
                           .buffers = {{salida, sizeof(*salida)}});
}

 



Result PedirVersionApi(uint32_t* salida) {
  return serviceDispatchOut(&g_servicio, 0, *salida);
}

 



Result PedirVersionTexto(char* salida, size_t bytes) {
  return serviceDispatch(&g_servicio, 1,
                         .buffer_attrs = {SfBufferAttr_HipcMapAlias | SfBufferAttr_Out},
                         .buffers = {{salida, bytes}});
}

 








 



template <unsigned N>
Result PedirContextoDe(unsigned char* salida) {
  struct Bloque {
    unsigned char b[N];
  };
  Bloque tmp{};
  const Result rc = serviceDispatchOut(&g_servicio, 2, tmp);
  if (R_SUCCEEDED(rc)) {
    std::memcpy(salida, tmp.b, N);
  }
  return rc;
}

void Volcar(const unsigned char* buf, unsigned tam) {
  char linea[340];
  int n = std::snprintf(linea, sizeof(linea), "[relojes] contexto (%u bytes):", tam);
  for (unsigned i = 0; i < tam && n > 0 && unsigned(n) + 4 < sizeof(linea); ++i) {
    n += std::snprintf(linea + n, sizeof(linea) - unsigned(n), " %02X", buf[i]);
  }
  Aviso(linea);
}

void VolcarContexto() {
  unsigned char buf[80];
  std::memset(buf, 0, sizeof(buf));
  if (R_SUCCEEDED(PedirContextoDe<28>(buf))) { Volcar(buf, 28); return; }
  if (R_SUCCEEDED(PedirContextoDe<32>(buf))) { Volcar(buf, 32); return; }
  if (R_SUCCEEDED(PedirContextoDe<36>(buf))) { Volcar(buf, 36); return; }
  if (R_SUCCEEDED(PedirContextoDe<40>(buf))) { Volcar(buf, 40); return; }
  if (R_SUCCEEDED(PedirContextoDe<44>(buf))) { Volcar(buf, 44); return; }
  if (R_SUCCEEDED(PedirContextoDe<48>(buf))) { Volcar(buf, 48); return; }
  if (R_SUCCEEDED(PedirContextoDe<52>(buf))) { Volcar(buf, 52); return; }
  if (R_SUCCEEDED(PedirContextoDe<56>(buf))) { Volcar(buf, 56); return; }
  if (R_SUCCEEDED(PedirContextoDe<64>(buf))) { Volcar(buf, 64); return; }
  if (R_SUCCEEDED(PedirContextoDe<72>(buf))) { Volcar(buf, 72); return; }
  Aviso("[relojes] GetCurrentContext no cuela con ninguno de los tamanos probados");
}

Result PonerOverride(uint32_t modulo, uint32_t hz) {
  const ArgsOverride args{modulo, hz};
  return serviceDispatchIn(&g_servicio, kOrdenOverride, args);
}

Result AccederCpuClkrst(uint32_t hz, uint32_t* anterior = nullptr) {
  Result rc = clkrstInitialize();
  if (R_FAILED(rc)) {
    return rc;
  }
  ClkrstSession ses{};
  rc = clkrstOpenSession(&ses, PcvModuleId_CpuBus, 3);
  if (R_SUCCEEDED(rc)) {
    if (anterior) {
      rc = clkrstGetClockRate(&ses, anterior);
      if (R_SUCCEEDED(rc) && *anterior == 0) {
        rc = MAKERESULT(Module_Libnx, LibnxError_BadInput);
      }
    }
    if (R_SUCCEEDED(rc) && hz != 0) {
      rc = clkrstSetClockRate(&ses, hz);
    }
    clkrstCloseSession(&ses);
  }
  clkrstExit();
  return rc;
}

 




bool HayServicio(const char* nombre) {
  const SmServiceName codificado = smEncodeName(nombre);
  bool hay = false;
  if (hosversionAtLeast(12, 0, 0)) {
    TipcService* sm = smGetServiceSessionTipc();
    if (!sm || R_FAILED(tipcDispatchInOut(sm, 65100, codificado, hay))) {
      return false;
    }
  } else {
    Service* sm = smGetServiceSession();
    if (!sm || R_FAILED(serviceDispatchInOut(sm, 65100, codificado, hay))) {
      return false;
    }
  }
  return hay;
}

bool Abrir() {
  if (g_abierto) {
    return true;
  }
  if (g_intentos >= 5) {
    return false;   
  }
  ++g_intentos;
   










  const char* elegido = nullptr;
  char hallados[160];
  hallados[0] = '\0';
  for (const char* nombre : kNombres) {
    if (!HayServicio(nombre)) {
      continue;
    }
    if (hallados[0]) {
      std::strncat(hallados, ", ", sizeof(hallados) - std::strlen(hallados) - 1);
    }
    std::strncat(hallados, nombre, sizeof(hallados) - std::strlen(hallados) - 1);
    if (!elegido) {
      elegido = nombre;
    }
  }
  if (!elegido) {
    if (g_intentos == 1) {
      Aviso("[relojes] no encuentro ningun sysmodule de relojes conocido (probados: sys:clk, hoc:clk, "
            "hocclk, sysclk, clk:sys, sys:oc): no hay a quien pedirselo");
    }
    g_intentos = 5;   
    return false;
  }
  const Result rc = smGetService(&g_servicio, elegido);
  if (R_FAILED(rc)) {
    if (g_intentos == 1) {
      std::fprintf(stderr, "[relojes] hay '%s' pero no se pudo abrir. Error 0x%X\n", elegido,
                   (unsigned)rc);
    }
    return false;
  }
   
  uint32_t version = 0;
  if (R_FAILED(PedirVersionApi(&version))) {
    std::fprintf(stderr,
                 "[relojes] '%s' abierto pero no contesta a GetApiVersion: no es la interfaz de "
                 "sys-clk, no se toca nada (servicios hallados: %s)\n",
                 elegido, hallados);
    serviceClose(&g_servicio);
    g_intentos = 5;
    return false;
  }
  char version_texto[64];
  std::memset(version_texto, 0, sizeof(version_texto));
  if (R_SUCCEEDED(PedirVersionTexto(version_texto, sizeof(version_texto)))) {
    version_texto[sizeof(version_texto) - 1] = 0;
    char linea[160];
    std::snprintf(linea, sizeof(linea), "[relojes] version del sysmodule: %s", version_texto);
    Aviso(linea);
  } else {
    Aviso("[relojes] el sysmodule no contesta a GetVersionString (orden 1)");
  }
  VolcarContexto();
  std::fprintf(stderr, "[relojes] sysmodule '%s', API %u (servicios hallados: %s)\n", elegido,
               (unsigned)version, hallados);
  g_abierto = true;
  return true;
}

uint32_t MhzDelPerfil(const ListaPerfiles& lista, unsigned perfil, unsigned modulo) {
  const uint32_t especifico = lista.mhz[perfil][modulo];
  if (especifico || (perfil != kPerfilUsb && perfil != kPerfilOficial)) {
    return especifico;
  }
  const uint32_t cargando = lista.mhz[kPerfilCargando][modulo];
  return cargando ? cargando : lista.mhz[kPerfilPortatil][modulo];
}

unsigned PerfilPortatilActual() {
  PsmChargerType cargador = PsmChargerType_Unconnected;
  if (R_SUCCEEDED(psmInitialize())) {
    psmGetChargerType(&cargador);
    psmExit();
  }
  if (cargador == PsmChargerType_EnoughPower) {
    return kPerfilOficial;
  }
  if (cargador == PsmChargerType_LowPower) {
    return kPerfilUsb;
  }
  return kPerfilPortatil;
}


void LeerPerfil(unsigned perfil, uint32_t salida[kModulos]) {
  std::memset(salida, 0, sizeof(uint32_t) * kModulos);

  uint64_t tid = 0;
  svcGetInfo(&tid, InfoType_ProgramId, CUR_PROCESS_HANDLE, 0);

  ListaPerfiles lista{};
  if (tid && R_SUCCEEDED(PedirPerfiles(tid, &lista))) {
    for (unsigned m = 0; m < kModulos; ++m) {
      salida[m] = MhzDelPerfil(lista, perfil, m);
    }
  }
  bool falta = false;
  for (unsigned m = 0; m < kModulos; ++m) {
    if (!salida[m]) {
      falta = true;
    }
  }
  if (!falta) {
    return;
  }
  ListaPerfiles global{};
  if (R_SUCCEEDED(PedirPerfiles(kPerfilGlobal, &global))) {
    for (unsigned m = 0; m < kModulos; ++m) {
      if (!salida[m]) {
        salida[m] = MhzDelPerfil(global, perfil, m);
      }
    }
  }
}

void Aplicar(bool a_sobremesa) {
   

  g_aplicado = true;
  uint32_t mhz[kModulos] = {0, 0, 0};
  LeerPerfil(a_sobremesa ? kPerfilSobremesa : kPerfilPortatil, mhz);
  uint32_t hz[kModulos] = {0, 0, 0};
  for (unsigned m = 0; m < kModulos; ++m) {
    hz[m] = mhz[m] * 1000000u;
  }
  if (!a_sobremesa) {
     

    for (unsigned m = 0; m < kModulos; ++m) {
      if (!hz[m]) {
        hz[m] = kPortatilDeSerieHz[m];
      }
    }
  }
  if (g_cpu_inicial || g_cpu_anterior_hz != 0) {
    hz[0] = 0;   
  }
  if (!hz[0] && !hz[1] && !hz[2]) {
    Aviso("[relojes] no tienes nada puesto en esa columna: no se toca nada");
    return;
  }
  for (unsigned m = 0; m < kModulos; ++m) {
    if (hz[m] && R_SUCCEEDED(PonerOverride(m, hz[m]))) {
      g_puesto[m] = true;
    }
  }
  std::fprintf(stderr,
               "[relojes] %s por Reverse-NX: CPU %u kHz, GPU %u kHz, memoria %u kHz (0 = como estaba)\n",
               a_sobremesa ? "sobremesa" : "portatil", hz[0] / 1000u, hz[1] / 1000u, hz[2] / 1000u);
}

void Soltar() {
  g_aplicado = false;
  bool alguno = false;
  for (unsigned m = 0; m < kModulos; ++m) {
     
    if (g_puesto[m]) {
      PonerOverride(m, 0);
      g_puesto[m] = false;
      alguno = true;
    }
  }
  if (alguno) {
    Aviso("[relojes] soltados: los vuelve a poner el sysmodule");
  }
}

 
void SoltarAlSalir(bool fatal) {
  g_finalizando = true;
  const bool bloqueo_cpu = g_cpu_inicial || g_cpu_anterior_hz != 0;
  if (bloqueo_cpu) {
    Result rc = 0;
    if (g_cpu_inicial) {
      rc = PonerOverride(0, 0);
    } else {
      ApmPerformanceMode modo = ApmPerformanceMode_Invalid;
      if (R_SUCCEEDED(apmGetPerformanceMode(&modo)) && modo == ApmPerformanceMode_Normal) {
        rc = AccederCpuClkrst(g_cpu_anterior_hz);
      }
    }
    if (!fatal) {
      std::fprintf(stderr, "[relojes] CPU al salir: %s (0x%X)\n",
                   R_SUCCEEDED(rc) ? "soltada" : "error", unsigned(rc));
    }
    g_cpu_inicial = false;
    g_cpu_anterior_hz = 0;
  }
  if (!fatal && g_abierto) {
    Soltar();
  }
  if (bloqueo_cpu) {
    appletUnlockExit();
  }
}

}   

void SeguirModo(bool sobremesa_efectivo, bool sobremesa_real) {
  Cerrojo cerrojo;
  if (g_finalizando) {
    return;
  }
   



  const bool queremos =
      g_habilitado.load(std::memory_order_relaxed) != 0 && sobremesa_efectivo != sobremesa_real;
  if (queremos == g_aplicado && (!queremos || sobremesa_efectivo == g_aplicado_sobremesa)) {
    return;
  }
  if (!Abrir()) {
    return;
  }
  if (queremos) {
    if (g_aplicado && sobremesa_efectivo != g_aplicado_sobremesa) {
      Soltar();   
    }
    g_aplicado_sobremesa = sobremesa_efectivo;
    Aplicar(sobremesa_efectivo);
  } else {
    Soltar();
  }
}

void Habilitar(bool habilitado) {
  g_habilitado.store(habilitado ? 1 : 0, std::memory_order_relaxed);
  Cerrojo cerrojo;
  if (!habilitado && g_aplicado) {
    Soltar();
  }
}

uint32_t LeerCpuActual() {
  uint32_t actual = 0;
  return R_SUCCEEDED(AccederCpuClkrst(0, &actual)) ? actual : 0;
}

void PedirCpuInicial(uint32_t hz, uint32_t antes_de_apm) {
  Cerrojo cerrojo;
  if (!hz || g_finalizando || g_cpu_inicial || g_cpu_anterior_hz != 0) {
    return;
  }
  ApmPerformanceMode modo = ApmPerformanceMode_Invalid;
  if (R_FAILED(apmGetPerformanceMode(&modo)) || modo != ApmPerformanceMode_Normal) {
    return;
  }
  const uint32_t actual = std::max(antes_de_apm, LeerCpuActual());
  if (!actual || actual >= hz) {
    std::fprintf(stderr, "[relojes] CPU inicial: lectura %u kHz, objetivo %u kHz; se omite la solicitud\n",
                 actual / 1000u, hz / 1000u);
    return;
  }
  const bool sysmodulo = Abrir();
  if (sysmodulo) {
    uint32_t perfil[kModulos]{};
    LeerPerfil(PerfilPortatilActual(), perfil);
    if (uint64_t(perfil[0]) * 1000000u >= hz) {
      std::fprintf(stderr, "[relojes] CPU inicial: perfil %u MHz, objetivo %u kHz; se respeta el perfil\n",
                   perfil[0], hz / 1000u);
      return;
    }
  }
   
  const Result rc_salida = appletLockExit();
  if (R_FAILED(rc_salida)) {
    std::fprintf(stderr, "[relojes] appletLockExit fallo (0x%X); se omite el override de CPU\n", unsigned(rc_salida));
    return;
  }
  uint32_t anterior = 0;
  const Result rc = sysmodulo ? PonerOverride(0, hz) : AccederCpuClkrst(hz, &anterior);
  if (R_FAILED(rc)) {
    std::fprintf(stderr, "[relojes] solicitud inicial de CPU rechazada (0x%X)\n", unsigned(rc));
    appletUnlockExit();
    return;
  }
  if (sysmodulo) {
    g_cpu_inicial = true;
    g_puesto[0] = false;
  } else {
    g_cpu_anterior_hz = anterior;
  }
  std::fprintf(stderr, "[relojes] CPU inicial: %u MHz solicitados una vez con %s\n",
               hz / 1000000u, sysmodulo ? "el sysmodule" : "clkrst");
}

}   

extern "C" void RexSwitchRelojesAlSalir(void) {
  using namespace rex::ui::switch_sysclk;
  Cerrojo cerrojo;
  SoltarAlSalir(false);
}

extern "C" void RexSwitchRelojesAlFallar(void) {
  using namespace rex::ui::switch_sysclk;
   
  if (mutexTryLock(&g_cerrojo)) {
    SoltarAlSalir(true);
    mutexUnlock(&g_cerrojo);
  }
}

extern "C" void RexSwitchRelojesReverseHabilitar(int habilitado) {
  rex::ui::switch_sysclk::Habilitar(habilitado != 0);
}

#endif   
