 



#include <atomic>
#include <cstdint>
#include <string>

#include "nfsmw_reflejo_demanda.h"

 
std::atomic<uint64_t> g_nfsmw_fotogramas_juego{0};

namespace nfsmw::escenario_lod {
std::string Resumen() { return "escenario_lod: no portado (ProStreet)"; }
}   

namespace nfsmw::guardia30 {
void Latir(double) {}
void Informe() {}
bool SinSombras(bool del_usuario) { return del_usuario; }   
}   

namespace nfsmw::nativo {
 
void ActivarConsumidorMarcadores(bool) {}
void AnotarComprobacionMarcador(bool, uint32_t, uint32_t, uint32_t, uint32_t) {}
}   

namespace nfsmw::render_targets {
 

uint32_t MuestrasOriginalesModoActual(const uint8_t*) { return 1; }
}   

namespace nfsmw::reflejo_demanda {
void AnotarLectura() {}
void AnotarCopia() {}
void AnotarSwap() {}
bool MedirVisibilidad() { return false; }
bool VisibilidadComprobada() { return false; }
void AnotarVisible(bool) {}
void AnotarOculto() {}
void AnotarTestigo(bool) {}
}   
