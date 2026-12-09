 



#ifndef REX_UI_SWITCH_SYSCLK_H_
#define REX_UI_SWITCH_SYSCLK_H_

#include <cstdint>

#include "rex/platform.h"

namespace rex::ui::switch_sysclk {

#if REX_PLATFORM_SWITCH

 








void SeguirModo(bool sobremesa_efectivo, bool sobremesa_real);

 
void Habilitar(bool habilitado);

 

void PedirCpuInicial(uint32_t hz);

#else

inline void SeguirModo(bool, bool) {}
inline void Habilitar(bool) {}
inline void PedirCpuInicial(uint32_t) {}

#endif   

}   

#if REX_PLATFORM_SWITCH
extern "C" void RexSwitchRelojesAlSalir(void);
#endif

#endif   
