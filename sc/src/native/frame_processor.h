#pragma once
#include <memory>
namespace rex::graphics { class CommandProcessor; class GraphicsSystem; }
namespace rex::system { class KernelState; }
namespace rex::ui::vulkan { class VulkanDevice; }
namespace nfsps::native {
std::unique_ptr<rex::graphics::CommandProcessor> CreateFrameProcessor(
    rex::graphics::GraphicsSystem* system,rex::system::KernelState* kernel,
    rex::ui::vulkan::VulkanDevice* device);
}
