 









#pragma once

#include <cstdint>
#include <span>

namespace nfsmw::nativo {
struct EntradaShader;
}

namespace nfsps::mwport {

 
struct ShaderCode {
  uint32_t offset = 0;       
  uint32_t bytes = 0;        
  uint32_t descriptor = 0;   
};
ShaderCode ReadShaderCode(const uint8_t* base, uint32_t container);
void RememberShaderAddress(const uint8_t* base, uint32_t object, const ShaderCode& code,
                           const nfsmw::nativo::EntradaShader* entry, bool vertex);

 

void RememberPatchedVertex(const uint8_t* base, uint32_t object, uint32_t destination, uint32_t variant);
void RefreshPatchedVertex(const uint8_t* base, uint32_t destination, uint32_t descriptor);

 

const nfsmw::nativo::EntradaShader* IdentidadProStreet(uint32_t tipo, uint32_t fisica,
                                                       std::span<const uint32_t> host);
 
uint64_t GeneracionIdentidadProStreet();
 
void InformeIdentidadProStreet();

}   
