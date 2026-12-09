 


#pragma once

#include <cstdint>

#include "nfsps_mw_identity.h"

namespace nfsps::mwport {

 
const void* IdentifyShaderCreation(const uint8_t* base, uint32_t container, bool vertex);
 
void RememberShaderCreation(const uint8_t* base, uint32_t object, const void* entry, const ShaderCode& code,
                            bool vertex);

}   
