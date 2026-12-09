#include "vulkan_resources.h"

namespace nfsps::native {
bool VulkanResources::Initialize() {
  const auto& f = device_->functions();
  VkCommandPoolCreateInfo pool{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
  pool.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
  pool.queueFamilyIndex = device_->queue_family_graphics_compute();
  VkFenceCreateInfo fence{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
  fence.flags = VK_FENCE_CREATE_SIGNALED_BIT;
  for (size_t i = 0; i < pools_.size(); ++i) {
    if (f.vkCreateCommandPool(device_->device(), &pool, nullptr, &pools_[i]) != VK_SUCCESS ||
        f.vkCreateFence(device_->device(), &fence, nullptr, &fences_[i]) != VK_SUCCESS) {
      Shutdown(); return false;
    }
  }
  if (!rex::ui::vulkan::util::CreateDedicatedAllocationBuffer(device_, 1024 * 1024,
      VK_BUFFER_USAGE_TRANSFER_SRC_BIT, rex::ui::vulkan::util::MemoryPurpose::kUpload,
      upload_, upload_memory_)) { Shutdown(); return false; }
  return true;
}

VkImage VulkanResources::ColorTarget(uint32_t width, uint32_t height, VkFormat format) {
   
  if (!width || !height || width > 1920 || height > 1080 ||
      format != VK_FORMAT_R8G8B8A8_UNORM) return VK_NULL_HANDLE;
  for (const auto& image : images_)
    if (image.image && image.width == width && image.height == height && image.format == format)
      return image.image;
  for (auto& image : images_) {
    if (image.image) continue;
    VkImageCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    info.imageType = VK_IMAGE_TYPE_2D; info.format = format;
    info.extent = {width, height, 1}; info.mipLevels = info.arrayLayers = 1;
    info.samples = VK_SAMPLE_COUNT_1_BIT; info.tiling = VK_IMAGE_TILING_OPTIMAL;
    info.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT |
                 VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    VkDeviceSize actual = 0;
    if (!rex::ui::vulkan::util::CreateDedicatedAllocationImage(device_, info,
        rex::ui::vulkan::util::MemoryPurpose::kDeviceLocal, image.image, image.memory,
        nullptr, &actual)) return VK_NULL_HANDLE;
    if (actual > 64 * 1024 * 1024 - image_bytes_) {
      device_->functions().vkDestroyImage(device_->device(), image.image, nullptr);
      device_->functions().vkFreeMemory(device_->device(), image.memory, nullptr);
      image = {}; return VK_NULL_HANDLE;
    }
    image.width = width; image.height = height; image.format = format;
    image_bytes_ += actual;
    return image.image;
  }
  return VK_NULL_HANDLE;
}

void VulkanResources::Shutdown() {
   

  const auto& f = device_->functions();
  for (auto& image : images_) {
    if (image.image) f.vkDestroyImage(device_->device(), image.image, nullptr);
    if (image.memory) f.vkFreeMemory(device_->device(), image.memory, nullptr);
    image = {};
  }
  if (upload_) f.vkDestroyBuffer(device_->device(), upload_, nullptr);
  if (upload_memory_) f.vkFreeMemory(device_->device(), upload_memory_, nullptr);
  upload_ = VK_NULL_HANDLE; upload_memory_ = VK_NULL_HANDLE;
  for (auto& fence : fences_) {
    if (fence) f.vkDestroyFence(device_->device(), fence, nullptr);
    fence = VK_NULL_HANDLE;
  }
  for (auto& pool : pools_) {
    if (pool) f.vkDestroyCommandPool(device_->device(), pool, nullptr);
    pool = VK_NULL_HANDLE;
  }
  image_bytes_ = 0;
}
}
