 















































#pragma once

#if defined(__SWITCH__)

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

 



typedef enum {
    REX_GM_NONE  = 0,
    REX_GM_READ  = 1 << 0,
    REX_GM_WRITE = (1 << 0) | (1 << 1),   
} RexGmAccess;

 
uint8_t* RexGmInit(size_t size);

 
void RexGmShutdown(void);

 
uint8_t* RexGmBase(void);

 
size_t RexGmSize(void);

 







bool RexGmWindowToOffset(uint64_t window_address, size_t* offset_out);

 









bool RexGmAddView(uint8_t* base, size_t offset, size_t length);

 





bool RexGmCommit(size_t offset, size_t length, RexGmAccess access);

 
bool RexGmDecommit(size_t offset, size_t length);

 











bool RexGmFaultIn(uint64_t window_address);

 














bool RexGmProtect(uint8_t* address, size_t length, RexGmAccess access, RexGmAccess* out_old);

 
bool RexGmQueryProtect(uint8_t* address, size_t* length, RexGmAccess* out_access);

 





void* RexGmShadowFor(uint64_t window_address);

 
size_t RexGmCommittedBytes(void);

 






size_t RexGmMappedBytes(void);

 





int RexGmModoProteccion(void);

 








uint32_t RexGmLastResult(void);

#define REX_GM_ERR_NOMEM    0xFFFF0001u   
#define REX_GM_ERR_NOCODEVA 0xFFFF0002u   

#ifdef __cplusplus
}
#endif

#endif  
