#pragma once

#include "nfsmw_shader_library.h"
#include <unordered_map>
#include <vulkan/vulkan.h>

namespace nfsmw::native {

 


class ModulosShaders {
 public:
  ModulosShaders(VkDevice dispositivo, PFN_vkCreateShaderModule crear,
                 PFN_vkDestroyShaderModule destruir);
  ~ModulosShaders();
  ModulosShaders(const ModulosShaders&) = delete;
  ModulosShaders& operator=(const ModulosShaders&) = delete;
  VkResult Obtener(const Shader& shader, VkShaderModule& modulo);

 private:
  VkDevice dispositivo_;
  PFN_vkCreateShaderModule crear_;
  PFN_vkDestroyShaderModule destruir_;
  std::unordered_map<const Shader*, VkShaderModule> modulos_;
};
}   
