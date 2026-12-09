 



#ifndef REX_UI_SWITCH_SALTYNX_H_
#define REX_UI_SWITCH_SALTYNX_H_

#include <cstdint>

#include "rex/platform.h"

namespace rex::ui::switch_saltynx {

#if REX_PLATFORM_SWITCH

 


void Iniciar();

 



void Actualizar(double fps_segundo, double fps_media, uint32_t ancho, uint32_t alto, uint64_t fotogramas);

 


void Latir(uint32_t ancho, uint32_t alto);

 
void Habilitar(bool habilitado);

 
bool ModoBase(bool real);

 



struct EstadoReverseNx {
  bool hay;
  bool en_base;
  bool por_defecto;
  bool plugin_activo;
};
EstadoReverseNx EstadoReverse();

#else

inline void Iniciar() {}
inline void Actualizar(double, double, uint32_t, uint32_t, uint64_t) {}
inline void Latir(uint32_t, uint32_t) {}
inline void Habilitar(bool) {}
inline bool ModoBase(bool real) { return real; }
struct EstadoReverseNx {
  bool hay;
  bool en_base;
  bool por_defecto;
  bool plugin_activo;
};
inline EstadoReverseNx EstadoReverse() { return {false, false, false, false}; }

#endif   

}   

#endif   
