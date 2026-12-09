 
#pragma once
#include "shader_library.h"
#include <rex/ui/vulkan/util.h>
#include <array>
#include <chrono>
#include <memory>
#include <span>
#include <vector>

namespace nfsps::native {
struct FrameImage {
  VkImage image{}; VkDeviceMemory memory{}; VkImageView view{};
  VkFormat format{}; VkImageAspectFlags aspect{};
  VkImageLayout layout=VK_IMAGE_LAYOUT_UNDEFINED;
  uint32_t width=0,height=0,mips=1;
  VkSampleCountFlagBits samples=VK_SAMPLE_COUNT_1_BIT;
  VkImageViewType view_type=VK_IMAGE_VIEW_TYPE_2D;
  uint32_t layers=1;
};
struct FrameBufferSlice { VkBuffer buffer{}; VkDeviceSize offset{}; VkDeviceAddress address{}; };
struct FrameReadbackSlice { VkDeviceSize offset=0,size=0; };
struct FrameDraw {
  const NativeShader *vertex=nullptr,*pixel=nullptr;
  std::array<FrameImage*,4> colors{};
  FrameImage* depth=nullptr;
  VkPrimitiveTopology topology=VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
  std::vector<VkVertexInputBindingDescription> bindings;
  std::vector<VkVertexInputAttributeDescription> attributes;
  std::vector<FrameBufferSlice> vertices;
  FrameBufferSlice indices{};
  uint32_t count=0,specialization=0;
  ShaderPushConstants constants{};
  VkViewport viewport{}; VkRect2D scissor{};
  VkCullModeFlags cull=VK_CULL_MODE_NONE;
  VkFrontFace front=VK_FRONT_FACE_COUNTER_CLOCKWISE;
  VkPipelineDepthStencilStateCreateInfo depth_state{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
  std::array<VkPipelineColorBlendAttachmentState,4> blends{};
  float blend_constants[4]{};
  std::array<FrameImage*,16> textures{};
  std::array<VkSampler,16> samplers{};
};
class FrameGpu {
 public:
  explicit FrameGpu(rex::ui::vulkan::VulkanDevice* device);
  ~FrameGpu();
  bool Initialize(std::string& error,bool overlap=false,bool coalesce_passes=false);
  bool overlap_enabled() const {return overlap_enabled_;}
  bool Upload(std::span<const uint8_t> bytes,FrameBufferSlice& slice,std::string& error);
   

  uint8_t* UploadReserve(size_t size,FrameBufferSlice& slice,std::string& error);
  bool UploadConstants(uint32_t bank,std::span<const uint8_t> bytes,FrameBufferSlice& slice,
                       std::string& error);
  uint64_t constant_bytes_saved() const {return constant_bytes_saved_;}
  bool CreateImage(uint32_t width,uint32_t height,uint32_t mips,VkFormat format,
                   VkImageAspectFlags aspect,FrameImage& image,std::string& error,bool attachment=false,
                   VkSampleCountFlagBits samples=VK_SAMPLE_COUNT_1_BIT,
                   VkImageViewType view_type=VK_IMAGE_VIEW_TYPE_2D,uint32_t depth=1,
                   VkComponentMapping components={});
  void DestroyImage(FrameImage& image);
  bool UploadImage(FrameImage& image,std::span<const uint8_t> bytes,
                   std::span<const VkBufferImageCopy> regions,std::string& error);
  bool Draw(const FrameDraw& draw,std::string& error);
  bool Clear(FrameImage* color,FrameImage* depth,const float rgba[4],float z,uint32_t stencil,
             VkRect2D rectangle,std::string& error,bool clear_stencil=false);
  bool Copy(FrameImage& source,FrameImage& destination,uint32_t x,uint32_t y,
            uint32_t width,uint32_t height,std::string& error,uint32_t dst_x=0,uint32_t dst_y=0,
            uint32_t dst_layer=0);
   
  bool Readback(FrameImage& image,VkRect2D rectangle,std::vector<uint8_t>& output,std::string& error);
  bool ReadbackFits(VkDeviceSize size) const;
  bool QueueReadback(FrameImage& image,VkRect2D rectangle,FrameReadbackSlice& slice,
                     std::string& error,VkDeviceSize reserve=0);
  bool CompleteReadbacks(std::string& error);
  std::span<const uint8_t> ReadbackBytes(FrameReadbackSlice slice) const;
  void ReleaseReadbacks();
  uint64_t submissions() const {return submissions_;}
  uint64_t early_submissions() const {return early_submissions_;}
  uint64_t recordings_with_prior_submission() const {return recordings_with_prior_submission_;}
  uint64_t reused_render_passes() const {return reused_render_passes_;}
  uint64_t reused_texture_descriptors() const {return reused_texture_descriptors_;}
  bool ReadbackDepthSampleZero(FrameImage& source,VkRect2D rectangle,
                               std::vector<uint8_t>& output,std::string& error);
   


  bool ResolveDepthSampleZero(FrameImage& source,VkRect2D rectangle,FrameImage*& resolved,std::string& error);
  bool DepthResolveFits(uint32_t width,uint32_t height) const {
    return depth_resolve_image_.image&&depth_resolve_image_.width>=width&&depth_resolve_image_.height>=height;
  }
  bool ReadyForSampling(FrameImage& image,std::string& error);
   
  bool ClearDepthImage(FrameImage& image,float depth,uint32_t stencil,std::string& error);
   

  bool ReplaceView(FrameImage& image,VkImageAspectFlags aspect,VkComponentMapping components,std::string& error);
   
  bool depth_sampling_supported() const {return depth_sampling_supported_;}
  bool KickIfUseful(std::string& error);
   



  bool Kick(std::string& error,uint32_t min_draws,bool wait_for_previous,bool& kicked);
   

  void set_pipelined(bool enabled) {pipelined_=enabled;}
  uint64_t partial_readback_waits() const {return partial_readback_waits_;}
   
  bool gpu_timing() const {return timestamps_!=VK_NULL_HANDLE;}
  double gpu_busy_ms() const {return double(gpu_busy_ticks_)*timestamp_ns_*1e-6;}
  uint64_t blocked_kicks() const {return blocked_kicks_;}
   
  uint64_t wait_count(size_t site) const {return wait_counts_[site];}
  double wait_ms(size_t site) const {return std::chrono::duration<double,std::milli>(wait_time_[site]).count();}
   
  bool DrawLimitReached(uint32_t limit=kDrawCapacity) const {return Active().draws>=(limit<kDrawCapacity?limit:kDrawCapacity);}
   
  bool Finish(std::string& error);
  VkDeviceSize UploadBytesRemaining() const;
  VkDeviceSize UploadAlignment() const;
  VkSampler Sampler(const VkSamplerCreateInfo& info,std::string& error);
  rex::ui::vulkan::VulkanDevice* device()const{return device_;}
 private:
  static constexpr uint32_t kDrawCapacity=512;
  struct Batch;
  Batch& Active() {return batches_[active_];}
  const Batch& Active() const {return batches_[active_];}
  bool InitializeBatch(Batch& batch,std::string& error);
  void DestroyBatch(Batch& batch);
  bool Submit(Batch& batch,std::string& error);
  bool Recycle(Batch& batch,std::string& error);
  bool Retire(Batch& batch,bool wait,std::string& error);
  bool BatchTime(Batch& batch,uint64_t& begin,uint64_t& end);
  void AddGpuTime(uint64_t begin,uint64_t end);
  bool Begin(std::string& error);
  void EndRenderPass(Batch& batch);
  bool EnsureReadbackBuffer(VkDeviceSize size,std::string& error);
  void DestroyReadbackBuffer();
  void Transition(FrameImage& image,VkImageLayout layout);
  VkRenderPass Pass(std::span<FrameImage* const> colors,FrameImage* depth,std::string& error);
  bool OpenRenderPass(VkRenderPass pass,std::span<FrameImage* const> colors,FrameImage* depth,std::string& error);
  VkShaderModule Module(const NativeShader& shader,std::string& error);
  VkPipeline Pipeline(const FrameDraw& draw,VkRenderPass pass,uint32_t color_count,
                      VkSampleCountFlagBits samples,std::string& error);
  bool Descriptors(const FrameDraw& draw,std::array<VkDescriptorSet,5>& sets,
                   std::array<uint32_t,3>& offsets,std::string& error);
  void Shutdown();
  struct Cache;
  std::unique_ptr<Cache> cache_;
  rex::ui::vulkan::VulkanDevice* device_;
  VkBuffer upload_{}; VkDeviceMemory upload_memory_{}; VkDeviceSize allocation_size_{};
  uint8_t* mapped_=nullptr; VkDeviceAddress upload_address_=0;
  bool coherent_=false,overlap_enabled_=false,coalesce_passes_=false;
  struct ConstantUpload {
    std::array<uint8_t,4096> bytes;
    size_t size=0;
    FrameBufferSlice slice;
  };
  struct TextureDescriptorBinding {
    VkImageView view{};
    VkSampler sampler{};
    uint8_t image_set=0;
    bool operator==(const TextureDescriptorBinding&) const=default;
  };
  struct TextureDescriptors {
    std::array<TextureDescriptorBinding,16> bindings;
    std::array<VkDescriptorSet,4> sets{};
  };
  struct Batch {
    VkCommandPool pool{};
    VkCommandBuffer command{};
    VkFence fence{};
    VkDescriptorPool descriptors{};
    VkDescriptorSet constant_descriptors{};
    std::array<TextureDescriptors,32> texture_descriptors;
    VkRenderPass open_pass{};
    std::array<VkImageView,5> open_views{};
    std::vector<VkFramebuffer> framebuffers;
    std::array<ConstantUpload,3> constants;
    VkDeviceSize upload_begin=0,upload_used=0,upload_limit=0;   
    uint32_t draws=0;
    bool recording=false,in_flight=false,readback_recorded=false,timed=false;
  };
  std::array<Batch,2> batches_;
  size_t active_=0;
  uint64_t constant_bytes_saved_=0;
  std::array<VkDescriptorSetLayout,5> set_layouts_{};
  VkPipelineLayout layout_{};
  FrameImage depth_resolve_image_;
  struct ReadbackBuffer {
    VkBuffer buffer{};
    VkDeviceMemory memory{};
    void* mapped=nullptr;
    VkDeviceSize size=0;
    bool coherent=false;
  } readback_;
  VkDeviceSize readback_used_=0;
  bool readback_ready_=false;
  uint64_t submissions_=0,early_submissions_=0,recordings_with_prior_submission_=0;
  uint64_t partial_readback_waits_=0,blocked_kicks_=0;
  std::array<uint64_t,3> wait_counts_{};
  std::array<std::chrono::steady_clock::duration,3> wait_time_{};
  VkQueryPool timestamps_=VK_NULL_HANDLE;
  double timestamp_ns_=0;
  uint64_t timestamp_mask_=0,gpu_busy_ticks_=0,last_gpu_end_=0;
  PFN_vkCmdWriteTimestamp write_timestamp_=nullptr;
  PFN_vkGetQueryPoolResults query_results_=nullptr;
  bool pipelined_=false;
  uint64_t reused_render_passes_=0,reused_texture_descriptors_=0;
  PFN_vkGetBufferDeviceAddress get_address_=nullptr;
  PFN_vkCmdCopyImage copy_image_=nullptr;
  PFN_vkCmdResolveImage resolve_image_=nullptr;
  PFN_vkCmdClearDepthStencilImage clear_depth_=nullptr;
  bool depth_sampling_supported_=false;
};
}
