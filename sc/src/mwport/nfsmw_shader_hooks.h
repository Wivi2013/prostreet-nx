#pragma once
#include "nfsmw_shader_library.h"

namespace nfsmw::native {
 
void IniciarBibliotecaShaders();
 

const Shader* ShaderDeObjeto(uint32_t objeto);
const Shader* ShaderOriginal(std::span<const uint8_t> contenedor);
}   
