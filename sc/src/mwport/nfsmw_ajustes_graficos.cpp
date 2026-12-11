 

#include "nfsmw_ajustes_graficos.h"

#include "nfsmw_nativo_sistema.h"

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/ui/overlay/settings_overlay.h>

#include <atomic>
#include <cstdlib>
#include <string>
#include <vector>

#if REX_PLATFORM_SWITCH
#include <switch.h>
#endif

REXCVAR_DEFINE_STRING(nfsmw_resolucion_interna, "automatico", "Graficos",
                      "Resolucion a la que dibuja el juego. automatico: 1920x1080 en sobremesa y 1280x720 en "
                      "portatil, cambiando en marcha al meter y sacar la consola de la base Y siguiendo tambien a "
                      "Reverse-NX. Ojo: con Reverse-NX los relojes no suben, asi que ahi el 1080p cuesta un tercio "
                      "de los FPS. 1280x720 es la de la Xbox 360. 1920x1080 la fija siempre. 1024x576 es el modo de "
                      "menos resolucion del propio juego: 36 % menos pixeles (este pide reiniciar). "
                      "640x360 y 640x480 bajan mas, pero OJO: medido el 20/09, esto NO cambia la resolucion a la "
                      "que DIBUJA el juego -sigue en 1280x720- sino solo el tamano al que se encoge al resolver. "
                      "Lo que ahorra es el posproceso, las copias y el cubo; la escena no se mueve. De 1280x720 a "
                      "1024x576 son 2,14 ms reales y el posproceso ya baja a 0,03, asi que por debajo queda poco "
                      "que rascar y el escalado si se ve")
    .allowed({"automatico", "1280x720", "1920x1080", "1024x576", "640x360", "640x480"});

 














REXCVAR_DEFINE_INT32(nfsmw_switch_gpu_mhz, 460, "Graficos",
                     "Switch: MHz de GPU que se piden al sistema en portatil (0 = no tocar nada, 384, "
                     "460). 460,8 MHz es un perfil oficial de Horizon, no un overclock; gasta mas "
                     "bateria y calienta mas")
    .allowed({"0", "384", "460"});

 








REXCVAR_DEFINE_INT32(nfsmw_switch_cpu_mhz, 1224, "Graficos",
                     "Switch: objetivo inicial de CPU en portatil (0 = desactivado, 1020 o 1224 MHz). "
                     "Se respeta un perfil o reloj vigente igual o mayor. El override propio se suelta al salir.")
    .allowed({"0", "1020", "1224"});

REXCVAR_DEFINE_BOOL(nfsmw_switch_ram_1600, false, "Graficos",
                    "Switch: aceptar el perfil de GPU alta aunque suba la memoria a 1600 MHz. Por "
                    "defecto NO: si no hay ninguno que deje la RAM donde estaba, la GPU se queda como "
                    "estaba. El log [apm] dice cual entro");

REXCVAR_DEFINE_BOOL(nfsmw_switch_saltynx, true, "Graficos",
                    "Switch: publica los FPS y la resolucion donde los leen los overlays de la consola "
                    "(SaltyNX) y sigue el modo portatil/sobremesa de Reverse-NX. Sin SaltyNX no hace nada");

REXCVAR_DEFINE_BOOL(nfsmw_switch_relojes_reverse, false, "Graficos",
                    "Switch: que los relojes sigan a Reverse-NX cuando no coincida con el hardware, en los DOS "
                    "sentidos, pidiendoselo al sysmodule (Horizon OC y demas forks de sys-clk). Si finge SOBREMESA con "
                    "la consola en la mano, se aplica TU columna de sobremesa (la del perfil del juego o la global): "
                    "eso es overclock y no sirve para medir. Si finge PORTATIL con la consola en la base, se baja a la "
                    "columna de portatil y, si la tienes vacia, a los relojes de serie (GPU 307,2 MHz y memoria "
                    "1331,2). Se suelta al coincidir otra vez y al salir");
 



















REXCVAR_DEFINE_STRING(nfsmw_limite_fps, "60", "Graficos",
                      "FPS maximos del juego. 60: sin limite propio (el juego va al ritmo de un vblank de 60 Hz). 30: "
                      "ritmo fijo de 30 FPS, sin altibajos, con el juego a su velocidad. Se aplica al reiniciar")
    .allowed({"60", "30"})
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);

 













 
















REXCVAR_DEFINE_UINT32(nfsmw_intervalo_swap, 0, "Graficos",
                      "Switch: vblanks entre imagenes. 0 = no tocarlo, manda el modo de la swapchain (lo normal "
                      "desde la compilacion 113: IMMEDIATE, o sea intervalo 0, que es lo que quita el hueco). "
                      "2 = 30 FPS clavados por el panel, solo util si el trabajo cabe en 33,3 ms. 1 = hasta 60");

 

REXCVAR_DEFINE_STRING(nfsmw_antialiasing, "apagado", "Graficos",
                      "Antialiasing de la imagen. apagado: como hasta ahora. fxaa: suaviza los bordes dentados (la Xbox "
                      "360 usa MSAA 4x, que aqui no hay); cuesta algo de GPU")
    .allowed({"apagado", "fxaa"});

 




REXCVAR_DEFINE_STRING(nfsmw_resplandor_cielo, "natural", "Graficos",
                      "Resplandor del cielo. natural (por defecto): el resplandor del juego sin el azul saturado que deja "
                      "bordes en arboles y tejados; las luces de colores igual. original: como la Xbox 360, con esos "
                      "bordes azules. suave: casi sin halo del cielo; las luces de un solo color (freno, policia) brillan "
                      "menos. Sin coste")
    .allowed({"original", "natural", "suave"});

 

REXCVAR_DEFINE_STRING(nfsmw_tratamiento_visual, "original", "Graficos",
                      "Filtro de color del juego (el tono amarillo, la desaturacion y la vineta). original (por "
                      "defecto): como la Xbox 360. suave: a mitad de fuerza. apagado: sin filtro; el resplandor y los "
                      "fundidos siguen igual. Sin coste")
    .allowed({"original", "suave", "apagado"});

 

REXCVAR_DEFINE_STRING(nfsmw_posproceso, "apagado", "Graficos/Posproceso",
                      "Posproceso de la imagen. apagado: como la Xbox 360. Preajustes: cine, sepia, noir, frio, calido, "
                      "vivo, matrix y crt. personalizado: los valores de abajo. La gradacion de un solo canal no cuesta "
                      "nada; saturacion, vibracion, vineta y lineas hacen algo de trabajo por pixel")
    .allowed({"apagado", "cine", "sepia", "noir", "frio", "calido", "vivo", "matrix", "crt", "personalizado"});
REXCVAR_DEFINE_STRING(nfsmw_posproceso_brillo, "0.00", "Graficos/Posproceso",
                      "Personalizado: brillo que se suma (0.00 = sin cambio)")
    .allowed({"-0.20", "-0.15", "-0.10", "-0.05", "0.00", "+0.05", "+0.10", "+0.15", "+0.20"});
REXCVAR_DEFINE_STRING(nfsmw_posproceso_contraste, "1.00", "Graficos/Posproceso",
                      "Personalizado: contraste alrededor del gris medio (1.00 = sin cambio)")
    .allowed({"0.70", "0.80", "0.90", "1.00", "1.10", "1.20", "1.30", "1.40"});
REXCVAR_DEFINE_STRING(nfsmw_posproceso_saturacion, "1.00", "Graficos/Posproceso",
                      "Personalizado: saturacion (0.00 = blanco y negro, 1.00 = sin cambio)")
    .allowed({"0.00", "0.25", "0.50", "0.75", "1.00", "1.10", "1.20", "1.35", "1.50", "2.00"});
REXCVAR_DEFINE_STRING(nfsmw_posproceso_vibracion, "0.00", "Graficos/Posproceso",
                      "Personalizado: vibracion, sube mas los colores menos saturados (0.00 = sin cambio)")
    .allowed({"-0.50", "-0.25", "0.00", "+0.15", "+0.25", "+0.50", "+0.75", "+1.00"});
REXCVAR_DEFINE_STRING(nfsmw_posproceso_temperatura, "0.00", "Graficos/Posproceso",
                      "Personalizado: temperatura, calida (+) o fria (-) (0.00 = sin cambio)")
    .allowed({"-1.00", "-0.75", "-0.50", "-0.25", "0.00", "+0.25", "+0.50", "+0.75", "+1.00"});
REXCVAR_DEFINE_STRING(nfsmw_posproceso_gamma, "1.00", "Graficos/Posproceso",
                      "Personalizado: gamma, mas de 1 aclara los medios tonos (1.00 = sin cambio)")
    .allowed({"0.70", "0.80", "0.90", "1.00", "1.10", "1.20", "1.30"});
REXCVAR_DEFINE_STRING(nfsmw_posproceso_vineta, "0.00", "Graficos/Posproceso",
                      "Personalizado: vineta, oscurece los bordes (0.00 = sin vineta)")
    .allowed({"0.00", "0.20", "0.30", "0.40", "0.55", "0.70", "1.00"});
REXCVAR_DEFINE_STRING(nfsmw_posproceso_lineas, "0.00", "Graficos/Posproceso",
                      "Personalizado: lineas de television antigua, una fila de cada tres (0.00 = sin lineas)")
    .allowed({"0.00", "0.25", "0.50", "0.75", "1.00"});

namespace nfsmw::ajustes {
namespace {

std::atomic<uint64_t> g_version_posproceso{1};
std::atomic<bool> g_fxaa{false};
std::atomic<int> g_resplandor_cielo{0};   
std::atomic<int> g_tratamiento_visual{0};   

constexpr const char* kCvarsPosproceso[] = {
    "nfsmw_posproceso",           "nfsmw_posproceso_brillo",      "nfsmw_posproceso_contraste",
    "nfsmw_posproceso_saturacion", "nfsmw_posproceso_vibracion",  "nfsmw_posproceso_temperatura",
    "nfsmw_posproceso_gamma",     "nfsmw_posproceso_vineta",      "nfsmw_posproceso_lineas",
};

 
int ModoResplandor(std::string_view valor) {
  return valor == "natural" ? 1 : valor == "suave" ? 2 : 0;
}

 
int ModoTratamiento(std::string_view valor) {
  return valor == "suave" ? 1 : valor == "apagado" ? 2 : 0;
}

float Numero(const char* nombre, float por_defecto) {
  const std::string texto = rex::cvar::GetFlagByName(nombre);
  char* fin = nullptr;
  const double valor = std::strtod(texto.c_str(), &fin);
  return fin && fin != texto.c_str() ? float(valor) : por_defecto;
}

 


void Poner(const char* nombre, const std::string& valor) {
  if (rex::cvar::GetFlagInfo(nombre) == nullptr) {
    REXLOG_WARN("[ajustes] el cvar {} no existe: no se aplica {}", nombre, valor);
    return;
  }
  if (rex::cvar::GetFlagSource(nombre) == rex::cvar::Source::kCommandLine) {
    REXLOG_INFO("[ajustes] {} viene de la linea de comandos ({}): no se toca", nombre,
                rex::cvar::GetFlagByName(nombre));
    return;
  }
  if (!rex::cvar::SetFlagByName(nombre, valor)) {
    REXLOG_WARN("[ajustes] no se pudo poner {} = {}", nombre, valor);
  }
}

}   

#if REX_PLATFORM_SWITCH
 
extern "C" void RexSwitchPerfResolution(unsigned ancho, unsigned alto);
extern "C" void RexSwitchPerfIntervaloSwap(unsigned vblanks);
extern "C" void RexSwitchSaltyNxHabilitar(int habilitado);
extern "C" void RexSwitchRelojesReverseHabilitar(int habilitado);
extern "C" void RexSwitchApmPedirGpuMhz(int mhz);
extern "C" void RexSwitchApmPedirCpuMhz(int mhz);
extern "C" void RexSwitchApmPermitirRam1600(int permitir);
extern "C" void RexSwitchApmAplicar(void);
#endif

void AplicarAjustesGraficos() {
  const std::string resolucion = REXCVAR_GET(nfsmw_resolucion_interna);
   






  const bool interno_1080p = resolucion == "1920x1080" || resolucion == "automatico";
  const std::string modo_video = interno_1080p ? std::string("1280x720") : resolucion;
  const size_t x = modo_video.find('x');
  if (x != std::string::npos) {
    Poner("video_mode_width", modo_video.substr(0, x));
    Poner("video_mode_height", modo_video.substr(x + 1));
  }
#if REX_PLATFORM_SWITCH
   
  RexSwitchSaltyNxHabilitar(REXCVAR_GET(nfsmw_switch_saltynx) ? 1 : 0);
  RexSwitchRelojesReverseHabilitar(REXCVAR_GET(nfsmw_switch_relojes_reverse) ? 1 : 0);
   
  RexSwitchApmPedirGpuMhz(REXCVAR_GET(nfsmw_switch_gpu_mhz));
  RexSwitchApmPedirCpuMhz(REXCVAR_GET(nfsmw_switch_cpu_mhz));
  RexSwitchApmPermitirRam1600(REXCVAR_GET(nfsmw_switch_ram_1600) ? 1 : 0);
  RexSwitchApmAplicar();
  RexSwitchPerfIntervaloSwap(unsigned(REXCVAR_GET(nfsmw_intervalo_swap)));
#endif
  Poner("resolution", "");   
  const std::string limite = REXCVAR_GET(nfsmw_limite_fps);
  Poner("video_mode_refresh_rate", limite == "30" ? "30" : "60");
  REXLOG_INFO("[ajustes] resolucion interna {} y limite de FPS {}: modo de video {}x{} a {} Hz", resolucion, limite,
              rex::cvar::GetFlagByName("video_mode_width"), rex::cvar::GetFlagByName("video_mode_height"),
              rex::cvar::GetFlagByName("video_mode_refresh_rate"));
#if REX_PLATFORM_SWITCH
  {
     

    unsigned ancho = unsigned(std::strtoul(rex::cvar::GetFlagByName("video_mode_width").c_str(), nullptr, 10));
    unsigned alto = unsigned(std::strtoul(rex::cvar::GetFlagByName("video_mode_height").c_str(), nullptr, 10));
     

    if (resolucion == "1920x1080") {
      ancho = 1920;
      alto = 1080;
    }
    if (ancho && alto) {
      RexSwitchPerfResolution(ancho, alto);   
    }
  }
#endif
}

void OcultarAjustesSinEfecto() {
  if (!nfsmw::nativo::Activo()) {
    return;   
  }
  const std::vector<std::string> ocultos = {
       
      "resolution_scale", "draw_resolution_scale_x", "draw_resolution_scale_y", "vsync", "anisotropic_override",
      "swap_post_effect",
       
      "video_mode_width", "video_mode_height", "resolution", "video_mode_refresh_rate",
  };
   


  std::string registrados;
  std::string sin_registrar;
  for (const std::string& nombre : ocultos) {
    std::string& lista = rex::cvar::GetFlagInfo(nombre) ? registrados : sin_registrar;
    lista += (lista.empty() ? "" : ", ") + nombre;
  }
  rex::ui::OcultarAjustesEnMenu(ocultos);
  REXLOG_INFO("[ajustes] menu: fuera, porque no hacen nada con el renderizador nativo o los sustituye la categoria "
              "Graficos: {}; no registrados en esta build: {}",
              registrados.empty() ? "ninguno" : registrados, sin_registrar.empty() ? "ninguno" : sin_registrar);
}

Posproceso LeerPosproceso() {
  struct Preajuste {
    const char* nombre;
    Posproceso valores;
  };
   

  static const Preajuste kPreajustes[] = {
      {"cine", {true, -0.04f, 1.15f, 1.05f, 0.15f, -0.10f, 1.0f, 1.0f, 0.95f, 0.85f, 0.12f, 0.40f, 0.0f}},
      {"sepia", {true, -0.02f, 1.05f, 0.20f, 0.0f, 0.25f, 1.0f, 1.0f, 0.82f, 0.55f, 0.50f, 0.30f, 0.0f}},
      {"noir", {true, -0.03f, 1.35f, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.0f, 0.55f, 0.0f}},
      {"frio", {true, 0.0f, 1.05f, 1.0f, 0.10f, -0.55f, 1.0f, 0.70f, 0.85f, 1.0f, 0.15f, 0.18f, 0.0f}},
      {"calido", {true, 0.02f, 1.05f, 1.05f, 0.15f, 0.55f, 1.0f, 1.0f, 0.85f, 0.60f, 0.12f, 0.18f, 0.0f}},
      {"vivo", {true, 0.0f, 1.10f, 1.20f, 0.50f, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.0f, 0.0f, 0.0f}},
      {"matrix", {true, -0.03f, 1.10f, 0.85f, 0.20f, 0.0f, 1.0f, 0.55f, 1.0f, 0.60f, 0.30f, 0.30f, 0.25f}},
      {"crt", {true, -0.02f, 1.05f, 1.10f, 0.10f, 0.0f, 1.0f, 0.90f, 1.0f, 0.90f, 0.10f, 0.20f, 0.50f}},
  };
  const std::string modo = rex::cvar::GetFlagByName("nfsmw_posproceso");
  for (const Preajuste& p : kPreajustes) {
    if (modo == p.nombre) {
      return p.valores;
    }
  }
  Posproceso resultado;
  if (modo != "personalizado") {
    return resultado;   
  }
  resultado.activo = true;
  resultado.brillo = Numero("nfsmw_posproceso_brillo", 0.0f);
  resultado.contraste = Numero("nfsmw_posproceso_contraste", 1.0f);
  resultado.saturacion = Numero("nfsmw_posproceso_saturacion", 1.0f);
  resultado.vibracion = Numero("nfsmw_posproceso_vibracion", 0.0f);
  resultado.temperatura = Numero("nfsmw_posproceso_temperatura", 0.0f);
  resultado.gamma = Numero("nfsmw_posproceso_gamma", 1.0f);
  resultado.vineta = Numero("nfsmw_posproceso_vineta", 0.0f);
  resultado.lineas = Numero("nfsmw_posproceso_lineas", 0.0f);
  return resultado;
}

uint64_t VersionPosproceso() {
  return g_version_posproceso.load(std::memory_order_relaxed);
}

bool AntialiasingFxaa() {
  return g_fxaa.load(std::memory_order_relaxed);
}

int ResplandorCielo() {
  return g_resplandor_cielo.load(std::memory_order_relaxed);
}

int TratamientoVisual() {
  return g_tratamiento_visual.load(std::memory_order_relaxed);
}

void VigilarAjustesEnVivo() {
   
  for (const char* nombre : kCvarsPosproceso) {
    rex::cvar::RegisterChangeCallback(nombre, [](std::string_view, std::string_view) {
      g_version_posproceso.fetch_add(1, std::memory_order_relaxed);
    });
  }
  g_fxaa.store(rex::cvar::GetFlagByName("nfsmw_antialiasing") == "fxaa", std::memory_order_relaxed);
  rex::cvar::RegisterChangeCallback("nfsmw_antialiasing", [](std::string_view, std::string_view valor) {
    g_fxaa.store(valor == "fxaa", std::memory_order_relaxed);
  });
  g_resplandor_cielo.store(ModoResplandor(rex::cvar::GetFlagByName("nfsmw_resplandor_cielo")),
                          std::memory_order_relaxed);
  rex::cvar::RegisterChangeCallback("nfsmw_resplandor_cielo", [](std::string_view, std::string_view valor) {
    g_resplandor_cielo.store(ModoResplandor(valor), std::memory_order_relaxed);
  });
  g_tratamiento_visual.store(ModoTratamiento(rex::cvar::GetFlagByName("nfsmw_tratamiento_visual")),
                             std::memory_order_relaxed);
  rex::cvar::RegisterChangeCallback("nfsmw_tratamiento_visual", [](std::string_view, std::string_view valor) {
    g_tratamiento_visual.store(ModoTratamiento(valor), std::memory_order_relaxed);
  });
}

 

void AplicarRelojesConsola() {
#if REX_PLATFORM_SWITCH
  const int gpu = REXCVAR_GET(nfsmw_switch_gpu_mhz);
  const int cpu = REXCVAR_GET(nfsmw_switch_cpu_mhz);
  RexSwitchApmPedirGpuMhz(gpu);
  RexSwitchApmPedirCpuMhz(cpu);
  RexSwitchApmPermitirRam1600(REXCVAR_GET(nfsmw_switch_ram_1600) ? 1 : 0);
  REXLOG_INFO("[relojes] en portatil: GPU {} MHz (apm), solicitud inicial de CPU {} MHz; detalles en "
              "rex_stderr.log, relojes reales en rex_perfil.log",
              gpu, cpu);
   


  static Thread hilo{};
  static bool creado = false;
  if (!creado) {
    creado = true;
    if (R_SUCCEEDED(threadCreate(&hilo, [](void*) { RexSwitchApmAplicar(); }, nullptr, nullptr, 64 * 1024, 0x2C,
                                 -2))) {
      threadStart(&hilo);
    } else {
      REXLOG_WARN("[relojes] no se pudo crear el hilo de relojes: el vigilante de rex_perfil los aplica");
    }
  }
#endif
}

}   
