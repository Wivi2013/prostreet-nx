 



#ifndef REX_UI_SWITCH_SYSCLK_H_
#define REX_UI_SWITCH_SYSCLK_H_

#include <cstdint>

#include "rex/platform.h"

namespace rex::ui::switch_sysclk {

#if REX_PLATFORM_SWITCH

 








void SeguirModo(bool sobremesa_efectivo, bool sobremesa_real);

 
void Habilitar(bool habilitado);

 
uint32_t LeerCpuActual();



void PedirCpuInicial(uint32_t hz, uint32_t antes_de_apm);

#else

inline void SeguirModo(bool, bool) {}
inline void Habilitar(bool) {}
inline uint32_t LeerCpuActual() { return 0; }
inline void PedirCpuInicial(uint32_t, uint32_t) {}

#endif   

}   

#if REX_PLATFORM_SWITCH
extern "C" void RexSwitchRelojesAlSalir(void);
#endif

#endif   
