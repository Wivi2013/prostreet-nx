#include "frame_gpu.h"
#include <algorithm>
#include <bit>
#include <cassert>
#include <cstring>
#include <map>
#include <tuple>
#include <unordered_map>

#ifdef __SWITCH__
extern "C" void RexSwitchPerfCount(uint32_t index);
#endif

namespace nfsps::native {
namespace {
constexpr VkDeviceSize kUploadBytes=32*1024*1024;
 
constexpr VkDeviceSize kKickUploadBytes=8*1024*1024;
bool Result(VkResult result,const char* operation,std::string& error) {
  if(result==VK_SUCCESS)return true;
  error=std::string(operation)+" VkResult="+std::to_string(int(result));return false;
}
template<class T> void Key(std::string& key,const T& value) {
  key.append(reinterpret_cast<const char*>(&value),sizeof(value));
}
}
struct FrameGpu::Cache {
  std::map<std::tuple<std::array<VkFormat,4>,VkFormat,VkSampleCountFlagBits>,VkRenderPass> passes;
  std::unordered_map<const NativeShader*,VkShaderModule> modules;
  std::unordered_map<std::string,VkPipeline> pipelines;
  std::map<std::string,VkSampler> samplers;
};
FrameGpu::FrameGpu(rex::ui::vulkan::VulkanDevice* device):cache_(std::make_unique<Cache>()),device_(device){}
FrameGpu::~FrameGpu(){Shutdown();}

bool FrameGpu::Initialize(std::string& error,bool overlap,bool coalesce_passes) {
  coalesce_passes_=coalesce_passes;
  const auto& f=device_->functions();const auto d=device_->device();
  const auto& properties=device_->properties();
  if(!properties.bufferDeviceAddress||!properties.shaderInt64||!properties.runtimeDescriptorArray||
      !properties.descriptorBindingPartiallyBound) {
    error="native shader device features were not enabled: bufferDeviceAddress="+std::to_string(properties.bufferDeviceAddress)+
        " shaderInt64="+std::to_string(properties.shaderInt64)+
        " runtimeDescriptorArray="+std::to_string(properties.runtimeDescriptorArray)+
        " descriptorBindingPartiallyBound="+std::to_string(properties.descriptorBindingPartiallyBound);
    return false;
  }
  const auto proc=device_->vulkan_instance()->functions().vkGetDeviceProcAddr;
  get_address_=reinterpret_cast<PFN_vkGetBufferDeviceAddress>(proc(d,"vkGetBufferDeviceAddress"));
  if(!get_address_)get_address_=reinterpret_cast<PFN_vkGetBufferDeviceAddress>(proc(d,"vkGetBufferDeviceAddressKHR"));
  copy_image_=reinterpret_cast<PFN_vkCmdCopyImage>(proc(d,"vkCmdCopyImage"));
  resolve_image_=reinterpret_cast<PFN_vkCmdResolveImage>(proc(d,"vkCmdResolveImage"));
  clear_depth_=reinterpret_cast<PFN_vkCmdClearDepthStencilImage>(proc(d,"vkCmdClearDepthStencilImage"));
  {
    VkFormatProperties depth_format{};
    device_->vulkan_instance()->functions().vkGetPhysicalDeviceFormatProperties(device_->physical_device(),
        VK_FORMAT_D24_UNORM_S8_UINT,&depth_format);
    constexpr VkFormatFeatureFlags needed=VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT|VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT|
        VK_FORMAT_FEATURE_TRANSFER_SRC_BIT|VK_FORMAT_FEATURE_TRANSFER_DST_BIT;
    depth_sampling_supported_=clear_depth_&&(depth_format.optimalTilingFeatures&needed)==needed;
  }
  write_timestamp_=reinterpret_cast<PFN_vkCmdWriteTimestamp>(proc(d,"vkCmdWriteTimestamp"));
  query_results_=reinterpret_cast<PFN_vkGetQueryPoolResults>(proc(d,"vkGetQueryPoolResults"));
  {
     
    const auto& instance=device_->vulkan_instance()->functions();
    VkPhysicalDeviceProperties physical{};
    instance.vkGetPhysicalDeviceProperties(device_->physical_device(),&physical);
    uint32_t families=0;
    instance.vkGetPhysicalDeviceQueueFamilyProperties(device_->physical_device(),&families,nullptr);
    std::vector<VkQueueFamilyProperties> family(families);
    instance.vkGetPhysicalDeviceQueueFamilyProperties(device_->physical_device(),&families,family.data());
    const uint32_t index=device_->queue_family_graphics_compute();
    const uint32_t bits=index<families?family[index].timestampValidBits:0;
    if(bits&&write_timestamp_&&query_results_&&physical.limits.timestampPeriod>0) {
      VkQueryPoolCreateInfo pool{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
      pool.queryType=VK_QUERY_TYPE_TIMESTAMP;pool.queryCount=4;
      if(f.vkCreateQueryPool(d,&pool,nullptr,&timestamps_)!=VK_SUCCESS)timestamps_=VK_NULL_HANDLE;
      timestamp_ns_=physical.limits.timestampPeriod;
      timestamp_mask_=bits>=64?~uint64_t(0):(uint64_t(1)<<bits)-1;
    }
  }
  if(!get_address_||!copy_image_||!resolve_image_){error="native required Vulkan device entry points missing";return false;}
   
  VkBufferCreateInfo buffer{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
  buffer.size=kUploadBytes;buffer.usage=VK_BUFFER_USAGE_VERTEX_BUFFER_BIT|VK_BUFFER_USAGE_INDEX_BUFFER_BIT|
      VK_BUFFER_USAGE_TRANSFER_SRC_BIT|VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT|VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
  if(!Result(f.vkCreateBuffer(d,&buffer,nullptr,&upload_),"native upload buffer",error))return false;
  VkMemoryRequirements req{};f.vkGetBufferMemoryRequirements(d,upload_,&req);
  uint32_t types=req.memoryTypeBits&device_->memory_types().host_visible;
  if(!types){error="native upload has no host-visible memory type";return false;}
  if(types&device_->memory_types().host_coherent)types&=device_->memory_types().host_coherent;
  const uint32_t type=std::countr_zero(types);coherent_=(device_->memory_types().host_coherent&(1u<<type))!=0;
  VkMemoryAllocateFlagsInfo flags{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO};flags.flags=VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT;
  VkMemoryAllocateInfo allocation{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
  allocation.pNext=&flags;allocation.allocationSize=req.size;allocation.memoryTypeIndex=type;
  allocation_size_=req.size;
  if(!Result(f.vkAllocateMemory(d,&allocation,nullptr,&upload_memory_),"native upload memory",error)||
     !Result(f.vkBindBufferMemory(d,upload_,upload_memory_,0),"native upload bind",error)||
     !Result(f.vkMapMemory(d,upload_memory_,0,VK_WHOLE_SIZE,0,reinterpret_cast<void**>(&mapped_)),"native upload map",error))return false;
  VkBufferDeviceAddressInfo address{VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO};address.buffer=upload_;
  upload_address_=get_address_(d,&address);
  if(!upload_address_){error="native upload device address is zero";return false;}
  constexpr VkShaderStageFlags stages=VK_SHADER_STAGE_VERTEX_BIT|VK_SHADER_STAGE_FRAGMENT_BIT;
  for(uint32_t set=0;set<5;++set) {
    VkDescriptorSetLayoutBinding bindings[3]{};VkDescriptorBindingFlags binding_flags[3]{};
    const uint32_t count=set==4?3:1;
    for(uint32_t b=0;b<count;++b) {
      bindings[b]={b,set==4?VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC:set==3?VK_DESCRIPTOR_TYPE_SAMPLER:VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
          set==4?1u:256u,stages,nullptr};
      binding_flags[b]=set==4?0:VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT;
    }
    VkDescriptorSetLayoutBindingFlagsCreateInfo flags_info{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO};
    flags_info.bindingCount=count;flags_info.pBindingFlags=binding_flags;
    VkDescriptorSetLayoutCreateInfo info{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    info.pNext=&flags_info;info.bindingCount=count;info.pBindings=bindings;
    if(!Result(f.vkCreateDescriptorSetLayout(d,&info,nullptr,&set_layouts_[set]),"native descriptor layout",error))return false;
  }
  VkPushConstantRange push{stages,0,24};
  VkPipelineLayoutCreateInfo layout{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
  layout.setLayoutCount=5;layout.pSetLayouts=set_layouts_.data();layout.pushConstantRangeCount=1;layout.pPushConstantRanges=&push;
  if(!Result(f.vkCreatePipelineLayout(d,&layout,nullptr,&layout_),"native pipeline layout",error))return false;
  if(!InitializeBatch(batches_[0],error))return false;
  if(overlap) {
    std::string setup_error;
    overlap_enabled_=InitializeBatch(batches_[1],setup_error);
    if(!overlap_enabled_)DestroyBatch(batches_[1]);
  }
  return true;
}
bool FrameGpu::InitializeBatch(Batch& batch,std::string& error) {
  const auto& f=device_->functions();const auto d=device_->device();
  VkCommandPoolCreateInfo pool{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
  pool.flags=VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
  pool.queueFamilyIndex=device_->queue_family_graphics_compute();
  if(!Result(f.vkCreateCommandPool(d,&pool,nullptr,&batch.pool),"native command pool",error))return false;
  VkCommandBufferAllocateInfo commands{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
  commands.commandPool=batch.pool;commands.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY;commands.commandBufferCount=1;
  if(!Result(f.vkAllocateCommandBuffers(d,&commands,&batch.command),"native command buffer",error))return false;
  VkFenceCreateInfo fence{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
  if(!Result(f.vkCreateFence(d,&fence,nullptr,&batch.fence),"native fence",error))return false;
   

  VkDescriptorPoolSize sizes[]={{VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,3*256*kDrawCapacity},
      {VK_DESCRIPTOR_TYPE_SAMPLER,256*kDrawCapacity},{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,3*kDrawCapacity}};
  VkDescriptorPoolCreateInfo descriptor_pool{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
  descriptor_pool.maxSets=5*kDrawCapacity;descriptor_pool.poolSizeCount=3;descriptor_pool.pPoolSizes=sizes;
  return Result(f.vkCreateDescriptorPool(d,&descriptor_pool,nullptr,&batch.descriptors),"native descriptor pool",error);
}
bool FrameGpu::Begin(std::string& error) {
  auto& batch=Active();
  if(batch.recording)return true;
  assert(!batch.in_flight);
  const auto& f=device_->functions();
  VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};begin.flags=VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
  if(!Result(f.vkBeginCommandBuffer(batch.command,&begin),"native begin commands",error))return false;
  batch.recording=true;
  if(batches_[1-active_].in_flight) {
     

    VkMemoryBarrier barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    barrier.srcAccessMask=VK_ACCESS_MEMORY_WRITE_BIT;
    barrier.dstAccessMask=VK_ACCESS_MEMORY_READ_BIT|VK_ACCESS_MEMORY_WRITE_BIT;
    f.vkCmdPipelineBarrier(batch.command,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                          0,1,&barrier,0,nullptr,0,nullptr);
    ++recordings_with_prior_submission_;
  }
  if(timestamps_) {
    const uint32_t query=uint32_t(&batch-batches_.data())*2;
    f.vkCmdResetQueryPool(batch.command,timestamps_,query,2);
    write_timestamp_(batch.command,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,timestamps_,query);
    batch.timed=true;
  }
  return true;
}
bool FrameGpu::BatchTime(Batch& batch,uint64_t& begin,uint64_t& end) {
  if(!batch.timed)return false;
  batch.timed=false;
  uint64_t ticks[2]{};
  const uint32_t query=uint32_t(&batch-batches_.data())*2;
  if(query_results_(device_->device(),timestamps_,query,2,sizeof(ticks),ticks,sizeof(uint64_t),
                    VK_QUERY_RESULT_64_BIT)!=VK_SUCCESS)return false;
  begin=ticks[0]&timestamp_mask_;end=ticks[1]&timestamp_mask_;
  return end>=begin;
}
void FrameGpu::AddGpuTime(uint64_t begin,uint64_t end) {
   
  if(begin<last_gpu_end_)begin=last_gpu_end_;
  if(end>begin)gpu_busy_ticks_+=end-begin;
  if(end>last_gpu_end_)last_gpu_end_=end;
}
VkDeviceSize FrameGpu::UploadAlignment() const {
  return std::max<VkDeviceSize>(256,device_->properties().minUniformBufferOffsetAlignment);
}
bool FrameGpu::Upload(std::span<const uint8_t> bytes,FrameBufferSlice& slice,std::string& error) {
  auto& batch=Active();
  const auto alignment=UploadAlignment();
  const auto offset=(batch.upload_used+alignment-1)&~(alignment-1);
   

  const VkDeviceSize limit=batch.upload_limit?batch.upload_limit:kUploadBytes;
  if(offset>limit||bytes.size()>limit-offset) {
    error="native upload batch exceeds 32 MiB; submission boundary required";return false;
  }
  std::memcpy(mapped_+offset,bytes.data(),bytes.size());batch.upload_used=offset+bytes.size();
  slice={upload_,offset,upload_address_+offset};return true;
}
uint8_t* FrameGpu::UploadReserve(size_t size,FrameBufferSlice& slice,std::string& error) {
  auto& batch=Active();
  const auto alignment=UploadAlignment();
  const auto offset=(batch.upload_used+alignment-1)&~(alignment-1);
  const VkDeviceSize limit=batch.upload_limit?batch.upload_limit:kUploadBytes;
  if(offset>limit||size>limit-offset) {
    error="native upload batch exceeds 32 MiB; submission boundary required";return nullptr;
  }
  batch.upload_used=offset+size;
  slice={upload_,offset,upload_address_+offset};return mapped_+offset;
}
VkDeviceSize FrameGpu::UploadBytesRemaining() const {
  const auto& batch=Active();
  const auto alignment=UploadAlignment();
  const auto offset=(batch.upload_used+alignment-1)&~(alignment-1);
  const VkDeviceSize limit=batch.upload_limit?batch.upload_limit:kUploadBytes;
  return offset<limit?limit-offset:0;
}
bool FrameGpu::UploadConstants(uint32_t bank,std::span<const uint8_t> bytes,FrameBufferSlice& slice,
    std::string& error) {
  auto& constants=Active().constants;
  if(bank>=constants.size()||bytes.empty()||bytes.size()>constants[bank].bytes.size()) {
    error="native constant bank upload range invalid";return false;
  }
  auto& previous=constants[bank];
  if(previous.size==bytes.size()&&std::memcmp(previous.bytes.data(),bytes.data(),bytes.size())==0) {
    slice=previous.slice;
    constant_bytes_saved_+=bytes.size();
    return true;
  }
  if(!Upload(bytes,slice,error))return false;
  std::memcpy(previous.bytes.data(),bytes.data(),bytes.size());
  previous.size=bytes.size();
  previous.slice=slice;
  return true;
}
bool FrameGpu::Submit(Batch& batch,std::string& error) {
  if(!batch.recording)return true;
  EndRenderPass(batch);
  const auto& f=device_->functions();const auto d=device_->device();
  if(batch.readback_recorded) {
    VkMemoryBarrier barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    barrier.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;barrier.dstAccessMask=VK_ACCESS_HOST_READ_BIT;
    f.vkCmdPipelineBarrier(batch.command,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_HOST_BIT,
                          0,1,&barrier,0,nullptr,0,nullptr);
  }
  if(batch.timed)write_timestamp_(batch.command,VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,timestamps_,
                                  uint32_t(&batch-batches_.data())*2+1);
  if(!Result(f.vkEndCommandBuffer(batch.command),"native end commands",error))return false;
  batch.recording=false;
  if(!coherent_&&batch.upload_used!=batch.upload_begin) {
    const auto atom=device_->properties().nonCoherentAtomSize;
    const auto end=std::min(allocation_size_,(batch.upload_used+atom-1)&~(atom-1));
    VkMappedMemoryRange range{VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE};
    range.memory=upload_memory_;range.offset=batch.upload_begin;range.size=end-batch.upload_begin;
    if(!Result(f.vkFlushMappedMemoryRanges(d,1,&range),"native upload flush",error))return false;
  }
  VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
  submit.commandBufferCount=1;submit.pCommandBuffers=&batch.command;
  auto queue=device_->AcquireQueue(device_->queue_family_graphics_compute(),0);
  if(!Result(f.vkQueueSubmit(queue.queue(),1,&submit,batch.fence),"native queue submit",error))return false;
  batch.in_flight=true;
  ++submissions_;
#ifdef __SWITCH__
  RexSwitchPerfCount(7);
#endif
  return true;
}
bool FrameGpu::Recycle(Batch& batch,std::string& error) {
  const auto& f=device_->functions();const auto d=device_->device();
  if(!Result(f.vkResetCommandPool(d,batch.pool,0),"native command pool reset",error)||
     !Result(f.vkResetDescriptorPool(d,batch.descriptors,0),"native descriptors reset",error))return false;
  for(auto framebuffer:batch.framebuffers)f.vkDestroyFramebuffer(d,framebuffer,nullptr);
  batch.framebuffers.clear();
  batch.constant_descriptors={};
  for(auto& entry:batch.texture_descriptors)entry.sets[0]={};
  return true;
}
bool FrameGpu::Retire(Batch& batch,bool wait,std::string& error) {
  if(!batch.in_flight)return true;
  const auto& f=device_->functions();const auto d=device_->device();
  if(wait&&!Result(f.vkWaitForFences(d,1,&batch.fence,VK_TRUE,10'000'000'000ull),"native submission wait",error))return false;
  batch.in_flight=false;
  uint64_t begin=0,end=0;
  if(BatchTime(batch,begin,end))AddGpuTime(begin,end);
  if(!Result(f.vkResetFences(d,1,&batch.fence),"native fence reset",error))return false;
  return Recycle(batch,error);
}
bool FrameGpu::KickIfUseful(std::string& error) {
   

  bool kicked=false;
  return Kick(error,24,false,kicked);
}
bool FrameGpu::Kick(std::string& error,uint32_t min_draws,bool wait_for_previous,bool& kicked) {
  kicked=false;
  auto& batch=Active();
  auto& next=batches_[1-active_];
  if(!overlap_enabled_||!batch.recording||batch.draws<min_draws)return true;
  if(next.in_flight) {
     
    if(!pipelined_)return true;
    const auto& f=device_->functions();
    const VkResult status=f.vkGetFenceStatus(device_->device(),next.fence);
    if(status!=VK_SUCCESS&&status!=VK_NOT_READY)return Result(status,"native fence status",error);
    if(status==VK_NOT_READY&&!wait_for_previous){++blocked_kicks_;return true;}
    const auto wait_start=std::chrono::steady_clock::now();
    if(!Retire(next,status==VK_NOT_READY,error))return false;
    if(status==VK_NOT_READY){++wait_counts_[0];wait_time_[0]+=std::chrono::steady_clock::now()-wait_start;}
  }
   

  const auto alignment=std::max(UploadAlignment(),device_->properties().nonCoherentAtomSize);
  const VkDeviceSize end=std::min(kUploadBytes,(batch.upload_used+alignment-1)&~(alignment-1));
  const VkDeviceSize head=batch.upload_begin&~(alignment-1);
  VkDeviceSize begin=0,limit=0;
  if(kUploadBytes-end>=kKickUploadBytes&&kUploadBytes-end>=head) {begin=end;limit=kUploadBytes;}
  else if(head>=kKickUploadBytes) {begin=0;limit=head;}
  else {++blocked_kicks_;return true;}
  if(!Submit(batch,error))return false;
  next.upload_begin=next.upload_used=begin;next.upload_limit=limit;
  next.draws=0;next.readback_recorded=false;
  for(auto& upload:next.constants)upload.size=0;
  active_=1-active_;
  ++early_submissions_;
  kicked=true;
  return true;
}
bool FrameGpu::Finish(std::string& error) {
  if(!Submit(Active(),error))return false;
  std::array<VkFence,2> fences{};
  std::array<Batch*,2> submitted{};
  uint32_t count=0;
  for(auto& batch:batches_)if(batch.in_flight) {
    fences[count]=batch.fence;
    submitted[count++]=&batch;
  }
  if(count) {
    const auto& f=device_->functions();const auto d=device_->device();
     
    const auto wait_start=std::chrono::steady_clock::now();
    if(!Result(f.vkWaitForFences(d,count,fences.data(),VK_TRUE,10'000'000'000ull),"native submission wait",error))return false;
    ++wait_counts_[2];wait_time_[2]+=std::chrono::steady_clock::now()-wait_start;
    for(auto* batch:std::span(submitted).first(count))batch->in_flight=false;
    std::array<std::pair<uint64_t,uint64_t>,2> times{};
    uint32_t timed=0;
    for(auto* batch:std::span(submitted).first(count))
      if(BatchTime(*batch,times[timed].first,times[timed].second))++timed;
    if(timed==2&&times[1].first<times[0].first)std::swap(times[0],times[1]);
    for(uint32_t i=0;i<timed;++i)AddGpuTime(times[i].first,times[i].second);
    if(!Result(f.vkResetFences(d,count,fences.data()),"native fence reset",error))return false;
    for(auto* batch:std::span(submitted).first(count))if(!Recycle(*batch,error))return false;
  }
  for(auto& batch:batches_) {
    batch.upload_begin=batch.upload_used=batch.upload_limit=0;
    batch.draws=0;batch.readback_recorded=false;
    for(auto& upload:batch.constants)upload.size=0;
  }
  active_=0;
  return true;
}
bool FrameGpu::CreateImage(uint32_t width,uint32_t height,uint32_t mips,VkFormat format,
    VkImageAspectFlags aspect,FrameImage& image,std::string& error,bool attachment,VkSampleCountFlagBits samples,
    VkImageViewType view_type,uint32_t depth,VkComponentMapping components) {
  const bool volume=view_type==VK_IMAGE_VIEW_TYPE_3D,cube=view_type==VK_IMAGE_VIEW_TYPE_CUBE;
  if(image.image||!width||!height||!depth||std::max({width,height,depth})>2048||!mips||
     mips>uint32_t(std::bit_width(std::max({width,height,depth})))||
     (!volume&&depth!=1)||(cube&&width!=height)||
     ((volume||cube)&&(attachment||aspect!=VK_IMAGE_ASPECT_COLOR_BIT||samples!=VK_SAMPLE_COUNT_1_BIT))) {
    error="native image dimensions/owner invalid";return false;
  }
  VkImageCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
  info.imageType=volume?VK_IMAGE_TYPE_3D:VK_IMAGE_TYPE_2D;info.format=format;
  info.flags=cube?VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT:0;
  info.extent={width,height,depth};info.mipLevels=mips;info.arrayLayers=cube?6:1;info.samples=samples;
  info.tiling=VK_IMAGE_TILING_OPTIMAL;info.usage=VK_IMAGE_USAGE_SAMPLED_BIT|VK_IMAGE_USAGE_TRANSFER_SRC_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT;
  if(aspect&VK_IMAGE_ASPECT_DEPTH_BIT)info.usage|=VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
  else if(attachment)info.usage|=VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
  if(!rex::ui::vulkan::util::CreateDedicatedAllocationImage(device_,info,rex::ui::vulkan::util::MemoryPurpose::kDeviceLocal,image.image,image.memory)) {
    error="native image allocation failed";return false;
  }
  image.width=width;image.height=height;image.mips=mips;image.format=format;image.aspect=aspect;image.samples=samples;
  image.view_type=view_type;image.layers=info.arrayLayers;
  VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};view.image=image.image;
  view.viewType=view_type;view.format=format;view.components=components;
  view.subresourceRange={aspect,0,mips,0,image.layers};
  if(!Result(device_->functions().vkCreateImageView(device_->device(),&view,nullptr,&image.view),"native image view",error)){DestroyImage(image);return false;}
  return true;
}
void FrameGpu::DestroyImage(FrameImage& image) {
  const auto& f=device_->functions();const auto d=device_->device();
  if(image.view)f.vkDestroyImageView(d,image.view,nullptr);
  if(image.image)f.vkDestroyImage(d,image.image,nullptr);
  if(image.memory)f.vkFreeMemory(d,image.memory,nullptr);image={};
}
void FrameGpu::Transition(FrameImage& image,VkImageLayout layout) {
  if(image.layout==layout)return;
  EndRenderPass(Active());
  VkImageMemoryBarrier barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
  barrier.srcAccessMask=image.layout==VK_IMAGE_LAYOUT_UNDEFINED?0:VK_ACCESS_MEMORY_READ_BIT|VK_ACCESS_MEMORY_WRITE_BIT;
  barrier.dstAccessMask=VK_ACCESS_MEMORY_READ_BIT|VK_ACCESS_MEMORY_WRITE_BIT;
  barrier.oldLayout=image.layout;barrier.newLayout=layout;
  barrier.srcQueueFamilyIndex=barrier.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;
  barrier.image=image.image;barrier.subresourceRange={image.aspect,0,image.mips,0,image.layers};
  device_->functions().vkCmdPipelineBarrier(Active().command,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,0,0,nullptr,0,nullptr,1,&barrier);
  image.layout=layout;
}
bool FrameGpu::UploadImage(FrameImage& image,std::span<const uint8_t> bytes,
    std::span<const VkBufferImageCopy> regions,std::string& error) {
  FrameBufferSlice slice;
  if(!Upload(bytes,slice,error)||!Begin(error))return false;
  EndRenderPass(Active());
  std::vector<VkBufferImageCopy> copies(regions.begin(),regions.end());
  for(auto& copy:copies)copy.bufferOffset+=slice.offset;
  Transition(image,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
  device_->functions().vkCmdCopyBufferToImage(Active().command,upload_,image.image,image.layout,uint32_t(copies.size()),copies.data());
  Transition(image,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);return true;
}
VkSampler FrameGpu::Sampler(const VkSamplerCreateInfo& info,std::string& error) {
   

  std::string key;Key(key,info.magFilter);Key(key,info.minFilter);Key(key,info.mipmapMode);
  Key(key,info.addressModeU);Key(key,info.addressModeV);Key(key,info.addressModeW);
  Key(key,info.mipLodBias);Key(key,info.minLod);Key(key,info.maxLod);Key(key,info.borderColor);
  if(auto i=cache_->samplers.find(key);i!=cache_->samplers.end())return i->second;
  if(cache_->samplers.size()>=256){error="native sampler cache limit";return VK_NULL_HANDLE;}
  VkSampler sampler{};
  if(!Result(device_->functions().vkCreateSampler(device_->device(),&info,nullptr,&sampler),"native sampler",error))return VK_NULL_HANDLE;
  cache_->samplers.emplace(key,sampler);return sampler;
}
VkRenderPass FrameGpu::Pass(std::span<FrameImage* const> colors,FrameImage* depth,std::string& error) {
  const auto samples=colors.empty()?depth->samples:colors.back()->samples;
  std::array<VkFormat,4> formats{};
  for(size_t i=0;i<colors.size();++i) {
    if(!colors[i])continue;
    if(colors[i]->samples!=samples){error="native color attachment sample counts disagree";return VK_NULL_HANDLE;}
    formats[i]=colors[i]->format;
  }
  if(depth&&depth->samples!=samples){error="native depth attachment sample count disagrees";return VK_NULL_HANDLE;}
  const auto key=std::make_tuple(formats,depth?depth->format:VK_FORMAT_UNDEFINED,samples);
  if(auto i=cache_->passes.find(key);i!=cache_->passes.end())return i->second;
  VkAttachmentDescription attachments[5]{};uint32_t count=0;
  VkAttachmentReference color_refs[4]{},depth_ref{};
  auto add=[&](FrameImage& image,VkAttachmentReference& ref,VkImageLayout layout) {
    ref={count,layout};auto& a=attachments[count++];a.format=image.format;a.samples=image.samples;
    a.loadOp=a.stencilLoadOp=VK_ATTACHMENT_LOAD_OP_LOAD;a.storeOp=a.stencilStoreOp=VK_ATTACHMENT_STORE_OP_STORE;
    a.initialLayout=a.finalLayout=layout;
  };
  for(size_t i=0;i<colors.size();++i) {
     
    if(colors[i])add(*colors[i],color_refs[i],VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    else color_refs[i]={VK_ATTACHMENT_UNUSED,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
  }
  if(depth)add(*depth,depth_ref,VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
  VkSubpassDescription subpass{};subpass.pipelineBindPoint=VK_PIPELINE_BIND_POINT_GRAPHICS;
  subpass.colorAttachmentCount=uint32_t(colors.size());subpass.pColorAttachments=color_refs;
  if(depth)subpass.pDepthStencilAttachment=&depth_ref;
   
  VkSubpassDependency dependencies[2]{};
  dependencies[0]={VK_SUBPASS_EXTERNAL,0,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,VK_PIPELINE_STAGE_ALL_GRAPHICS_BIT,
      VK_ACCESS_MEMORY_WRITE_BIT,VK_ACCESS_COLOR_ATTACHMENT_READ_BIT|VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT|
      VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT|VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,VK_DEPENDENCY_BY_REGION_BIT};
  dependencies[1]={0,VK_SUBPASS_EXTERNAL,VK_PIPELINE_STAGE_ALL_GRAPHICS_BIT,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
      VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT|VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,VK_ACCESS_MEMORY_READ_BIT|VK_ACCESS_MEMORY_WRITE_BIT,0};
  VkRenderPassCreateInfo info{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};info.attachmentCount=count;info.pAttachments=attachments;
  info.subpassCount=1;info.pSubpasses=&subpass;info.dependencyCount=2;info.pDependencies=dependencies;
  VkRenderPass pass{};
  if(!Result(device_->functions().vkCreateRenderPass(device_->device(),&info,nullptr,&pass),"native render pass",error))return VK_NULL_HANDLE;
  cache_->passes.emplace(key,pass);return pass;
}
bool FrameGpu::OpenRenderPass(VkRenderPass pass,std::span<FrameImage* const> colors,
                              FrameImage* depth,std::string& error) {
  std::array<VkImageView,5> views{};
  uint32_t count=0;
  VkExtent2D extent{UINT32_MAX,UINT32_MAX};
  const auto add=[&](const FrameImage& image) {
    views[count++]=image.view;
    extent.width=std::min(extent.width,image.width);
    extent.height=std::min(extent.height,image.height);
  };
  for(auto* color:colors)if(color)add(*color);
  if(depth)add(*depth);
  auto& batch=Active();
  if(batch.open_pass==pass&&batch.open_views==views) {
    ++reused_render_passes_;
    return true;
  }
  EndRenderPass(batch);
  VkFramebufferCreateInfo info{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};info.renderPass=pass;
  info.attachmentCount=count;info.pAttachments=views.data();info.width=extent.width;info.height=extent.height;info.layers=1;
  VkFramebuffer framebuffer{};
  if(!Result(device_->functions().vkCreateFramebuffer(device_->device(),&info,nullptr,&framebuffer),"native framebuffer",error))return false;
  batch.framebuffers.push_back(framebuffer);
  batch.open_pass=pass;
  batch.open_views=views;
  VkRenderPassBeginInfo begin{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};begin.renderPass=pass;begin.framebuffer=framebuffer;
  begin.renderArea.extent=extent;
  device_->functions().vkCmdBeginRenderPass(batch.command,&begin,VK_SUBPASS_CONTENTS_INLINE);
  return true;
}
void FrameGpu::EndRenderPass(Batch& batch) {
  if(!batch.open_pass)return;
  device_->functions().vkCmdEndRenderPass(batch.command);
  batch.open_pass={};
}
VkShaderModule FrameGpu::Module(const NativeShader& shader,std::string& error) {
  if(auto i=cache_->modules.find(&shader);i!=cache_->modules.end())return i->second;
  VkShaderModuleCreateInfo info{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};info.codeSize=shader.spirv.size()*4;info.pCode=shader.spirv.data();
  VkShaderModule module{};
  if(!Result(device_->functions().vkCreateShaderModule(device_->device(),&info,nullptr,&module),"native shader module",error))return VK_NULL_HANDLE;
  cache_->modules.emplace(&shader,module);return module;
}
VkPipeline FrameGpu::Pipeline(const FrameDraw& draw,VkRenderPass pass,uint32_t color_count,
                              VkSampleCountFlagBits sample_count,std::string& error) {
  std::string key;
  Key(key,draw.vertex);Key(key,draw.pixel);Key(key,pass);Key(key,draw.topology);Key(key,draw.specialization);
  Key(key,draw.cull);Key(key,draw.front);
  for(uint32_t i=0;i<color_count;++i)Key(key,draw.blends[i]);
  const auto& ds=draw.depth_state;
  Key(key,ds.depthTestEnable);Key(key,ds.depthWriteEnable);Key(key,ds.depthCompareOp);Key(key,ds.stencilTestEnable);
  Key(key,ds.front);Key(key,ds.back);
  Key(key,draw.bindings.size());for(const auto& b:draw.bindings){Key(key,b.binding);Key(key,b.stride);Key(key,b.inputRate);}
  Key(key,draw.attributes.size());for(const auto& a:draw.attributes){Key(key,a.location);Key(key,a.binding);Key(key,a.format);Key(key,a.offset);}
  if(auto i=cache_->pipelines.find(key);i!=cache_->pipelines.end())return i->second;
  if(cache_->pipelines.size()>=2048){error="native pipeline cache limit";return VK_NULL_HANDLE;}
  VkPipelineShaderStageCreateInfo stages[2]{};uint32_t stage_count=draw.pixel?2:1;
  VkSpecializationMapEntry map{0,0,4};VkSpecializationInfo spec{1,&map,4,&draw.specialization};
  for(uint32_t s=0;s<stage_count;++s) {
    stages[s].sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[s].stage=s?VK_SHADER_STAGE_FRAGMENT_BIT:VK_SHADER_STAGE_VERTEX_BIT;
    stages[s].module=Module(s?*draw.pixel:*draw.vertex,error);stages[s].pName="main";stages[s].pSpecializationInfo=&spec;
    if(!stages[s].module)return VK_NULL_HANDLE;
  }
  VkPipelineVertexInputStateCreateInfo vertex{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
  vertex.vertexBindingDescriptionCount=uint32_t(draw.bindings.size());vertex.pVertexBindingDescriptions=draw.bindings.data();
  vertex.vertexAttributeDescriptionCount=uint32_t(draw.attributes.size());vertex.pVertexAttributeDescriptions=draw.attributes.data();
  VkPipelineInputAssemblyStateCreateInfo assembly{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};assembly.topology=draw.topology;
  VkPipelineViewportStateCreateInfo viewport{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};viewport.viewportCount=viewport.scissorCount=1;
  VkPipelineRasterizationStateCreateInfo raster{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
  raster.polygonMode=VK_POLYGON_MODE_FILL;raster.cullMode=draw.cull;raster.frontFace=draw.front;raster.lineWidth=1;
  VkPipelineMultisampleStateCreateInfo samples{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};samples.rasterizationSamples=sample_count;
  VkPipelineColorBlendStateCreateInfo blend{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
  blend.attachmentCount=color_count;blend.pAttachments=draw.blends.data();std::memcpy(blend.blendConstants,draw.blend_constants,16);
  VkDynamicState dynamic[]={VK_DYNAMIC_STATE_VIEWPORT,VK_DYNAMIC_STATE_SCISSOR,VK_DYNAMIC_STATE_BLEND_CONSTANTS};
  VkPipelineDynamicStateCreateInfo dynamics{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};dynamics.dynamicStateCount=3;dynamics.pDynamicStates=dynamic;
  VkGraphicsPipelineCreateInfo info{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
  info.stageCount=stage_count;info.pStages=stages;info.pVertexInputState=&vertex;info.pInputAssemblyState=&assembly;
  info.pViewportState=&viewport;info.pRasterizationState=&raster;info.pMultisampleState=&samples;
  info.pDepthStencilState=&ds;info.pColorBlendState=&blend;info.pDynamicState=&dynamics;info.layout=layout_;info.renderPass=pass;
  VkPipeline pipeline{};
  const auto result=device_->functions().vkCreateGraphicsPipelines(device_->device(),VK_NULL_HANDLE,1,&info,nullptr,&pipeline);
  if(!Result(result,"native draw pipeline",error)) {
    if(pipeline)device_->functions().vkDestroyPipeline(device_->device(),pipeline,nullptr);return VK_NULL_HANDLE;
  }
  cache_->pipelines.emplace(key,pipeline);return pipeline;
}
bool FrameGpu::Descriptors(const FrameDraw& draw,std::array<VkDescriptorSet,5>& sets,
                           std::array<uint32_t,3>& offsets,std::string& error) {
  const auto& f=device_->functions();const auto d=device_->device();
  auto& batch=Active();
  VkDescriptorSetAllocateInfo allocation{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
  allocation.descriptorPool=batch.descriptors;
  constexpr std::array<VkDeviceSize,3> sizes{4096,4096,512};
  const uint64_t addresses[]={draw.constants.vertex,draw.constants.pixel,draw.constants.shared};
  for(uint32_t i=0;i<sizes.size();++i) {
    const uint64_t offset=addresses[i]?addresses[i]-upload_address_:0;
    if(offset>kUploadBytes-sizes[i]||offset%UploadAlignment()){error="native constant buffer range invalid";return false;}
    offsets[i]=uint32_t(offset);
  }
  if(!batch.constant_descriptors) {
    allocation.descriptorSetCount=1;allocation.pSetLayouts=&set_layouts_[4];
    if(!Result(f.vkAllocateDescriptorSets(d,&allocation,&batch.constant_descriptors),"native constant descriptor set",error))return false;
    std::array<VkDescriptorBufferInfo,3> buffers{};
    std::array<VkWriteDescriptorSet,3> writes{};
    for(uint32_t i=0;i<sizes.size();++i) {
      buffers[i]={upload_,0,sizes[i]};
      auto& write=writes[i];
      write={VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};write.dstSet=batch.constant_descriptors;write.dstBinding=i;
      write.descriptorCount=1;write.descriptorType=VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;write.pBufferInfo=&buffers[i];
    }
    f.vkUpdateDescriptorSets(d,uint32_t(writes.size()),writes.data(),0,nullptr);
  }
  sets[4]=batch.constant_descriptors;
  std::array<TextureDescriptorBinding,16> bindings{};
  size_t hash=0;
  for(uint32_t i=0;i<16;++i) {
    if(!draw.textures[i])continue;
    if(!draw.samplers[i]){error="native texture has no sampler";return false;}
    const auto view_type=draw.textures[i]->view_type;
    const uint8_t image_set=view_type==VK_IMAGE_VIEW_TYPE_3D?1:view_type==VK_IMAGE_VIEW_TYPE_CUBE?2:0;
    auto& binding=bindings[i];
    binding={draw.textures[i]->view,draw.samplers[i],image_set};
    hash^=std::hash<VkImageView>{}(binding.view)+0x9E3779B9u+(hash<<6)+(hash>>2)+(i<<2)+image_set;
    hash^=std::hash<VkSampler>{}(binding.sampler)+0x9E3779B9u+(hash<<6)+(hash>>2);
  }
  auto& cached=batch.texture_descriptors[hash%batch.texture_descriptors.size()];
  if(cached.sets[0]&&cached.bindings==bindings) {
    std::copy(cached.sets.begin(),cached.sets.end(),sets.begin());
    ++reused_texture_descriptors_;
    return true;
  }
  allocation.descriptorSetCount=4;allocation.pSetLayouts=set_layouts_.data();
  if(!Result(f.vkAllocateDescriptorSets(d,&allocation,sets.data()),"native texture descriptor sets",error))return false;
  VkDescriptorImageInfo images[16]{},samplers[16]{};
  std::array<VkWriteDescriptorSet,32> writes{};
  uint32_t count=0;
  for(uint32_t i=0;i<bindings.size();++i) {
    const auto& binding=bindings[i];
    if(!binding.view)continue;
    images[i]={VK_NULL_HANDLE,binding.view,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    samplers[i].sampler=binding.sampler;
    for(uint32_t kind=0;kind<2;++kind) {
      auto& w=writes[count++];
      w={VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};w.dstSet=sets[kind?3:binding.image_set];
      w.dstArrayElement=i;w.descriptorCount=1;w.descriptorType=kind?VK_DESCRIPTOR_TYPE_SAMPLER:VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
      w.pImageInfo=kind?&samplers[i]:&images[i];
    }
  }
  if(count)f.vkUpdateDescriptorSets(d,count,writes.data(),0,nullptr);
  cached.bindings=bindings;
  std::copy_n(sets.begin(),cached.sets.size(),cached.sets.begin());
  return true;
}
bool FrameGpu::Draw(const FrameDraw& draw,std::string& error) {
  std::span<FrameImage* const> colors=draw.colors;
  while(!colors.empty()&&!colors.back())colors=colors.first(colors.size()-1);
  if(!draw.vertex||(colors.empty()&&!draw.depth)||draw.bindings.size()!=draw.vertices.size()||draw.attributes.size()>16) {
    error="native draw plan invalid";return false;
  }
  if(colors.size()>1&&!device_->properties().independentBlend) {
    error="native multiple color targets require independent blending";return false;
  }
  for(size_t i=0;i<colors.size();++i)if(colors[i]&&
      std::find(colors.begin(),colors.begin()+i,colors[i])!=colors.begin()+i) {
    error="native draw binds the same color target twice";return false;
  }
  for(auto* texture:draw.textures)if(texture&&(texture==draw.depth||
      std::find(colors.begin(),colors.end(),texture)!=colors.end())) {
    error="native attachment feedback requires a separate snapshot";return false;
  }
  if(!Begin(error))return false;
  for(auto* texture:draw.textures)if(texture)Transition(*texture,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
  for(auto* color:colors)if(color)Transition(*color,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
  if(draw.depth)Transition(*draw.depth,VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
  const auto pass=Pass(colors,draw.depth,error);if(!pass)return false;
  const auto samples=colors.empty()?draw.depth->samples:colors.back()->samples;
  const auto pipeline=Pipeline(draw,pass,uint32_t(colors.size()),samples,error);if(!pipeline)return false;
  std::array<VkDescriptorSet,5> sets{};
  std::array<uint32_t,3> offsets{};
  if(!Descriptors(draw,sets,offsets,error)||!OpenRenderPass(pass,colors,draw.depth,error))return false;
  const auto& f=device_->functions();
  f.vkCmdBindPipeline(Active().command,VK_PIPELINE_BIND_POINT_GRAPHICS,pipeline);
  f.vkCmdBindDescriptorSets(Active().command,VK_PIPELINE_BIND_POINT_GRAPHICS,layout_,0,5,sets.data(),uint32_t(offsets.size()),offsets.data());
  f.vkCmdPushConstants(Active().command,layout_,VK_SHADER_STAGE_VERTEX_BIT|VK_SHADER_STAGE_FRAGMENT_BIT,0,24,&draw.constants);
  f.vkCmdSetViewport(Active().command,0,1,&draw.viewport);f.vkCmdSetScissor(Active().command,0,1,&draw.scissor);
  f.vkCmdSetBlendConstants(Active().command,draw.blend_constants);
  for(uint32_t b=0;b<draw.vertices.size();++b) {
    const auto& slice=draw.vertices[b];f.vkCmdBindVertexBuffers(Active().command,draw.bindings[b].binding,1,&slice.buffer,&slice.offset);
  }
  if(draw.indices.buffer) {
    f.vkCmdBindIndexBuffer(Active().command,draw.indices.buffer,draw.indices.offset,VK_INDEX_TYPE_UINT32);
    f.vkCmdDrawIndexed(Active().command,draw.count,1,0,0,0);
  } else f.vkCmdDraw(Active().command,draw.count,1,0,0);
  if(!coalesce_passes_)EndRenderPass(Active());
  ++Active().draws;
  return true;
}
bool FrameGpu::Clear(FrameImage* color,FrameImage* depth,const float rgba[4],float z,uint32_t stencil,
    VkRect2D rectangle,std::string& error,bool clear_stencil) {
  if(!color&&!depth){error="native clear has no targets";return false;}
  for(const auto* target:{color,depth}) {
    if(!target)continue;
    if(rectangle.offset.x<0||rectangle.offset.y<0||!rectangle.extent.width||!rectangle.extent.height||
        uint64_t(rectangle.offset.x)+rectangle.extent.width>target->width||
        uint64_t(rectangle.offset.y)+rectangle.extent.height>target->height) {
      error="native clear rectangle lies outside its attachments";return false;
    }
  }
  if(!Begin(error))return false;
  if(color)Transition(*color,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
  if(depth)Transition(*depth,VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
  const std::span<FrameImage* const> colors(&color,color?1:0);
  const auto pass=Pass(colors,depth,error);if(!pass)return false;
  if(!OpenRenderPass(pass,colors,depth,error))return false;
  VkClearAttachment attachments[2]{};uint32_t count=0;
  if(color){auto& a=attachments[count++];a.aspectMask=VK_IMAGE_ASPECT_COLOR_BIT;std::memcpy(a.clearValue.color.float32,rgba,16);}
  if(depth){auto& a=attachments[count++];a.aspectMask=VK_IMAGE_ASPECT_DEPTH_BIT|(clear_stencil?VK_IMAGE_ASPECT_STENCIL_BIT:0);a.clearValue.depthStencil={z,stencil};}
  VkClearRect rect{rectangle,0,1};
  device_->functions().vkCmdClearAttachments(Active().command,count,attachments,1,&rect);
  if(!coalesce_passes_)EndRenderPass(Active());
  return true;
}
bool FrameGpu::Copy(FrameImage& source,FrameImage& destination,uint32_t x,uint32_t y,
    uint32_t width,uint32_t height,std::string& error,uint32_t dst_x,uint32_t dst_y,uint32_t dst_layer) {
  if(source.image==destination.image||!width||!height||source.format!=destination.format||source.aspect!=destination.aspect||
      dst_layer>=destination.layers||x>source.width||width>source.width-x||
      y>source.height||height>source.height-y||dst_x>destination.width||width>destination.width-dst_x||
      dst_y>destination.height||height>destination.height-dst_y) {
    error="native resolve range/format unsupported";return false;
  }
  if(source.samples!=destination.samples &&
      (destination.samples!=VK_SAMPLE_COUNT_1_BIT||source.aspect!=VK_IMAGE_ASPECT_COLOR_BIT)) {
    error="native depth/sample-select resolve unsupported";return false;
  }
  if(!Begin(error))return false;
  EndRenderPass(Active());
  Transition(source,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);Transition(destination,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
  VkImageCopy region{};region.srcSubresource={source.aspect,0,0,1};region.dstSubresource={destination.aspect,0,dst_layer,1};
  region.srcOffset={int32_t(x),int32_t(y),0};region.dstOffset={int32_t(dst_x),int32_t(dst_y),0};
  region.extent={width,height,1};
  if(source.samples!=destination.samples) {
    VkImageResolve resolve{};resolve.srcSubresource=region.srcSubresource;resolve.dstSubresource=region.dstSubresource;
    resolve.srcOffset=region.srcOffset;resolve.dstOffset=region.dstOffset;resolve.extent=region.extent;
    resolve_image_(Active().command,source.image,source.layout,destination.image,destination.layout,1,&resolve);
  } else {
     

    std::array<VkImageCopy, 3> regions{};
    uint32_t count=0;
    for (auto aspect : {VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_ASPECT_STENCIL_BIT}) {
      if (!(source.aspect & aspect)) continue;
      region.srcSubresource.aspectMask=region.dstSubresource.aspectMask=aspect;
      regions[count++]=region;
    }
    copy_image_(Active().command,source.image,source.layout,destination.image,destination.layout,count,regions.data());
  }
  return true;
}
void FrameGpu::DestroyReadbackBuffer() {
  const auto& f=device_->functions();const auto d=device_->device();
  if(readback_.mapped)f.vkUnmapMemory(d,readback_.memory);
  if(readback_.buffer)f.vkDestroyBuffer(d,readback_.buffer,nullptr);
  if(readback_.memory)f.vkFreeMemory(d,readback_.memory,nullptr);
  readback_={};
}
bool FrameGpu::EnsureReadbackBuffer(VkDeviceSize size,std::string& error) {
  if(size<=readback_.size)return true;
  if(readback_used_){error="native readback storage is still in use";return false;}
  DestroyReadbackBuffer();
  uint32_t type=0;
  if(!rex::ui::vulkan::util::CreateDedicatedAllocationBuffer(device_,size,VK_BUFFER_USAGE_TRANSFER_DST_BIT,
      rex::ui::vulkan::util::MemoryPurpose::kReadback,readback_.buffer,readback_.memory,&type)) {
    error="native readback allocation";return false;
  }
  const auto& f=device_->functions();const auto d=device_->device();
  if(!Result(f.vkMapMemory(d,readback_.memory,0,VK_WHOLE_SIZE,0,&readback_.mapped),"native readback map",error)) {
    DestroyReadbackBuffer();return false;
  }
  readback_.size=size;
  readback_.coherent=(device_->memory_types().host_coherent&(1u<<type))!=0;
  return true;
}
bool FrameGpu::ReadbackFits(VkDeviceSize size) const {
  const VkDeviceSize offset=(readback_used_+15)&~VkDeviceSize(15);
  return !readback_used_||(offset<=readback_.size&&size<=readback_.size-offset);
}
bool FrameGpu::QueueReadback(FrameImage& image,VkRect2D rectangle,FrameReadbackSlice& slice,
    std::string& error,VkDeviceSize reserve) {
  const bool depth=image.format==VK_FORMAT_D24_UNORM_S8_UINT;
  if((!depth&&image.format!=VK_FORMAT_R8G8B8A8_UNORM)||image.mips!=1||image.samples!=VK_SAMPLE_COUNT_1_BIT) {
    error="native readback requires single-sample RGBA8 or D24S8";return false;
  }
  const auto [x,y]=rectangle.offset;
  const auto [width,height]=rectangle.extent;
  if(x<0||y<0||!width||!height||uint32_t(x)>image.width||uint32_t(y)>image.height||
      width>image.width-uint32_t(x)||height>image.height-uint32_t(y)) {
    error="native readback rectangle outside image";return false;
  }
  const auto& f=device_->functions();
  const VkDeviceSize pixels=uint64_t(width)*height;
  const VkDeviceSize size=pixels*(depth?5:4);
  const VkDeviceSize offset=(readback_used_+15)&~VkDeviceSize(15);
  if(!ReadbackFits(size)){error="native readback batch is full";return false;}
  if(!readback_used_&&reserve>size&&reserve>readback_.size) {
    std::string reserve_error;
    EnsureReadbackBuffer(reserve,reserve_error);
  }
  if(!EnsureReadbackBuffer(offset+size,error)||!Begin(error))return false;
  EndRenderPass(Active());
  Transition(image,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
  VkBufferImageCopy planes[2]{};
  planes[0].bufferOffset=offset;
  planes[0].imageSubresource={depth?VK_IMAGE_ASPECT_DEPTH_BIT:VK_IMAGE_ASPECT_COLOR_BIT,0,0,1};
  planes[0].imageOffset={x,y,0};planes[0].imageExtent={width,height,1};
  if(depth) {
    planes[1]=planes[0];
    planes[1].bufferOffset=offset+pixels*4;
    planes[1].imageSubresource.aspectMask=VK_IMAGE_ASPECT_STENCIL_BIT;
  }
  f.vkCmdCopyImageToBuffer(Active().command,image.image,image.layout,readback_.buffer,depth?2:1,planes);
  slice={offset,size};
  readback_used_=offset+size;
  Active().readback_recorded=true;
  readback_ready_=false;
  return true;
}
bool FrameGpu::CompleteReadbacks(std::string& error) {
  if(pipelined_&&overlap_enabled_&&readback_used_&&!Active().readback_recorded) {
     


    auto& older=batches_[1-active_];
    const auto wait_start=std::chrono::steady_clock::now();
    if(older.in_flight&&!Retire(older,true,error))return false;
    ++wait_counts_[1];wait_time_[1]+=std::chrono::steady_clock::now()-wait_start;
    ++partial_readback_waits_;
  } else if(!Finish(error))return false;
  if(readback_used_&&!readback_ready_&&!readback_.coherent) {
    const auto& f=device_->functions();const auto d=device_->device();
    VkMappedMemoryRange range{VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE};range.memory=readback_.memory;range.size=VK_WHOLE_SIZE;
    if(!Result(f.vkInvalidateMappedMemoryRanges(d,1,&range),"native readback invalidate",error))return false;
  }
  readback_ready_=readback_used_!=0;
  return true;
}
std::span<const uint8_t> FrameGpu::ReadbackBytes(FrameReadbackSlice slice) const {
  if(!readback_ready_||slice.offset>readback_used_||slice.size>readback_used_-slice.offset)return {};
  return {static_cast<const uint8_t*>(readback_.mapped)+slice.offset,size_t(slice.size)};
}
void FrameGpu::ReleaseReadbacks() {
  assert(readback_ready_||!readback_used_);
  readback_used_=0;
  readback_ready_=false;
}
bool FrameGpu::Readback(FrameImage& image,VkRect2D rectangle,std::vector<uint8_t>& output,std::string& error) {
  if(readback_used_){error="finish the pending readbacks before a synchronous read";return false;}
  FrameReadbackSlice slice;
  if(!QueueReadback(image,rectangle,slice,error)||!CompleteReadbacks(error))return false;
  const auto bytes=ReadbackBytes(slice);
  output.assign(bytes.begin(),bytes.end());
  ReleaseReadbacks();
  return true;
}
bool FrameGpu::ResolveDepthSampleZero(FrameImage& source,VkRect2D rectangle,FrameImage*& out,std::string& error) {
  constexpr auto aspects=VK_IMAGE_ASPECT_DEPTH_BIT|VK_IMAGE_ASPECT_STENCIL_BIT;
  const auto& f=device_->functions();
  const auto& properties=device_->properties();
  if(!properties.dynamicRendering||!properties.standardSampleLocations||
      !f.vkCmdBeginRendering||!f.vkCmdEndRendering) {
    error="4x depth sample-zero resolve requires Vulkan dynamic rendering and standard sample locations";
    return false;
  }
  const auto [x,y]=rectangle.offset;
  const auto [width,height]=rectangle.extent;
  if(!source.image||source.aspect!=aspects||source.format!=VK_FORMAT_D24_UNORM_S8_UINT||
      source.samples!=VK_SAMPLE_COUNT_4_BIT||source.layout==VK_IMAGE_LAYOUT_UNDEFINED||source.mips!=1||
      x<0||y<0||!width||!height||uint64_t(x)+width>source.width||uint64_t(y)+height>source.height) {
    error="native 4x D24S8 resolve source or rectangle invalid";
    return false;
  }
  auto& resolved=depth_resolve_image_;
  const uint32_t target_width=uint32_t(x)+width,target_height=uint32_t(y)+height;
  if(resolved.width<target_width||resolved.height<target_height) {
     

    if(resolved.image&&!Finish(error))return false;
    DestroyImage(resolved);
    if(!CreateImage(target_width,target_height,1,source.format,aspects,resolved,error,true))return false;
  }
  if(!Begin(error))return false;
  EndRenderPass(Active());
  Transition(source,VK_IMAGE_LAYOUT_GENERAL);
  Transition(resolved,VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
  VkRenderingAttachmentInfo attachment{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
  attachment.imageView=source.view;attachment.imageLayout=source.layout;
  attachment.resolveMode=VK_RESOLVE_MODE_SAMPLE_ZERO_BIT;
  attachment.resolveImageView=resolved.view;attachment.resolveImageLayout=resolved.layout;
  attachment.loadOp=VK_ATTACHMENT_LOAD_OP_LOAD;attachment.storeOp=VK_ATTACHMENT_STORE_OP_STORE;
  VkRenderingInfo render{VK_STRUCTURE_TYPE_RENDERING_INFO};
  render.renderArea=rectangle;render.layerCount=1;
  render.pDepthAttachment=&attachment;render.pStencilAttachment=&attachment;
   
  f.vkCmdBeginRendering(Active().command,&render);
  f.vkCmdEndRendering(Active().command);
  out=&resolved;
  return true;
}
bool FrameGpu::ReadbackDepthSampleZero(FrameImage& source,VkRect2D rectangle,
                                     std::vector<uint8_t>& output,std::string& error) {
  FrameImage* resolved=nullptr;
  return ResolveDepthSampleZero(source,rectangle,resolved,error)&&Readback(*resolved,rectangle,output,error);
}
bool FrameGpu::ClearDepthImage(FrameImage& image,float depth,uint32_t stencil,std::string& error) {
  constexpr auto aspects=VK_IMAGE_ASPECT_DEPTH_BIT|VK_IMAGE_ASPECT_STENCIL_BIT;
  if(!clear_depth_||!image.image||image.aspect!=aspects||image.samples!=VK_SAMPLE_COUNT_1_BIT) {
    error="native depth image clear unsupported";return false;
  }
  if(!Begin(error))return false;
  EndRenderPass(Active());
  Transition(image,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
  const VkClearDepthStencilValue value{depth,stencil};
  const VkImageSubresourceRange range{aspects,0,image.mips,0,image.layers};
  clear_depth_(Active().command,image.image,image.layout,&value,1,&range);
  return true;
}
bool FrameGpu::ReplaceView(FrameImage& image,VkImageAspectFlags aspect,VkComponentMapping components,std::string& error) {
  if(!image.image||!(image.aspect&aspect)){error="native image view replacement invalid";return false;}
  const auto& f=device_->functions();
  VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};view.image=image.image;
  view.viewType=image.view_type;view.format=image.format;view.components=components;
  view.subresourceRange={aspect,0,image.mips,0,image.layers};
  VkImageView created{};
  if(!Result(f.vkCreateImageView(device_->device(),&view,nullptr,&created),"native image view",error))return false;
  if(image.view)f.vkDestroyImageView(device_->device(),image.view,nullptr);
  image.view=created;
  return true;
}
bool FrameGpu::ReadyForSampling(FrameImage& image,std::string& error) {
  if(!Begin(error))return false;
  EndRenderPass(Active());
  Transition(image,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
  return true;
}
void FrameGpu::DestroyBatch(Batch& batch) {
  const auto& f=device_->functions();const auto d=device_->device();
  for(auto framebuffer:batch.framebuffers)f.vkDestroyFramebuffer(d,framebuffer,nullptr);
  if(batch.descriptors)f.vkDestroyDescriptorPool(d,batch.descriptors,nullptr);
  if(batch.fence)f.vkDestroyFence(d,batch.fence,nullptr);
  if(batch.pool)f.vkDestroyCommandPool(d,batch.pool,nullptr);
  batch={};
}
void FrameGpu::Shutdown() {
  if(!device_)return;
  std::string error;
  if(!Finish(error))return;  
  for(auto& batch:batches_)DestroyBatch(batch);
  if(timestamps_)device_->functions().vkDestroyQueryPool(device_->device(),timestamps_,nullptr);
  timestamps_=VK_NULL_HANDLE;
  DestroyImage(depth_resolve_image_);
  DestroyReadbackBuffer();
  const auto& f=device_->functions();const auto d=device_->device();
  for(const auto& [key,pipeline]:cache_->pipelines)f.vkDestroyPipeline(d,pipeline,nullptr);
  for(const auto& [shader,module]:cache_->modules)f.vkDestroyShaderModule(d,module,nullptr);
  for(const auto& [key,pass]:cache_->passes)f.vkDestroyRenderPass(d,pass,nullptr);
  for(const auto& [key,sampler]:cache_->samplers)f.vkDestroySampler(d,sampler,nullptr);
  if(layout_)f.vkDestroyPipelineLayout(d,layout_,nullptr);
  for(auto set:set_layouts_)if(set)f.vkDestroyDescriptorSetLayout(d,set,nullptr);
  if(mapped_)f.vkUnmapMemory(d,upload_memory_);
  if(upload_)f.vkDestroyBuffer(d,upload_,nullptr);
  if(upload_memory_)f.vkFreeMemory(d,upload_memory_,nullptr);
  device_=nullptr;
}
}
