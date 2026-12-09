 

#pragma once
#include <array>
#include <rex/ui/vulkan/util.h>

namespace nfsps::native {
class VulkanResources {
 public:
  explicit VulkanResources(rex::ui::vulkan::VulkanDevice* device) : device_(device) {}
  ~VulkanResources() { Shutdown(); }
  VulkanResources(const VulkanResources&) = delete;
  VulkanResources& operator=(const VulkanResources&) = delete;
  bool Initialize();
  VkImage ColorTarget(uint32_t width, uint32_t height, VkFormat format);
  void Shutdown();
 private:
  rex::ui::vulkan::VulkanDevice* device_;
  std::array<VkCommandPool, 3> pools_{};
  std::array<VkFence, 3> fences_{};
  VkBuffer upload_ = VK_NULL_HANDLE;
  VkDeviceMemory upload_memory_ = VK_NULL_HANDLE;
  struct Image { uint32_t width = 0, height = 0; VkFormat format = VK_FORMAT_UNDEFINED;
    VkImage image = VK_NULL_HANDLE; VkDeviceMemory memory = VK_NULL_HANDLE; };
  std::array<Image, 8> images_{};
  uint64_t image_bytes_ = 0;
};
}
