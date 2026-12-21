#include "graphics.h"
#include "frame_processor.h"
#if defined(NFSPS_MWPORT)
#include "../mwport/nfsmw_nativo_sistema.h"
#endif
#include <rex/cvar.h>
#include <rex/filesystem.h>
#include <rex/graphics/vulkan/graphics_system.h>
#include <rex/graphics/vulkan/command_processor.h>
#include <rex/ui/vulkan/provider.h>
#include <fstream>

REXCVAR_DEFINE_STRING(nfsps_renderer, "xenos", "GPU",
    "ProStreet backend: xenos (reference), native (first-frame prototype), "
    "mw (NFSMW-NX ring renderer port, src/mwport)")
    .allowed({"xenos", "native", "mw"})
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);

extern "C" [[noreturn]] void RexSwitchFatalError(const char* reason);

namespace nfsps::native {
using namespace rex::graphics;
namespace {
std::filesystem::path GameFolder() {
  auto root = rex::filesystem::GetExecutableFolder();
  if (root.empty()) root = "/switch/NFSPS";
  return root;
}

class Graphics final : public vulkan::VulkanGraphicsSystem {
 public:
  explicit Graphics(bool native) : native_(native) {}
  std::string name() const override { return native_?"ProStreet native Vulkan":"Vulkan / ProStreet"; }
 protected:
  void CreateProvider(bool presentation) override {
    if(native_) {
      if(!rex::cvar::Query<bool>("vulkan_native_shader_features") &&
          (!rex::cvar::SetFlagByName("vulkan_native_shader_features","true") ||
           !rex::cvar::Query<bool>("vulkan_native_shader_features")))
        RexSwitchFatalError("Native Vulkan feature request could not be enabled before device creation");
      REXLOG_INFO("Native Vulkan shader features requested before device creation");
    }
    provider_ = rex::ui::vulkan::VulkanProvider::Create(true, presentation);
  }
 private:
  std::unique_ptr<CommandProcessor> CreateCommandProcessor() override {
    if(native_) {
      auto* provider=static_cast<rex::ui::vulkan::VulkanProvider*>(provider_.get());
      if(!provider)RexSwitchFatalError("Native frame backend has no Vulkan provider");
      return CreateFrameProcessor(this,kernel_state_,provider->vulkan_device());
    }
    return std::make_unique<vulkan::VulkanCommandProcessor>(this, kernel_state_);
  }
  const bool native_;
};
}
std::unique_ptr<rex::system::IGraphicsSystem> CreateGraphics() {
  bool native = REXCVAR_GET(nfsps_renderer) == "native";
  const auto root=GameFolder();
  std::error_code error;
  const auto frame_flag=root/"native_frame_once.flag";
  if(std::filesystem::is_regular_file(frame_flag,error)&&
      std::filesystem::file_size(frame_flag,error)==0&&!error) {
    if(!std::filesystem::remove(frame_flag,error))RexSwitchFatalError("Native frame flag could not be consumed");
    native=true;
  }
  const auto persistent_frame_flag=root/"native_frame.flag";
  if(std::filesystem::is_regular_file(persistent_frame_flag,error)&&
      std::filesystem::file_size(persistent_frame_flag,error)==0&&!error) {
    native=true;
  }
#if defined(NFSPS_MWPORT)
  bool mw = REXCVAR_GET(nfsps_renderer) == "mw";
  const auto mw_flag=root/"mw_renderer.flag";
  if(std::filesystem::is_regular_file(mw_flag,error)&&std::filesystem::file_size(mw_flag,error)==0&&!error)mw=true;
  if(mw) {
    nfsmw::nativo::ActivarPorProStreet();
    REXLOG_INFO("ProStreet renderer: mw (NFSMW-NX ring renderer port)");
    return nfsmw::nativo::CrearSistemaGrafico();
  }
#endif
  if(native) {
    std::ofstream status(root/"native_frame_result.txt",std::ios::trunc);
    status<<"STARTING\nNative Vulkan frame backend requested.\nGuest draw attempts: 0\nPresented swaps: 0\n";status.flush();
    if(!status)RexSwitchFatalError("Native frame status could not be written");
  }
  REXLOG_INFO("ProStreet renderer: {}", native?"native frame prototype":"xenos");
  return std::make_unique<Graphics>(native);
}
}
