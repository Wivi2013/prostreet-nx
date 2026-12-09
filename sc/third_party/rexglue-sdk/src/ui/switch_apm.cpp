 




















































#include "rex/ui/switch_apm.h"
#include "rex/ui/switch_sysclk.h"

#if REX_PLATFORM_SWITCH

#include <switch.h>

#include <atomic>
#include <cstdio>

namespace {

std::atomic<int> g_pedido{0};
std::atomic<bool> g_hecho{false};
 




std::atomic<bool> g_permitir_ram_1600{false};

 




std::atomic<u32> g_emc_original{0};
std::atomic<int> g_tics_emc{0};
std::atomic<int> g_correcciones_emc{0};
std::atomic<bool> g_aviso_emc{false};
std::atomic<bool> g_rendido_emc{false};

 





constexpr int kTicsSeguidos = 20;
constexpr int kTicsEspaciados = 30;
 





constexpr int kMaxCorreccionesEmc = 3;

 








constexpr u64 kSondeoPasoNs = 150000000ULL;
constexpr int kSondeoPasos = 10;   
constexpr u32 kMargenHz = 20000000u;   

 



bool LeerRelojes(u32& gpu_hz, u32& emc_hz) {
  gpu_hz = 0;
  emc_hz = 0;
  if (R_FAILED(clkrstInitialize())) {
    return false;
  }
  bool ok = true;
  ClkrstSession ses_gpu{};
  ClkrstSession ses_emc{};
  if (R_SUCCEEDED(clkrstOpenSession(&ses_gpu, PcvModuleId_GPU, 3))) {
    if (R_FAILED(clkrstGetClockRate(&ses_gpu, &gpu_hz))) ok = false;
    clkrstCloseSession(&ses_gpu);
  } else {
    ok = false;
  }
  if (R_SUCCEEDED(clkrstOpenSession(&ses_emc, PcvModuleId_EMC, 3))) {
    if (R_FAILED(clkrstGetClockRate(&ses_emc, &emc_hz))) ok = false;
    clkrstCloseSession(&ses_emc);
  } else {
    ok = false;
  }
  clkrstExit();
  return ok;
}

 





bool MemoriaQuietaDurante(u32 emc0, u32& gpu, u32& emc) {
  for (int i = 0; i < kSondeoPasos; ++i) {
    svcSleepThread(kSondeoPasoNs);
    if (!LeerRelojes(gpu, emc)) {
      return false;
    }
    if ((emc > emc0 ? emc - emc0 : emc0 - emc) > kMargenHz) {
      return false;
    }
  }
  return true;
}

 



bool FijarMemoria(u32 hz) {
  bool ok = false;
  if (R_SUCCEEDED(clkrstInitialize())) {
    ClkrstSession ses{};
    if (R_SUCCEEDED(clkrstOpenSession(&ses, PcvModuleId_EMC, 3))) {
      ok = R_SUCCEEDED(clkrstSetClockRate(&ses, hz));
      clkrstCloseSession(&ses);
    }
    clkrstExit();
  }
  return ok;
}

std::atomic<u32> g_cpu_pedido_hz{0};
std::atomic<bool> g_en_curso{false};
std::atomic<bool> g_aviso_sobremesa{false};
std::atomic<int> g_tics_apm{0};

struct Candidata {
  int mhz;
  uint32_t config;
  int emc;   
};
 













constexpr Candidata kCandidatas[] = {
    {460, 0x92220008u, 1331},   
    {460, 0x92220007u, 1600},   
    {384, 0x00020004u, 1331},   
    {384, 0x00010000u, 1600},   
};


}   

extern "C" void RexSwitchApmPedirGpuMhz(int mhz) {
  g_pedido.store(mhz, std::memory_order_relaxed);
}

extern "C" void RexSwitchApmPermitirRam1600(int permitir) {
  g_permitir_ram_1600.store(permitir != 0, std::memory_order_relaxed);
}

extern "C" void RexSwitchApmPedirCpuMhz(int mhz) {
  g_cpu_pedido_hz.store(mhz > 0 ? u32(mhz) * 1000000u : 0u, std::memory_order_relaxed);
}

namespace {

void AplicarGpu(ApmPerformanceMode modo, int mhz) {
  uint32_t config_original = 0;
  const bool hay_original = R_SUCCEEDED(apmGetPerformanceConfiguration(modo, &config_original));

  u32 gpu0 = 0, emc0 = 0;
  if (!LeerRelojes(gpu0, emc0)) {
    std::fprintf(stderr,
                 "[apm] no se pueden leer los relojes reales (clkrst): NO se cambia nada, porque sin "
                 "comprobar no se puede garantizar que la memoria se quede donde esta\n");
    return;
  }
  std::fprintf(stderr, "[apm] de partida: config 0x%08X, GPU %.1f MHz, memoria %.1f MHz\n",
               hay_original ? config_original : 0u, double(gpu0) / 1e6, double(emc0) / 1e6);

  const u32 objetivo_gpu_hz = u32(mhz) * 1000000u;

   




  for (const Candidata& c : kCandidatas) {
    if (c.mhz != mhz) {
      continue;
    }
    if (R_FAILED(apmSetPerformanceConfiguration(modo, c.config))) {
      continue;   
    }
    u32 gpu1 = 0, emc1 = 0;
    const bool quieta_de_verdad = MemoriaQuietaDurante(emc0, gpu1, emc1);
    const bool memoria_quieta =
        quieta_de_verdad || g_permitir_ram_1600.load(std::memory_order_relaxed);
    const bool gpu_subio = gpu1 + kMargenHz >= objetivo_gpu_hz;
    if (gpu_subio && memoria_quieta) {
      if (!quieta_de_verdad) {
        std::fprintf(stderr,
                     "[apm] 0x%08X sube la memoria a %.1f MHz, pero nfsmw_switch_ram_1600 esta en "
                     "true: se acepta y NO se vigila la memoria\n",
                     c.config, double(emc1) / 1e6);
        std::fprintf(stderr, "[apm] PUESTA 0x%08X: GPU %.1f MHz (era %.1f), memoria %.1f MHz\n",
                     c.config, double(gpu1) / 1e6, double(gpu0) / 1e6, double(emc1) / 1e6);
        return;   
      }
       



      g_emc_original.store(emc0, std::memory_order_relaxed);
      std::fprintf(stderr,
                   "[apm] PUESTA la configuracion 0x%08X (tabla: GPU %d, EMC %d): GPU %.1f MHz (era "
                   "%.1f) y la memoria se queda en %.1f MHz, comprobada durante %.1f s seguidos; "
                   "queda vigilada\n",
                   c.config, c.mhz, c.emc, double(gpu1) / 1e6, double(gpu0) / 1e6,
                   double(emc1) / 1e6, double(kSondeoPasoNs) * kSondeoPasos / 1e9);
      return;
    }
    std::fprintf(stderr, "[apm] descartada 0x%08X: GPU %.1f MHz, memoria %.1f MHz (%s)\n", c.config,
                 double(gpu1) / 1e6, double(emc1) / 1e6,
                 !gpu_subio ? "la GPU no sube lo pedido" : "MUEVE LA MEMORIA");
  }

   







  if (hay_original && R_SUCCEEDED(apmSetPerformanceConfiguration(modo, config_original))) {
    u32 gpu2 = 0, emc2 = 0;
    MemoriaQuietaDurante(emc0, gpu2, emc2);
    std::fprintf(stderr,
                 "[apm] este firmware NO tiene ninguna configuracion de %d MHz que deje la memoria "
                 "en %.1f MHz; se vuelve a la original 0x%08X (GPU %.1f MHz, memoria %.1f MHz).\n"
                 "[apm] SI PREFIERES LA GPU ALTA AUNQUE LA RAM SUBA A 1600: pon "
                 "nfsmw_switch_ram_1600 = true en nfsmw.toml\n",
                 mhz, double(emc0) / 1e6, config_original, double(gpu2) / 1e6, double(emc2) / 1e6);
  } else {
    std::fprintf(stderr, "[apm] ninguna configuracion de %d MHz sirvio y NO se pudo restaurar la "
                         "original: revisa los relojes en el overlay\n",
                 mhz);
  }
}

}   

extern "C" void RexSwitchApmAplicar(void) {
  const int mhz = g_pedido.load(std::memory_order_relaxed);
  if ((mhz <= 0 && g_cpu_pedido_hz.load(std::memory_order_relaxed) == 0) ||
      g_hecho.load(std::memory_order_relaxed) || g_en_curso.exchange(true)) {
    return;
  }
  if (g_hecho.load(std::memory_order_relaxed)) {
    g_en_curso.store(false);
    return;
  }
  ApmPerformanceMode modo = ApmPerformanceMode_Invalid;
  if (R_FAILED(apmGetPerformanceMode(&modo))) {
    std::fprintf(stderr, "[apm] no se pudo leer el modo de rendimiento; no se toca nada\n");
    g_hecho.store(true, std::memory_order_relaxed);
    g_en_curso.store(false);
    return;
  }
  if (modo != ApmPerformanceMode_Normal) {
    if (!g_aviso_sobremesa.exchange(true)) {
      std::fprintf(stderr, "[apm] la consola esta en sobremesa (modo %d): no se pide nada hasta que pase a "
                           "portatil\n",
                   int(modo));
    }
    g_en_curso.store(false);
    return;   
  }
  g_hecho.store(true, std::memory_order_relaxed);
  const u32 cpu_hz = g_cpu_pedido_hz.load(std::memory_order_relaxed);

  const u32 cpu_antes_de_apm = cpu_hz && mhz > 0 ? rex::ui::switch_sysclk::LeerCpuActual() : 0;
  if (mhz > 0) {
    AplicarGpu(modo, mhz);
  }
  rex::ui::switch_sysclk::PedirCpuInicial(cpu_hz, cpu_antes_de_apm);
  g_en_curso.store(false);
}

extern "C" void RexSwitchApmVigilar(void) {
  if (!g_hecho.load(std::memory_order_relaxed) &&
      (g_pedido.load(std::memory_order_relaxed) > 0 || g_cpu_pedido_hz.load(std::memory_order_relaxed) > 0) &&
      g_tics_apm.fetch_add(1, std::memory_order_relaxed) % 5 == 0) {
    RexSwitchApmAplicar();
  }
  const u32 emc0 = g_emc_original.load(std::memory_order_relaxed);
  if (emc0 == 0 || g_rendido_emc.load(std::memory_order_relaxed)) {
    return;   
  }

  const int tic = g_tics_emc.fetch_add(1, std::memory_order_relaxed);
  if (tic >= kTicsSeguidos && (tic % kTicsEspaciados) != 0) {
    return;
  }

  u32 gpu = 0, emc = 0;
  if (!LeerRelojes(gpu, emc) || emc <= emc0 + kMargenHz) {
    return;   
  }

   
  const bool bajada = FijarMemoria(emc0);
  const int n = g_correcciones_emc.fetch_add(1, std::memory_order_relaxed) + 1;
  if (!g_aviso_emc.exchange(true)) {
    std::fprintf(stderr,
                 "[apm] la memoria habia subido sola a %.1f MHz (t=%d s): se baja a %.1f con clkrst "
                 "(%s)\n",
                 double(emc) / 1e6, tic, double(emc0) / 1e6, bajada ? "aceptado" : "RECHAZADO");
  }
  if (!bajada || n >= kMaxCorreccionesEmc) {
    g_rendido_emc.store(true, std::memory_order_relaxed);
    std::fprintf(stderr,
                 "[apm] se deja de insistir con la memoria tras %d intento(s): este firmware la "
                 "reimpone. La GPU se queda en lo pedido; la RAM, en lo que mande el sistema\n",
                 n);
  }
}

#else    
extern "C" void RexSwitchApmPedirGpuMhz(int) {}
extern "C" void RexSwitchApmPedirCpuMhz(int) {}
extern "C" void RexSwitchApmPermitirRam1600(int) {}
extern "C" void RexSwitchApmAplicar(void) {}
extern "C" void RexSwitchApmVigilar(void) {}
#endif   
