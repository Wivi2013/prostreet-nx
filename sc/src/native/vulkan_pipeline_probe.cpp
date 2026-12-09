#include "vulkan_pipeline_probe.h"
#include <array>

namespace nfsps::native {
namespace {
VkFormat AttributeFormat(const NativeVertexInput& input) {
  static constexpr VkFormat floats[]={VK_FORMAT_R32_SFLOAT,VK_FORMAT_R32G32_SFLOAT,
      VK_FORMAT_R32G32B32_SFLOAT,VK_FORMAT_R32G32B32A32_SFLOAT};
  static constexpr VkFormat uints[]={VK_FORMAT_R32_UINT,VK_FORMAT_R32G32_UINT,
      VK_FORMAT_R32G32B32_UINT,VK_FORMAT_R32G32B32A32_UINT};
  static constexpr VkFormat ints[]={VK_FORMAT_R32_SINT,VK_FORMAT_R32G32_SINT,
      VK_FORMAT_R32G32B32_SINT,VK_FORMAT_R32G32B32A32_SINT};
  return (input.integer ? (input.signed_value?ints:uints):floats)[input.components-1];
}
}
VkShaderModule VulkanPipelineProbe::Module(const NativeShader* shader)const {
  for(const auto& entry:modules_)if(entry.shader==shader)return entry.module;
  return VK_NULL_HANDLE;
}
bool VulkanPipelineProbe::Initialize(rex::ui::vulkan::VulkanDevice* device,
    const ShaderLibrary& library,std::string& error) {
  Shutdown();
  if(!device||library.entries().empty()||library.pairs().empty()){
    error="native probe requires shader modules and captured pairs";return false;
  }
  device_=device;
  const auto& f=device_->functions();const auto d=device_->device();
  auto fail=[&](const char* what,VkResult result){
    error=std::string(what)+" VkResult="+std::to_string(int(result));Shutdown();return false;
  };
  for(const auto& shader:library.entries()) {
    VkShaderModuleCreateInfo info{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    info.codeSize=shader.spirv.size()*4;info.pCode=shader.spirv.data();VkShaderModule module;
    VkResult result=f.vkCreateShaderModule(d,&info,nullptr,&module);
    if(result!=VK_SUCCESS)return fail("native shader module",result);
    modules_.push_back({&shader,module});
  }
  constexpr VkShaderStageFlags stages=VK_SHADER_STAGE_VERTEX_BIT|VK_SHADER_STAGE_FRAGMENT_BIT;
  for(uint32_t i=0;i<5;++i) {
    VkDescriptorSetLayoutBinding bindings[3]{};
    uint32_t count=i==4?3:1;
    VkDescriptorBindingFlags flags[3]{};
    for(uint32_t b=0;b<count;++b) {
      bindings[b].binding=b;bindings[b].stageFlags=stages;
      bindings[b].descriptorCount=i==4?1:256;
      bindings[b].descriptorType=i==4?VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC:
          i==3?VK_DESCRIPTOR_TYPE_SAMPLER:VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
      flags[b]=i==4?0:VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT;
    }
    VkDescriptorSetLayoutBindingFlagsCreateInfo binding_flags{
        VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO};
    binding_flags.bindingCount=count;binding_flags.pBindingFlags=flags;
    VkDescriptorSetLayoutCreateInfo info{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    info.pNext=&binding_flags;info.bindingCount=count;info.pBindings=bindings;
    auto result=f.vkCreateDescriptorSetLayout(d,&info,nullptr,&sets_[i]);
    if(result!=VK_SUCCESS)return fail("native descriptor layout",result);
  }
  VkPushConstantRange push{stages,0,sizeof(ShaderPushConstants)};
  VkPipelineLayoutCreateInfo layout{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
  layout.setLayoutCount=5;layout.pSetLayouts=sets_;layout.pushConstantRangeCount=1;layout.pPushConstantRanges=&push;
  auto result=f.vkCreatePipelineLayout(d,&layout,nullptr,&layout_);
  if(result!=VK_SUCCESS)return fail("native pipeline layout",result);
   

  std::array<VkAttachmentDescription,5> attachments{};
  VkAttachmentReference colors[4];
  for(uint32_t i=0;i<attachments.size();++i) {
    auto& a=attachments[i];a.format=i==4?VK_FORMAT_D32_SFLOAT:VK_FORMAT_R8G8B8A8_UNORM;
    a.samples=VK_SAMPLE_COUNT_1_BIT;a.loadOp=VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    a.storeOp=VK_ATTACHMENT_STORE_OP_STORE;a.stencilLoadOp=VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    a.stencilStoreOp=VK_ATTACHMENT_STORE_OP_DONT_CARE;
    a.initialLayout=VK_IMAGE_LAYOUT_UNDEFINED;
    a.finalLayout=i==4?VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL:VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    if(i<4)colors[i]={i,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
  }
  VkAttachmentReference depth{4,VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
  VkSubpassDescription subpass{};subpass.pipelineBindPoint=VK_PIPELINE_BIND_POINT_GRAPHICS;
  subpass.colorAttachmentCount=4;subpass.pColorAttachments=colors;subpass.pDepthStencilAttachment=&depth;
  VkRenderPassCreateInfo pass{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
  pass.attachmentCount=attachments.size();pass.pAttachments=attachments.data();pass.subpassCount=1;pass.pSubpasses=&subpass;
  result=f.vkCreateRenderPass(d,&pass,nullptr,&render_pass_);
  if(result!=VK_SUCCESS)return fail("native compilation render pass",result);
  for(const auto& pair:library.pairs()) {
    const auto* vs=library.FindContainer(0,pair.vertex);const auto* ps=library.FindContainer(1,pair.pixel);
    if(!vs||!ps){error="native stage pair missing";Shutdown();return false;}
    std::vector<NativeVertexInput> reflected;
    if(!library.VertexInputs(*vs,reflected,error)){Shutdown();return false;}
    std::vector<VkVertexInputAttributeDescription> attributes;
    for(const auto& input:reflected)
      attributes.push_back({input.location,0,AttributeFormat(input),input.location*16});
    VkVertexInputBindingDescription binding{0,256,VK_VERTEX_INPUT_RATE_VERTEX};
    VkPipelineVertexInputStateCreateInfo vertex{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    vertex.vertexBindingDescriptionCount=attributes.empty()?0:1;vertex.pVertexBindingDescriptions=&binding;
    vertex.vertexAttributeDescriptionCount=attributes.size();vertex.pVertexAttributeDescriptions=attributes.data();
    VkPipelineShaderStageCreateInfo shaders[2]{};
    for(uint32_t i=0;i<2;++i) {
      shaders[i].sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
      shaders[i].stage=i==0?VK_SHADER_STAGE_VERTEX_BIT:VK_SHADER_STAGE_FRAGMENT_BIT;
      shaders[i].module=Module(i==0?vs:ps);shaders[i].pName="main";
    }
    VkPipelineInputAssemblyStateCreateInfo assembly{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    assembly.topology=VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo viewport{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    viewport.viewportCount=viewport.scissorCount=1;
    VkPipelineRasterizationStateCreateInfo raster{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    raster.polygonMode=VK_POLYGON_MODE_FILL;raster.cullMode=VK_CULL_MODE_NONE;
    raster.frontFace=VK_FRONT_FACE_COUNTER_CLOCKWISE;raster.lineWidth=1;
    VkPipelineMultisampleStateCreateInfo samples{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    samples.rasterizationSamples=VK_SAMPLE_COUNT_1_BIT;
    VkPipelineDepthStencilStateCreateInfo depth_state{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
    depth_state.depthCompareOp=VK_COMPARE_OP_ALWAYS;
    VkPipelineColorBlendAttachmentState blend[4]{};
    for(auto& b:blend)b.colorWriteMask=15;
    VkPipelineColorBlendStateCreateInfo blending{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    blending.attachmentCount=4;blending.pAttachments=blend;
    VkDynamicState dynamic[]={VK_DYNAMIC_STATE_VIEWPORT,VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dynamics{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    dynamics.dynamicStateCount=2;dynamics.pDynamicStates=dynamic;
    VkGraphicsPipelineCreateInfo info{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    info.stageCount=2;info.pStages=shaders;info.pVertexInputState=&vertex;info.pInputAssemblyState=&assembly;
    info.pViewportState=&viewport;info.pRasterizationState=&raster;info.pMultisampleState=&samples;
    info.pDepthStencilState=&depth_state;info.pColorBlendState=&blending;info.pDynamicState=&dynamics;
    info.layout=layout_;info.renderPass=render_pass_;
    VkPipeline pipeline=VK_NULL_HANDLE;
    result=f.vkCreateGraphicsPipelines(d,VK_NULL_HANDLE,1,&info,nullptr,&pipeline);
    if(result!=VK_SUCCESS) {
      if(pipeline)f.vkDestroyPipeline(d,pipeline,nullptr);
      return fail("native graphics pipeline",result);
    }
    pipelines_.push_back(pipeline);
  }
  error.clear();return true;
}
void VulkanPipelineProbe::Shutdown() {
  if(!device_)return;
  const auto& f=device_->functions();const auto d=device_->device();
  for(auto pipeline:pipelines_)f.vkDestroyPipeline(d,pipeline,nullptr);
  pipelines_.clear();
  if(render_pass_)f.vkDestroyRenderPass(d,render_pass_,nullptr);
  if(layout_)f.vkDestroyPipelineLayout(d,layout_,nullptr);
  for(auto& set:sets_) {if(set)f.vkDestroyDescriptorSetLayout(d,set,nullptr);set=VK_NULL_HANDLE;}
  for(auto module:modules_)f.vkDestroyShaderModule(d,module.module,nullptr);
  modules_.clear();render_pass_=VK_NULL_HANDLE;layout_=VK_NULL_HANDLE;device_=nullptr;
}
}
