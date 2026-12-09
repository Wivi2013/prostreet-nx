#pragma once
#include "shader_library.h"
#include <rex/ui/vulkan/device.h>

namespace nfsps::native {
 

class VulkanPipelineProbe {
 public:
  ~VulkanPipelineProbe() { Shutdown(); }
  bool Initialize(rex::ui::vulkan::VulkanDevice* device,const ShaderLibrary& library,
                  std::string& error);
  void Shutdown();
  size_t module_count()const{return modules_.size();}
  size_t pipeline_count()const{return pipelines_.size();}
 private:
  VkShaderModule Module(const NativeShader* shader)const;
  rex::ui::vulkan::VulkanDevice* device_=nullptr;
  struct ModuleEntry { const NativeShader* shader; VkShaderModule module; };
  std::vector<ModuleEntry> modules_;
  std::vector<VkPipeline> pipelines_;
  VkDescriptorSetLayout sets_[5]{};
  VkPipelineLayout layout_=VK_NULL_HANDLE;
  VkRenderPass render_pass_=VK_NULL_HANDLE;
};
}
