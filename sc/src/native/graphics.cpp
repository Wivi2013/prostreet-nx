#include "graphics.h"
#include "frame_capture.h"
#include "vulkan_resources.h"
#include "vulkan_pipeline_probe.h"
#include "frame_processor.h"
#if defined(NFSPS_MWPORT)
#include "../mwport/nfsmw_nativo_sistema.h"
#endif
#include <rex/cvar.h>
#include <rex/filesystem.h>
#include <rex/graphics/vulkan/graphics_system.h>
#include <rex/graphics/vulkan/command_processor.h>
#include <rex/system/xmemory.h>
#include <rex/ui/vulkan/provider.h>
#include <xxhash.h>
#include <fstream>

REXCVAR_DEFINE_STRING(nfsps_renderer, "xenos", "GPU",
    "ProStreet backend: xenos (reference), native (first-frame prototype), native_probe (compilation diagnostic), "
    "mw (NFSMW-NX ring renderer port, src/mwport)")
    .allowed({"xenos", "native", "native_probe", "mw"})
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);

extern "C" [[noreturn]] void RexSwitchFatalError(const char* reason);
extern "C" [[noreturn]] void NfspsPipelineProbeExit();

namespace nfsps::native {
using namespace rex::graphics;
namespace {
std::filesystem::path CaptureDirectory() {
  auto root = rex::filesystem::GetExecutableFolder();
  if (root.empty()) root = "/switch/NFSPS";
  return root / "captures";
}
void ObservePacket(void* user, const uint8_t* ring, uint32_t capacity,
                   uint32_t start, uint32_t dwords) {
  static_cast<FrameCapture*>(user)->Packet(ring, capacity, start, dwords);
}

class ObservedProcessor final : public vulkan::VulkanCommandProcessor {
 public:
  ObservedProcessor(vulkan::VulkanGraphicsSystem* system, rex::system::KernelState* kernel)
      : VulkanCommandProcessor(system, kernel), capture_(CaptureDirectory(), false) {
    SetPacketObserver(ObservePacket, &capture_);
  }
 protected:
  Shader* LoadShader(xenos::ShaderType type, uint32_t guest, const uint32_t* host,
                     uint32_t count) override {
    auto* shader = VulkanCommandProcessor::LoadShader(type, guest, host, count);
    capture_.ShaderLoaded(shader, guest);
    return shader;
  }
  bool IssueDraw(xenos::PrimitiveType primitive, uint32_t count,
                 IndexBufferInfo* index, bool major) override {
    capture_.Draw(*register_file_, active_vertex_shader(), active_pixel_shader(),
        uint32_t(primitive), count, index ? index->guest_base : 0,
        index ? uint32_t(index->length) : 0, index ? uint32_t(index->format) : 0,
        index ? uint32_t(index->endianness) : 0, major, memory_->physical_membase());
    return VulkanCommandProcessor::IssueDraw(primitive, count, index, major);
  }
  bool IssueCopy() override {
    capture_.Copy(*register_file_);
    return VulkanCommandProcessor::IssueCopy();
  }
  void IssueSwap(uint32_t ptr, uint32_t w, uint32_t h) override {
    capture_.Swap(*register_file_, active_vertex_shader(), active_pixel_shader(),
                  counter(), ptr, w, h);
    VulkanCommandProcessor::IssueSwap(ptr, w, h);
  }
 private:
  FrameCapture capture_;
};

 

[[noreturn]] void RunPipelineProbe(rex::ui::vulkan::VulkanDevice* device) {
  ShaderLibrary library;
  VulkanPipelineProbe pipeline;
  VulkanResources resources(device);
  std::string error;
  const auto root=CaptureDirectory().parent_path();
  if(!library.LoadFile(root/"shaders"/"nfsps_shaders.npsl",error)) {
    REXLOG_ERROR("NFSPS native shader bundle: {}",error);
    RexSwitchFatalError("Native shader bundle missing/invalid; see runtime log");
  }
  if(!pipeline.Initialize(device,library,error)) {
    REXLOG_ERROR("NFSPS native pipeline probe: {}",error);
    RexSwitchFatalError("Native Vulkan shader/pipeline compilation failed; see runtime log");
  }
  if(!resources.Initialize() || !resources.ColorTarget(1280,720,VK_FORMAT_R8G8B8A8_UNORM))
    RexSwitchFatalError("Native probe Vulkan resource initialization failed");
  REXLOG_INFO("NFSPS native pipeline probe PASS: {} modules, {} captured stage pairs; no guest started",
              pipeline.module_count(),pipeline.pipeline_count());
  {
    std::ofstream file(root/"native_pipeline_result.txt",std::ios::trunc);
    file<<"PASS\nNative shader modules: "<<pipeline.module_count()
        <<"\nCaptured stage pairs compiled: "<<pipeline.pipeline_count()
        <<"\nVulkan resource allocation: PASS\nShader ABI: "<<std::hex<<kShaderAbiTag
        <<"\nGuest started: no\nGame draw commands: 0\n"
          "This is a compilation probe, not rendered gameplay.\n";
    file.flush();
    if(!file)RexSwitchFatalError("Native pipeline probe report could not be written");
  }
   
  pipeline.Shutdown();resources.Shutdown();
  NfspsPipelineProbeExit();
}

class Graphics final : public vulkan::VulkanGraphicsSystem {
 public:
  explicit Graphics(bool probe,bool native) : probe_(probe),native_(native) {}
  std::string name() const override { return probe_ ? "ProStreet native probe" : native_?"ProStreet native Vulkan":"Vulkan / ProStreet capture"; }
  rex::X_STATUS SetupGuestGpu(rex::runtime::FunctionDispatcher* dispatcher,
                        rex::system::KernelState* kernel) override {
    if(probe_) {
      auto* provider=static_cast<rex::ui::vulkan::VulkanProvider*>(provider_.get());
      if(!provider)RexSwitchFatalError("Native pipeline probe has no Vulkan provider");
      RunPipelineProbe(provider->vulkan_device());
    }
    return VulkanGraphicsSystem::SetupGuestGpu(dispatcher,kernel);
  }
 protected:
  void CreateProvider(bool presentation) override {
     


    if(native_||probe_) {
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
    return std::make_unique<ObservedProcessor>(this, kernel_state_);
  }
  const bool probe_,native_;
};
}
std::unique_ptr<rex::system::IGraphicsSystem> CreateGraphics() {
  bool probe = REXCVAR_GET(nfsps_renderer) == "native_probe";
  bool native = REXCVAR_GET(nfsps_renderer) == "native";
  const auto root=CaptureDirectory().parent_path();
  const auto flag=root/"native_pipeline_probe_once.flag";
  std::error_code error;
  if(std::filesystem::is_regular_file(flag,error) &&
      std::filesystem::file_size(flag,error)==0 && !error) {
    if(!std::filesystem::remove(flag,error))
      RexSwitchFatalError("Native one-shot probe flag could not be consumed");
    probe=true;
  }
  const auto frame_flag=root/"native_frame_once.flag";
  if(std::filesystem::is_regular_file(frame_flag,error)&&
      std::filesystem::file_size(frame_flag,error)==0&&!error) {
    if(!std::filesystem::remove(frame_flag,error))RexSwitchFatalError("Native frame flag could not be consumed");
    native=true;probe=false;
  }
   

  const auto persistent_frame_flag=root/"native_frame.flag";
  if(std::filesystem::is_regular_file(persistent_frame_flag,error)&&
      std::filesystem::file_size(persistent_frame_flag,error)==0&&!error) {
    native=true;probe=false;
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
  if(probe) {
    std::ofstream status(root/"native_pipeline_result.txt",std::ios::trunc);
    status<<"RUNNING\nNative shader/pipeline probe requested.\n";status.flush();
    if(!status)RexSwitchFatalError("Native pipeline probe status could not be written");
  }
  if(native) {
    std::ofstream status(root/"native_frame_result.txt",std::ios::trunc);
    status<<"STARTING\nNative Vulkan frame backend requested.\nGuest draw attempts: 0\nPresented swaps: 0\n";status.flush();
    if(!status)RexSwitchFatalError("Native frame status could not be written");
  }
  REXLOG_INFO("ProStreet renderer: {}", probe ? "native_probe (diagnostic only)" : native?"native frame prototype":"xenos + one-frame capture");
  return std::make_unique<Graphics>(probe,native);
}
}
