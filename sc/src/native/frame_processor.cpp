#include "frame_processor.h"
#include "frame_gpu.h"
#include "frame_capture.h"
#include "original_shaders.h"
#include "builtin_quad.h"
#include "edram_color_resolve.h"
#include "edram_depth_resolve.h"
#include "frame_clear_geometry.h"
#include "resolve_texture.h"
#include "texture_writes.h"
#include "texture_detile.h"
#include "parallel_for.h"
#include <rex/cvar.h>
#include <rex/filesystem.h>
#include <rex/logging.h>
#include <rex/thread.h>
#include <rex/graphics/command_processor.h>
#include <rex/graphics/graphics_system.h>
#include <rex/graphics/pipeline/shader/shader.h>
#include <rex/graphics/pipeline/shader/interpreter.h>
#include <rex/graphics/pipeline/texture/info.h>
#include <rex/graphics/pipeline/texture/util.h>
#include <rex/graphics/pipeline/texture/conversion.h>
#include <rex/graphics/util/draw.h>
#include <rex/ui/vulkan/presenter.h>
#define XXH_STATIC_LINKING_ONLY
#include <xxhash.h>
#include <algorithm>
#include <atomic>
#include <bit>
#include <cassert>
#include <chrono>
#include <unordered_map>
#include <cmath>
#include <cstring>
#include <fstream>
#include <list>
#include <map>
#include <optional>
#include <sstream>
#include <tuple>
#include "frame_present_spirv.h"

extern "C" [[noreturn]] void RexSwitchFatalError(const char* reason);
extern "C" bool RexGmVisitShadow(uint64_t address,size_t size,
    void (*visit)(void*,const uint8_t*,size_t),void* context);
extern "C" void RexSwitchPerfCount(unsigned id);
extern "C" void RexSwitchPerfAdd(unsigned id,uint64_t value);
namespace nfsps::native {
using namespace rex::graphics;
namespace {
REXCVAR_DEFINE_BOOL(nfsps_batch_resolves, true, "GPU", "Batch compatible color resolve readbacks");
REXCVAR_DEFINE_BOOL(nfsps_overlap_submissions, true, "GPU", "Overlap native Vulkan recording and execution");
REXCVAR_DEFINE_BOOL(nfsps_coalesce_render_passes, true, "GPU", "Reuse compatible native Vulkan render passes");
REXCVAR_DEFINE_BOOL(nfsps_fast_texture_detile, true, "GPU", "Copy contiguous tiled/linear texture runs instead of single blocks");
REXCVAR_DEFINE_BOOL(nfsps_texture_epoch_invalidate_state, false, "GPU", "Revalidate cached textures after PM4 INVALIDATE_STATE packets");
REXCVAR_DEFINE_BOOL(nfsps_defer_coherent_resolves, true, "GPU", "Keep pending resident color resolves across COHER_STATUS_HOST requests");
REXCVAR_DEFINE_BOOL(nfsps_defer_cpu_color_resolves, true, "GPU", "Queue single-sample color resolves without a resident image instead of reading them back immediately");
REXCVAR_DEFINE_UINT32(nfsps_draws_per_batch, 512, "GPU", "Native draws recorded per Vulkan batch before a blocking finish (128-512)");
REXCVAR_DEFINE_BOOL(nfsps_texture_check_backoff, true, "GPU", "Check unchanged cached textures less often (nfsmw-nx style)");
REXCVAR_DEFINE_UINT32(nfsps_texture_check_max_swaps, 32, "GPU", "Longest interval between checks of an unchanged texture, in frames");
REXCVAR_DEFINE_UINT32(nfsps_texture_check_max_ms, 1000, "GPU", "Longest interval between checks of an unchanged texture, in milliseconds");
REXCVAR_DEFINE_UINT32(nfsps_texture_cache_entries, 1024, "GPU", "Most textures kept on the GPU before the least recently used is evicted (64-3072, one Vulkan allocation each; 192 = previous limit)");
REXCVAR_DEFINE_UINT32(nfsps_texture_cache_mb, 128, "GPU", "GPU texture cache size in MiB (64-512; 96 = previous limit)");
REXCVAR_DEFINE_BOOL(nfsps_gpu_surface_check_per_swap, true, "GPU", "Check a GPU-only surface's guest bytes for CPU changes once per swap (and after an announced write to its range) instead of at every texture lookup");
REXCVAR_DEFINE_BOOL(nfsps_wait_submit_only, true, "GPU", "When the PM4 stream waits (WAIT_REG_MEM poll that did not match, or an empty ring), submit the recorded Vulkan work without waiting for the GPU to finish it (false = full submit and idle wait, previous behaviour). The values the game waits on are written by its CPU");
REXCVAR_DEFINE_INT32(nfsps_wait_poll_us, 100, "GPU", "Pause between WAIT_REG_MEM polls in microseconds (0 = SDK default: 1 ms)");
REXCVAR_DEFINE_BOOL(nfsps_target_keep_spare, true, "GPU", "Keep a render target image that a layout switch at the same EDRAM base would destroy as a spare and reuse it at the next switch, and drain the GPU only when an image is really destroyed (false = destroy, recreate and drain the GPU at every switch)");
REXCVAR_DEFINE_BOOL(nfsps_cube_from_gpu_surfaces, true, "GPU", "Serve a cube texture whose six faces are GPU-only resolve surfaces (the car reflection cube) by copying the faces into a cube image on the GPU, instead of writing them back to guest memory and re-uploading");
REXCVAR_DEFINE_BOOL(nfsps_shadow_skip_alpha_tested, true, "GPU", "Skip colorless draws that alpha-test, kill or write depth from the pixel shader on 1600+ wide surfaces (the shadow map): trees, bushes and wire fences stop casting shadows (nfsmw-nx nfsmw_sombras_sin_vegetacion)");
REXCVAR_DEFINE_BOOL(nfsps_vertex_single_pass, true, "GPU", "Copy and endian-swap vertex data from guest memory straight into the upload buffer in one pass (false = read to scratch, swap, then copy)");
REXCVAR_DEFINE_BOOL(nfsps_vertex_float_to_integer, true, "GPU","Convert 32-bit FLOAT vertex elements that feed integer shader inputs (BLENDINDICES declared as FLOAT3 in race-intro cutscenes) instead of stopping the renderer");
REXCVAR_DEFINE_BOOL(nfsps_texture_write_pages, true, "GPU", "Track announced guest-memory writes per 4 KiB page (unbounded history) instead of the last 128 writes, so unchanged textures keep their check backoff");
REXCVAR_DEFINE_BOOL(nfsps_defer_msaa_color_resolves, true, "GPU", "Resolve multisample RGBA8 color copies into a reused 1x image and queue their readback instead of waiting for the GPU");
REXCVAR_DEFINE_BOOL(nfsps_defer_depth_resolves, true, "GPU", "Queue non-uniform D24S8 resolve readbacks (1x and 4x sample 0) instead of waiting for the GPU");
REXCVAR_DEFINE_BOOL(nfsps_pipelined_readbacks, true, "GPU", "Submit after queued resolves and at the draw limit, and wait only for the batch holding the readback copies");
REXCVAR_DEFINE_BOOL(nfsps_resolve_kick_wait, true, "GPU", "When kicking after a queued resolve, wait for the older batch if it still runs (false: skip the kick instead)");
REXCVAR_DEFINE_UINT32(nfsps_resolve_writeback, 1, "GPU", "Color resolve write-back to guest memory: 0 = never, images stay on the GPU (like Xenia readback_resolve=false); 1 = only for destinations no GPU texture has read yet; 2 = always (previous behavior)");
REXCVAR_DEFINE_BOOL(nfsps_gpu_only_depth_resolves, true, "GPU", "Keep depth resolves (shadow maps, scene depth) on the GPU like color resolves when nfsps_resolve_writeback is 0 or 1; guest memory gets them only when a native read needs the bytes");
REXCVAR_DEFINE_UINT32(nfsps_helper_threads, 2, "GPU", "Helper threads for large resolve write-backs and texture compare/hash/swap/detile passes (0-3, 0 = off)");
REXCVAR_DEFINE_BOOL(nfsps_texture_update_in_place, true, "GPU", "Upload changed texture contents into the existing image instead of recreating it");
enum class ResolveBoundary {kMaintenance,kRead,kWrite,kCoherence,kWait,kInterrupt,kRingEnd,kResolve,kPresent,kCount};
 
enum class FlushSite {kOther,kTextureEvict,kResolveEvict,kUploadSpace,kScratch,kCount};
 
enum class ResidentDecline {kGeometry,kFormat,kMsaaRows,kBudget,kNotConsumed,kCreate,kMirrorRead,kLayered,kCount};
 
enum class EpochReason {kEventWrite,kWaitRegMem,kWaitForIdle,kMemWriteCntr,kEventWriteShd,kEventWriteCfl,
  kInvalidateState,kInvalidateGpuMemory,kClearCaches,kPrepareForWait,kWriteRangeOverflow,kCoherence,
  kResidentMismatch,kSwap,kCount};
enum class TextureCheck {kEpochDisabled,kEpochChanged,kUnstable,kRangeWritten,kPeriodic,kCount};
constexpr uint64_t kBuiltinQuadProgram=0xA2BA4A92476D5F9Bull;
constexpr uint64_t kCompositeQuadContainer=0x39024BCAFE54BED0ull;
uint32_t BE(const uint8_t* p){return uint32_t(p[0])<<24|uint32_t(p[1])<<16|uint32_t(p[2])<<8|p[3];}
template<class T> std::span<const uint8_t> Bytes(const T& value) {
  return {reinterpret_cast<const uint8_t*>(&value),sizeof(value)};
}
bool VisitPhysical(rex::memory::Memory* memory,uint32_t address,size_t size,
    void (*visit)(void*,const uint8_t*,size_t),void* context) {
  if(address>=0x20000000||size>0x20000000-address)return false;
  const uint64_t host=reinterpret_cast<uint64_t>(memory->physical_membase())+address;
  return RexGmVisitShadow(host,size,visit,context);
}
bool ReadPhysical(rex::memory::Memory* memory,uint32_t address,std::span<uint8_t> output) {
  auto* cursor=output.data();
  return VisitPhysical(memory,address,output.size(),[](void* context,const uint8_t* bytes,size_t size) {
    auto& dest=*static_cast<uint8_t**>(context);
    std::memcpy(dest,bytes,size);
    dest+=size;
  },&cursor);
}
 


struct CopySwapCursor {uint8_t* dest;xenos::Endian endian;};
void CopySwapChunk(void* context,const uint8_t* bytes,size_t size) {
  auto& cursor=*static_cast<CopySwapCursor*>(context);
  texture_conversion::CopySwapBlock(cursor.endian,cursor.dest,bytes,size);
  cursor.dest+=size;
}
bool CopySwapPhysical(rex::memory::Memory* memory,uint32_t address,uint8_t* dest,size_t size,xenos::Endian endian) {
  if(address&3)return false;
  CopySwapCursor cursor{dest,endian};
  return VisitPhysical(memory,address,size,CopySwapChunk,&cursor);
}
struct LoadedShader final:Shader {
  LoadedShader(xenos::ShaderType stage,uint64_t hash,const uint32_t* code,uint32_t words,std::optional<uint32_t> address)
    :Shader(stage,hash,code,words),guest(address){}
  std::optional<uint32_t> guest;
};
struct Shared {
  uint32_t textures_2d[16]{},textures_3d[16]{},textures_cube[16]{},samplers[16]{};
  uint32_t booleans=0,swapped_texcoords=0;
  float half_pixel[2]{},alpha_threshold=0;
  uint32_t alpha_function=7;
  float ndc_scale[2]{1,1},ndc_offset[2]{};
  uint32_t input_remap[16]{};
  float inverse_size[16][2]{};
  uint8_t reserved[24]{};
};
static_assert(sizeof(Shared)==512&&offsetof(Shared,input_remap)==296&&offsetof(Shared,inverse_size)==360);
VkBlendFactor BlendFactor(uint32_t factor) {
  static constexpr VkBlendFactor values[]={VK_BLEND_FACTOR_ZERO,VK_BLEND_FACTOR_ONE,VK_BLEND_FACTOR_ZERO,VK_BLEND_FACTOR_ZERO,
    VK_BLEND_FACTOR_SRC_COLOR,VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR,VK_BLEND_FACTOR_SRC_ALPHA,VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
    VK_BLEND_FACTOR_DST_COLOR,VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR,VK_BLEND_FACTOR_DST_ALPHA,VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA,
    VK_BLEND_FACTOR_CONSTANT_COLOR,VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_COLOR,VK_BLEND_FACTOR_CONSTANT_ALPHA,VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_ALPHA,
    VK_BLEND_FACTOR_SRC_ALPHA_SATURATE};
  return factor<std::size(values)?values[factor]:VK_BLEND_FACTOR_ZERO;
}
VkBlendOp BlendOp(uint32_t op) {
  static constexpr VkBlendOp values[]={VK_BLEND_OP_ADD,VK_BLEND_OP_SUBTRACT,VK_BLEND_OP_MIN,VK_BLEND_OP_MAX,VK_BLEND_OP_REVERSE_SUBTRACT};
  return values[std::min(op,4u)];
}
VkStencilOp Stencil(uint32_t op) {
  static constexpr VkStencilOp values[]={VK_STENCIL_OP_KEEP,VK_STENCIL_OP_ZERO,VK_STENCIL_OP_REPLACE,VK_STENCIL_OP_INCREMENT_AND_CLAMP,
    VK_STENCIL_OP_DECREMENT_AND_CLAMP,VK_STENCIL_OP_INVERT,VK_STENCIL_OP_INCREMENT_AND_WRAP,VK_STENCIL_OP_DECREMENT_AND_WRAP};
  return values[op&7];
}
class FrameProcessor final:public CommandProcessor {
 public:
  FrameProcessor(GraphicsSystem* system,rex::system::KernelState* kernel,rex::ui::vulkan::VulkanDevice* device)
    :CommandProcessor(system,kernel),gpu_(device),capture_(rex::filesystem::GetExecutableFolder()/"captures",false) {
    SetPacketObserver([](void* user,const uint8_t* ring,uint32_t capacity,uint32_t start,uint32_t count){
      auto& processor=*static_cast<FrameProcessor*>(user);
      processor.capture_.Packet(ring,capacity,start,count);
      if(capacity<4||start>capacity-4||(ring[start]>>6)!=3)return;
      EpochReason reason=EpochReason::kCount;
      switch(ring[start+2]&0x7F) {
        case xenos::PM4_EVENT_WRITE:
           
          if(count==2)return;
          reason=EpochReason::kEventWrite;
          break;
        case xenos::PM4_WAIT_REG_MEM:
           
          if(count==6&&!((capacity|start)&3)&&
              !(BE(ring+((uint64_t(start)+4)%capacity))&0x10)&&
              BE(ring+((uint64_t(start)+8)%capacity))==XE_GPU_REG_COHER_STATUS_HOST)return;
          processor.FlushPendingResolves(ResolveBoundary::kWait);
          reason=EpochReason::kWaitRegMem;
          break;
        case xenos::PM4_INTERRUPT:
          processor.FlushPendingResolves(ResolveBoundary::kInterrupt);
          return;
        case xenos::PM4_WAIT_FOR_IDLE:
          processor.FlushPendingResolves(ResolveBoundary::kWait);
          reason=EpochReason::kWaitForIdle;
          break;
        case xenos::PM4_MEM_WRITE_CNTR:reason=EpochReason::kMemWriteCntr;break;
        case xenos::PM4_EVENT_WRITE_SHD:reason=EpochReason::kEventWriteShd;break;
        case xenos::PM4_EVENT_WRITE_CFL:reason=EpochReason::kEventWriteCfl;break;
        case xenos::PM4_INVALIDATE_STATE:
           


          if(!processor.epoch_on_invalidate_state_){++processor.invalidate_state_ignored_;return;}
          reason=EpochReason::kInvalidateState;
          break;
        default:
          return;
      }
      processor.BumpTextureEpoch(reason);
    },this);
  }
  void IssueSwap(uint32_t ptr,uint32_t width,uint32_t height) override;
  void InvalidateGpuMemory() override { BumpTextureEpoch(EpochReason::kInvalidateGpuMemory); }
  void ClearCaches() override { BumpTextureEpoch(EpochReason::kClearCaches); }
 protected:
  bool SetupContext() override;
  void ShutdownContext() override;
  Shader* LoadShader(xenos::ShaderType stage,uint32_t address,const uint32_t* code,uint32_t words) override;
  Shader* LoadInlineShader(xenos::ShaderType stage,uint32_t address,const uint32_t* code,uint32_t words) override;
  bool IssueDraw(xenos::PrimitiveType primitive,uint32_t count,IndexBufferInfo* index,bool major) override;
  bool IssueCopy() override;
  void MakeCoherent() override;
  void PrepareForWait() override;
  void WaitRegMemPollSleep(uint32_t wait) override;
  void OnGuestMemoryRead(uint32_t address,uint32_t bytes) override;
  void OnGuestMemoryWrite(uint32_t address,uint32_t bytes) override;
  void OnPrimaryBufferEnd() override { FlushPendingResolves(ResolveBoundary::kRingEnd); }
 private:
  [[noreturn]] void Fail(std::string message);
  void Flush(ResolveBoundary reason=ResolveBoundary::kMaintenance,FlushSite site=FlushSite::kOther);
  void FlushPendingResolves(ResolveBoundary reason=ResolveBoundary::kMaintenance);
  void FlushOverlappingResolves(uint32_t address,uint32_t bytes,ResolveBoundary reason);
  bool OverlapsPendingResolve(uint32_t address,uint32_t bytes) const;
  void MarkGuestMemoryWrite(uint32_t address,uint32_t bytes);
  bool ReadGuestPhysical(uint32_t address,std::span<uint8_t> output);
  bool VisitGuestPhysical(uint32_t address,size_t bytes,
                          void (*visit)(void*,const uint8_t*,size_t),void* context);
  Shader* LoadShaderVersion(xenos::ShaderType stage,std::optional<uint32_t> guest,
      uint32_t capture_address,const uint32_t* code,uint32_t words);
  const NativeShader* Resolve(LoadedShader& shader);
  const NativeShader* ResolveUncached(LoadedShader& shader);
   

  std::map<std::tuple<uint32_t,uint32_t,uint64_t,uint64_t>,const NativeShader*> resolved_shaders_;
  uint64_t resolved_shaders_generation_=~uint64_t(0),shader_resolve_hits_=0,shader_resolve_misses_=0;
  enum class TargetWrite { kPartial, kFullscreenQuad, kFullWidthClear };
  FrameImage* Target(bool depth,uint32_t width,uint32_t height,uint32_t write_bottom=0,
                     TargetWrite write=TargetWrite::kPartial,uint32_t color_slot=0,
                     const char* overwrite_rejection=nullptr);
  void ReadColorResolve(FrameImage& source,uint32_t x,uint32_t y,uint32_t width,uint32_t height,
                        std::vector<uint8_t>& rgba);
  void ReadSplitColorResolve(FrameImage& overlay,FrameImage& retained,uint32_t width,uint32_t overlay_height,
                            uint32_t height,std::vector<uint8_t>& rgba);
  struct ResolveEntry;
  void WriteResolve(const draw_util::ResolveInfo& info,uint32_t width,uint32_t height,
                    std::span<const uint8_t> pixels,bool uniform_depth,uint32_t packed_depth,
                    ResolveEntry* resident);
  void QueueResolveReadback(FrameImage& source,VkRect2D rect,FrameReadbackSlice& readback,uint32_t bytes_per_pixel=4);
  struct GpuSurface;
  bool GpuSurfaceResolve(const draw_util::ResolveInfo& info,FrameImage& source,uint32_t left,uint32_t top,
                         uint32_t width,uint32_t height,bool uniform_depth=false,uint32_t packed_depth=0);
  bool DepthSurfaceSampled(GpuSurface& surface,const xenos::xe_gpu_texture_fetch_t& fetch);
  FrameImage* CubeFromSurfaces(uint32_t address,const xenos::xe_gpu_texture_fetch_t& fetch);
  void WritebackGpuSurface(GpuSurface& surface,ResolveBoundary reason,const char* why);
  void DropGpuSurface(uint32_t key,const char* why);
   
  std::array<uint32_t,8> gpu_log_counts_{};
  bool GpuLog(size_t kind){return gpu_log_counts_[kind]<16&&++gpu_log_counts_[kind];}
  void DropOverlappingGpuSurfaces(uint32_t address,uint32_t bytes,uint32_t keep_key);
  void WritebackOverlappingGpuSurfaces(uint32_t address,uint32_t bytes,ResolveBoundary reason);
  uint64_t RangeFingerprint(uint32_t address,uint32_t bytes);
  ResolveEntry* CacheColorResolve(const draw_util::ResolveInfo& info, FrameImage& source,
      uint32_t left, uint32_t top, uint32_t width, uint32_t height, uint32_t logical_height,
      std::vector<uint8_t>& pixels,FrameReadbackSlice* queued=nullptr);
  const char* CheckColorOverwrite(const LoadedShader& vertex, const LoadedShader& pixel, const FrameDraw& draw,
                       const draw_util::ViewportInfo& viewport, const std::vector<uint32_t>& indices,
                       uint32_t width, uint32_t visible_height);
  bool VertexInputs(FrameDraw& draw,Shared& shared,LoadedShader& shader,const std::vector<uint32_t>& indices);
  bool Textures(FrameDraw& draw,Shared& shared,LoadedShader* vertex,LoadedShader* pixel);
  FrameImage* Texture(uint32_t slot,const xenos::xe_gpu_texture_fetch_t& fetch);
  FrameImage* NullTexture(VkImageViewType view_type);
  VkSampler TextureSampler(const xenos::xe_gpu_texture_fetch_t& fetch,uint32_t levels);
  bool InternalClear(LoadedShader& vertex, LoadedShader* pixel, const std::vector<uint32_t>& indices,
                     FrameDraw& draw, uint32_t surface_width);
  void Report(const char* status,const std::string& detail);
  void CountDraw(const FrameDraw& draw);
  FrameGpu gpu_;ShaderLibrary library_;FrameCapture capture_;
  static constexpr size_t kShaderCacheLimit=4096;
  using ShaderKey=std::tuple<xenos::ShaderType,std::optional<uint32_t>,uint64_t,uint32_t>;
  struct ShaderVersion {
    std::unique_ptr<LoadedShader> shader;
    std::list<ShaderKey>::iterator last_use;
  };
  std::list<ShaderKey> shader_lru_;
  std::map<ShaderKey,ShaderVersion> shaders_;
  struct RenderTarget {
    FrameImage image;
    FrameImage previous;
     
    FrameImage spare;
    uint32_t overwritten_rows=0;
  };
  std::map<std::tuple<bool,uint32_t,uint32_t>,RenderTarget> targets_;
  struct UniformDepthClear {
    FrameImage* image=nullptr;
    DepthResolveRect rect{};
    uint32_t base=0, pitch_tiles=0, packed=0;
  };
  UniformDepthClear last_depth_clear_;
  struct TextureEntry {
    FrameImage image;
    uint64_t hash=0,used=0,checked_epoch=0,checked_swap=0;
    uint32_t bytes=0,raw_bytes=0,stable_swaps=0,reuses=0;
    std::vector<uint8_t> snapshot;
    uint64_t retry_snapshot_swap=0;
    std::array<TextureByteRange,13> ranges{};
    uint64_t checked_writes=0;
    uint32_t range_count=0;
     
    uint32_t check_interval=0;
    uint64_t next_check_swap=0,next_check_ms=0;
  };
  void TrimTextureSnapshots(size_t limit);
  static constexpr size_t kTextureBudget=96*1024*1024;
  static constexpr size_t kSnapshotBudget=32*1024*1024;
  std::map<std::array<uint32_t,6>,TextureEntry> textures_;
  std::vector<uint8_t> vertex_scratch_,index_scratch_;
  std::vector<uint32_t> draw_indices_,quad_indices_;
  std::array<FrameImage,3> null_textures_;
  struct ResolveEntry {
    FrameImage image;
    ResolvedTextureLayout layout{};
    std::vector<uint8_t> mirror;
    uint64_t last_use=0;
    bool ready=false,pending=false;
  };
  struct PendingResolve {
    draw_util::ResolveInfo info;
    uint32_t width,height;
    FrameReadbackSlice readback;
    ResolveEntry* resident;
  };
  std::map<uint32_t,ResolveEntry> resolves_;
   






  struct GpuSurfaceRecord {draw_util::ResolveInfo info;uint32_t x,y,width,height;bool uniform=false;uint32_t packed=0;};
  struct GpuSurface {
    FrameImage image;
    ResolvedTextureLayout layout{};
    uint32_t extent_start=0,extent_end=0;
    uint64_t last_use=0,fingerprint=0;
     
    uint64_t checked_swap=~0ull,checked_writes=0;
    bool consumed=false,has_image=false;
     

    bool depth=false;
    uint32_t view_swizzle=~0u;
    uint32_t blocks_x=0,blocks_y=0,covered_count=0;
    std::vector<uint8_t> covered;   
    std::vector<GpuSurfaceRecord> dirty;   

    uint64_t generation=0;
    bool full() const {return has_image&&covered_count==blocks_x*blocks_y;}
  };
  std::map<uint32_t,GpuSurface> gpu_surfaces_;
   
  struct SurfaceCube {FrameImage image;std::array<uint64_t,6> generation{};};
  std::map<uint32_t,SurfaceCube> surface_cubes_;
  bool cube_from_surfaces_=true;
  uint64_t gpu_surface_generation_=0,cube_surface_hits_=0,cube_face_copies_=0,cube_surface_declines_=0;
  size_t gpu_surface_bytes_=0;
  uint32_t resolve_writeback_mode_=1;
  bool gpu_only_depth_=true;
  uint64_t gpu_surface_depth_resolves_=0,gpu_surface_depth_hits_=0,gpu_surface_depth_view_rejects_=0;
   

  uint64_t gpu_surface_depth_packed_hits_=0,gpu_surface_depth_clean_clears_=0,gpu_surface_depth_uniform_writebacks_=0;
  bool in_surface_writeback_=false;
  uint64_t gpu_surface_hits_=0,gpu_surface_misses_=0,gpu_surface_partial_=0,gpu_surface_writebacks_=0,
      gpu_surface_writeback_records_=0,gpu_surface_cpu_changes_=0,gpu_surface_drops_=0,gpu_surface_creates_=0,
      gpu_surface_unconsumed_=0,gpu_surface_contained_=0,gpu_surface_kept_taller_=0;
   
  std::array<uint64_t,6> gpu_surface_rejects_{};
  std::chrono::steady_clock::duration gpu_surface_writeback_time_{};
   
  struct UniformDepthWrite {uint32_t length=0,packed=0;uint64_t fingerprint=0;};
  std::map<uint32_t,UniformDepthWrite> uniform_depth_writes_;
  uint64_t uniform_depth_skips_=0;
   

  bool presenting_=false;
   

  struct IbTrace {uint32_t ptr=0,dwords=0,draws=0,resolves=0,window=0,scissor_tl=0,scissor_br=0;uint64_t bin=0,mask=0;bool drew=false;};
  std::vector<IbTrace> ib_trace_;
  std::map<std::pair<uint32_t,uint64_t>,uint32_t> tile_draws_;
  uint32_t ib_trace_frames_=0,frame_draws_=0;
  bool in_native_read_=false;
   
  bool TracingTiles() const {return ib_trace_frames_<3&&swaps_>=1500;}
  uint64_t gpu_surface_present_hits_=0;
   

  struct RangeCheck {uint64_t swap=0,writes=0,hash=0;size_t size=0;};
  std::unordered_map<uint64_t,RangeCheck> texture_range_checks_;
  uint64_t texture_range_memo_hits_=0,texture_range_memo_bytes_=0;
  std::array<PendingResolve,16> pending_resolves_{};
  size_t pending_resolve_count_=0;
  uint64_t deferred_resolves_=0,readback_batches_=0,deferred_texture_hits_=0;
  uint64_t combined_split_resolves_=0;
  std::array<uint64_t,size_t(ResolveBoundary::kCount)> resolve_boundaries_{};
  bool batch_resolves_=true;
  std::vector<uint8_t> resolve_pixels_;
  size_t resolve_cache_bytes_=0;
  uint64_t resolve_cache_clock_=0, resident_resolves_=0, resident_resolve_swaps_=0;
  uint64_t resident_texture_hits_=0, resident_texture_mismatches_=0;
  NativeShader present_vs_,present_ps_;
  uint64_t attempts_=0,draws_=0,copies_=0,swaps_=0,texture_bytes_=0;
  uint64_t target_replacements_=0,target_spares_kept_=0,target_spare_reuses_=0,target_drains_skipped_=0;
  bool keep_target_spare_=true,wait_submit_only_=true;
  int32_t wait_poll_us_=100;
  uint64_t wait_kicks_=0,wait_no_kick_=0,wait_polls_=0;
  uint64_t texture_raw_hits_=0,texture_uploads_=0,repeated_texture_bindings_=0;
  uint64_t texture_copy_bytes_saved_=0;
  size_t texture_snapshot_bytes_=0;
  uint64_t texture_snapshot_hits_=0,texture_snapshot_compared_=0;
  uint64_t texture_epoch_=1,texture_epoch_hits_=0,texture_hash_bytes_saved_=0,texture_epoch_checks_=0;
  bool texture_epoch_cache_enabled_=true;
  void BumpTextureEpoch(EpochReason reason){++texture_epoch_;++epoch_reasons_[size_t(reason)];}
  std::array<uint64_t,size_t(EpochReason::kCount)> epoch_reasons_{};
  std::array<uint64_t,size_t(TextureCheck::kCount)> texture_checks_{};
  uint64_t invalidate_state_ignored_=0;
  bool epoch_on_invalidate_state_=false,fast_texture_detile_=true,defer_coherent_resolves_=true;
  bool defer_cpu_color_resolves_=true;uint32_t draws_per_batch_=512;
  bool texture_check_backoff_=true,texture_update_in_place_=true,defer_msaa_color_resolves_=true,defer_depth_resolves_=true;
  uint64_t deferred_depth_resolves_=0,deferred_depth_msaa_resolves_=0;
  bool pipelined_readbacks_=true,resolve_kick_wait_=true;
  std::unique_ptr<ParallelFor> parallel_;
   
  template<class F> void Parallel(size_t count,size_t min_part,size_t align,F& f) {
    if(!parallel_){if(count)f(size_t(0),count);return;}
    parallel_->Run(count,min_part,align,[](void* context,size_t begin,size_t end) {
      (*static_cast<F*>(context))(begin,end);
    },&f);
  }
   


  struct ChunkHasher {
    static constexpr size_t kChunk=256*1024;
    std::vector<uint64_t> hashes;
    XXH3_state_t state;
    size_t level_position=0,partial=0;
    void Reset(){hashes.clear();level_position=0;partial=0;}
    void BeginLevel(){level_position=0;partial=0;}
    void EndLevel(){if(partial)hashes.push_back(XXH3_64bits_digest(&state));partial=0;}
    uint64_t Digest()const{return XXH3_64bits(hashes.data(),hashes.size()*sizeof(uint64_t));}
  };
   

  template<class Use> void HashBytes(ChunkHasher& hasher,const uint8_t* bytes,size_t size,Use& use) {
    constexpr size_t kChunk=ChunkHasher::kChunk;
    while(size) {
      if(hasher.partial||size<kChunk||hasher.level_position%kChunk) {
        const size_t take=std::min(size,kChunk-hasher.level_position%kChunk);
        if(!hasher.partial)XXH3_64bits_reset(&hasher.state);
        XXH3_64bits_update(&hasher.state,bytes,take);
        use(bytes,hasher.level_position,take);
        hasher.partial+=take;hasher.level_position+=take;bytes+=take;size-=take;
        if(hasher.partial==kChunk){hasher.hashes.push_back(XXH3_64bits_digest(&hasher.state));hasher.partial=0;}
        continue;
      }
      const size_t full=size/kChunk,first=hasher.hashes.size(),position=hasher.level_position;
      hasher.hashes.resize(first+full);
      uint64_t* out=hasher.hashes.data()+first;
      auto part=[&](size_t begin,size_t end) {
        for(size_t i=begin;i<end;++i) {
          const uint8_t* chunk=bytes+i*kChunk;
          out[i]=XXH3_64bits(chunk,kChunk);
          use(chunk,position+i*kChunk,kChunk);
        }
      };
      Parallel(full,1,1,part);
      bytes+=full*kChunk;size-=full*kChunk;hasher.level_position+=full*kChunk;
    }
  }
  ChunkHasher texture_hasher_;
  uint64_t parallel_texture_compares_=0;
  uint64_t resolve_kicks_=0,draw_limit_kicks_=0,upload_kicks_=0;
  FrameImage msaa_resolve_scratch_{};   
  uint64_t msaa_deferred_resolves_=0,msaa_scratch_resizes_=0;
  uint32_t texture_check_max_swaps_=32,texture_check_max_ms_=1000;
  uint64_t swap_time_ms_=0;   
  std::chrono::steady_clock::time_point processor_start_=std::chrono::steady_clock::now();
  uint64_t texture_backoff_reuses_=0,texture_backoff_checks_=0,texture_backoff_late_changes_=0;
  uint64_t texture_in_place_updates_=0;
   
  std::array<uint64_t,8> resolve_kinds_{};
  uint64_t coherence_deferrals_=0,vertex_input_reflections_=0;
  bool vertex_float_to_integer_=true;
  bool shadow_skip_alpha_tested_=true;uint64_t shadow_map_draws_=0,shadow_map_colorless_ps_=0,shadow_alpha_tested_skipped_=0;
  bool vertex_single_pass_=true;uint64_t vertex_single_pass_bindings_=0,vertex_upload_bytes_=0,vertex_bytes_below_min_=0;
  bool surface_check_per_swap_=true;uint64_t gpu_surface_checks_=0,gpu_surface_checks_skipped_=0;
  size_t texture_budget_=kTextureBudget;size_t texture_entry_limit_=192;
  uint64_t texture_evictions_[3]={};   
  uint64_t vertex_float_integer_draws_=0,vertex_float_integer_inexact_=0;uint32_t vertex_float_integer_logs_=0;
   
  std::map<const NativeShader*,std::vector<NativeVertexInput>> vertex_inputs_;
  uint64_t texture_hash_validations_=0,texture_hash_validation_bytes_=0,texture_reuploads_=0;
  uint64_t texture_upload_source_bytes_=0,texture_upload_bytes_=0,texture_tiled_uploads_=0;
  uint64_t texture_detile_copies_=0,texture_detile_blocks_=0;
  std::chrono::steady_clock::duration texture_upload_time_{};
  std::map<uint32_t,std::pair<uint64_t,uint64_t>> texture_upload_formats_;   

  struct UninitBytes {
    std::unique_ptr<uint8_t[]> bytes;size_t used=0,capacity=0;
    void clear(){used=0;}
    size_t size()const{return used;}
    uint8_t* data(){return bytes.get();}
    const uint8_t* data()const{return bytes.get();}
    void resize(size_t size) {
      if(size>capacity) {
        const size_t grown=std::max(size,capacity+capacity/2);
        std::unique_ptr<uint8_t[]> next(new uint8_t[grown]);
        if(used)std::memcpy(next.get(),bytes.get(),used);
        bytes=std::move(next);capacity=grown;
      }
      used=size;
    }
    operator std::span<const uint8_t>()const{return {bytes.get(),used};}
  };
  std::vector<uint8_t> texture_swapped_;
  UninitBytes texture_upload_;
  std::vector<VkBufferImageCopy> texture_copies_;
  TextureWrites texture_writes_;
  uint64_t unrelated_texture_writes_=0,unrelated_texture_write_bytes_=0;
  uint64_t inline_shader_loads_=0,inline_shader_hits_=0,shader_evictions_=0;
  std::chrono::steady_clock::duration resolve_source_time_{},resolve_writeback_time_{};
  std::chrono::steady_clock::duration texture_prepare_time_{},vertex_prepare_time_{},draw_record_time_{};
   
  std::array<uint64_t,size_t(ResolveBoundary::kCount)> flush_counts_{};
  std::array<std::chrono::steady_clock::duration,size_t(ResolveBoundary::kCount)> flush_time_{};
  std::array<uint64_t,size_t(FlushSite::kCount)> maintenance_sites_{};
  std::array<uint64_t,size_t(ResidentDecline::kCount)> resident_declines_{};
  ResidentDecline last_decline_=ResidentDecline::kGeometry;
  uint64_t resident_evictions_=0;
  struct ResolveDest {
    uint32_t length=0,width=0,height=0;
    uint64_t resolves=0,lookups=0,resident_hits=0,slow_lookups=0,hash_bytes=0,compare_bytes=0,uploads=0,upload_bytes=0;
    std::array<uint64_t,8> kinds{};
    std::array<uint64_t,size_t(ResidentDecline::kCount)> declines{};
  };
  std::map<uint32_t,ResolveDest> resolve_dests_;
  ResolveDest* FindResolveDest(uint32_t address) {
    auto it=resolve_dests_.upper_bound(address);
    if(it==resolve_dests_.begin())return nullptr;
    --it;
    return address-it->first<it->second.length?&it->second:nullptr;
  }
   
  std::array<uint64_t,2> texture_slow_calls_{},texture_slow_hash_bytes_{},texture_slow_compare_bytes_{},texture_slow_upload_bytes_{};
  std::array<std::chrono::steady_clock::duration,2> texture_slow_time_{};
  std::chrono::steady_clock::time_point last_running_report_{};
  bool reported_first_coherency_=false;
  bool reported_color_alias_=false;
  bool reported_color_restore_=false;
  bool reported_depth_restore_=false;
  bool reported_depth_overlay_=false;
  bool reported_depth_resolve_=false;
  bool reported_msaa_depth_resolve_=false;
  bool reported_mrt_draw_=false;
  bool reported_secondary_resolve_=false;
  std::string error_;
};
void FrameProcessor::Report(const char* status,const std::string& detail) {
  std::ofstream file(rex::filesystem::GetExecutableFolder()/"native_frame_result.txt",std::ios::trunc);
  file<<status<<"\nBackend: native Vulkan (no Xenos renderer)\nGuest draw attempts: "<<attempts_
      <<"\nNative draws/clears recorded: "<<draws_<<"\nResolves: "<<copies_<<"\nPresented swaps: "<<swaps_
      <<"\nResident color resolves: "<<resident_resolves_
      <<"\nResident color image exchanges: "<<resident_resolve_swaps_
      <<"\nResident resolve texture hits: "<<resident_texture_hits_
      <<"\nResident resolve mirror mismatches: "<<resident_texture_mismatches_
      <<"\nDeferred color resolves: "<<deferred_resolves_
      <<"\nDeferred resolve readback batches: "<<readback_batches_
      <<"\nResolve retirements (maintenance/read/write/coherence/wait/interrupt/ring/resolve/present): ";
  for(const auto count:resolve_boundaries_)file<<count<<' ';
  file
      <<"\nTexture hits before deferred writeback: "<<deferred_texture_hits_
      <<"\nNative Vulkan submissions: "<<gpu_.submissions()
      <<"\nNative submission overlap enabled: "<<gpu_.overlap_enabled()
      <<"\nEarly native Vulkan submissions: "<<gpu_.early_submissions()
      <<"\nNative recordings started with a prior submission: "<<gpu_.recordings_with_prior_submission()
      <<"\nNative render pass reuses: "<<gpu_.reused_render_passes()
      <<"\nNative texture descriptor reuses: "<<gpu_.reused_texture_descriptors()
      <<"\nSplit color resolves read in one batch: "<<combined_split_resolves_
      <<"\nRender target replacements: "<<target_replacements_
      <<"\nPM4 waits (submit only/poll us/kicks/no kick needed or possible/short polls): "<<wait_submit_only_<<'/'<<wait_poll_us_<<'/'
      <<wait_kicks_<<'/'<<wait_no_kick_<<'/'<<wait_polls_
      <<"\nRender target spare (enabled/kept/reused/GPU drains skipped): "<<keep_target_spare_<<'/'<<target_spares_kept_<<'/'
      <<target_spare_reuses_<<'/'<<target_drains_skipped_
      <<"\nTexture uploads: "<<texture_uploads_<<"\nRaw texture cache hits: "<<texture_raw_hits_
      <<"\nExact texture snapshot hits: "<<texture_snapshot_hits_
      <<"\nExact texture snapshot bytes matched: "<<texture_snapshot_compared_
      <<"\nExact texture snapshot storage bytes: "<<texture_snapshot_bytes_
      <<"\nRepeated texture bindings reused: "<<repeated_texture_bindings_
      <<"\nGuest texture scratch copy bytes skipped: "<<texture_copy_bytes_saved_
      <<"\nTexture epoch cache enabled: "<<texture_epoch_cache_enabled_
      <<"\nTexture epoch cache hits: "<<texture_epoch_hits_
      <<"\nTexture epoch verification checks: "<<texture_epoch_checks_
      <<"\nTracked texture write ranges: "<<texture_writes_.position()
      <<"\nTexture write tracking (page mode/queries/touched by a write/history could not answer): "<<texture_writes_.paged()<<'/'
      <<texture_writes_.queries()<<'/'<<texture_writes_.failed_overlap()<<'/'<<texture_writes_.failed_history()
      <<"\nTexture reuses across unrelated writes: "<<unrelated_texture_writes_
      <<"\nTexture scan bytes avoided across unrelated writes: "<<unrelated_texture_write_bytes_
      <<"\nGuest texture hash bytes skipped: "<<texture_hash_bytes_saved_
      <<"\nTexture hash validations: "<<texture_hash_validations_
      <<"\nTexture hash validation bytes: "<<texture_hash_validation_bytes_
      <<"\nTexture revalidations (epoch disabled/epoch changed/unstable/range written/periodic): ";
  for(const auto count:texture_checks_)file<<count<<' ';
  file<<"\nTexture epoch bumps (event/waitmem/idle/cntr/shd/cfl/invalidate/gpumem/clear/prewait/overflow/coher/resident/swap): ";
  for(const auto count:epoch_reasons_)file<<count<<' ';
  file<<"\nINVALIDATE_STATE packets not treated as texture changes: "<<invalidate_state_ignored_
      <<"\nFast texture detile enabled: "<<fast_texture_detile_
      <<"\nDeferred coherent resolves enabled: "<<defer_coherent_resolves_
      <<"\nCOHER requests acknowledged with resolves still pending: "<<coherence_deferrals_
      <<"\nVertex input reflections parsed: "<<vertex_input_reflections_
      <<"\nFLOAT vertex elements converted for integer inputs (enabled/draws/inexact values): "<<vertex_float_to_integer_<<'/'
      <<vertex_float_integer_draws_<<'/'<<vertex_float_integer_inexact_
      <<"\nTexture cache (entry limit/MiB limit/resident entries/resident MiB): "<<texture_entry_limit_<<'/'<<(texture_budget_>>20)<<'/'
      <<textures_.size()<<'/'<<(texture_bytes_>>20)
      <<"\nGPU-only surface guest-byte checks (once per swap/fingerprints taken/skipped): "<<surface_check_per_swap_<<'/'<<gpu_surface_checks_<<'/'<<gpu_surface_checks_skipped_
      <<"\nVertex uploads (single pass/bindings in one pass/MB uploaded/MB below the draw's minimum index): "<<vertex_single_pass_<<'/'
      <<vertex_single_pass_bindings_<<'/'<<(vertex_upload_bytes_>>20)<<'/'<<(vertex_bytes_below_min_>>20)
      <<"\nShadow map draws (skip alpha-tested enabled/1600+ draws/colorless with pixel shader/alpha-tested skipped): "<<shadow_skip_alpha_tested_<<'/'
      <<shadow_map_draws_<<'/'<<shadow_map_colorless_ps_<<'/'<<shadow_alpha_tested_skipped_
      <<"\nCube textures from GPU surfaces (enabled/hits/face copies/declined): "<<cube_from_surfaces_<<'/'<<cube_surface_hits_<<'/'
      <<cube_face_copies_<<'/'<<cube_surface_declines_
      <<"\nTexture evictions (same address replaced/entry limit/byte limit): "<<texture_evictions_[0]<<'/'<<texture_evictions_[1]<<'/'<<texture_evictions_[2]
      <<"\nDeferred CPU color resolves enabled: "<<defer_cpu_color_resolves_
      <<"\nNative draws per Vulkan batch: "<<draws_per_batch_
      <<"\nTexture check backoff enabled (max frames/ms): "<<texture_check_backoff_<<" ("<<texture_check_max_swaps_<<'/'<<texture_check_max_ms_<<')'
      <<"\nTexture lookups served by check backoff: "<<texture_backoff_reuses_
      <<"\nBacked-off texture checks that found no change: "<<texture_backoff_checks_
      <<"\nTexture changes found after a backed-off interval: "<<texture_backoff_late_changes_
      <<"\nTexture contents updated in place: "<<texture_in_place_updates_
      <<"\nGPU busy time in native batches (ms, timing available): "<<uint64_t(gpu_.gpu_busy_ms())<<" ("<<gpu_.gpu_timing()<<')'
      <<"\nHelper threads (parallel runs/parts on helpers/parallel snapshot compares): "<<(parallel_?parallel_->helpers():0)
      <<" ("<<(parallel_?parallel_->runs():0)<<'/'<<(parallel_?parallel_->helper_parts():0)<<'/'<<parallel_texture_compares_<<')'
      <<"\nShader identity lookups cached/resolved: "<<shader_resolve_hits_<<'/'<<shader_resolve_misses_
      <<"\nPipelined readbacks enabled (wait for older batch at resolve kicks): "<<pipelined_readbacks_<<" ("<<resolve_kick_wait_<<')' 
      <<"\nReadback waits limited to submitted batches: "<<gpu_.partial_readback_waits()
      <<"\nKicks (after queued resolves/at draw limit/for upload space/blocked): "<<resolve_kicks_<<' '<<draw_limit_kicks_<<' '<<upload_kicks_<<' '<<gpu_.blocked_kicks()
      <<"\nDeferred depth resolves enabled: "<<defer_depth_resolves_
      <<"\nDepth resolves queued (of them 4x sample 0): "<<deferred_depth_resolves_<<" ("<<deferred_depth_msaa_resolves_<<')'
      <<"\nDeferred multisample color resolves enabled: "<<defer_msaa_color_resolves_
      <<"\nMultisample color resolves deferred through the 1x scratch image (scratch resizes): "<<msaa_deferred_resolves_<<" ("<<msaa_scratch_resizes_<<')' 
      <<"\nResolve kinds (color resident deferred/color CPU deferred/color sync MSAA or split/color sync 1x/depth uniform/depth readback/color GPU-only/depth GPU-only): ";
  for(const auto count:resolve_kinds_)file<<count<<' ';
  file
      <<"\nTexture re-uploads of a cached key: "<<texture_reuploads_
      <<"\nTiled texture uploads: "<<texture_tiled_uploads_
      <<"\nTexture upload source bytes: "<<texture_upload_source_bytes_
      <<"\nTexture upload staged bytes: "<<texture_upload_bytes_
      <<"\nTexture upload blocks: "<<texture_detile_blocks_
      <<"\nTexture upload run copies: "<<texture_detile_copies_
      <<"\nTexture upload read/hash/convert/stage (us): "
      <<std::chrono::duration_cast<std::chrono::microseconds>(texture_upload_time_).count()
      <<"\nTexture uploads by guest format (format:uploads/source bytes):";
  for(const auto& [format,stats]:texture_upload_formats_)file<<' '<<format<<':'<<stats.first<<'/'<<stats.second;
  file
      <<"\nTexture binding preparation (us): "
      <<std::chrono::duration_cast<std::chrono::microseconds>(texture_prepare_time_).count()
      <<"\nVertex binding and buffer preparation (us): "
      <<std::chrono::duration_cast<std::chrono::microseconds>(vertex_prepare_time_).count()
      <<"\nVulkan draw recording (us): "
      <<std::chrono::duration_cast<std::chrono::microseconds>(draw_record_time_).count()
      <<"\nConstant upload bytes skipped: "<<gpu_.constant_bytes_saved()
      <<"\nCached shader versions: "<<shaders_.size()
      <<"\nInline shader loads: "<<inline_shader_loads_<<"\nInline shader cache hits: "<<inline_shader_hits_
      <<"\nShader cache evictions: "<<shader_evictions_
      <<"\nResolve source preparation and readback (us): "
      <<std::chrono::duration_cast<std::chrono::microseconds>(resolve_source_time_).count()
      <<"\nResolve guest writeback (us): "
      <<std::chrono::duration_cast<std::chrono::microseconds>(resolve_writeback_time_).count();
  const auto ms=[](auto duration){return int64_t(std::chrono::duration<double,std::milli>(duration).count());};
  file<<"\nResolve write-back mode (0 never/1 unconsumed only/2 always): "<<resolve_writeback_mode_
      <<"\nGPU-only surfaces (live/created/dropped/MB): "<<gpu_surfaces_.size()<<'/'<<gpu_surface_creates_<<'/'<<gpu_surface_drops_<<'/'<<(gpu_surface_bytes_>>20)
      <<"\nGPU-only surface texture hits/layout misses/partial-coverage lookups/guest CPU changes: "
      <<gpu_surface_hits_<<'/'<<gpu_surface_misses_<<'/'<<gpu_surface_partial_<<'/'<<gpu_surface_cpu_changes_
      <<"\nGPU-only surface demand write-backs (count/records/ms): "<<gpu_surface_writebacks_<<'/'<<gpu_surface_writeback_records_<<'/'
      <<int64_t(std::chrono::duration<double,std::milli>(gpu_surface_writeback_time_).count())
      <<"\nGPU-only depth (enabled/D24S8 sampling supported/resolves/texture hits/view rejects): "<<gpu_only_depth_<<'/'
      <<gpu_.depth_sampling_supported()<<'/'<<gpu_surface_depth_resolves_<<'/'<<gpu_surface_depth_hits_<<'/'<<gpu_surface_depth_view_rejects_
      <<"\nGPU-only depth (packed-mip single-level hits/clears already in guest memory/clear write-backs without readback): "
      <<gpu_surface_depth_packed_hits_<<'/'<<gpu_surface_depth_clean_clears_<<'/'<<gpu_surface_depth_uniform_writebacks_
      <<"\nResolves written back because no GPU texture read the destination yet: "<<gpu_surface_unconsumed_
      <<"\nGPU-only resolves placed into a containing surface / kept a taller surface: "<<gpu_surface_contained_<<'/'<<gpu_surface_kept_taller_
      <<"\nGPU-only rejects (mode 2/format/base or size/no tile origin/outside/create): "
      <<gpu_surface_rejects_[0]<<'/'<<gpu_surface_rejects_[1]<<'/'<<gpu_surface_rejects_[2]<<'/'<<gpu_surface_rejects_[3]<<'/'
      <<gpu_surface_rejects_[4]<<'/'<<gpu_surface_rejects_[5]
      <<"\nUnchanged uniform depth resolves skipped: "<<uniform_depth_skips_
      <<"\nPresent lookups served by a GPU-only surface (alpha swizzle tolerated): "<<gpu_surface_present_hits_
      <<"\nTexture validations reused within a swap (count/MB): "<<texture_range_memo_hits_<<'/'<<(texture_range_memo_bytes_>>20);
  file<<"\nDIAG fence waits count/ms (kick retire, partial readback, finish): ";
  for(size_t i=0;i<3;++i)file<<gpu_.wait_count(i)<<'/'<<int64_t(gpu_.wait_ms(i))<<' ';
  file<<"\nDIAG full flushes count/ms (maintenance/read/write/coherence/wait/interrupt/ring/resolve/present): ";
  for(size_t i=0;i<flush_counts_.size();++i)file<<flush_counts_[i]<<'/'<<ms(flush_time_[i])<<' ';
  file<<"\nDIAG maintenance flush sites (other/texture evict/resident resolve evict/upload space/scratch or depth fit): ";
  for(const auto count:maintenance_sites_)file<<count<<' ';
  file<<"\nDIAG resident resolve evictions: "<<resident_evictions_
      <<"\nDIAG color resolves without resident image (geometry/format/msaa rows/budget/not consumed/create/mirror read/layered): ";
  for(const auto count:resident_declines_)file<<count<<' ';
  file<<"\nDIAG texture slow paths elsewhere vs at resolve destinations (calls/ms/hash MB/compare MB/upload MB): ";
  for(size_t i=0;i<2;++i)file<<(i?" | ":"")<<texture_slow_calls_[i]<<'/'<<ms(texture_slow_time_[i])<<'/'
      <<(texture_slow_hash_bytes_[i]>>20)<<'/'<<(texture_slow_compare_bytes_[i]>>20)<<'/'<<(texture_slow_upload_bytes_[i]>>20);
  {
    std::vector<std::pair<uint32_t,const ResolveDest*>> dests;
    for(const auto& [base,dest]:resolve_dests_)dests.push_back({base,&dest});
    std::sort(dests.begin(),dests.end(),[](const auto& a,const auto& b){
      return a.second->resolves*a.second->length>b.second->resolves*b.second->length;});
    file<<"\nDIAG resolve destinations: "<<dests.size()
        <<" (base length WxH | resolves kinds r/c/s/s1/du/dr/g/gd | declines g/f/m/b/n/c/r/l | lookups resident slow | hashMB cmpMB uploads upMB)";
    for(size_t i=0;i<std::min<size_t>(dests.size(),24);++i) {
      const auto& d=*dests[i].second;
      file<<"\nDIAG  0x"<<std::hex<<dests[i].first<<std::dec<<' '<<d.length<<' '<<d.width<<'x'<<d.height<<" | "<<d.resolves<<' ';
      for(auto k:d.kinds)file<<k<<'/';
      file<<" | ";for(auto k:d.declines)file<<k<<'/';
      file<<" | "<<d.lookups<<' '<<d.resident_hits<<' '<<d.slow_lookups<<" | "<<(d.hash_bytes>>20)<<' '<<(d.compare_bytes>>20)
          <<' '<<d.uploads<<' '<<(d.upload_bytes>>20);
    }
  }
  file<<"\n"<<detail<<"\n";file.flush();
}
[[noreturn]] void FrameProcessor::Fail(std::string message) {
  std::ostringstream detail;detail<<message<<"; VS="<<std::hex
      <<(active_vertex_shader()?active_vertex_shader()->ucode_data_hash():0)<<" PS="
      <<(active_pixel_shader()?active_pixel_shader()->ucode_data_hash():0);
  if(register_file_)detail<<" surface="<<(*register_file_)[XE_GPU_REG_RB_SURFACE_INFO]
      <<" color="<<(*register_file_)[XE_GPU_REG_RB_COLOR_INFO]<<" depth="<<(*register_file_)[XE_GPU_REG_RB_DEPTH_INFO]
      <<" depthControl="<<(*register_file_)[XE_GPU_REG_RB_DEPTHCONTROL]<<" vte="<<(*register_file_)[XE_GPU_REG_PA_CL_VTE_CNTL]
      <<" windowScissorBR="<<(*register_file_)[XE_GPU_REG_PA_SC_WINDOW_SCISSOR_BR]
      <<" screenScissorBR="<<(*register_file_)[XE_GPU_REG_PA_SC_SCREEN_SCISSOR_BR];
  Report("STOPPED",detail.str());REXLOG_ERROR("NFSPS native frame: {}",detail.str());
   


  try {
    if(register_file_&&memory_) {
      if(capture_.state()==FrameCapture::Idle||capture_.state()==FrameCapture::Armed) {
        capture_.BeginProbe(*register_file_);
        capture_.Draw(*register_file_,active_vertex_shader(),active_pixel_shader(),0,0,0,0,0,0,false,memory_->physical_membase());
      }
      if(capture_.state()==FrameCapture::Recording)capture_.StopUnsupported(0x4E460001);
      if(capture_.state()==FrameCapture::Pending||capture_.state()==FrameCapture::Writing)capture_.WaitForWriter();
    }
  } catch(...) {}  
  RexSwitchFatalError("Native frame renderer stopped; see native_frame_result.txt and runtime log");
}
void FrameProcessor::Flush(ResolveBoundary reason,FlushSite site){
   

  const auto flush_start=std::chrono::steady_clock::now();
  if(pending_resolve_count_)FlushPendingResolves(reason);
  if(!gpu_.Finish(error_))Fail(error_);
  ++flush_counts_[size_t(reason)];flush_time_[size_t(reason)]+=std::chrono::steady_clock::now()-flush_start;
  if(reason==ResolveBoundary::kMaintenance)++maintenance_sites_[size_t(site)];
}
void FrameProcessor::PrepareForWait() {
  BumpTextureEpoch(EpochReason::kPrepareForWait);
  if(!wait_submit_only_){Flush(ResolveBoundary::kWait);return;}
   



  if(pending_resolve_count_)FlushPendingResolves(ResolveBoundary::kWait);
  bool kicked=false;
  if(!gpu_.Kick(error_,1,false,kicked))Fail(error_);
  ++(kicked?wait_kicks_:wait_no_kick_);
}
void FrameProcessor::WaitRegMemPollSleep(uint32_t wait) {
  if(wait_poll_us_<=0){CommandProcessor::WaitRegMemPollSleep(wait);return;}
  ++wait_polls_;
  rex::thread::Sleep(std::chrono::microseconds(wait_poll_us_));
}
void FrameProcessor::FlushPendingResolves(ResolveBoundary reason) {
  if(!pending_resolve_count_)return;
  if(!gpu_.CompleteReadbacks(error_))Fail(error_);
  for(const auto& pending:std::span(pending_resolves_).first(pending_resolve_count_)) {
    const auto pixels=gpu_.ReadbackBytes(pending.readback);
     
    const size_t bytes_per_pixel=pending.info.IsCopyingDepth()?5:4;
    if(pixels.size()!=size_t(pending.width)*pending.height*bytes_per_pixel)Fail("invalid deferred resolve readback");
    WriteResolve(pending.info,pending.width,pending.height,pixels,false,0,pending.resident);
    if(pending.resident) {
      pending.resident->pending=false;
      pending.resident->ready=true;
    }
  }
  pending_resolve_count_=0;
  gpu_.ReleaseReadbacks();
  ++readback_batches_;
  ++resolve_boundaries_[size_t(reason)];
}
void FrameProcessor::OnGuestMemoryRead(uint32_t address,uint32_t bytes) {
   
  if(!in_native_read_&&TracingTiles()&&ib_trace_.size()<256)ib_trace_.push_back({address,bytes/4});
  FlushOverlappingResolves(address,bytes,ResolveBoundary::kRead);
  if(!gpu_surfaces_.empty()&&!in_surface_writeback_)WritebackOverlappingGpuSurfaces(address,bytes,ResolveBoundary::kRead);
}
uint64_t FrameProcessor::RangeFingerprint(uint32_t address,uint32_t bytes) {
   
  constexpr uint32_t kSamples=64,kSample=64;
  if(bytes<kSample)return 0;
  std::array<uint8_t,kSamples*kSample> buffer{};
  const uint64_t span=bytes-kSample;
  for(uint32_t i=0;i<kSamples;++i) {
    const uint32_t offset=uint32_t((span*i/(kSamples-1))&~uint64_t(kSample-1));
    if(!ReadPhysical(memory_,address+offset,std::span(buffer).subspan(size_t(i)*kSample,kSample)))return 0;
  }
  return XXH3_64bits(buffer.data(),buffer.size())|1;
}
void FrameProcessor::WritebackGpuSurface(GpuSurface& surface,ResolveBoundary reason,const char* why) {
  if(surface.dirty.empty()||in_surface_writeback_)return;
  if(GpuLog(0))REXLOG_INFO("NFSPS GPU-only: write-back of surface {:08X} {}x{} ({} records): {}",
      surface.extent_start,surface.layout.width,surface.layout.height,surface.dirty.size(),why);
  in_surface_writeback_=true;
  const auto start=std::chrono::steady_clock::now();
   


  const bool uniform_only=std::all_of(surface.dirty.begin(),surface.dirty.end(),[](const GpuSurfaceRecord& r){return r.uniform;});
  if(uniform_only)FlushOverlappingResolves(surface.extent_start,surface.extent_end-surface.extent_start,reason);
  else FlushPendingResolves(reason);
  std::vector<uint8_t> pixels;
  for(const auto& record:surface.dirty) {
    const uint32_t start=record.info.copy_dest_extent_start,length=record.info.copy_dest_extent_length;
    if(record.uniform) {
      WriteResolve(record.info,record.width,record.height,{},true,record.packed,nullptr);
      ++gpu_surface_depth_uniform_writebacks_;
    } else {
       
      if(!gpu_.Readback(surface.image,{{int32_t(record.x),int32_t(record.y)},{record.width,record.height}},pixels,error_))
        Fail(error_);
      WriteResolve(record.info,record.width,record.height,pixels,false,0,nullptr);
    }
    MarkGuestMemoryWrite(start,length);
     
    if(record.uniform)uniform_depth_writes_[start]={length,record.packed,RangeFingerprint(start,length)};
    ++gpu_surface_writeback_records_;
  }
   

  if(!uniform_only)
    std::erase_if(uniform_depth_writes_,[&](const auto& entry) {
      return entry.first<surface.extent_end&&surface.extent_start<uint64_t(entry.first)+entry.second.length;
    });
  surface.dirty.clear();
  surface.fingerprint=RangeFingerprint(surface.extent_start,surface.extent_end-surface.extent_start);
  ++gpu_surface_writebacks_;
  gpu_surface_writeback_time_+=std::chrono::steady_clock::now()-start;
  in_surface_writeback_=false;
}
void FrameProcessor::DropGpuSurface(uint32_t key,const char* why) {
  auto it=gpu_surfaces_.find(key);
  if(it==gpu_surfaces_.end())return;
  if(it->second.has_image) {
    if(GpuLog(1))REXLOG_INFO("NFSPS GPU-only: drop surface {:08X} {}x{}: {}",key,it->second.layout.width,it->second.layout.height,why);
    WritebackGpuSurface(it->second,ResolveBoundary::kMaintenance,"surface dropped");
    Flush(ResolveBoundary::kMaintenance,FlushSite::kResolveEvict);
    gpu_.DestroyImage(it->second.image);
    gpu_surface_bytes_-=size_t(it->second.layout.width)*it->second.layout.height*4;
    ++gpu_surface_drops_;
  }
  gpu_surfaces_.erase(it);
}
void FrameProcessor::DropOverlappingGpuSurfaces(uint32_t address,uint32_t bytes,uint32_t keep_key) {
  const uint64_t end=uint64_t(address)+bytes;
  std::vector<uint32_t> keys;
  for(const auto& [key,surface]:gpu_surfaces_)
    if(key!=keep_key&&surface.has_image&&address<surface.extent_end&&surface.extent_start<end)keys.push_back(key);
  for(const auto key:keys)DropGpuSurface(key,"another resolve or write took its bytes");
}
void FrameProcessor::WritebackOverlappingGpuSurfaces(uint32_t address,uint32_t bytes,ResolveBoundary reason) {
  if(!bytes)return;
  const uint64_t end=uint64_t(address)+bytes;
  for(auto& [key,surface]:gpu_surfaces_)
    if(!surface.dirty.empty()&&address<surface.extent_end&&surface.extent_start<end) {
      if(GpuLog(2))REXLOG_INFO("NFSPS GPU-only: native read {:08X}+{} overlaps surface {:08X}",address,bytes,key);
      WritebackGpuSurface(surface,reason,"native guest-memory read");
    }
}
bool FrameProcessor::GpuSurfaceResolve(const draw_util::ResolveInfo& info,FrameImage& source,
    uint32_t left,uint32_t top,uint32_t width,uint32_t height,bool uniform_depth,uint32_t packed_depth) {
  const bool depth=info.IsCopyingDepth();
  const auto reject=[&](size_t why,const char* text) {
    ++gpu_surface_rejects_[why];
    if(GpuLog(3))REXLOG_INFO("NFSPS GPU-only: resolve to {:08X} (RB base {:08X}, pitch {}, height {}, {}x{} from {},{}, offset {},{}, source format {} x{}) kept on the old path: {}",
        info.copy_dest_base,(*register_file_)[XE_GPU_REG_RB_COPY_DEST_BASE],
        info.copy_dest_coordinate_info.pitch_aligned_div_32<<5,register_file_->Get<reg::RB_COPY_DEST_PITCH>().copy_dest_height,
        width,height,left,top,info.copy_dest_coordinate_info.offset_x_div_8<<3,info.copy_dest_coordinate_info.offset_y_div_8<<3,
        uint32_t(source.format),uint32_t(source.samples),text);
    return false;
  };
  if(resolve_writeback_mode_>=2)return reject(0,"write-back mode 2");
  if(depth) {
    if(!gpu_only_depth_||!gpu_.depth_sampling_supported())return reject(1,"GPU-only depth off or D24S8 sampling unsupported");
    if(!uniform_depth&&(source.format!=VK_FORMAT_D24_UNORM_S8_UINT||source.samples!=VK_SAMPLE_COUNT_1_BIT))
      return reject(1,"depth source is not 1x D24S8");
  } else if(source.format!=VK_FORMAT_R8G8B8A8_UNORM)return reject(1,"source is not RGBA8");
  const uint32_t rb_base=(*register_file_)[XE_GPU_REG_RB_COPY_DEST_BASE];
  const uint32_t pitch=info.copy_dest_coordinate_info.pitch_aligned_div_32<<5;
  uint32_t logical_height=register_file_->Get<reg::RB_COPY_DEST_PITCH>().copy_dest_height;
  if(!width||!height||!rb_base||(rb_base&4095)||rb_base>=0x20000000||info.copy_dest_base<rb_base||!pitch||pitch>8192||
      !logical_height||logical_height>8192||!info.copy_dest_extent_length)return reject(2,"base, pitch or height out of range");
  const auto endian=xenos::Endian(uint32_t(info.copy_dest_info.copy_dest_endian));
  const bool swap_red_blue=info.copy_dest_info.copy_dest_swap!=0;
   

  const auto texture_bytes=[](const GpuSurface& s) {
    return uint64_t((s.layout.height+31)/32)*(s.layout.width/32)*4096;
  };
  uint32_t key=rb_base;
  for(const auto& [k,s]:gpu_surfaces_)
    if(s.has_image&&k!=rb_base&&s.depth==depth&&s.layout.width==pitch&&s.layout.endian==endian&&s.layout.swap_red_blue==swap_red_blue&&
        info.copy_dest_base>=k&&info.copy_dest_base-k<texture_bytes(s)) {
      key=k;logical_height=s.layout.height;++gpu_surface_contained_;break;
    }
  if(key==rb_base)
    if(auto same=gpu_surfaces_.find(key);same!=gpu_surfaces_.end()&&same->second.has_image&&same->second.depth==depth&&
        same->second.layout.width==pitch&&same->second.layout.endian==endian&&
        same->second.layout.swap_red_blue==swap_red_blue&&same->second.layout.height>logical_height) {
      logical_height=same->second.layout.height;++gpu_surface_kept_taller_;
    }
   
  const uint32_t delta=info.copy_dest_base-key;
  bool found=false;
  uint32_t tile_x=0,tile_y=0;
  for(uint32_t y=0;y<logical_height&&!found;y+=32)
    for(uint32_t x=0;x<pitch;x+=32)
      if(uint32_t(texture_util::GetTiledOffset2D(int32_t(x),int32_t(y),pitch,2))==delta){tile_x=x;tile_y=y;found=true;break;}
  if(!found)return reject(3,"no tile origin inside the destination texture");
  const uint32_t dx=tile_x+(info.copy_dest_coordinate_info.offset_x_div_8<<3);
  const uint32_t dy=tile_y+(info.copy_dest_coordinate_info.offset_y_div_8<<3);
  if(dx>=pitch||dy>=logical_height)return reject(4,"origin outside the destination texture");
  const uint32_t copy_width=std::min(width,pitch-dx),copy_height=std::min(height,logical_height-dy);
   
  if(uniform_depth&&(dx||dy||copy_width!=pitch||copy_height!=logical_height))
    return reject(4,"cleared depth resolve does not cover the whole texture");
  const ResolvedTextureLayout layout{pitch,logical_height,endian,swap_red_blue};
  const uint32_t extent_end=info.copy_dest_extent_start+info.copy_dest_extent_length;
   
  DropOverlappingGpuSurfaces(info.copy_dest_extent_start,info.copy_dest_extent_length,key);
  auto it=gpu_surfaces_.find(key);
  if(it!=gpu_surfaces_.end()) {
    const auto& old=it->second.layout;
    if(old.width!=layout.width||old.height!=layout.height||old.endian!=layout.endian||
        old.swap_red_blue!=layout.swap_red_blue||it->second.depth!=depth){DropGpuSurface(key,"destination layout changed");it=gpu_surfaces_.end();}
  }
  if(it==gpu_surfaces_.end()) {
    while(gpu_surfaces_.size()>=64) {
      const auto oldest=std::min_element(gpu_surfaces_.begin(),gpu_surfaces_.end(),
          [](const auto& a,const auto& b){return a.second.last_use<b.second.last_use;});
      DropGpuSurface(oldest->first,"surface count limit");
    }
    it=gpu_surfaces_.emplace(key,GpuSurface{}).first;
    it->second.layout=layout;
    it->second.depth=depth;
    it->second.extent_start=info.copy_dest_extent_start;
    it->second.extent_end=extent_end;
  }
  auto& surface=it->second;
  const bool extent_grew=info.copy_dest_extent_start<surface.extent_start||extent_end>surface.extent_end;
  surface.extent_start=std::min(surface.extent_start,info.copy_dest_extent_start);
  surface.extent_end=std::max(surface.extent_end,extent_end);
  surface.last_use=++resolve_cache_clock_;
  if(resolve_writeback_mode_==1&&!surface.consumed){++gpu_surface_unconsumed_;return false;}
  if(!surface.has_image) {
    const size_t bytes=size_t(pitch)*logical_height*4;
    constexpr size_t kSurfaceBudget=128*1024*1024;
    while(gpu_surface_bytes_+bytes>kSurfaceBudget) {
      uint32_t victim=0;uint64_t oldest=~uint64_t(0);
      for(const auto& [key,other]:gpu_surfaces_)
        if(key!=rb_base&&other.has_image&&other.last_use<oldest){oldest=other.last_use;victim=key;}
      if(oldest==~uint64_t(0))break;
      DropGpuSurface(victim,"memory budget");
    }
     

    FlushOverlappingResolves(surface.extent_start,surface.extent_end-surface.extent_start,ResolveBoundary::kResolve);
    for(auto entry=resolves_.begin();entry!=resolves_.end();) {
      const uint64_t entry_end=uint64_t(entry->first)+entry->second.mirror.size();
      if(entry->first<surface.extent_end&&surface.extent_start<entry_end) {
        Flush(ResolveBoundary::kMaintenance,FlushSite::kResolveEvict);
        resolve_cache_bytes_-=size_t(entry->second.image.width)*entry->second.image.height*4+entry->second.mirror.size();
        gpu_.DestroyImage(entry->second.image);
        entry=resolves_.erase(entry);
      } else ++entry;
    }
    std::string allocation_error;
    if(!gpu_.CreateImage(pitch,logical_height,1,depth?VK_FORMAT_D24_UNORM_S8_UINT:VK_FORMAT_R8G8B8A8_UNORM,
        depth?VK_IMAGE_ASPECT_DEPTH_BIT|VK_IMAGE_ASPECT_STENCIL_BIT:VK_IMAGE_ASPECT_COLOR_BIT,
        surface.image,allocation_error,true))return reject(5,"image creation failed");
    surface.view_swizzle=~0u;
    if(GpuLog(4))REXLOG_INFO("NFSPS GPU-only: new {}surface {:08X} {}x{} (extent {:08X}..{:08X})",
        depth?"depth ":"",key,pitch,logical_height,surface.extent_start,surface.extent_end);
    surface.has_image=true;gpu_surface_bytes_+=bytes;++gpu_surface_creates_;
    surface.blocks_x=(pitch+7)/8;surface.blocks_y=(logical_height+7)/8;
    surface.covered.assign(size_t(surface.blocks_x)*surface.blocks_y,0);
    surface.covered_count=0;surface.dirty.clear();
    surface.fingerprint=RangeFingerprint(surface.extent_start,surface.extent_end-surface.extent_start);
  } else if(extent_grew) {
    surface.fingerprint=RangeFingerprint(surface.extent_start,surface.extent_end-surface.extent_start);
  }
  if(uniform_depth) {
    if(!gpu_.ClearDepthImage(surface.image,DepthStencilUnorm(packed_depth),packed_depth&255,error_))Fail(error_);
  } else if(!gpu_.Copy(source,surface.image,left,top,copy_width,copy_height,error_,dx,dy))Fail(error_);
  surface.generation=++gpu_surface_generation_;
  if(depth)++gpu_surface_depth_resolves_;
  for(uint32_t by=dy/8;by<(dy+copy_height+7)/8;++by)
    for(uint32_t bx=dx/8;bx<(dx+copy_width+7)/8;++bx) {
      auto& block=surface.covered[size_t(by)*surface.blocks_x+bx];
      if(!block){block=1;++surface.covered_count;}
    }
   
  std::erase_if(surface.dirty,[&](const GpuSurfaceRecord& r) {
    return r.x>=dx&&r.y>=dy&&r.x+r.width<=dx+copy_width&&r.y+r.height<=dy+copy_height;
  });
  if(uniform_depth) {
     


    const auto last=uniform_depth_writes_.find(info.copy_dest_extent_start);
    if(last!=uniform_depth_writes_.end()&&last->second.fingerprint&&last->second.length==info.copy_dest_extent_length&&
        last->second.packed==packed_depth&&
        last->second.fingerprint==RangeFingerprint(info.copy_dest_extent_start,info.copy_dest_extent_length)) {
      ++gpu_surface_depth_clean_clears_;
      return true;
    }
    surface.dirty.push_back({info,dx,dy,copy_width,copy_height,true,packed_depth});
    return true;
  }
  surface.dirty.push_back({info,dx,dy,copy_width,copy_height});
  if(surface.dirty.size()>16)WritebackGpuSurface(surface,ResolveBoundary::kResolve,"more than 16 pending rectangles");
  return true;
}
bool FrameProcessor::OverlapsPendingResolve(uint32_t address,uint32_t bytes) const {
  if(!bytes)return false;
  const uint64_t end=uint64_t(address)+bytes;
  for(const auto& pending:std::span(pending_resolves_).first(pending_resolve_count_)) {
    const uint32_t begin=pending.info.copy_dest_extent_start;
    if(address<begin+uint64_t(pending.info.copy_dest_extent_length)&&begin<end)return true;
  }
  return false;
}
void FrameProcessor::FlushOverlappingResolves(uint32_t address,uint32_t bytes,ResolveBoundary reason) {
  if(!bytes)return;
  const uint64_t end=uint64_t(address)+bytes;
  for(const auto& pending:std::span(pending_resolves_).first(pending_resolve_count_)) {
    const uint32_t begin=pending.info.copy_dest_extent_start;
    if(address<begin+uint64_t(pending.info.copy_dest_extent_length)&&begin<end) {
      FlushPendingResolves(reason);
      return;
    }
  }
}
bool FrameProcessor::ReadGuestPhysical(uint32_t address,std::span<uint8_t> output) {
  in_native_read_=true;OnGuestMemoryRead(address,uint32_t(output.size()));in_native_read_=false;
  return ReadPhysical(memory_,address,output);
}
bool FrameProcessor::VisitGuestPhysical(uint32_t address,size_t bytes,
    void (*visit)(void*,const uint8_t*,size_t),void* context) {
  in_native_read_=true;OnGuestMemoryRead(address,uint32_t(bytes));in_native_read_=false;
  return VisitPhysical(memory_,address,bytes,visit,context);
}
void FrameProcessor::MarkGuestMemoryWrite(uint32_t address,uint32_t bytes) {
  if(!texture_writes_.Record(address,bytes))BumpTextureEpoch(EpochReason::kWriteRangeOverflow);
}
void FrameProcessor::OnGuestMemoryWrite(uint32_t address,uint32_t bytes) {
   

  FlushPendingResolves(ResolveBoundary::kWrite);
  MarkGuestMemoryWrite(address,bytes);
}
void FrameProcessor::MakeCoherent() {
   

  const auto status=register_file_->Get<reg::COHER_STATUS_HOST>();
  if(!status.status)return;
  const uint32_t base=(*register_file_)[XE_GPU_REG_COHER_BASE_HOST];
  const uint32_t size=(*register_file_)[XE_GPU_REG_COHER_SIZE_HOST];
   

  constexpr uint32_t kKnownBits=0x83000100;
  if((status.vc_action_ena||status.tc_action_ena)&&!(status.value&~kKnownBits)&&!((base|size)&4095)&&
      size&&base<TextureWrites::kPhysicalSize&&size<=TextureWrites::kPhysicalSize-base) {
     





    if(batch_resolves_&&defer_coherent_resolves_) {
      if(OverlapsPendingResolve(base,size))++coherence_deferrals_;
    } else if(batch_resolves_)FlushOverlappingResolves(base,size,ResolveBoundary::kCoherence);
    else Flush(ResolveBoundary::kCoherence);
    MarkGuestMemoryWrite(base,size);
  } else {
    Flush(ResolveBoundary::kCoherence);
    BumpTextureEpoch(EpochReason::kCoherence);
  }
  CommandProcessor::MakeCoherent();
  if(!reported_first_coherency_) {
    reported_first_coherency_=true;
    REXLOG_INFO("NFSPS native: acknowledged the first COHER_STATUS_HOST wait");
  }
}
void FrameProcessor::CountDraw(const FrameDraw& draw) {
  ++draws_;RexSwitchPerfCount(5);RexSwitchPerfAdd(6,uint64_t(draw.scissor.extent.width)*draw.scissor.extent.height);
  const uint32_t width=register_file_->Get<reg::RB_SURFACE_INFO>().surface_pitch;
  RexSwitchPerfCount(width>=1600?28u:width>=1280?29u:width>=640?30u:width>=256?31u:32u);
}
bool FrameProcessor::SetupContext() {
  if(!CommandProcessor::SetupContext())return false;
  batch_resolves_=REXCVAR_GET(nfsps_batch_resolves);
  fast_texture_detile_=REXCVAR_GET(nfsps_fast_texture_detile);
  epoch_on_invalidate_state_=REXCVAR_GET(nfsps_texture_epoch_invalidate_state);
  defer_coherent_resolves_=REXCVAR_GET(nfsps_defer_coherent_resolves);
  defer_cpu_color_resolves_=REXCVAR_GET(nfsps_defer_cpu_color_resolves);
  draws_per_batch_=std::clamp<uint32_t>(REXCVAR_GET(nfsps_draws_per_batch),128,512);
  texture_check_backoff_=REXCVAR_GET(nfsps_texture_check_backoff);
  texture_check_max_swaps_=std::clamp<uint32_t>(REXCVAR_GET(nfsps_texture_check_max_swaps),1,256);
  texture_check_max_ms_=std::clamp<uint32_t>(REXCVAR_GET(nfsps_texture_check_max_ms),1,10000);
  texture_writes_.SetPaged(REXCVAR_GET(nfsps_texture_write_pages));
  vertex_float_to_integer_=REXCVAR_GET(nfsps_vertex_float_to_integer);
  surface_check_per_swap_=REXCVAR_GET(nfsps_gpu_surface_check_per_swap);
  vertex_single_pass_=REXCVAR_GET(nfsps_vertex_single_pass);
  shadow_skip_alpha_tested_=REXCVAR_GET(nfsps_shadow_skip_alpha_tested);
  cube_from_surfaces_=REXCVAR_GET(nfsps_cube_from_gpu_surfaces);
  keep_target_spare_=REXCVAR_GET(nfsps_target_keep_spare);
  wait_submit_only_=REXCVAR_GET(nfsps_wait_submit_only);
  wait_poll_us_=std::clamp<int32_t>(REXCVAR_GET(nfsps_wait_poll_us),0,1000);
  texture_entry_limit_=std::clamp<uint32_t>(REXCVAR_GET(nfsps_texture_cache_entries),64,3072);
  texture_budget_=size_t(std::clamp<uint32_t>(REXCVAR_GET(nfsps_texture_cache_mb),64,512))*1024*1024;
  texture_update_in_place_=REXCVAR_GET(nfsps_texture_update_in_place);
  defer_msaa_color_resolves_=REXCVAR_GET(nfsps_defer_msaa_color_resolves);
  defer_depth_resolves_=REXCVAR_GET(nfsps_defer_depth_resolves);
  resolve_writeback_mode_=std::min<uint32_t>(REXCVAR_GET(nfsps_resolve_writeback),2);
  gpu_only_depth_=REXCVAR_GET(nfsps_gpu_only_depth_resolves);
  if(!library_.LoadFile(rex::filesystem::GetExecutableFolder()/"shaders"/"nfsps_frame_shaders.npsl",error_,kFrameShaderAbiTag))Fail(error_);
  const bool overlap=REXCVAR_GET(nfsps_overlap_submissions);
  if(!gpu_.Initialize(error_,overlap,REXCVAR_GET(nfsps_coalesce_render_passes)))Fail(error_);
  if(const uint32_t helpers=std::min<uint32_t>(REXCVAR_GET(nfsps_helper_threads),3))
    parallel_=std::make_unique<ParallelFor>(helpers);
  pipelined_readbacks_=REXCVAR_GET(nfsps_pipelined_readbacks)&&gpu_.overlap_enabled();
  gpu_.set_pipelined(pipelined_readbacks_);
  resolve_kick_wait_=REXCVAR_GET(nfsps_resolve_kick_wait);
  if(overlap&&!gpu_.overlap_enabled())REXLOG_WARN("NFSPS native: second Vulkan batch unavailable; using synchronous submissions");
  present_vs_.stage=0;present_vs_.spirv.assign(std::begin(kPresentVertex),std::end(kPresentVertex));
  present_ps_.stage=1;present_ps_.spirv.assign(std::begin(kPresentPixel),std::end(kPresentPixel));
  EnablePatchedShaderTracking(true);
  Report("RUNNING","First native frame prototype; rendered-image correctness and performance require console validation.");
  REXLOG_INFO("NFSPS native frame backend initialized: {} offline shader modules; Xenos GPU caches disabled",library_.entries().size());
  return true;
}
void FrameProcessor::ShutdownContext() {
  EnablePatchedShaderTracking(false);Flush();
  parallel_.reset();
  for(auto& [key,entry]:textures_)gpu_.DestroyImage(entry.image);
  for(auto& image:null_textures_)gpu_.DestroyImage(image);
  for(auto& [key,cube]:surface_cubes_)gpu_.DestroyImage(cube.image);
  surface_cubes_.clear();
  for(auto& [key,target]:targets_) {
    gpu_.DestroyImage(target.image);
    gpu_.DestroyImage(target.previous);
    gpu_.DestroyImage(target.spare);
  }
  for(auto& [key,entry]:resolves_)gpu_.DestroyImage(entry.image);
  for(auto& [key,surface]:gpu_surfaces_)if(surface.has_image)gpu_.DestroyImage(surface.image);
  gpu_surfaces_.clear();
  if(msaa_resolve_scratch_.image)gpu_.DestroyImage(msaa_resolve_scratch_);
  msaa_resolve_scratch_={};
  textures_.clear();targets_.clear();resolves_.clear();
  Report("CLOSED","Native renderer shut down after submission completion.");
  CommandProcessor::ShutdownContext();
}
Shader* FrameProcessor::LoadShader(xenos::ShaderType stage,uint32_t address,const uint32_t* code,uint32_t words) {
  return LoadShaderVersion(stage,address,address,code,words);
}
Shader* FrameProcessor::LoadInlineShader(xenos::ShaderType stage,uint32_t address,const uint32_t* code,uint32_t words) {
  ++inline_shader_loads_;
  return LoadShaderVersion(stage,std::nullopt,address,code,words);
}
Shader* FrameProcessor::LoadShaderVersion(xenos::ShaderType stage,std::optional<uint32_t> guest,
    uint32_t capture_address,const uint32_t* code,uint32_t words) {
  if(!words||words>16384)Fail("shader program length invalid");
  const uint64_t hash=XXH3_64bits(code,size_t(words)*4);
  const ShaderKey key{stage,guest,hash,words};
  if(auto i=shaders_.find(key);i!=shaders_.end()) {
    auto& entry=i->second;
    shader_lru_.splice(shader_lru_.end(),shader_lru_,entry.last_use);
    if(!guest) {
      ++inline_shader_hits_;
      capture_.ShaderLoaded(entry.shader.get(),capture_address);
    }
    return entry.shader.get();
  }
  auto shader=std::make_unique<LoadedShader>(stage,hash,code,words,guest);
  rex::string::StringBuffer text;shader->AnalyzeUcode(text);
  if(shader->memexport_eM_written())Fail("shader memexport requires a native implementation");
  if(shaders_.size()>=kShaderCacheLimit) {
     

    for(auto oldest=shader_lru_.begin();oldest!=shader_lru_.end();++oldest) {
      auto entry=shaders_.find(*oldest);
      auto* expired=entry->second.shader.get();
      if(expired==active_vertex_shader()||expired==active_pixel_shader())continue;
      capture_.ShaderUnloaded(expired);
      shaders_.erase(entry);
      shader_lru_.erase(oldest);
      ++shader_evictions_;
      break;
    }
    if(shaders_.size()>=kShaderCacheLimit)Fail("loaded shader cache has no inactive entry");
  }
  auto* result=shader.get();
  auto last_use=shader_lru_.insert(shader_lru_.end(),key);
  try {
    shaders_.emplace(key,ShaderVersion{std::move(shader),last_use});
  } catch(...) {
    shader_lru_.erase(last_use);
    throw;
  }
  capture_.ShaderLoaded(result,capture_address);
  return result;
}
const NativeShader* FrameProcessor::Resolve(LoadedShader& shader) {
  const uint64_t generation=ShaderTablesGeneration();
  if(generation!=resolved_shaders_generation_){resolved_shaders_.clear();resolved_shaders_generation_=generation;}
  const std::tuple key{uint32_t(shader.type()),uint32_t(shader.ucode_dword_count()*4),shader.ucode_data_hash(),
      shader.guest?uint64_t(*shader.guest):~uint64_t(0)};
  if(auto it=resolved_shaders_.find(key);it!=resolved_shaders_.end()){++shader_resolve_hits_;return it->second;}
  const auto* native=ResolveUncached(shader);
  ++shader_resolve_misses_;
  resolved_shaders_.emplace(key,native);
  return native;
}
const NativeShader* FrameProcessor::ResolveUncached(LoadedShader& shader) {
  PatchedShaderIdentity identity;const auto stage=uint32_t(shader.type());
  const auto bytes=uint32_t(shader.ucode_dword_count()*4);const auto hash=shader.ucode_data_hash();
   

  if(stage==0&&hash==kBuiltinQuadProgram) {
    if(auto* quad=library_.FindUnambiguousProgram(0,kBuiltinQuadProgram))return quad;
  }
  if((stage==0&&FindPatchedVertexShader(hash,bytes,identity))||
      (shader.guest&&FindOriginalProgram(stage,*shader.guest,hash,bytes,identity))) {
    if(identity.variant)Fail("secondary vertex shader variant not in offline library");
    if(auto* native=library_.FindContainer(stage,identity.container_hash))return native;
  }
  if(auto* native=library_.FindUnambiguousProgram(stage,hash))return native;
  if(stage==0) {
    if(auto* quad=library_.FindUnambiguousProgram(0,kBuiltinQuadProgram)) {
      const auto container=library_.Container(*quad);
      if(IsBuiltinQuad(shader.ucode_data(),container.subspan(quad->program_offset,quad->program_bytes)))return quad;
    }
  }
  Fail("shader identity has no unambiguous offline native program");
}
FrameImage* FrameProcessor::Target(bool depth,uint32_t width,uint32_t height,uint32_t write_bottom,
                                  TargetWrite write,uint32_t color_slot,const char* overwrite_rejection) {
  const auto& regs=*register_file_;const auto surface=regs.Get<reg::RB_SURFACE_INFO>();
  const uint32_t msaa=uint32_t(surface.msaa_samples);
  if(msaa>2)Fail("native render target sample count invalid");
  const auto samples=msaa==2?VK_SAMPLE_COUNT_4_BIT:msaa==1?VK_SAMPLE_COUNT_2_BIT:VK_SAMPLE_COUNT_1_BIT;
  uint32_t base;VkFormat format;
  if(depth) {
    const auto info=regs.Get<reg::RB_DEPTH_INFO>();base=info.depth_base;
    if(uint32_t(info.depth_format)!=0)Fail("float24 depth surface requires explicit conversion");
    format=VK_FORMAT_D24_UNORM_S8_UINT;
  } else {
    const auto info=regs.Get<reg::RB_COLOR_INFO>(reg::RB_COLOR_INFO::rt_register_indices[color_slot]);base=info.color_base;
    if(info.color_exp_bias)Fail("color render target exponent bias unsupported");
    switch(uint32_t(info.color_format)) {
      case 0:format=VK_FORMAT_R8G8B8A8_UNORM;break;
      case 1:format=VK_FORMAT_R8G8B8A8_SRGB;break;
      case 6:format=VK_FORMAT_R16G16_SFLOAT;break;
      case 7:format=VK_FORMAT_R16G16B16A16_SFLOAT;break;
      case 14:format=VK_FORMAT_R32_SFLOAT;break;
      case 15:format=VK_FORMAT_R32G32_SFLOAT;break;
      default:Fail("native render target format unsupported");
    }
  }
  auto& target=targets_[{depth,base,surface.surface_pitch}];
  auto& image=target.image;
  bool changing_layout = image.image && (image.format != format || image.samples != samples);
  bool discard_for_clear=false;
  bool retain_depth_for_clear=false;
  if(changing_layout && write==TargetWrite::kFullWidthClear &&
      (format==VK_FORMAT_R8G8B8A8_UNORM||format==VK_FORMAT_D24_UNORM_S8_UINT) &&
      base<xenos::kEdramTileCount &&
      (width*(samples==VK_SAMPLE_COUNT_4_BIT?2u:1u))%xenos::kEdramTileWidthSamples==0) {
    const uint32_t clear_pitch=xenos::GetSurfacePitchTiles(width,surface.msaa_samples,false);
    const uint32_t clear_sample_rows=write_bottom*(samples==VK_SAMPLE_COUNT_1_BIT?1u:2u);
    const uint32_t tiles_available=xenos::kEdramTileCount-base;
    const auto covers=[&](const FrameImage& old,uint32_t owned_rows) {
      if(!old.image)return true;
      if(old.format!=format)return false;
      const auto old_msaa=old.samples==VK_SAMPLE_COUNT_4_BIT?xenos::MsaaSamples::k4X:
          old.samples==VK_SAMPLE_COUNT_2_BIT?xenos::MsaaSamples::k2X:xenos::MsaaSamples::k1X;
      return ClearCoversColorTiles(clear_pitch,clear_sample_rows,
          xenos::GetSurfacePitchTiles(old.width,old_msaa,false),
          owned_rows*(old.samples==VK_SAMPLE_COUNT_1_BIT?1u:2u),
          xenos::kEdramTileHeightSamples,tiles_available);
    };
    const uint32_t owned_rows=target.previous.image?target.overwritten_rows:image.height;
    if(covers(image,owned_rows)) {
      if(target.previous.image&&target.previous.format==format&&target.previous.samples==samples) {
         



        if(keep_target_spare_&&!target.spare.image) {
          target.spare=image;++target_spares_kept_;++target_drains_skipped_;
        } else {
          Flush();
          gpu_.DestroyImage(image);
        }
        image=target.previous;
        target.previous={};
        target.overwritten_rows=0;
        changing_layout=false;
        auto& reported=depth?reported_depth_restore_:reported_color_restore_;
        if(!reported) {
          REXLOG_INFO("NFSPS native: restored retained {}x {} at EDRAM base {} for a {}x{} clear",
                      uint32_t(samples),depth?"depth/stencil":"color",base,width,write_bottom);
          reported=true;
        }
      } else {
        discard_for_clear=covers(target.previous,target.previous.height);
      }
    } else if(depth && !target.previous.image && image.format==format && width==image.width &&
              image.samples==VK_SAMPLE_COUNT_2_BIT && samples==VK_SAMPLE_COUNT_1_BIT &&
              clear_sample_rows && clear_sample_rows%xenos::kEdramTileHeightSamples==0 &&
              clear_pitch*(clear_sample_rows/xenos::kEdramTileHeightSamples)<=tiles_available) {
       

      retain_depth_for_clear=true;
    }
  }
  if(target.previous.image && !discard_for_clear && (changing_layout || write_bottom>target.overwritten_rows)) {
    Fail("draw or clear exceeds the tracked 1x EDRAM overwrite at base="+std::to_string(base));
  }
  if(image.image) {
    if(changing_layout && !discard_for_clear && !retain_depth_for_clear && write!=TargetWrite::kFullscreenQuad) {
      Fail("EDRAM layout change needs previous pixels at base="+std::to_string(base)+
           " samples="+std::to_string(image.samples)+"->"+std::to_string(samples)+
           " format="+std::to_string(image.format)+"->"+std::to_string(format)+
           (overwrite_rejection?std::string("; fullscreen proof: ")+overwrite_rejection:""));
    }
    if(!changing_layout && image.width>=width && image.height>=height) return &image;
  }
  if(targets_.size()>32)Fail("native target cache limit");
  FrameImage next;
  if(keep_target_spare_&&target.spare.image&&target.spare.format==format&&target.spare.samples==samples&&
      target.spare.width==width&&target.spare.height==height) {
     
    next=target.spare;target.spare={};++target_spare_reuses_;
  } else if(!gpu_.CreateImage(width,height,1,format,depth?VK_IMAGE_ASPECT_DEPTH_BIT|VK_IMAGE_ASPECT_STENCIL_BIT:VK_IMAGE_ASPECT_COLOR_BIT,next,error_,true,samples))Fail(error_);
  const float zero[4]{};
  if(!gpu_.Clear(depth?nullptr:&next,depth?&next:nullptr,zero,0,0,{{0,0},{width,height}},error_,depth))Fail(error_);
  if(image.image) {
    if(!changing_layout && !gpu_.Copy(image,next,0,0,std::min(width,image.width),std::min(height,image.height),error_))Fail(error_);
     

    const bool retain=!discard_for_clear&&(retain_depth_for_clear||(changing_layout && !depth && image.format==VK_FORMAT_R8G8B8A8_UNORM && format==image.format &&
        image.samples!=VK_SAMPLE_COUNT_1_BIT && samples==VK_SAMPLE_COUNT_1_BIT &&
        width==image.width && width==surface.surface_pitch && write_bottom && !(write_bottom & 1)));
    const bool keep_as_spare=keep_target_spare_&&!discard_for_clear&&!retain&&!target.spare.image;
    if(keep_target_spare_&&(retain||keep_as_spare))++target_drains_skipped_;
    else Flush();
    if(++target_replacements_==1) {
      REXLOG_INFO("NFSPS native: replaced EDRAM base {} ({}x{}, {} samples -> {}x{}, {} samples)",
                  base,image.width,image.height,uint32_t(image.samples),width,height,uint32_t(samples));
    }
    if(discard_for_clear) {
      gpu_.DestroyImage(target.previous);
      target.overwritten_rows=0;
      gpu_.DestroyImage(image);
      REXLOG_INFO("NFSPS native: full {}x clear at EDRAM base {} retired prior {} views ({}x{} clear)",
                  uint32_t(samples),base,depth?"depth/stencil":"color",width,write_bottom);
    } else if(retain) {
      target.previous=image;
      target.overwritten_rows=write_bottom;
      if(retain_depth_for_clear&&!reported_depth_overlay_) {
        REXLOG_INFO("NFSPS native: retained 2x depth/stencil at EDRAM base {} below a {}x{} 1x clear",
                    base,width,write_bottom);
        reported_depth_overlay_=true;
      }
    } else if(keep_as_spare) {
      target.spare=image;++target_spares_kept_;
    } else {
      gpu_.DestroyImage(image);
    }
  }
  image=next;
  return &image;
}

const char* FrameProcessor::CheckColorOverwrite(const LoadedShader& vertex, const LoadedShader& pixel, const FrameDraw& draw,
    const draw_util::ViewportInfo& viewport, const std::vector<uint32_t>& indices,
    uint32_t width, uint32_t visible_height) {
  const auto& regs=*register_file_;
  const auto& blend=draw.blends[0];
  if(!draw.vertex||!draw.pixel)return "missing resolved shader";
  const auto* quad=library_.FindUnambiguousProgram(0,kBuiltinQuadProgram);
  const auto* composite_quad=library_.FindContainer(0,kCompositeQuadContainer);
  const auto matches=[&](const NativeShader* reference) {
    return reference&&(reference==draw.vertex||
        (reference->spirv_hash==draw.vertex->spirv_hash&&reference->spirv==draw.vertex->spirv));
  };
  const bool composite=matches(composite_quad);
  if(composite)quad=composite_quad;
  else if(!matches(quad))return "resolved vertex program is not a verified quad";
   

  if(pixel.kills_pixels()||!draw.pixel->stores_full_color0_on_return)
    return "fragment shader does not prove a full color export";
  if((draw.depth_state.depthTestEnable&&draw.depth_state.depthCompareOp!=VK_COMPARE_OP_ALWAYS)||
      indices.size()!=4||draw.cull!=VK_CULL_MODE_NONE||
      draw.depth_state.stencilTestEnable||draw.specialization||blend.colorWriteMask!=15||
      blend.srcColorBlendFactor!=VK_BLEND_FACTOR_ONE||blend.dstColorBlendFactor!=VK_BLEND_FACTOR_ZERO||
      blend.srcAlphaBlendFactor!=VK_BLEND_FACTOR_ONE||blend.dstAlphaBlendFactor!=VK_BLEND_FACTOR_ZERO||
      blend.colorBlendOp!=VK_BLEND_OP_ADD||blend.alphaBlendOp!=VK_BLEND_OP_ADD||
      regs.Get<reg::PA_CL_CLIP_CNTL>().clip_disable||
      regs.Get<reg::PA_SU_SC_MODE_CNTL>().poly_mode!=xenos::PolygonModeEnable::kDisabled)
    return "blend, clip, depth or stencil state can preserve old pixels";
  if(draw.scissor.offset.x||draw.scissor.offset.y||draw.scissor.extent.width!=width||
      draw.scissor.extent.height!=visible_height||
      !CoversViewportAxis(viewport.xy_offset[0],viewport.xy_extent[0],
                          viewport.ndc_scale[0],viewport.ndc_offset[0],width)||
      !CoversViewportAxis(viewport.xy_offset[1],viewport.xy_extent[1],
                          viewport.ndc_scale[1],viewport.ndc_offset[1],visible_height))
    return "viewport or scissor leaves part of the target uncovered";
  const auto& code=vertex.ucode_data();
  if(!IsBuiltinQuad(code,library_.Container(*quad).subspan(quad->program_offset,quad->program_bytes),composite))
    return "live vertex program differs from the verified quad";
  const uint32_t slot=((code[9]>>20)&31)*3+((code[9]>>25)&3);
  if(slot>=96)return "position fetch slot is out of range";
  const auto fetch=regs.GetVertexFetch(slot);
  if(fetch.type!=xenos::FetchConstantType::kVertex)return "position fetch is not a vertex buffer";
  std::array<std::array<float,3>,4> positions{};
  for(size_t i=0;i<indices.size();++i) {
    const uint64_t offset=uint64_t(indices[i])*20;
    const uint64_t address=uint64_t(fetch.address)*4+offset;
    std::array<uint8_t,12> data{};
    if(offset+data.size()>uint64_t(fetch.size)*4||address+data.size()>0x20000000||
        !ReadGuestPhysical(uint32_t(address),data))return "cannot read the four quad positions";
    for(size_t c=0;c<3;++c) {
      uint32_t word;
      std::memcpy(&word,data.data()+c*4,4);
      positions[i][c]=std::bit_cast<float>(xenos::GpuSwap(word,fetch.endian));
    }
  }
  return CoversClipRectangle(code,positions)?nullptr:"position fetch or quad corners leave pixels uncovered";
}
namespace {
VkFormat VertexFormat(const ParsedVertexFetchInstruction::Attributes& a,bool integer) {
  const bool sign=a.is_signed;
  if(integer&&!a.is_integer)return VK_FORMAT_UNDEFINED;
  switch(uint32_t(a.data_format)) {
    case 6:return integer?(sign?VK_FORMAT_R8G8B8A8_SINT:VK_FORMAT_R8G8B8A8_UINT):
        a.is_integer?(sign?VK_FORMAT_R8G8B8A8_SSCALED:VK_FORMAT_R8G8B8A8_USCALED):
        sign?VK_FORMAT_R8G8B8A8_SNORM:VK_FORMAT_R8G8B8A8_UNORM;
    case 7:return integer?(sign?VK_FORMAT_A2B10G10R10_SINT_PACK32:VK_FORMAT_A2B10G10R10_UINT_PACK32):
        a.is_integer?(sign?VK_FORMAT_A2B10G10R10_SSCALED_PACK32:VK_FORMAT_A2B10G10R10_USCALED_PACK32):
        sign?VK_FORMAT_A2B10G10R10_SNORM_PACK32:VK_FORMAT_A2B10G10R10_UNORM_PACK32;
    case 25:return integer?(sign?VK_FORMAT_R16G16_SINT:VK_FORMAT_R16G16_UINT):
        a.is_integer?(sign?VK_FORMAT_R16G16_SSCALED:VK_FORMAT_R16G16_USCALED):sign?VK_FORMAT_R16G16_SNORM:VK_FORMAT_R16G16_UNORM;
    case 26:return integer?(sign?VK_FORMAT_R16G16B16A16_SINT:VK_FORMAT_R16G16B16A16_UINT):
        a.is_integer?(sign?VK_FORMAT_R16G16B16A16_SSCALED:VK_FORMAT_R16G16B16A16_USCALED):sign?VK_FORMAT_R16G16B16A16_SNORM:VK_FORMAT_R16G16B16A16_UNORM;
    case 31:return integer?VK_FORMAT_UNDEFINED:VK_FORMAT_R16G16_SFLOAT;
    case 32:return integer?VK_FORMAT_UNDEFINED:VK_FORMAT_R16G16B16A16_SFLOAT;
    case 33:return integer?(sign?VK_FORMAT_R32_SINT:VK_FORMAT_R32_UINT):VK_FORMAT_UNDEFINED;
    case 34:return integer?(sign?VK_FORMAT_R32G32_SINT:VK_FORMAT_R32G32_UINT):VK_FORMAT_UNDEFINED;
    case 35:return integer?(sign?VK_FORMAT_R32G32B32A32_SINT:VK_FORMAT_R32G32B32A32_UINT):VK_FORMAT_UNDEFINED;
    case 36:return integer?VK_FORMAT_UNDEFINED:VK_FORMAT_R32_SFLOAT;
    case 37:return integer?VK_FORMAT_UNDEFINED:VK_FORMAT_R32G32_SFLOAT;
    case 38:return integer?VK_FORMAT_UNDEFINED:VK_FORMAT_R32G32B32A32_SFLOAT;
    case 57:return integer?VK_FORMAT_UNDEFINED:VK_FORMAT_R32G32B32_SFLOAT;
    default:return VK_FORMAT_UNDEFINED;
  }
}
 




uint32_t FloatVertexComponents(const ParsedVertexFetchInstruction::Attributes& a) {
  switch(uint32_t(a.data_format)) {
    case 36:return 1;case 37:return 2;case 57:return 3;case 38:return 4;
    default:return 0;
  }
}
VkFormat IntegerFromFloatVertexFormat(uint32_t components,bool signed_value) {
  static constexpr VkFormat kUnsigned[]={VK_FORMAT_R32_UINT,VK_FORMAT_R32G32_UINT,VK_FORMAT_R32G32B32_UINT,VK_FORMAT_R32G32B32A32_UINT};
  static constexpr VkFormat kSigned[]={VK_FORMAT_R32_SINT,VK_FORMAT_R32G32_SINT,VK_FORMAT_R32G32B32_SINT,VK_FORMAT_R32G32B32A32_SINT};
  return components<1||components>4?VK_FORMAT_UNDEFINED:(signed_value?kSigned:kUnsigned)[components-1];
}
 

uint64_t ConvertFloatVertexAttribute(std::span<uint8_t> data,uint32_t stride,uint32_t offset,uint32_t components,
                                     bool signed_value) {
  const size_t size=size_t(components)*4;
  if(uint64_t(offset)+size>data.size())return 0;
  const size_t count=stride?(data.size()-offset-size)/stride+1:1;
  uint64_t inexact=0;
  for(size_t v=0;v<count;++v) {
    uint8_t* const p=data.data()+v*stride+offset;
    for(uint32_t c=0;c<components;++c) {
      float f;std::memcpy(&f,p+c*4,4);
      const float low=signed_value?-2147483648.0f:0.0f,high=signed_value?2147483520.0f:4294967040.0f;
      const float r=std::isnan(f)?0.0f:std::nearbyint(std::clamp(f,low,high));
      if(r!=f)++inexact;
      const uint32_t out=signed_value?uint32_t(int32_t(r)):uint32_t(r);
      std::memcpy(p+c*4,&out,4);
    }
  }
  return inexact;
}
}
bool FrameProcessor::VertexInputs(FrameDraw& draw,Shared& shared,LoadedShader& shader,const std::vector<uint32_t>& indices) {
  auto reflected=vertex_inputs_.find(draw.vertex);
  if(reflected==vertex_inputs_.end()) {
    std::vector<NativeVertexInput> parsed;
    if(!library_.VertexInputs(*draw.vertex,parsed,error_))return false;
    reflected=vertex_inputs_.emplace(draw.vertex,std::move(parsed)).first;
    ++vertex_input_reflections_;
  }
  const auto& inputs=reflected->second;
  const auto container=library_.Container(*draw.vertex);if(container.size()<36)return false;
  const uint32_t metadata=BE(container.data()+4),description=BE(container.data()+24);
  if(description>metadata||metadata-description<36){error_="native VS descriptor range";return false;}
  const auto* desc=container.data()+description;
  const uint32_t table=BE(desc+24),elements=BE(desc+28);
  if(elements>16||uint64_t(description)+36+(uint64_t(table)+elements)*4>metadata){error_="native VS input metadata range";return false;}
  uint32_t min_index=0,max_index=0;
  if(!indices.empty()) {
    const auto [low,high]=std::minmax_element(indices.begin(),indices.end());
    min_index=*low;max_index=*high;
  }
  std::map<uint32_t,uint32_t> bindings;
  std::array<const ParsedVertexFetchInstruction*,16> selected_fetches{};
   
  struct FloatToInteger {uint32_t binding,offset,components;bool signed_value;};
  std::array<FloatToInteger,16> conversions{};uint32_t conversion_count=0;
  struct ByteRange {uint32_t binding,begin,end;};
  std::array<ByteRange,16> ranges{};uint32_t range_count=0;
  for(const auto& input:inputs) {
    if(input.location>=elements){error_="native VS input location not in metadata";return false;}
    const uint32_t element=BE(desc+36+(table+input.location)*4),address=element&4095;
    if(uint64_t(address)*12+12>draw.vertex->program_bytes){error_="native VF metadata instruction range";return false;}
    const uint8_t* original=container.data()+draw.vertex->program_offset+address*12;
    const auto declaration=std::bit_cast<ucode::VertexFetchInstruction>(
        std::array{BE(original),BE(original+4),BE(original+8)});
    uint32_t declaration_mask=0;
    for(uint32_t c=0;c<4;++c) {
      if(ucode::GetFetchDestinationComponentSwizzle(declaration.dest_swizzle(),c)!=
          ucode::FetchDestinationSwizzle::kKeep) declaration_mask|=1u<<c;
    }
    struct Match {
      const Shader::VertexBinding* binding=nullptr;
      const ParsedVertexFetchInstruction* fetch=nullptr;
    };
    Match first,exact;
    uint32_t matches=0,live_mask=0;
    bool split_compatible=!declaration.is_dest_relative();
    for(const auto& binding:shader.vertex_bindings())for(const auto& attribute:binding.attributes) {
      const auto& fetch=attribute.fetch_instr;
      if(fetch.result.storage_index!=declaration.dest())continue;
      if(!matches++)first={&binding,&fetch};
      const uint32_t mask=fetch.result.original_write_mask;
      split_compatible=split_compatible&&!(live_mask&mask)&&
          fetch.result.storage_addressing_mode==InstructionStorageAddressingMode::kAbsolute&&
          declaration.is_predicated()==fetch.is_predicated&&
          (!fetch.is_predicated||declaration.predicate_condition()==fetch.predicate_condition);
      live_mask|=mask;
      if(mask==declaration_mask)exact={&binding,&fetch};
    }
     

    if(matches>1&&(!split_compatible||!exact.fetch)) {
      error_="ambiguous rewritten vertex destination register r"+std::to_string(declaration.dest());
      return false;
    }
    const auto [found_binding,found]=matches>1?exact:first;
    if(!found){error_="original vertex input has no rewritten fetch";return false;}
    if(std::find(selected_fetches.begin(),selected_fetches.end(),found)!=selected_fetches.end()) {
      error_="rewritten vertex fetch matched more than one declaration";
      return false;
    }
    selected_fetches[input.location]=found;
    const auto& a=found->attributes;
    const uint32_t float_components=input.integer&&vertex_float_to_integer_?FloatVertexComponents(a):0;
    if(input.integer&&!float_components&&a.is_signed!=input.signed_value){error_="native integer vertex input signedness mismatch";return false;}
    if(a.offset<0||a.exp_adjust||a.stride>2048||a.signed_rf_mode!=xenos::SignedRepeatingFractionMode::kZeroClampMinusOne) {
      error_="native vertex offset/exponent/stride/fraction mode unsupported";return false;
    }
    uint32_t swizzle=0;
    for(uint32_t c=0;c<4;++c) {
      uint32_t source=7;
      if(found->result.original_write_mask&(1u<<c))source=uint32_t(found->result.components[c]);
      swizzle|=source<<(3*c);
    }
     

    shared.input_remap[input.location]=swizzle;
    const auto format=float_components?IntegerFromFloatVertexFormat(float_components,input.signed_value):
        VertexFormat(a,input.integer);
    if(format==VK_FORMAT_UNDEFINED){error_="native vertex format/type unsupported: "+std::to_string(uint32_t(a.data_format));return false;}
    const uint32_t fetch_index=found_binding->fetch_constant;
    const auto fetch=register_file_->GetVertexFetch(fetch_index);
    if(uint32_t(fetch.type)!=3){error_="native vertex fetch constant is not a vertex buffer";return false;}
    const uint32_t stride=a.stride*4,attribute_size=std::bit_width(xenos::GetVertexFormatNeededWords(a.data_format,15))*4;
    if(uint64_t(a.offset)*4+attribute_size>uint64_t(fetch.size)*4){error_="native vertex attribute outside fetch range";return false;}
    uint32_t binding;
    if(auto it=bindings.find(fetch_index);it!=bindings.end()) {
      binding=it->second;
      if(draw.bindings[binding].stride!=stride){error_="same fetch constant used with different strides";return false;}
    } else {
      binding=uint32_t(draw.bindings.size());bindings.emplace(fetch_index,binding);
      draw.bindings.push_back({binding,stride,VK_VERTEX_INPUT_RATE_VERTEX});draw.vertices.push_back({});
    }
    draw.attributes.push_back({input.location,binding,format,uint32_t(a.offset)*4});
    const uint64_t end=uint64_t(max_index)*stride+uint64_t(a.offset)*4+attribute_size;
    if(end>uint64_t(fetch.size)*4||end>16*1024*1024){error_="native vertex draw exceeds source buffer/budget";return false;}
    if(range_count<ranges.size())ranges[range_count++]={binding,uint32_t(a.offset)*4,uint32_t(a.offset)*4+attribute_size};
    if(float_components&&conversion_count<conversions.size())
      conversions[conversion_count++]={binding,uint32_t(a.offset)*4,float_components,input.signed_value};
  }
   
  for(uint32_t i=0;i<conversion_count;++i) {
    const auto& c=conversions[i];
    const uint32_t c_end=c.offset+c.components*4;
    uint32_t overlaps=0;
    for(uint32_t r=0;r<range_count;++r)
      if(ranges[r].binding==c.binding&&ranges[r].begin<c_end&&c.offset<ranges[r].end)++overlaps;
    if(overlaps>1){error_="converted FLOAT vertex input shares bytes with another input";return false;}
  }
  if(conversion_count) {
    ++vertex_float_integer_draws_;
    if(vertex_float_integer_logs_<16) {
      ++vertex_float_integer_logs_;
      REXLOG_INFO("NFSPS native: VS {:016X} feeds {} FLOAT vertex element(s) to integer inputs; converted to 32-bit integers",
          shader.ucode_data_hash(),conversion_count);
    }
  }
   

  if(pending_resolve_count_)for(const auto& [fetch_index,binding]:bindings) {
    const auto fetch=register_file_->GetVertexFetch(fetch_index);
    OnGuestMemoryRead(fetch.address<<2,fetch.size*4);
  }
  std::array<uint32_t,16> binding_bytes{};
  const auto alignment=gpu_.UploadAlignment();
  const auto align=[alignment](VkDeviceSize size){return (size+alignment-1)&~(alignment-1);};
  VkDeviceSize upload_bytes=align(4096)*2+align(sizeof(Shared))+indices.size()*sizeof(uint32_t);
  for(const auto& [fetch_index,binding]:bindings) {
    const auto fetch=register_file_->GetVertexFetch(fetch_index);
    uint32_t tail=0;
    for(const auto& a:draw.attributes)if(a.binding==binding) {
       


      tail=std::max(tail,a.offset+16);
    }
    const uint64_t needed=std::min<uint64_t>(uint64_t(fetch.size)*4,uint64_t(max_index)*draw.bindings[binding].stride+std::max(tail,draw.bindings[binding].stride));
    if(needed>16*1024*1024){error_="native vertex upload budget";return false;}
    binding_bytes[binding]=uint32_t(needed);
    upload_bytes+=align(needed);
  }
   
  if(gpu_.overlap_enabled()&&upload_bytes>gpu_.UploadBytesRemaining())Flush(ResolveBoundary::kMaintenance,FlushSite::kUploadSpace);
  for(const auto& [fetch_index,binding]:bindings) {
    const auto fetch=register_file_->GetVertexFetch(fetch_index);
    const auto needed=binding_bytes[binding];
    vertex_upload_bytes_+=needed;
    vertex_bytes_below_min_+=std::min<uint64_t>(needed,uint64_t(min_index)*draw.bindings[binding].stride);
    const bool converted=std::any_of(conversions.begin(),conversions.begin()+conversion_count,
        [binding](const FloatToInteger& c){return c.binding==binding;});
    if(vertex_single_pass_&&!converted) {
       
      uint8_t* const dest=gpu_.UploadReserve(needed,draw.vertices[binding],error_);
      if(!dest)return false;
      if(!CopySwapPhysical(memory_,fetch.address<<2,dest,needed,fetch.endian)){error_="native vertex source has no CPU shadow";return false;}
      ++vertex_single_pass_bindings_;
      continue;
    }
    const bool swap=fetch.endian!=xenos::Endian::kNone;
    const size_t scratch_bytes=size_t(needed)*(swap?2:1);
    std::vector<uint8_t> large_scratch;
    auto& scratch=scratch_bytes<=512*1024?vertex_scratch_:large_scratch;
    if(scratch.size()<scratch_bytes)scratch.resize(scratch_bytes);
    auto source=std::span(scratch).first(needed);
    if(!ReadPhysical(memory_,fetch.address<<2,source)){error_="native vertex source has no CPU shadow";return false;}
    auto data=source;
    if(swap) {
      data=std::span(scratch).subspan(needed,needed);
      texture_conversion::CopySwapBlock(fetch.endian,data.data(),source.data(),source.size());
    }
    for(uint32_t i=0;i<conversion_count;++i)if(conversions[i].binding==binding) {
      const auto& c=conversions[i];
      vertex_float_integer_inexact_+=ConvertFloatVertexAttribute(data,draw.bindings[binding].stride,c.offset,c.components,c.signed_value);
    }
    if(!gpu_.Upload(data,draw.vertices[binding],error_))return false;
  }
  return true;
}
namespace {
VkFormat TextureFormat(xenos::TextureFormat format,bool signed_data,bool gamma) {
  switch(uint32_t(GetBaseFormat(format))) {
    case 2:case 8:return signed_data?VK_FORMAT_R8_SNORM:VK_FORMAT_R8_UNORM;
    case 10:return signed_data?VK_FORMAT_R8G8_SNORM:VK_FORMAT_R8G8_UNORM;
    case 6:case 14:return gamma?VK_FORMAT_R8G8B8A8_SRGB:signed_data?VK_FORMAT_R8G8B8A8_SNORM:VK_FORMAT_R8G8B8A8_UNORM;
    case 7:return signed_data?VK_FORMAT_UNDEFINED:VK_FORMAT_A2B10G10R10_UNORM_PACK32;
    case 18:return gamma?VK_FORMAT_BC1_RGBA_SRGB_BLOCK:VK_FORMAT_BC1_RGBA_UNORM_BLOCK;
    case 19:return gamma?VK_FORMAT_BC2_SRGB_BLOCK:VK_FORMAT_BC2_UNORM_BLOCK;
    case 20:return gamma?VK_FORMAT_BC3_SRGB_BLOCK:VK_FORMAT_BC3_UNORM_BLOCK;
    case 22:return VK_FORMAT_R32_SFLOAT;
    case 24:return signed_data?VK_FORMAT_R16_SNORM:VK_FORMAT_R16_UNORM;
    case 25:return signed_data?VK_FORMAT_R16G16_SNORM:VK_FORMAT_R16G16_UNORM;
    case 26:return signed_data?VK_FORMAT_R16G16B16A16_SNORM:VK_FORMAT_R16G16B16A16_UNORM;
    case 30:return VK_FORMAT_R16_SFLOAT;
    case 31:return VK_FORMAT_R16G16_SFLOAT;
    case 32:return VK_FORMAT_R16G16B16A16_SFLOAT;
    case 36:return VK_FORMAT_R32_SFLOAT;
    case 37:return VK_FORMAT_R32G32_SFLOAT;
    case 38:return VK_FORMAT_R32G32B32A32_SFLOAT;
    case 49:return signed_data?VK_FORMAT_BC5_SNORM_BLOCK:VK_FORMAT_BC5_UNORM_BLOCK;
    case 59:return signed_data?VK_FORMAT_BC4_SNORM_BLOCK:VK_FORMAT_BC4_UNORM_BLOCK;
    default:return VK_FORMAT_UNDEFINED;
  }
}
VkComponentSwizzle Component(uint32_t value,uint32_t format) {
   

  if(value<4&&(format==2||format==8||format==22||format==24||format==30||format==36||format==59))value=0;
   

  if(value<4&&value>0&&(format==10||format==25||format==31||format==37||format==49))value=1;
  static constexpr VkComponentSwizzle map[]={VK_COMPONENT_SWIZZLE_R,VK_COMPONENT_SWIZZLE_G,VK_COMPONENT_SWIZZLE_B,VK_COMPONENT_SWIZZLE_A,
      VK_COMPONENT_SWIZZLE_ZERO,VK_COMPONENT_SWIZZLE_ONE};
  return value<6?map[value]:VK_COMPONENT_SWIZZLE_IDENTITY;
}
VkImageViewType TextureViewType(uint32_t dimension) {
  return dimension==2?VK_IMAGE_VIEW_TYPE_3D:dimension==3?VK_IMAGE_VIEW_TYPE_CUBE:VK_IMAGE_VIEW_TYPE_2D;
}
}
FrameImage* FrameProcessor::NullTexture(VkImageViewType view_type) {
  const uint32_t kind=view_type==VK_IMAGE_VIEW_TYPE_3D?1:view_type==VK_IMAGE_VIEW_TYPE_CUBE?2:0;
  auto& image=null_textures_[kind];
  if(image.image)return &image;
  if(!gpu_.CreateImage(1,1,1,VK_FORMAT_R8G8B8A8_UNORM,VK_IMAGE_ASPECT_COLOR_BIT,image,error_,
      false,VK_SAMPLE_COUNT_1_BIT,view_type))Fail(error_);
  const std::array<uint8_t,24> black{};
  VkBufferImageCopy copy{};
  copy.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,image.layers};
  copy.imageExtent={1,1,1};
  if(gpu_.overlap_enabled()&&image.layers*4>gpu_.UploadBytesRemaining())Flush(ResolveBoundary::kMaintenance,FlushSite::kUploadSpace);
  if(!gpu_.UploadImage(image,std::span(black).first(image.layers*4),{&copy,1},error_))Fail(error_);
  return &image;
}
void FrameProcessor::TrimTextureSnapshots(size_t limit) {
  while(texture_snapshot_bytes_>limit) {
    TextureEntry* oldest=nullptr;
    for(auto& [key,entry]:textures_) {
      if(!entry.snapshot.empty()&&(!oldest||entry.used<oldest->used))oldest=&entry;
    }
    assert(oldest);
    texture_snapshot_bytes_-=oldest->snapshot.size();
    std::vector<uint8_t>().swap(oldest->snapshot);
    oldest->retry_snapshot_swap=swaps_+4;
  }
}
bool FrameProcessor::DepthSurfaceSampled(GpuSurface& surface,const xenos::xe_gpu_texture_fetch_t& fetch) {
   

  if(fetch.format!=xenos::TextureFormat::k_24_8)return false;
  auto as_color=fetch;
  as_color.format=xenos::TextureFormat::k_8_8_8_8;
  as_color.swizzle=surface.layout.swap_red_blue?(2|(1<<3)|(3<<9)):((1<<3)|(2<<6)|(3<<9));
   


  const bool packed_single_level=as_color.packed_mips&&!as_color.mip_min_level&&!as_color.mip_max_level;
  if(packed_single_level)as_color.packed_mips=0;
  if(!surface.layout.Matches(as_color))return false;
  if(packed_single_level)++gpu_surface_depth_packed_hits_;
  const uint32_t swizzle=uint32_t(fetch.swizzle);
  if(surface.view_swizzle==swizzle)return true;
   
  if(surface.view_swizzle!=~0u){++gpu_surface_depth_view_rejects_;return false;}
  constexpr uint32_t kDepthFormat=uint32_t(xenos::TextureFormat::k_24_8);
  const VkComponentMapping components={Component(swizzle&7,kDepthFormat),Component((swizzle>>3)&7,kDepthFormat),
      Component((swizzle>>6)&7,kDepthFormat),Component((swizzle>>9)&7,kDepthFormat)};
  if(!gpu_.ReplaceView(surface.image,VK_IMAGE_ASPECT_DEPTH_BIT,components,error_))Fail(error_);
  surface.view_swizzle=swizzle;
  if(GpuLog(6))REXLOG_INFO("NFSPS GPU-only: depth surface {:08X} {}x{} sampled as k_24_8 (swizzle {:03X})",
      surface.extent_start,surface.layout.width,surface.layout.height,swizzle);
  return true;
}
 





FrameImage* FrameProcessor::CubeFromSurfaces(uint32_t address,const xenos::xe_gpu_texture_fetch_t& fetch) {
  auto face_fetch=fetch;face_fetch.dimension=xenos::DataDimension::k2DOrStacked;
  const uint32_t size=fetch.size_2d.width+1;
   
  const uint32_t stride=((((size+31)&~31u)*((size+31)&~31u)*4)+4095)&~4095u;
  std::array<GpuSurface*,6> faces{};
  for(uint32_t i=0;i<6;++i) {
    auto it=gpu_surfaces_.find(address+i*stride);
    if(it==gpu_surfaces_.end())return nullptr;
    auto& face=it->second;
    if(face.depth||!face.full()||!face.layout.Matches(face_fetch))return nullptr;
    if(i) {
       
      const TextureByteRange range{face.extent_start,face.extent_end};
      if(surface_check_per_swap_&&face.checked_swap==swaps_&&
          texture_writes_.Unchanged(face.checked_writes,std::span(&range,1)))++gpu_surface_checks_skipped_;
      else {
        ++gpu_surface_checks_;
        const bool changed=face.fingerprint!=RangeFingerprint(face.extent_start,face.extent_end-face.extent_start);
        face.checked_swap=swaps_;face.checked_writes=texture_writes_.position();
        if(changed)return nullptr;
      }
    }
    faces[i]=&face;
  }
  auto& cube=surface_cubes_[address];
  if(cube.image.image&&(cube.image.width!=size||cube.image.format!=faces[0]->image.format)) {
     
    Flush(ResolveBoundary::kMaintenance,FlushSite::kOther);
    gpu_.DestroyImage(cube.image);cube.generation={};
  }
  if(!cube.image.image&&!gpu_.CreateImage(size,size,1,faces[0]->image.format,VK_IMAGE_ASPECT_COLOR_BIT,cube.image,error_,
      false,VK_SAMPLE_COUNT_1_BIT,VK_IMAGE_VIEW_TYPE_CUBE))Fail(error_);
  bool copied=false;
  for(uint32_t i=0;i<6;++i) {
    auto& face=*faces[i];
    face.consumed=true;face.last_use=++resolve_cache_clock_;
    if(cube.generation[i]==face.generation)continue;
    if(!gpu_.Copy(face.image,cube.image,0,0,size,size,error_,0,0,i))Fail(error_);
    cube.generation[i]=face.generation;copied=true;++cube_face_copies_;
  }
  if(copied&&!gpu_.ReadyForSampling(cube.image,error_))Fail(error_);
  return &cube.image;
}
FrameImage* FrameProcessor::Texture(uint32_t slot,const xenos::xe_gpu_texture_fetch_t& fetch) {
  if(fetch.type!=xenos::FetchConstantType::kTexture||fetch.stacked||fetch.exp_adjust||fetch.num_format) {
    Fail("native sampled texture dimension/type/exponent/number format unsupported in slot "+std::to_string(slot));
  }
  const uint32_t address=fetch.base_address<<12;
  ResolveDest* const rdest=FindResolveDest(address);
  if(rdest)++rdest->lookups;
  if(!gpu_surfaces_.empty()) {
    GpuSurface* surface=nullptr;uint32_t key=0;
    for(auto& [k,s]:gpu_surfaces_)if(address>=s.extent_start&&address<s.extent_end){surface=&s;key=k;break;}
    if(surface) {
      surface->consumed=true;
      surface->last_use=++resolve_cache_clock_;
      if(surface->has_image) {
         

        const TextureByteRange surface_range{surface->extent_start,surface->extent_end};
        const bool checked=surface_check_per_swap_&&surface->checked_swap==swaps_&&
            texture_writes_.Unchanged(surface->checked_writes,std::span(&surface_range,1));
        bool changed=false;
        if(checked)++gpu_surface_checks_skipped_;
        else {
          ++gpu_surface_checks_;
          changed=surface->fingerprint!=RangeFingerprint(surface->extent_start,surface->extent_end-surface->extent_start);
          surface->checked_swap=swaps_;surface->checked_writes=texture_writes_.position();
        }
        if(!changed&&cube_from_surfaces_&&address==key&&!surface->depth&&
            fetch.dimension==xenos::DataDimension::kCube) {
          if(FrameImage* cube=CubeFromSurfaces(address,fetch)) {
            ++gpu_surface_hits_;++cube_surface_hits_;
            if(rdest)++rdest->resident_hits;
            return cube;
          }
          ++cube_surface_declines_;
        }
        if(changed) {
           
          ++gpu_surface_cpu_changes_;
          surface->dirty.clear();
          DropGpuSurface(key,"guest CPU changed its bytes");
          BumpTextureEpoch(EpochReason::kResidentMismatch);
        } else if(address==key&&surface->full()&&surface->depth&&DepthSurfaceSampled(*surface,fetch)) {
          ++gpu_surface_hits_;++gpu_surface_depth_hits_;
          if(rdest)++rdest->resident_hits;
          return &surface->image;
        } else if(address==key&&surface->full()&&!surface->depth&&(surface->layout.Matches(fetch)||(presenting_&&[&] {
             
            const uint32_t expected=surface->layout.swap_red_blue?(2|(1<<3)|(3<<9)):((1<<3)|(2<<6)|(3<<9));
            const uint32_t w=(uint32_t(fetch.swizzle)>>9)&7;
            if((uint32_t(fetch.swizzle)&0x1FF)!=(expected&0x1FF)||(w!=4&&w!=5))return false;
            auto adjusted=fetch;adjusted.swizzle=expected;
            return surface->layout.Matches(adjusted);
          }()))) {
          if(!surface->layout.Matches(fetch))++gpu_surface_present_hits_;
          ++gpu_surface_hits_;
          if(rdest)++rdest->resident_hits;
          return &surface->image;
        } else {
           

          if(surface->full())++gpu_surface_misses_;else ++gpu_surface_partial_;
          if(GpuLog(5))REXLOG_INFO("NFSPS GPU-only: slot {} fetch {:08X} (pitch {}, {}x{}, dim {}, format {}, endian {}, swizzle {:03X}, tiled {}, "
              "mips {}-{} packed {}, signs {}{}{}{}, exp {}, num {}) vs surface {:08X} {}x{} endian {} swap {} covered {}/{}",
              slot,address,fetch.pitch<<5,fetch.size_2d.width+1,fetch.size_2d.height+1,uint32_t(fetch.dimension),
              uint32_t(fetch.format),uint32_t(fetch.endianness),uint32_t(fetch.swizzle),uint32_t(fetch.tiled),
              uint32_t(fetch.mip_min_level),uint32_t(fetch.mip_max_level),uint32_t(fetch.packed_mips),
              uint32_t(fetch.sign_x),uint32_t(fetch.sign_y),uint32_t(fetch.sign_z),uint32_t(fetch.sign_w),
              uint32_t(fetch.exp_adjust),uint32_t(fetch.num_format),key,surface->layout.width,surface->layout.height,
              uint32_t(surface->layout.endian),uint32_t(surface->layout.swap_red_blue),surface->covered_count,
              surface->blocks_x*surface->blocks_y);
          WritebackGpuSurface(*surface,ResolveBoundary::kRead,surface->full()?"texture layout differs":"surface not fully covered");
        }
      }
    }
  }
  if(auto resident=resolves_.find(address);resident!=resolves_.end()) {
    auto& entry=resident->second;
    if(entry.pending&&entry.layout.Matches(fetch)) {
      entry.last_use=++resolve_cache_clock_;
      ++resident_texture_hits_;
      ++deferred_texture_hits_;
      if(rdest)++rdest->resident_hits;
      return &entry.image;
    }
    if(entry.ready&&entry.layout.Matches(fetch)) {
      ResolveMirrorComparison comparison(entry.mirror);
      if(VisitGuestPhysical(address,entry.mirror.size(),ResolveMirrorComparison::Visit,&comparison)&&
          comparison.matches()) {
        entry.last_use=++resolve_cache_clock_;
        ++resident_texture_hits_;
        if(rdest)++rdest->resident_hits;
        return &entry.image;
      }
      entry.ready=false;
      ++resident_texture_mismatches_;
       

      BumpTextureEpoch(EpochReason::kResidentMismatch);
    }
  }
  std::array<uint32_t,6> key;std::memcpy(key.data(),&fetch,sizeof(fetch));
  auto it=textures_.find(key);
   


  const bool check_reuse=texture_epoch_cache_enabled_&&it!=textures_.end()&&
      it->second.checked_epoch==texture_epoch_&&it->second.stable_swaps>=2&&
      texture_writes_.Unchanged(it->second.checked_writes,std::span(it->second.ranges).first(it->second.range_count));
  if(check_reuse) {
    auto& entry=it->second;
    if(++entry.reuses<64) {
      if(entry.checked_writes!=texture_writes_.position()) {
        ++unrelated_texture_writes_;
        unrelated_texture_write_bytes_+=entry.raw_bytes;
        entry.checked_writes=texture_writes_.position();
      }
      entry.used=attempts_;
      ++texture_epoch_hits_;
      texture_copy_bytes_saved_+=entry.raw_bytes;
      texture_hash_bytes_saved_+=entry.raw_bytes;
      return &entry.image;
    }
    ++texture_epoch_checks_;
    ++texture_checks_[size_t(TextureCheck::kPeriodic)];
  } else if(texture_check_backoff_&&texture_epoch_cache_enabled_&&it!=textures_.end()&&
            it->second.stable_swaps>=2&&it->second.check_interval&&
            swaps_<it->second.next_check_swap&&swap_time_ms_<it->second.next_check_ms&&
            texture_writes_.Unchanged(it->second.checked_writes,std::span(it->second.ranges).first(it->second.range_count))) {
     

    auto& entry=it->second;
    entry.checked_writes=texture_writes_.position();
    entry.used=attempts_;
    ++texture_backoff_reuses_;
    texture_copy_bytes_saved_+=entry.raw_bytes;
    texture_hash_bytes_saved_+=entry.raw_bytes;
    return &entry.image;
  } else if(it!=textures_.end()) {
    const auto& entry=it->second;
    const auto check=!texture_epoch_cache_enabled_?TextureCheck::kEpochDisabled:
        entry.checked_epoch!=texture_epoch_?TextureCheck::kEpochChanged:
        entry.stable_swaps<2?TextureCheck::kUnstable:TextureCheck::kRangeWritten;
    ++texture_checks_[size_t(check)];
  }
   
  struct SlowTimer {
    FrameProcessor* self;size_t at;std::chrono::steady_clock::time_point start;
    ~SlowTimer(){++self->texture_slow_calls_[at];self->texture_slow_time_[at]+=std::chrono::steady_clock::now()-start;}
  } slow_timer{this,rdest?1u:0u,std::chrono::steady_clock::now()};
  if(rdest)++rdest->slow_lookups;
  const size_t slow_at=rdest?1:0;
  const bool one_dimensional=fetch.dimension==xenos::DataDimension::k1D;
  const bool volume=fetch.dimension==xenos::DataDimension::k3D;
  const bool cube=fetch.dimension==xenos::DataDimension::kCube;
  const uint32_t width=volume?fetch.size_3d.width+1:one_dimensional?fetch.size_1d.width+1:fetch.size_2d.width+1;
  const uint32_t height=volume?fetch.size_3d.height+1:one_dimensional?1:fetch.size_2d.height+1;
  const uint32_t depth=volume?fetch.size_3d.depth+1:1;
  const uint32_t largest=std::max({width,height,depth});
  if(!largest||largest>2048||!fetch.base_address||fetch.mip_min_level||(cube&&width!=height)||
      (one_dimensional&&(fetch.tiled||fetch.packed_mips)))Fail("native texture extent/base/min mip unsupported");
  const uint32_t levels=std::min(uint32_t(fetch.mip_max_level),uint32_t(std::bit_width(largest)-1))+1;
  if(levels>1&&(!std::has_single_bit(width)||!std::has_single_bit(height)||
      !std::has_single_bit(depth)||!fetch.mip_address))Fail("native NPOT/missing mip chain unsupported");
  const uint32_t signs[]={uint32_t(fetch.sign_x),uint32_t(fetch.sign_y),uint32_t(fetch.sign_z),uint32_t(fetch.sign_w)};
  bool sign=false,gamma=false;
  for(auto s:signs){if(s==2)Fail("biased unsigned texture requires shader conversion");sign|=s==1;gamma|=s==3;}
  if(sign&&gamma)Fail("mixed signed/gamma texture requires explicit component conversion");
  const uint32_t base_format=uint32_t(GetBaseFormat(fetch.format));
  if(sign&&(base_format==18||base_format==19||base_format==20||base_format==49||base_format==59))Fail("signed compressed texture conversion is unverified");
  if(gamma&&base_format!=6&&base_format!=14&&base_format!=18&&base_format!=19&&base_format!=20)Fail("native gamma conversion for this texture format is unsupported");
  if(sign)for(auto s:signs)if(s!=1)Fail("mixed signed texture components unsupported");
  if(gamma&&(signs[0]!=3||signs[1]!=3||signs[2]!=3||signs[3]==3))Fail("non-RGB gamma texture unsupported");
  const auto format=TextureFormat(fetch.format,sign,gamma);
  if(format==VK_FORMAT_UNDEFINED)Fail("native sampled texture format unsupported: "+std::to_string(uint32_t(fetch.format)));
  const auto* info=FormatInfo::Get(fetch.format);
  if(!info||!info->bytes_per_block())Fail("native texture block format invalid");
  if(volume&&(info->block_width!=1||info->block_height!=1))Fail("native compressed volume textures unsupported");
  const auto layout=texture_util::GetGuestTextureLayout(fetch.dimension,fetch.pitch,width,height,depth,
      fetch.tiled,fetch.format,fetch.packed_mips,true,levels-1);
  const uint32_t block_bytes=info->bytes_per_block(),block_log=std::countr_zero(block_bytes);
  if(!std::has_single_bit(block_bytes))Fail("native texture block size unsupported");
  struct RawLevel {
    const texture_util::TextureGuestLayout::Level* layout=nullptr;
    size_t offset=0,bytes=0;
    uint32_t address=0;
  };
  std::array<RawLevel,13> raw_levels{};
  size_t raw_size=0;
  for(uint32_t mip=0;mip<levels;++mip) {
    const uint32_t storage=mip?std::min(mip,layout.packed_level):0;
    auto& raw=raw_levels[mip?1+storage:0];
    if(raw.layout)continue;
    raw.layout=mip?&layout.mips[storage]:&layout.base;
    const uint64_t address=mip?(uint64_t(fetch.mip_address)<<12)+layout.mip_offsets_bytes[storage]:
        uint64_t(fetch.base_address)<<12;
    raw.offset=raw_size;
    raw.bytes=(size_t(raw.layout->level_data_extent_bytes)+3)&~size_t(3);
    if(!raw.bytes||raw.bytes>32*1024*1024||raw.offset+raw.bytes>64*1024*1024)
      Fail("native texture guest level exceeds memory budget");
    if(address>=0x20000000||raw.bytes>0x20000000-address)
      Fail("native texture source has no CPU shadow; slot "+std::to_string(slot));
    raw.address=uint32_t(address);
    raw_size+=raw.bytes;
  }
  const auto read_raw=[&](std::span<uint8_t> destination) {
    for(const auto& raw:raw_levels)if(raw.layout) {
      if(!ReadGuestPhysical(raw.address,destination.subspan(raw.offset,raw.bytes)))return false;
    }
    return true;
  };
  if(it!=textures_.end()) {
    auto& entry=it->second;
    bool raw_match=false;
    const bool compare_snapshot=entry.snapshot.size()==raw_size;
    uint64_t range_key=raw_size;
    for(const auto& raw:raw_levels)if(raw.layout) {
      const uint64_t part[2]={raw.address,raw.bytes};
      range_key=XXH3_64bits_withSeed(part,sizeof(part),range_key);
    }
    bool memo_hit=false;
    if(auto memo=texture_range_checks_.find(range_key);memo!=texture_range_checks_.end()&&
        memo->second.swap==swaps_&&memo->second.size==raw_size&&memo->second.hash==entry.hash&&
        texture_writes_.Unchanged(memo->second.writes,std::span(entry.ranges).first(entry.range_count))) {
      memo_hit=true;raw_match=true;
      ++texture_range_memo_hits_;texture_range_memo_bytes_+=raw_size;
    }
     

    if(memo_hit) {
    } else if(compare_snapshot) {
      raw_match=true;
      for(const auto& raw:raw_levels)if(raw.layout) {
         

        struct Compare {FrameProcessor* self;const uint8_t* expected;size_t remaining;bool equal;};
        Compare compare{this,entry.snapshot.data()+raw.offset,raw.bytes,true};
        if(!VisitGuestPhysical(raw.address,raw.bytes,[](void* context,const uint8_t* bytes,size_t size) {
          auto& c=*static_cast<Compare*>(context);
          if(!c.equal)return;
          if(size>c.remaining){c.equal=false;return;}
          if(size>=512*1024&&c.self->parallel_) {
            std::atomic<bool> differs{false};
            const uint8_t* expected=c.expected;
            auto band=[&](size_t begin,size_t end) {
              if(!differs.load(std::memory_order_relaxed)&&std::memcmp(bytes+begin,expected+begin,end-begin))
                differs.store(true,std::memory_order_relaxed);
            };
            c.self->Parallel(size,128*1024,64,band);
            ++c.self->parallel_texture_compares_;
            c.equal=!differs.load();
          } else c.equal=std::memcmp(bytes,c.expected,size)==0;
          c.expected+=size;c.remaining-=size;
        },&compare))
          Fail("native texture source has no CPU shadow; slot "+std::to_string(slot));
        if(!compare.equal||compare.remaining){raw_match=false;break;}
      }
    } else {
      ++texture_hash_validations_;texture_hash_validation_bytes_+=raw_size;
      texture_slow_hash_bytes_[slow_at]+=raw_size;if(rdest)rdest->hash_bytes+=raw_size;
      auto& hasher=texture_hasher_;
      hasher.Reset();
      struct HashVisit {FrameProcessor* self;ChunkHasher* hasher;};
      for(const auto& raw:raw_levels)if(raw.layout) {
        hasher.BeginLevel();
        HashVisit visit{this,&hasher};
        if(!VisitGuestPhysical(raw.address,raw.bytes,[](void* context,const uint8_t* bytes,size_t size) {
          auto& v=*static_cast<HashVisit*>(context);
          auto none=[](const uint8_t*,size_t,size_t){};
          v.self->HashBytes(*v.hasher,bytes,size,none);
        },&visit))Fail("native texture source has no CPU shadow; slot "+std::to_string(slot));
        hasher.EndLevel();
      }
      raw_match=entry.hash==hasher.Digest();
    }
    if(raw_match) {
      if(!memo_hit)texture_range_checks_[range_key]={swaps_,texture_writes_.position(),entry.hash,raw_size};
      if(entry.check_interval)++texture_backoff_checks_;
      if(entry.stable_swaps>=2) {
        entry.check_interval=entry.check_interval?std::min(entry.check_interval*2,texture_check_max_swaps_):1u;
        entry.next_check_swap=swaps_+entry.check_interval;
        entry.next_check_ms=swap_time_ms_+texture_check_max_ms_;
      }
      entry.used=attempts_;
      entry.checked_epoch=texture_epoch_;
      entry.checked_writes=texture_writes_.position();
      if(entry.checked_swap!=swaps_) {
        entry.checked_swap=swaps_;
        entry.stable_swaps=std::min(entry.stable_swaps+1,2u);
      }
      entry.reuses=0;
      ++texture_raw_hits_;
      texture_copy_bytes_saved_+=raw_size;
      if(compare_snapshot) {
        ++texture_snapshot_hits_;
        texture_snapshot_compared_+=raw_size;
        texture_slow_compare_bytes_[slow_at]+=raw_size;if(rdest)rdest->compare_bytes+=raw_size;
        texture_hash_bytes_saved_+=raw_size;
      } else if(entry.stable_swaps>=2&&swaps_>=entry.retry_snapshot_swap&&raw_size>=64*1024) {
        const size_t budget=std::min(kSnapshotBudget,texture_budget_-texture_bytes_);
         

        if(raw_size<=budget/4) {
          entry.retry_snapshot_swap=swaps_+4;
          TrimTextureSnapshots(budget-raw_size);
          std::vector<uint8_t> snapshot(raw_size);
          auto& hasher=texture_hasher_;
          hasher.Reset();
          bool copied=read_raw(snapshot);
          if(copied)for(const auto& raw:raw_levels)if(raw.layout) {
            hasher.BeginLevel();
            auto none=[](const uint8_t*,size_t,size_t){};
            HashBytes(hasher,snapshot.data()+raw.offset,raw.bytes,none);
            hasher.EndLevel();
          }
          if(copied&&entry.hash==hasher.Digest()) {
            texture_snapshot_bytes_+=snapshot.size();
            entry.snapshot=std::move(snapshot);
          }
        }
      }
      return &entry.image;
    }
    if(check_reuse) {
      texture_epoch_cache_enabled_=false;
      REXLOG_WARN("NFSPS native: texture changed within a coherency interval in slot {}; reverting to full validation",slot);
    }
  }
   

  const auto upload_start=std::chrono::steady_clock::now();
   


  auto& swapped=texture_swapped_;
  swapped.resize(raw_size);
  auto& upload_hasher=texture_hasher_;
  upload_hasher.Reset();
  struct SwapVisit {FrameProcessor* self;ChunkHasher* hasher;uint8_t* out;xenos::Endian endian;};
  for(const auto& raw:raw_levels)if(raw.layout) {
    upload_hasher.BeginLevel();
    SwapVisit visit{this,&upload_hasher,swapped.data()+raw.offset,xenos::Endian(fetch.endianness)};
    if(!VisitGuestPhysical(raw.address,raw.bytes,[](void* context,const uint8_t* bytes,size_t size) {
      auto& v=*static_cast<SwapVisit*>(context);
      auto swap=[&](const uint8_t* source,size_t position,size_t count) {
        texture_conversion::CopySwapBlock(v.endian,v.out+position,source,count);
      };
      v.self->HashBytes(*v.hasher,bytes,size,swap);
    },&visit)||upload_hasher.level_position!=raw.bytes)
      Fail("native texture source has no CPU shadow; slot "+std::to_string(slot));
    upload_hasher.EndLevel();
  }
  const uint64_t hash=upload_hasher.Digest();
   
  auto& data=texture_upload_;data.clear();
  auto& copies=texture_copies_;copies.clear();
  const bool fast_copy=fast_texture_detile_&&base_format!=uint32_t(xenos::TextureFormat::k_24_8)&&!(fetch.tiled&&volume);
  for(uint32_t mip=0;mip<levels;++mip) {
    const uint32_t storage=mip?std::min(mip,layout.packed_level):0;
    const auto& raw=raw_levels[mip?1+storage:0];
    const auto& level=*raw.layout;
    const uint32_t w=std::max(1u,width>>mip),h=std::max(1u,height>>mip),d=std::max(1u,depth>>mip);
    const uint32_t bw=(w+info->block_width-1)/info->block_width,bh=(h+info->block_height-1)/info->block_height;
    uint32_t ox=0,oy=0,oz=0;
    if(fetch.packed_mips)texture_util::GetPackedMipOffset(width,height,depth,fetch.format,mip,ox,oy,oz);
    const size_t offset=(data.size()+15)&~size_t(15),bytes=size_t(bw)*bh*d*layout.array_size*block_bytes;
    if(offset+bytes>32*1024*1024)Fail("native texture upload exceeds memory budget");
    data.resize(offset+bytes);
    const uint32_t pitch=level.row_pitch_bytes/block_bytes;
    texture_detile_blocks_+=uint64_t(bw)*bh*d*layout.array_size;
    if(fast_copy) {
      texture_detile::Level copy_level;
      copy_level.source=swapped.data()+raw.offset;copy_level.source_bytes=raw.bytes;
      copy_level.destination=data.data()+offset;
      copy_level.bw=bw;copy_level.bh=bh;copy_level.d=d;copy_level.layers=layout.array_size;
      copy_level.ox=ox;copy_level.oy=oy;copy_level.oz=oz;
      copy_level.block_bytes=block_bytes;copy_level.block_log=block_log;
      copy_level.row_pitch_bytes=level.row_pitch_bytes;
      copy_level.array_slice_stride_bytes=level.array_slice_stride_bytes;
      copy_level.z_slice_stride_block_rows=level.z_slice_stride_block_rows;
      copy_level.tiled=fetch.tiled;
      const auto tiled_offset=[](int32_t x,int32_t y,uint32_t p,uint32_t l) {
        return texture_util::GetTiledOffset2D(x,y,p,l);
      };
      if(parallel_&&d==1&&layout.array_size==1&&bh>=64&&bytes>=512*1024) {
         
        std::atomic<bool> outside{false};
        std::atomic<uint64_t> copies_done{0};
        auto band=[&](size_t begin,size_t end) {
          texture_detile::Level part=copy_level;
          part.oy+=uint32_t(begin);part.bh=uint32_t(end-begin);
          part.destination+=begin*size_t(bw)*block_bytes;
          uint64_t calls=0;
          if(!texture_detile::CopyLevel(part,tiled_offset,&calls))outside=true;
          copies_done+=calls;
        };
        Parallel(bh,32,8,band);
        texture_detile_copies_+=copies_done.load();
        if(outside)Fail("native texture block outside guest level");
      } else if(!texture_detile::CopyLevel(copy_level,tiled_offset,&texture_detile_copies_))
        Fail("native texture block outside guest level");
    } else for(uint32_t layer=0;layer<layout.array_size;++layer)for(uint32_t z=0;z<d;++z)
        for(uint32_t y=0;y<bh;++y)for(uint32_t x=0;x<bw;++x) {
      const uint32_t bx=x+ox,by=y+oy,bz=z+oz;
      uint64_t from=uint64_t(layer)*level.array_slice_stride_bytes;
      if(!fetch.tiled) {
        from+=(uint64_t(bz)*level.z_slice_stride_block_rows+by)*level.row_pitch_bytes+uint64_t(bx)*block_bytes;
      } else if(volume) {
        from+=uint32_t(texture_util::GetTiledOffset3D(bx,by,bz,pitch,level.z_slice_stride_block_rows,block_log));
      } else {
        from+=uint32_t(texture_util::GetTiledOffset2D(bx,by,pitch,block_log));
      }
      if(from>raw.bytes||block_bytes>raw.bytes-from)Fail("native texture block outside guest level");
      const auto* source=swapped.data()+raw.offset+from;
      auto* pixel=data.data()+offset+(((size_t(layer)*d+z)*bh+y)*bw+x)*block_bytes;
      if(base_format==uint32_t(xenos::TextureFormat::k_24_8)) {
        uint32_t packed;
        std::memcpy(&packed,source,sizeof(packed));
        const float depth_value=DepthStencilUnorm(packed);
        std::memcpy(pixel,&depth_value,sizeof(depth_value));
      } else {
        std::memcpy(pixel,source,block_bytes);
      }
    }
    VkBufferImageCopy copy{};copy.bufferOffset=offset;
    copy.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,mip,0,layout.array_size};
    copy.imageExtent={w,h,d};copies.push_back(copy);
  }
  if(it!=textures_.end()) {
    ++texture_reuploads_;
    if(it->second.check_interval)++texture_backoff_late_changes_;
  }
  if(it!=textures_.end()&&texture_update_in_place_&&it->second.bytes==data.size()&&it->second.image.image) {
     


    auto& entry=it->second;
    texture_snapshot_bytes_-=entry.snapshot.size();std::vector<uint8_t>().swap(entry.snapshot);
    entry.hash=hash;entry.used=attempts_;entry.raw_bytes=uint32_t(raw_size);
    entry.checked_epoch=texture_epoch_;entry.checked_swap=swaps_;entry.checked_writes=texture_writes_.position();
    entry.stable_swaps=0;entry.reuses=0;entry.retry_snapshot_swap=0;
    entry.check_interval=0;entry.next_check_swap=0;entry.next_check_ms=0;
    if(gpu_.overlap_enabled()&&data.size()>gpu_.UploadBytesRemaining())Flush(ResolveBoundary::kMaintenance,FlushSite::kUploadSpace);
    if(!gpu_.UploadImage(entry.image,data,copies,error_))Fail(error_);
    ++texture_in_place_updates_;
    texture_upload_source_bytes_+=raw_size;texture_upload_bytes_+=data.size();
    texture_slow_upload_bytes_[slow_at]+=raw_size;if(rdest){++rdest->uploads;rdest->upload_bytes+=raw_size;}
    if(fetch.tiled)++texture_tiled_uploads_;
    auto& format_stats=texture_upload_formats_[uint32_t(fetch.format)];
    ++format_stats.first;format_stats.second+=raw_size;
    texture_upload_time_+=std::chrono::steady_clock::now()-upload_start;
    ++texture_uploads_;return &entry.image;
  }
  if(it!=textures_.end()) {
     

    Flush(ResolveBoundary::kMaintenance,FlushSite::kTextureEvict);texture_bytes_-=it->second.bytes;texture_snapshot_bytes_-=it->second.snapshot.size();
    gpu_.DestroyImage(it->second.image);textures_.erase(it);++texture_evictions_[0];
  }
  while(textures_.size()>=texture_entry_limit_||texture_bytes_+data.size()>texture_budget_) {
    if(textures_.empty())Fail("native texture cache allocation exceeds budget");
    ++texture_evictions_[textures_.size()>=texture_entry_limit_?1:2];
    auto old=std::min_element(textures_.begin(),textures_.end(),[](const auto& a,const auto& b){return a.second.used<b.second.used;});
    Flush(ResolveBoundary::kMaintenance,FlushSite::kTextureEvict);texture_bytes_-=old->second.bytes;texture_snapshot_bytes_-=old->second.snapshot.size();
    gpu_.DestroyImage(old->second.image);textures_.erase(old);
  }
  TrimTextureSnapshots(texture_budget_-texture_bytes_-data.size());
  auto& entry=textures_[key];entry.hash=hash;entry.used=attempts_;entry.bytes=uint32_t(data.size());
  entry.raw_bytes=uint32_t(raw_size);
  entry.checked_epoch=texture_epoch_;
  entry.checked_swap=swaps_;
  entry.checked_writes=texture_writes_.position();
  for(const auto& raw:raw_levels)if(raw.layout) {
    entry.ranges[entry.range_count++]={raw.address,raw.address+uint32_t(raw.bytes)};
  }
  const VkComponentMapping components={Component(fetch.swizzle&7,base_format),Component((fetch.swizzle>>3)&7,base_format),
      Component((fetch.swizzle>>6)&7,base_format),Component((fetch.swizzle>>9)&7,base_format)};
  if(!gpu_.CreateImage(width,height,levels,format,VK_IMAGE_ASPECT_COLOR_BIT,entry.image,error_,false,
      VK_SAMPLE_COUNT_1_BIT,TextureViewType(uint32_t(fetch.dimension)),depth,components))Fail(error_);
  if(gpu_.overlap_enabled()&&data.size()>gpu_.UploadBytesRemaining())Flush(ResolveBoundary::kMaintenance,FlushSite::kUploadSpace);
  if(!gpu_.UploadImage(entry.image,data,copies,error_))Fail(error_);
  texture_upload_source_bytes_+=raw_size;texture_upload_bytes_+=data.size();
    texture_slow_upload_bytes_[slow_at]+=raw_size;if(rdest){++rdest->uploads;rdest->upload_bytes+=raw_size;}
  if(fetch.tiled)++texture_tiled_uploads_;
  auto& format_stats=texture_upload_formats_[uint32_t(fetch.format)];
  ++format_stats.first;format_stats.second+=raw_size;
  texture_upload_time_+=std::chrono::steady_clock::now()-upload_start;
  texture_bytes_+=data.size();++texture_uploads_;return &entry.image;
}
VkSampler FrameProcessor::TextureSampler(const xenos::xe_gpu_texture_fetch_t& fetch,uint32_t levels) {
  auto address=[&](uint32_t value) {
    switch(value) {
      case 0:return VK_SAMPLER_ADDRESS_MODE_REPEAT;
      case 1:return VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT;
      case 2:return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
      case 3:if(gpu_.device()->properties().samplerMirrorClampToEdge)return VK_SAMPLER_ADDRESS_MODE_MIRROR_CLAMP_TO_EDGE;break;
      case 6:return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
    }
    Fail("native sampler clamp mode unsupported");
  };
  VkSamplerCreateInfo sampler{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
  if(uint32_t(fetch.mag_filter)>1||uint32_t(fetch.min_filter)>1||uint32_t(fetch.mip_filter)>2||uint32_t(fetch.aniso_filter)>1)
    Fail("native sampler filter/aniso override unsupported");
  sampler.magFilter=fetch.mag_filter==xenos::TextureFilter::kLinear?VK_FILTER_LINEAR:VK_FILTER_NEAREST;
  sampler.minFilter=fetch.min_filter==xenos::TextureFilter::kLinear?VK_FILTER_LINEAR:VK_FILTER_NEAREST;
  sampler.mipmapMode=uint32_t(fetch.mip_filter)==1?VK_SAMPLER_MIPMAP_MODE_LINEAR:VK_SAMPLER_MIPMAP_MODE_NEAREST;
  sampler.addressModeU=address(uint32_t(fetch.clamp_x));sampler.addressModeV=address(uint32_t(fetch.clamp_y));sampler.addressModeW=address(uint32_t(fetch.clamp_z));
  sampler.mipLodBias=float(fetch.lod_bias)/32.0f;
  sampler.minLod=float(fetch.mip_min_level);sampler.maxLod=uint32_t(fetch.mip_filter)==2?sampler.minLod:float(levels-1);
  if(uint32_t(fetch.border_color)>1)Fail("native sampler border color unsupported");
  sampler.borderColor=uint32_t(fetch.border_color)==1?VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE:VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK;
  auto result=gpu_.Sampler(sampler,error_);if(!result)Fail(error_);return result;
}
bool FrameProcessor::Textures(FrameDraw& draw,Shared& shared,LoadedShader* vertex,LoadedShader* pixel) {
  std::array<bool,16> used{};
  std::array<xenos::xe_gpu_texture_fetch_t,16> prepared;
  for(auto* shader:{vertex,pixel})if(shader)for(const auto& binding:shader->texture_bindings()) {
    const auto& instr=binding.fetch_instr;const auto& a=instr.attributes;const auto slot=binding.fetch_constant;
    if(slot>=16||shader==vertex){error_="native texture instruction stage/slot unsupported";return false;}
    const auto view_type=TextureViewType(uint32_t(instr.dimension));
    auto fetch=register_file_->GetTextureFetch(slot);
    const bool unbound=fetch.type==xenos::FetchConstantType::kInvalidTexture&&
        !fetch.base_address&&!fetch.mip_address;
    if(!unbound&&view_type!=TextureViewType(uint32_t(fetch.dimension))) {
      error_="native sampled texture view does not match its instruction in slot "+std::to_string(slot);
      return false;
    }
    if(a.mag_filter!=xenos::TextureFilter::kUseFetchConst)fetch.mag_filter=a.mag_filter;
    if(a.min_filter!=xenos::TextureFilter::kUseFetchConst)fetch.min_filter=a.min_filter;
    if(a.mip_filter!=xenos::TextureFilter::kUseFetchConst)fetch.mip_filter=a.mip_filter;
    if(a.aniso_filter!=xenos::AnisoFilter::kUseFetchConst)fetch.aniso_filter=a.aniso_filter;
    if(view_type==VK_IMAGE_VIEW_TYPE_3D&&!unbound) {
      const auto vol_mag=a.vol_mag_filter==xenos::TextureFilter::kUseFetchConst?
          xenos::TextureFilter(fetch.vol_mag_filter):a.vol_mag_filter;
      const auto vol_min=a.vol_min_filter==xenos::TextureFilter::kUseFetchConst?
          xenos::TextureFilter(fetch.vol_min_filter):a.vol_min_filter;
      if(vol_mag!=fetch.mag_filter||vol_min!=fetch.min_filter) {
        error_="native volume texture has different XY and Z filters in slot "+std::to_string(slot);
        return false;
      }
    }
    if(view_type!=VK_IMAGE_VIEW_TYPE_2D&&(a.offset_x!=0||a.offset_y!=0||a.offset_z!=0)) {
      error_="native volume/cube texture instruction offsets unsupported in slot "+std::to_string(slot);
      return false;
    }
     

    const bool lod_invariant=!fetch.mip_min_level&&!fetch.mip_max_level&&
        fetch.mag_filter==fetch.min_filter&&fetch.aniso_filter<=xenos::AnisoFilter::kMax_1_1;
    const bool has_lowered_bias=draw.pixel&&draw.pixel->has_texture_lod_bias&&
        instr.dimension==xenos::FetchOpDimension::k2D&&a.use_computed_lod;
    if(a.unnormalized_coordinates||a.use_register_gradients||
        (a.use_register_lod&&!lod_invariant&&!has_lowered_bias)||
        a.lod_bias!=0.0f||(!a.use_computed_lod&&fetch.mip_max_level>0)) {
      error_="native texture instruction LOD/coordinate mode unsupported in slot "+std::to_string(slot);
      return false;
    }
    if(used[slot]) {
      if(draw.textures[slot]->view_type!=view_type||std::memcmp(&prepared[slot],&fetch,sizeof(fetch))) {
        error_="same native texture slot has conflicting instruction overrides";return false;
      }
      ++repeated_texture_bindings_;
      continue;
    }
    auto* image=unbound?NullTexture(view_type):Texture(slot,fetch);
    auto sampler=TextureSampler(fetch,image->mips);
    prepared[slot]=fetch;
    used[slot]=true;draw.textures[slot]=image;draw.samplers[slot]=sampler;
    if(view_type==VK_IMAGE_VIEW_TYPE_3D)shared.textures_3d[slot]=slot;
    else if(view_type==VK_IMAGE_VIEW_TYPE_CUBE)shared.textures_cube[slot]=slot;
    else shared.textures_2d[slot]=slot;
    shared.samplers[slot]=slot;
    shared.inverse_size[slot][0]=1.0f/float(image->width);shared.inverse_size[slot][1]=1.0f/float(image->height);
  }
  return true;
}
namespace {
struct PositionSink final:ShaderInterpreter::ExportSink {
  float position[4]{};uint32_t mask=0;
  void Export(ucode::ExportRegister reg,const float* value,uint32_t written) override {
    if(reg!=ucode::ExportRegister::kVSPosition)return;
    for(uint32_t i=0;i<4;++i)if(written&(1u<<i))position[i]=value[i];mask|=written;
  }
};
struct ColorSink final:ShaderInterpreter::ExportSink {
  float color[4]{};uint32_t mask=0;
  void Export(ucode::ExportRegister reg,const float* value,uint32_t written) override {
    if(reg!=ucode::ExportRegister::kPSColor0)return;
    for(uint32_t i=0;i<4;++i)if(written&(1u<<i))color[i]=value[i];mask|=written;
  }
};
}
bool FrameProcessor::InternalClear(LoadedShader& vertex, LoadedShader* pixel,
    const std::vector<uint32_t>& indices, FrameDraw& draw, uint32_t surface_width) {
  const auto& regs = *register_file_;
  const auto& blend=draw.blends[0];
  const bool clear_color=blend.colorWriteMask!=0;
  if(vertex.ucode_data_hash()!=0x0A6D1DD7767FDF27ull||indices.size()!=3||
      (clear_color&&(!pixel||pixel->ucode_data_hash()!=0x2E372EA28CC404B7ull))) {
    error_="rectangle shader is not the verified internal clear program";return false;
  }
  const auto control=draw_util::GetNormalizedDepthControl(regs);
  const auto stencil=regs.Get<reg::RB_STENCILREFMASK>();
  const bool clear_depth = control.z_enable && control.z_write_enable;
  if((control.z_enable&&(!clear_depth||control.zfunc!=xenos::CompareFunction::kAlways))||
      (clear_color&&(blend.colorWriteMask!=15||blend.srcColorBlendFactor!=VK_BLEND_FACTOR_ONE||
       blend.dstColorBlendFactor!=VK_BLEND_FACTOR_ZERO||blend.colorBlendOp!=VK_BLEND_OP_ADD||
       blend.srcAlphaBlendFactor!=VK_BLEND_FACTOR_ONE||blend.dstAlphaBlendFactor!=VK_BLEND_FACTOR_ZERO||
       blend.alphaBlendOp!=VK_BLEND_OP_ADD))||draw.specialization) {
    error_="internal clear has non-replace color/depth/alpha state";return false;
  }
  const bool clear_stencil=control.stencil_enable!=0;
  if(clear_stencil&&(!clear_depth||control.stencilfunc!=xenos::CompareFunction::kAlways||control.stencilzpass!=xenos::StencilOp::kReplace||
      stencil.stencilwritemask!=255||control.backface_enable)) {
    error_="internal clear has non-replace stencil state";return false;
  }
  if(!ShaderInterpreter::CanInterpretShader(vertex)||(clear_color&&!ShaderInterpreter::CanInterpretShader(*pixel))) {
    error_="internal clear shader cannot be interpreted";return false;
  }
  if (!regs.Get<reg::PA_CL_CLIP_CNTL>().clip_disable || regs.Get<reg::PA_CL_CLIP_CNTL>().ucp_ena) {
    error_="internal clear requires unclipped screen-space coordinates";return false;
  }
   


  draw_util::ViewportInfo viewport{};
  constexpr uint32_t guest_extent = xenos::kTexture2DCubeMaxWidthHeight;
  draw_util::GetHostViewportInfo(regs, 1, 1, false, guest_extent, guest_extent, true,
                                 control, false, false, false, viewport);
  ShaderInterpreter interpreter(regs,*memory_);interpreter.SetShader(vertex);
  std::array<std::array<float, 2>, 3> positions{};
  float z=0;
  const auto vte=regs.Get<reg::PA_CL_VTE_CNTL>();
  for(uint32_t n=0;n<3;++n) {
    PositionSink sink;interpreter.SetExportSink(&sink);
    std::memset(interpreter.temp_registers(),0,xenos::kMaxShaderTempRegisters*4*sizeof(float));
    interpreter.temp_registers()[0]=float(indices[n]);interpreter.Execute();
    if(sink.mask!=15){error_="internal clear did not export a complete position";return false;}
    float w=sink.position[3];if(!vte.vtx_w0_fmt)w=1.0f/w;
    const float x=((vte.vtx_xy_fmt?sink.position[0]:sink.position[0]/w)*viewport.ndc_scale[0]+viewport.ndc_offset[0]+1)*float(viewport.xy_extent[0])*0.5f+float(viewport.xy_offset[0]);
    const float y=((vte.vtx_xy_fmt?sink.position[1]:sink.position[1]/w)*viewport.ndc_scale[1]+viewport.ndc_offset[1]+1)*float(viewport.xy_extent[1])*0.5f+float(viewport.xy_offset[1]);
    const float depth=((vte.vtx_z_fmt?sink.position[2]:sink.position[2]/w)*viewport.ndc_scale[2]+viewport.ndc_offset[2])*(viewport.z_max-viewport.z_min)+viewport.z_min;
    if(!std::isfinite(depth)||(clear_depth&&(depth<0.0f||depth>1.0f))) {
      error_="internal clear produced invalid bounds";return false;
    }
    if(n&&std::abs(z-depth)>0.000001f){error_="internal clear has varying depth";return false;}
    z=depth;positions[n]={x,y};
  }
  const ClearRectangle scissor{draw.scissor.offset.x,draw.scissor.offset.y,
      draw.scissor.offset.x+int32_t(draw.scissor.extent.width),
      draw.scissor.offset.y+int32_t(draw.scissor.extent.height)};
  ClearRectangle bounds{};
  const bool multisampled = regs.Get<reg::RB_SURFACE_INFO>().msaa_samples != xenos::MsaaSamples::k1X;
  if (!GetClearRectangle(positions, scissor, multisampled, bounds)) {
    error_="internal clear does not cover an axis-aligned whole-sample rectangle";return false;
  }
  if (bounds.right <= bounds.left || bounds.bottom <= bounds.top) return true;
  if (bounds.bottom > 2048) {
    error_="native clear geometry exceeds the attachment height limit: bottom="+std::to_string(bounds.bottom);
    return false;
  }
  ColorSink color;
  if(clear_color) {
    interpreter.SetShader(*pixel);interpreter.SetExportSink(&color);
    std::memset(interpreter.temp_registers(),0,xenos::kMaxShaderTempRegisters*4*sizeof(float));interpreter.Execute();
    if(color.mask!=15){error_="internal clear did not export a complete color";return false;}
  }
  const uint32_t height=(uint32_t(bounds.bottom)+31)&~31u;
  draw.scissor={{bounds.left,bounds.top},{uint32_t(bounds.right-bounds.left),uint32_t(bounds.bottom-bounds.top)}};
  const bool full_width_clear=bounds.left==0 && bounds.top==0 && uint32_t(bounds.right)==surface_width;
  if(clear_color)draw.colors[0]=Target(false,surface_width,height,uint32_t(bounds.bottom),
      full_width_clear?TargetWrite::kFullWidthClear:TargetWrite::kPartial);
  if(clear_depth)draw.depth=Target(true,surface_width,height,uint32_t(bounds.bottom),
      full_width_clear&&clear_stencil?TargetWrite::kFullWidthClear:TargetWrite::kPartial);
  if(!gpu_.Clear(draw.colors[0],draw.depth,color.color,z,stencil.stencilref,draw.scissor,error_,clear_stencil))return false;
  if(draw.colors[0]||draw.depth)last_depth_clear_={};
  if(clear_depth&&clear_stencil&&!clear_color) {
    const auto surface=regs.Get<reg::RB_SURFACE_INFO>();
    const uint32_t depth=uint32_t(std::lround(double(z)*16777215.0));
    last_depth_clear_={draw.depth,
        {uint32_t(bounds.left),uint32_t(bounds.top),draw.scissor.extent.width,draw.scissor.extent.height},
        regs.Get<reg::RB_DEPTH_INFO>().depth_base,
        xenos::GetSurfacePitchTiles(surface_width,surface.msaa_samples,false),
        PackDepthStencil(depth,uint8_t(stencil.stencilref))};
  }
  return true;
}
bool FrameProcessor::IssueDraw(xenos::PrimitiveType primitive,uint32_t count,IndexBufferInfo* index,bool major) {
  if(TracingTiles()) {
    ++frame_draws_;
    const uint32_t window=(*register_file_)[XE_GPU_REG_PA_SC_WINDOW_OFFSET];
    if(!ib_trace_.empty()) {
      auto& ib=ib_trace_.back();
      if(!ib.drew) {
        ib.drew=true;ib.window=window;ib.bin=bin_select_;ib.mask=bin_mask_;
        ib.scissor_tl=(*register_file_)[XE_GPU_REG_PA_SC_WINDOW_SCISSOR_TL];
        ib.scissor_br=(*register_file_)[XE_GPU_REG_PA_SC_WINDOW_SCISSOR_BR];
      }
      ++ib.draws;
    }
    ++tile_draws_[{window,bin_select_}];
  }
  if(!gpu_.overlap_enabled()&&pending_resolve_count_&&gpu_.UploadBytesRemaining()<16*1024*1024)FlushPendingResolves();
  if(pipelined_readbacks_&&gpu_.UploadBytesRemaining()<4*1024*1024) {
     

    bool kicked=false;
    if(!gpu_.Kick(error_,0,true,kicked))Fail(error_);
    if(kicked)++upload_kicks_;
    else Flush();
  }
  ++attempts_;
  if(attempts_==1) {
    REXLOG_INFO("NFSPS native: first guest draw packet, primitive={}, vertices={}",uint32_t(primitive),count);
    Report("RUNNING","Processing the first guest draw packet.");
  }
  capture_.Draw(*register_file_,active_vertex_shader(),active_pixel_shader(),uint32_t(primitive),count,
      index?index->guest_base:0,index?uint32_t(index->length):0,index?uint32_t(index->format):0,
      index?uint32_t(index->endianness):0,major,memory_->physical_membase());
  const auto& regs=*register_file_;
  const auto mode=regs.Get<reg::RB_MODECONTROL>().edram_mode;
  if(mode==xenos::EdramMode::kCopy)return IssueCopy();
  if(!count||mode==xenos::EdramMode::kNoOperation)return true;
  if(mode!=xenos::EdramMode::kColorDepth&&mode!=xenos::EdramMode::kDepthOnly)Fail("native EDRAM draw mode unsupported");
  auto* vs=static_cast<LoadedShader*>(active_vertex_shader());
  auto* ps=mode==xenos::EdramMode::kColorDepth?static_cast<LoadedShader*>(active_pixel_shader()):nullptr;
  if(!vs||(mode==xenos::EdramMode::kColorDepth&&!ps))Fail("draw is missing an active shader");
  const auto dc=draw_util::GetNormalizedDepthControl(regs);
  const uint32_t color_mask=ps?draw_util::GetNormalizedColorMask(regs,ps->writes_color_targets()):0;
   

  if(!color_mask&&!dc.z_write_enable&&!dc.stencil_enable)return true;
  const auto surface=regs.Get<reg::RB_SURFACE_INFO>();
  draw_util::Scissor scissor{};draw_util::GetScissor(regs,scissor);
  if(!scissor.extent[0]||!scissor.extent[1])return true;
  if(!surface.surface_pitch||surface.surface_pitch>2048)Fail("native draw surface pitch unsupported");
  const uint32_t width=surface.surface_pitch;
   



  if(width>=1600) {
    ++shadow_map_draws_;
    if(ps&&!color_mask) {
      ++shadow_map_colorless_ps_;
      const auto shadow_cc=regs.Get<reg::RB_COLORCONTROL>();
      const bool alpha_test=shadow_cc.alpha_test_enable&&uint32_t(shadow_cc.alpha_func)!=7;   
      if(shadow_skip_alpha_tested_&&(alpha_test||ps->kills_pixels()||ps->writes_depth())) {
        ++shadow_alpha_tested_skipped_;
        return true;
      }
    }
  }
  FrameDraw draw;draw.scissor={{int32_t(scissor.offset[0]),int32_t(scissor.offset[1])},{scissor.extent[0],scissor.extent[1]}};
  const auto raster=regs.Get<reg::PA_SU_SC_MODE_CNTL>();
  if(raster.poly_offset_front_enable||raster.poly_offset_back_enable||raster.poly_offset_para_enable||raster.persp_corr_dis||raster.multi_prim_ib_ena)
    Fail("native polygon offset/interpolation/primitive restart state unsupported");
  draw.cull=(raster.cull_front?VK_CULL_MODE_FRONT_BIT:0)|(raster.cull_back?VK_CULL_MODE_BACK_BIT:0);
  draw.front=raster.face?VK_FRONT_FACE_CLOCKWISE:VK_FRONT_FACE_COUNTER_CLOCKWISE;
  draw.depth_state.depthTestEnable=dc.z_enable;draw.depth_state.depthWriteEnable=dc.z_write_enable;draw.depth_state.depthCompareOp=VkCompareOp(uint32_t(dc.zfunc));
  draw.depth_state.stencilTestEnable=dc.stencil_enable;
  auto stencil=[&](bool back) {
    const auto mask=regs.Get<reg::RB_STENCILREFMASK>(back?XE_GPU_REG_RB_STENCILREFMASK_BF:XE_GPU_REG_RB_STENCILREFMASK);
    return VkStencilOpState{Stencil(uint32_t(back?dc.stencilfail_bf:dc.stencilfail)),Stencil(uint32_t(back?dc.stencilzpass_bf:dc.stencilzpass)),
      Stencil(uint32_t(back?dc.stencilzfail_bf:dc.stencilzfail)),VkCompareOp(uint32_t(back?dc.stencilfunc_bf:dc.stencilfunc)),mask.stencilmask,mask.stencilwritemask,mask.stencilref};
  };
  draw.depth_state.front=stencil(false);draw.depth_state.back=stencil(dc.backface_enable!=0);
  for(uint32_t i=0;i<draw.colors.size();++i) {
    const uint32_t write_mask=(color_mask>>(i*4))&15;
    if(!write_mask)continue;
    const auto blend=regs.Get<reg::RB_BLENDCONTROL>(reg::RB_BLENDCONTROL::rt_register_indices[i]);
    if(uint32_t(blend.color_srcblend)>16||uint32_t(blend.color_destblend)>16||
        uint32_t(blend.alpha_srcblend)>16||uint32_t(blend.alpha_destblend)>16||
        uint32_t(blend.color_comb_fcn)>4||uint32_t(blend.alpha_comb_fcn)>4)Fail("native blend state invalid");
    draw.blends[i]={VK_TRUE,BlendFactor(uint32_t(blend.color_srcblend)),BlendFactor(uint32_t(blend.color_destblend)),
        BlendOp(uint32_t(blend.color_comb_fcn)),BlendFactor(uint32_t(blend.alpha_srcblend)),
        BlendFactor(uint32_t(blend.alpha_destblend)),BlendOp(uint32_t(blend.alpha_comb_fcn)),write_mask};
  }
  for(uint32_t i=0;i<4;++i)std::memcpy(&draw.blend_constants[i],&regs.values[XE_GPU_REG_RB_BLEND_RED+i],4);
  const auto cc=regs.Get<reg::RB_COLORCONTROL>();
  if(cc.alpha_to_mask_enable)Fail("native alpha-to-coverage requires explicit sample-mask implementation");
  if(cc.alpha_test_enable)draw.specialization=2|(uint32_t(cc.alpha_func)<<16);
  if(count>1024*1024)Fail("native draw index count exceeds budget");
  std::vector<uint32_t> large_indices,large_triangles;
  auto& indices=count<=16384?draw_indices_:large_indices;
  indices.resize(count);
  if(index) {
    const uint32_t bytes=uint32_t(index->format)==0?2:4;
    if(uint64_t(count)*bytes>index->length)Fail("native index count exceeds provided source");
    const size_t read_bytes=(size_t(count)*bytes+3)&~size_t(3);
    const bool swap=index->endianness!=xenos::Endian::kNone;
    const size_t scratch_bytes=read_bytes*(swap?2:1);
    std::vector<uint8_t> large_scratch;
    auto& scratch=scratch_bytes<=512*1024?index_scratch_:large_scratch;
    if(scratch.size()<scratch_bytes)scratch.resize(scratch_bytes);
    auto source=std::span(scratch).first(read_bytes);
    if(!ReadGuestPhysical(index->guest_base,source))Fail("native index source has no CPU shadow");
    auto data=source;
    if(swap) {
      data=std::span(scratch).subspan(read_bytes,read_bytes);
      texture_conversion::CopySwapBlock(index->endianness,data.data(),source.data(),source.size());
    }
    for(uint32_t i=0;i<count;++i)if(bytes==2){uint16_t value;std::memcpy(&value,data.data()+i*2,2);indices[i]=value;}
      else std::memcpy(&indices[i],data.data()+i*4,4);
  } else for(uint32_t i=0;i<count;++i)indices[i]=i;
  const uint32_t base=regs.Get<reg::VGT_INDX_OFFSET>().indx_offset;
  const uint32_t minimum=regs.Get<reg::VGT_MIN_VTX_INDX>().min_indx,maximum=regs.Get<reg::VGT_MAX_VTX_INDX>().max_indx;
  if(minimum>maximum)Fail("native index clamp range invalid");
  for(auto& i:indices)i=std::clamp((i+base)&0xFFFFFF,minimum,maximum);
  if(primitive==xenos::PrimitiveType::kRectangleList) {
    if(color_mask&0xFFF0)Fail("native rectangle clear exports to more than color target 0");
    if(!InternalClear(*vs,ps,indices,draw,width))Fail(error_);
    if(draw.colors[0]||draw.depth)CountDraw(draw);
    return true;
  }
  const uint32_t scissor_bottom=scissor.offset[1]+scissor.extent[1];
  if(scissor_bottom>2048)Fail("native draw scissor exceeds the attachment height limit: bottom="+std::to_string(scissor_bottom));
  const uint32_t height=(scissor_bottom+31)&~31u;
  draw_util::ViewportInfo viewport{};
  draw_util::GetHostViewportInfo(regs,1,1,false,width,height,true,dc,false,false,ps&&ps->writes_depth(),viewport);
  if(!viewport.xy_extent[0]||!viewport.xy_extent[1])return true;
  draw.viewport={float(viewport.xy_offset[0]),float(viewport.xy_offset[1]),float(viewport.xy_extent[0]),float(viewport.xy_extent[1]),viewport.z_min,viewport.z_max};
  const auto vte=regs.Get<reg::PA_CL_VTE_CNTL>();
  if(vte.vtx_xy_fmt||vte.vtx_z_fmt||!vte.vtx_w0_fmt||viewport.ndc_scale[2]!=1||viewport.ndc_offset[2]!=0)
    Fail("native vertex position/depth conversion state unsupported");
  if(regs.Get<reg::PA_CL_CLIP_CNTL>().ucp_ena)Fail("native user clip planes unsupported");
  draw.vertex=Resolve(*vs);if(ps)draw.pixel=Resolve(*ps);
  const bool overwrite_candidate=color_mask==15 && primitive==xenos::PrimitiveType::kQuadList &&
      surface.msaa_samples==xenos::MsaaSamples::k1X;
  const char* overwrite_rejection=overwrite_candidate?
      CheckColorOverwrite(*vs,*ps,draw,viewport,indices,width,scissor_bottom):nullptr;
  const bool full_overwrite=overwrite_candidate&&!overwrite_rejection;
  for(uint32_t i=0;i<draw.colors.size();++i)if(draw.blends[i].colorWriteMask) {
    draw.colors[i]=Target(false,width,height,scissor_bottom,
        full_overwrite?TargetWrite::kFullscreenQuad:TargetWrite::kPartial,i,overwrite_rejection);
  }
  if(dc.z_enable||dc.stencil_enable)draw.depth=Target(true,width,height,scissor_bottom);
  switch(primitive) {
    case xenos::PrimitiveType::kTriangleList:draw.topology=VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;break;
    case xenos::PrimitiveType::kTriangleStrip:draw.topology=VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;break;
    case xenos::PrimitiveType::kTriangleFan:draw.topology=VK_PRIMITIVE_TOPOLOGY_TRIANGLE_FAN;break;
    case xenos::PrimitiveType::kLineList:draw.topology=VK_PRIMITIVE_TOPOLOGY_LINE_LIST;break;
    case xenos::PrimitiveType::kLineStrip:draw.topology=VK_PRIMITIVE_TOPOLOGY_LINE_STRIP;break;
    case xenos::PrimitiveType::kQuadList: {
      if(count%4)Fail("incomplete native quad primitive");
      auto& triangles=count<=16384?quad_indices_:large_triangles;
      triangles.clear();triangles.reserve(size_t(count)/4*6);
      for(uint32_t i=0;i<count;i+=4)for(uint32_t j:{0u,1u,2u,0u,2u,3u})triangles.push_back(indices[i+j]);
      indices.swap(triangles);draw.topology=VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;break;
    }
    default:Fail("native primitive type unsupported: "+std::to_string(uint32_t(primitive)));
  }
   

  draw.specialization|=(1u<<8)|(1u<<9);
  Shared shared;std::fill(std::begin(shared.input_remap),std::end(shared.input_remap),0xFFF);
  std::memcpy(shared.ndc_scale,viewport.ndc_scale,8);std::memcpy(shared.ndc_offset,viewport.ndc_offset,8);
  shared.booleans=(regs[XE_GPU_REG_SHADER_CONSTANT_BOOL_000_031]&0xFFFF)|((regs[XE_GPU_REG_SHADER_CONSTANT_BOOL_000_031+4]&0xFFFF)<<16);
  std::memcpy(&shared.alpha_threshold,&regs.values[XE_GPU_REG_RB_ALPHA_REF],4);shared.alpha_function=uint32_t(cc.alpha_func);
   

  const auto texture_start=std::chrono::steady_clock::now();
  if(!Textures(draw,shared,vs,ps))Fail(error_);
  const auto vertex_start=std::chrono::steady_clock::now();
  texture_prepare_time_+=vertex_start-texture_start;
  if(!VertexInputs(draw,shared,*vs,indices))Fail(error_);
  vertex_prepare_time_+=std::chrono::steady_clock::now()-vertex_start;
  const uint32_t vs_base=regs.Get<reg::SQ_VS_CONST>().base,ps_base=regs.Get<reg::SQ_PS_CONST>().base;
  if(vs_base>256||ps_base>256)Fail("native constant bank base outside 512-register file");
  FrameBufferSlice vc,pc,sc;
  if(!gpu_.UploadConstants(0,{reinterpret_cast<const uint8_t*>(&regs.values[XE_GPU_REG_SHADER_CONSTANT_000_X+vs_base*4]),4096},vc,error_)||
      !gpu_.UploadConstants(1,{reinterpret_cast<const uint8_t*>(&regs.values[XE_GPU_REG_SHADER_CONSTANT_000_X+ps_base*4]),4096},pc,error_)||
      !gpu_.UploadConstants(2,Bytes(shared),sc,error_)||
      !gpu_.Upload({reinterpret_cast<const uint8_t*>(indices.data()),indices.size()*4},draw.indices,error_))Fail(error_);
  draw.constants={vc.address,pc.address,sc.address};draw.count=uint32_t(indices.size());
  const auto draw_start=std::chrono::steady_clock::now();
  if(!gpu_.Draw(draw,error_))Fail(error_);
  draw_record_time_+=std::chrono::steady_clock::now()-draw_start;
  last_depth_clear_={};
  if((color_mask&0xFFF0)&&!reported_mrt_draw_) {
    REXLOG_INFO("NFSPS native: rendered secondary color locations (guest write mask {:04X})",color_mask);
    reported_mrt_draw_=true;
  }
  CountDraw(draw);
   
  if(gpu_.DrawLimitReached(draws_per_batch_)) {
     

    bool kicked=false;
    if(pipelined_readbacks_&&!gpu_.Kick(error_,0,true,kicked))Fail(error_);
    if(kicked)++draw_limit_kicks_;
    else Flush();
  } else if(!gpu_.KickIfUseful(error_))Fail(error_);
  return true;
}
void FrameProcessor::ReadColorResolve(FrameImage& source,uint32_t x,uint32_t y,uint32_t width,
                                      uint32_t height,std::vector<uint8_t>& rgba) {
  FlushPendingResolves(ResolveBoundary::kResolve);
  if(source.format!=VK_FORMAT_R8G8B8A8_UNORM)Fail("native CPU-visible resolve currently requires RGBA8 source");
  if(source.samples==VK_SAMPLE_COUNT_1_BIT) {
    if(!gpu_.Readback(source,{{int32_t(x),int32_t(y)},{width,height}},rgba,error_))Fail(error_);
    return;
  }
  FrameImage copy;
  if(!gpu_.CreateImage(width,height,1,VK_FORMAT_R8G8B8A8_UNORM,VK_IMAGE_ASPECT_COLOR_BIT,copy,error_)||
      !gpu_.Copy(source,copy,x,y,width,height,error_)||
      !gpu_.Readback(copy,{{0,0},{width,height}},rgba,error_))Fail(error_);
  gpu_.DestroyImage(copy);
}

void FrameProcessor::ReadSplitColorResolve(FrameImage& overlay,FrameImage& retained,uint32_t width,
                                          uint32_t overlay_height,uint32_t height,std::vector<uint8_t>& rgba) {
  const uint32_t tail_rows=height-overlay_height;
  if(!tail_rows) {
    ReadColorResolve(overlay,0,0,width,overlay_height*2,rgba);
    ResolveColorRows2x(rgba.data(),width,overlay_height);
    rgba.resize(size_t(width)*overlay_height*4);
    return;
  }
  FlushPendingResolves(ResolveBoundary::kResolve);
  if(overlay.format!=VK_FORMAT_R8G8B8A8_UNORM||retained.format!=overlay.format)
    Fail("native split color resolve requires RGBA8 sources");
  FrameImage tail;
  if(!gpu_.CreateImage(width,tail_rows,1,overlay.format,VK_IMAGE_ASPECT_COLOR_BIT,tail,error_)||
      !gpu_.Copy(retained,tail,0,overlay_height,width,tail_rows,error_))Fail(error_);
  const VkRect2D top_rect{{0,0},{width,overlay_height*2}},tail_rect{{0,0},{width,tail_rows}};
  const VkDeviceSize top_size=VkDeviceSize(width)*overlay_height*8,tail_size=VkDeviceSize(width)*tail_rows*4;
  FrameReadbackSlice top_read,tail_read;
  if(!gpu_.QueueReadback(overlay,top_rect,top_read,error_,top_size+tail_size))Fail(error_);
  const bool combined=gpu_.ReadbackFits(tail_size);
  if(combined&&!gpu_.QueueReadback(tail,tail_rect,tail_read,error_))Fail(error_);
  if(!gpu_.CompleteReadbacks(error_))Fail(error_);
  const auto top_bytes=gpu_.ReadbackBytes(top_read);
  if(top_bytes.size()!=top_size)Fail("invalid split color overlay readback");
  rgba.assign(top_bytes.begin(),top_bytes.end());
  ResolveColorRows2x(rgba.data(),width,overlay_height);
  rgba.resize(size_t(width)*overlay_height*4);
  if(combined) {
    const auto tail_bytes=gpu_.ReadbackBytes(tail_read);
    if(tail_bytes.size()!=tail_size)Fail("invalid split color tail readback");
    rgba.insert(rgba.end(),tail_bytes.begin(),tail_bytes.end());
    ++combined_split_resolves_;
  }
  gpu_.ReleaseReadbacks();
  if(!combined) {
    std::vector<uint8_t> tail_bytes;
    if(!gpu_.Readback(tail,tail_rect,tail_bytes,error_))Fail(error_);
    rgba.insert(rgba.end(),tail_bytes.begin(),tail_bytes.end());
  }
  gpu_.DestroyImage(tail);
}

void FrameProcessor::QueueResolveReadback(FrameImage& source,VkRect2D rect,FrameReadbackSlice& readback,
                                          uint32_t bytes_per_pixel) {
  constexpr VkDeviceSize kBatchReserve=8*1024*1024;
  const VkDeviceSize size=VkDeviceSize(rect.extent.width)*rect.extent.height*bytes_per_pixel;
  if(pending_resolve_count_==pending_resolves_.size()||!gpu_.ReadbackFits(size))FlushPendingResolves();
  if(!gpu_.QueueReadback(source,rect,readback,error_,kBatchReserve))Fail(error_);
}

FrameProcessor::ResolveEntry* FrameProcessor::CacheColorResolve(const draw_util::ResolveInfo& info,
    FrameImage& source,uint32_t left,uint32_t top,uint32_t width,uint32_t height,
    uint32_t logical_height,std::vector<uint8_t>& pixels,FrameReadbackSlice* queued) {
  constexpr size_t kCacheBudget=24*1024*1024;
  constexpr size_t kEntryLimit=24;
  const uint32_t base=info.copy_dest_base;
  const size_t mirror_size=info.copy_dest_extent_length;
  const size_t image_size=size_t(width)*logical_height*4;
  const size_t bytes=image_size+mirror_size;
  const auto& coordinates=info.copy_dest_coordinate_info;
  if(!base||(base&4095)||base!=info.copy_dest_extent_start||base>=0x20000000||
      !mirror_size||mirror_size>0x20000000-base||coordinates.offset_x_div_8||coordinates.offset_y_div_8||
      (coordinates.pitch_aligned_div_32<<5)!=width||!logical_height||logical_height>height||
      height-logical_height>=8){last_decline_=ResidentDecline::kGeometry;return nullptr;}
  if(source.format!=VK_FORMAT_R8G8B8A8_UNORM){last_decline_=ResidentDecline::kFormat;return nullptr;}
  if(source.samples!=VK_SAMPLE_COUNT_1_BIT&&logical_height!=height){last_decline_=ResidentDecline::kMsaaRows;return nullptr;}
  if(bytes>kCacheBudget){last_decline_=ResidentDecline::kBudget;return nullptr;}
  const ResolvedTextureLayout layout{width,logical_height,
      xenos::Endian(uint32_t(info.copy_dest_info.copy_dest_endian)),info.copy_dest_info.copy_dest_swap!=0};

  const auto erase_entry=[&](auto entry) {
    Flush(ResolveBoundary::kMaintenance,FlushSite::kResolveEvict);
    ++resident_evictions_;
    auto& value=entry->second;
    resolve_cache_bytes_-=size_t(value.image.width)*value.image.height*4+value.mirror.size();
    gpu_.DestroyImage(value.image);
    resolves_.erase(entry);
  };
  auto it=resolves_.find(base);
  if(it!=resolves_.end()&&(it->second.image.width!=width||it->second.image.height!=logical_height||
      it->second.mirror.size()!=mirror_size)) {
    erase_entry(it);
    it=resolves_.end();
  }
  if(it==resolves_.end()) {
     

    const auto consumed=std::any_of(textures_.begin(),textures_.end(),[&](const auto& texture) {
      if((texture.first[1]>>12)!=(base>>12))return false;
      xenos::xe_gpu_texture_fetch_t fetch;
      std::memcpy(&fetch,texture.first.data(),sizeof(fetch));
      return layout.Matches(fetch);
    });
    if(!consumed){last_decline_=ResidentDecline::kNotConsumed;return nullptr;}
    while(resolves_.size()>=kEntryLimit||resolve_cache_bytes_+bytes>kCacheBudget) {
      const auto oldest=std::min_element(resolves_.begin(),resolves_.end(),
          [](const auto& a,const auto& b){return a.second.last_use<b.second.last_use;});
      erase_entry(oldest);
    }
    ResolveEntry entry;
    entry.mirror.resize(mirror_size);
    std::string allocation_error;
    if(!gpu_.CreateImage(width,logical_height,1,VK_FORMAT_R8G8B8A8_UNORM,
        VK_IMAGE_ASPECT_COLOR_BIT,entry.image,allocation_error,true)){last_decline_=ResidentDecline::kCreate;return nullptr;}
    it=resolves_.emplace(base,std::move(entry)).first;
    resolve_cache_bytes_+=bytes;
  }
  auto& entry=it->second;
  entry.ready=false;
  entry.last_use=++resolve_cache_clock_;
   

  if(((height&31)||mirror_size!=size_t(width)*height*4)&&!ReadGuestPhysical(base,entry.mirror)){last_decline_=ResidentDecline::kMirrorRead;return nullptr;}
  entry.layout=layout;

   

  if(info.IsClearingColor()&&!left&&!top&&width==source.width&&height==source.height&&
      height==logical_height&&source.samples==VK_SAMPLE_COUNT_1_BIT) {
    std::swap(source,entry.image);
    ++resident_resolve_swaps_;
  } else if(!gpu_.Copy(source,entry.image,left,top,width,logical_height,error_)) {
    Fail(error_);
  }
  const bool read_snapshot=logical_height==height;
  auto& read_source=read_snapshot?entry.image:source;
  const uint32_t read_x=read_snapshot?0:left,read_y=read_snapshot?0:top;
  if(queued)QueueResolveReadback(read_source,{{int32_t(read_x),int32_t(read_y)},{width,height}},*queued);
  else ReadColorResolve(read_source,read_x,read_y,width,height,pixels);
  return &entry;
}

bool FrameProcessor::IssueCopy() {
  if(TracingTiles()&&!ib_trace_.empty())++ib_trace_.back().resolves;
  capture_.Copy(*register_file_);
  const auto& regs=*register_file_;
  const auto fetch=regs.GetVertexFetch(0);
  std::array<uint8_t,24> vertices;
  if(uint32_t(fetch.type)!=3||fetch.size!=6||!ReadGuestPhysical(fetch.address<<2,vertices))Fail("native resolve rectangle is not a readable D3D vf0 triangle");
  draw_util::ResolveInfo info{};
  if(!draw_util::GetResolveInfo(regs,*memory_,1,1,false,false,info))Fail("native resolve state invalid");
  const uint32_t width=info.coordinate_info.width_div_8<<3,height=info.height_div_8<<3;
  if(!width||!height)return true;
  const bool copying_depth=info.IsCopyingDepth();
  const uint32_t source_slot=info.rb_copy_control.copy_src_select;
  if(copying_depth&&source_slot!=4)Fail("native depth resolve source selection unsupported");
  const auto edram=copying_depth?info.depth_edram_info:info.color_edram_info;
  const uint32_t base=copying_depth?info.depth_original_base:info.color_original_base;
  const uint32_t delta=(uint32_t(edram.base_tiles)-base)&2047;
  if(!edram.pitch_tiles||edram.format_is_64bpp)Fail("native resolve source tile layout unsupported");
  const uint32_t sx=uint32_t(edram.msaa_samples)>=2?1:0,sy=uint32_t(edram.msaa_samples)>=1?1:0;
  const uint32_t left=((delta%edram.pitch_tiles)*80>>sx)+(info.coordinate_info.edram_offset_x_div_8<<3);
  const uint32_t top=((delta/edram.pitch_tiles)*16>>sy)+(info.coordinate_info.edram_offset_y_div_8<<3);
  const auto pitch=regs.Get<reg::RB_COPY_DEST_PITCH>();const auto surface=regs.Get<reg::RB_SURFACE_INFO>();
  const uint64_t range_end=uint64_t(info.copy_dest_extent_start)+info.copy_dest_extent_length;
  if(!info.copy_dest_extent_length||range_end>0x20000000||
      !info.copy_dest_coordinate_info.pitch_aligned_div_32||!pitch.copy_dest_height)Fail("native resolve guest range invalid");
   

  FlushOverlappingResolves(info.copy_dest_extent_start,info.copy_dest_extent_length,ResolveBoundary::kResolve);
  const auto dest=info.copy_dest_info;
  const auto dest_format=copying_depth?xenos::TextureFormat::k_24_8:xenos::TextureFormat::k_8_8_8_8;
  if(uint32_t(dest.copy_dest_format)!=uint32_t(dest_format)||dest.copy_dest_array||dest.copy_dest_exp_bias||uint32_t(dest.copy_dest_number)!=0||
      uint32_t(dest.copy_dest_endian)>3)Fail("native resolve destination format/array/exponent/number/endian unsupported");
  const auto selected=info.copy_dest_coordinate_info.copy_sample_select;
  const uint32_t samples=1u<<uint32_t(edram.msaa_samples);
  if(!copying_depth&&((samples==4&&selected!=xenos::CopySampleSelect::k0123)||
      (samples==2&&selected!=xenos::CopySampleSelect::k01)))Fail("native multisample resolve selects individual samples");
  const auto source_start=std::chrono::steady_clock::now();
  auto target=targets_.find({copying_depth,base,surface.surface_pitch});
  RenderTarget* layered=!copying_depth && target!=targets_.end() && target->second.previous.image ? &target->second : nullptr;
  FrameImage* source=nullptr;
  ResolveEntry* resident=nullptr;
  bool gpu_only=false;
  FrameReadbackSlice queued;
  auto& pixels=resolve_pixels_;
  pixels.clear();
  uint32_t overlay_height=0;
  const DepthResolveRect guest_rect{left,top,width,height};
  DepthResolveRect depth_rect=guest_rect;
  const auto as_vk_rect=[](DepthResolveRect rect) {
    return VkRect2D{{int32_t(rect.x),int32_t(rect.y)},{rect.width,rect.height}};
  };
  bool uniform_depth=false;
  uint32_t packed_depth=0;
  if(copying_depth) {
    const auto& clear=last_depth_clear_;
    uniform_depth=clear.image && clear.base==base && clear.pitch_tiles==edram.pitch_tiles &&
        ProjectUniformDepthRect(clear.rect,uint32_t(clear.image->samples),guest_rect,samples,depth_rect);
     


    const bool tracked=uniform_depth||(target!=targets_.end()&&uint32_t(target->second.image.samples)==samples&&
        !(target->second.previous.image&&top+height>target->second.overwritten_rows));
    if(gpu_only_depth_&&resolve_writeback_mode_<2&&gpu_.depth_sampling_supported()&&tracked&&
        (uniform_depth||samples==1||(samples==4&&selected==xenos::CopySampleSelect::k0))) {
      FrameImage* copy_source=uniform_depth?clear.image:&target->second.image;
      if(!uniform_depth&&samples==4) {
        if(!gpu_.DepthResolveFits(depth_rect.x+depth_rect.width,depth_rect.y+depth_rect.height))
          Flush(ResolveBoundary::kMaintenance,FlushSite::kScratch);
        if(!gpu_.ResolveDepthSampleZero(*copy_source,as_vk_rect(depth_rect),copy_source,error_))Fail(error_);
      }
      if(GpuSurfaceResolve(info,*copy_source,depth_rect.x,depth_rect.y,width,height,uniform_depth,clear.packed)) {
        gpu_only=true;
        source=uniform_depth?clear.image:&target->second.image;
        if(uniform_depth)packed_depth=clear.packed;
      }
    }
     

    if(!gpu_only&&!gpu_surfaces_.empty())
      DropOverlappingGpuSurfaces(info.copy_dest_extent_start,info.copy_dest_extent_length,0);
     

    const bool defer_depth=!uniform_depth&&batch_resolves_&&defer_depth_resolves_&&
        (samples==1||(samples==4&&selected==xenos::CopySampleSelect::k0));
    if(!defer_depth&&!gpu_only)FlushPendingResolves(ResolveBoundary::kResolve);
    if(gpu_only) {
       
    } else if(uniform_depth) {
      source=clear.image;
      packed_depth=clear.packed;
    } else {
      if(target==targets_.end()||uint32_t(target->second.image.samples)!=samples) {
        Fail("native depth resolve source layout is not tracked at EDRAM base "+std::to_string(base));
      }
      if(target->second.previous.image&&top+height>target->second.overwritten_rows) {
        Fail("native depth resolve crosses into retained multisample rows");
      }
      source=&target->second.image;
      const auto rect=as_vk_rect(depth_rect);
      if(defer_depth&&samples==1) {
        QueueResolveReadback(*source,rect,queued,5);
        ++deferred_depth_resolves_;
      } else if(defer_depth) {
         
        if(!gpu_.DepthResolveFits(depth_rect.x+depth_rect.width,depth_rect.y+depth_rect.height))
          Flush(ResolveBoundary::kMaintenance,FlushSite::kScratch);
        FrameImage* resolved=nullptr;
        if(!gpu_.ResolveDepthSampleZero(*source,rect,resolved,error_))Fail(error_);
        QueueResolveReadback(*resolved,rect,queued,5);
        ++deferred_depth_resolves_;++deferred_depth_msaa_resolves_;
      } else if(samples==1) {
        if(!gpu_.Readback(*source,rect,pixels,error_))Fail(error_);
      } else if(samples==4&&selected==xenos::CopySampleSelect::k0) {
         

        if(!gpu_.ReadbackDepthSampleZero(*source,as_vk_rect(depth_rect),pixels,error_))Fail(error_);
      } else {
        Fail("native depth resolve does not support the requested multisample selection");
      }
    }
  } else if(layered && edram.msaa_samples==xenos::MsaaSamples::k2X) {
    if(!gpu_surfaces_.empty())DropOverlappingGpuSurfaces(info.copy_dest_extent_start,info.copy_dest_extent_length,0);
     

    if(layered->previous.samples!=VK_SAMPLE_COUNT_2_BIT||left||top||width!=surface.surface_pitch||uint32_t(edram.format)!=0||
        !info.IsClearingColor()||
        !SplitColorResolveRows(layered->overwritten_rows,layered->previous.height,height,overlay_height)) {
      Fail("2x EDRAM resolve and clear do not cover the tracked 1x overwrite");
    }
    ReadSplitColorResolve(layered->image,layered->previous,width,overlay_height,height,pixels);
    ++resolve_kinds_[2];
  } else {
    if(layered && top+height>layered->overwritten_rows)
      Fail("1x EDRAM resolve crosses into the retained 2x rows");
    source=Target(false,surface.surface_pitch,(top+height+31)&~31u,0,TargetWrite::kPartial,source_slot);
     

    if(GpuSurfaceResolve(info,*source,left,top,width,height)) {
      gpu_only=true;
      ++resolve_kinds_[6];
    } else {
     

    if(!gpu_surfaces_.empty())DropOverlappingGpuSurfaces(info.copy_dest_extent_start,info.copy_dest_extent_length,0);
    last_decline_=ResidentDecline::kGeometry;
    if(!layered)resident=CacheColorResolve(info,*source,left,top,width,height,pitch.copy_dest_height,pixels,
                                         batch_resolves_?&queued:nullptr);
    if(resident) {
      ++resolve_kinds_[0];
    } else if(batch_resolves_&&defer_cpu_color_resolves_&&source->samples==VK_SAMPLE_COUNT_1_BIT&&
              source->format==VK_FORMAT_R8G8B8A8_UNORM) {
       



      QueueResolveReadback(*source,{{int32_t(left),int32_t(top)},{width,height}},queued);
      ++resolve_kinds_[1];
    } else if(batch_resolves_&&defer_msaa_color_resolves_&&source->samples!=VK_SAMPLE_COUNT_1_BIT&&
              source->format==VK_FORMAT_R8G8B8A8_UNORM) {
       



      auto& scratch=msaa_resolve_scratch_;
      if(!scratch.image||scratch.width<width||scratch.height<height) {
        const uint32_t scratch_width=std::max(width,scratch.image?scratch.width:0u);
        const uint32_t scratch_height=std::max(height,scratch.image?scratch.height:0u);
        if(scratch.image) {
          Flush(ResolveBoundary::kMaintenance,FlushSite::kScratch);
          gpu_.DestroyImage(scratch);
          scratch={};
          ++msaa_scratch_resizes_;
        }
        if(!gpu_.CreateImage(scratch_width,scratch_height,1,VK_FORMAT_R8G8B8A8_UNORM,VK_IMAGE_ASPECT_COLOR_BIT,scratch,error_))
          Fail(error_);
      }
      if(!gpu_.Copy(*source,scratch,left,top,width,height,error_))Fail(error_);
      QueueResolveReadback(scratch,{{0,0},{width,height}},queued);
      ++resolve_kinds_[1];
      ++msaa_deferred_resolves_;
    } else {
      ReadColorResolve(*source,left,top,width,height,pixels);
      ++resolve_kinds_[source->samples==VK_SAMPLE_COUNT_1_BIT?3:2];
    }
    }
  }
  resolve_source_time_+=std::chrono::steady_clock::now()-source_start;
  {
     
    const size_t kind=gpu_only?(copying_depth?7:6):copying_depth?(uniform_depth?4:5):resident?0:overlay_height?2:
        queued.size?1:(source&&source->samples==VK_SAMPLE_COUNT_1_BIT?3:2);
    auto found=resolve_dests_.find(info.copy_dest_extent_start);
    if(found!=resolve_dests_.end()||resolve_dests_.size()<256) {
      auto& dest=resolve_dests_[info.copy_dest_extent_start];
      dest.length=info.copy_dest_extent_length;dest.width=width;dest.height=height;
      ++dest.resolves;++dest.kinds[kind];
      if(!copying_depth&&!resident&&!gpu_only) {
        const auto decline=layered?ResidentDecline::kLayered:last_decline_;
        ++dest.declines[size_t(decline)];++resident_declines_[size_t(decline)];
      }
    }
  }
   

  bool skip_guest_write=gpu_only;
  if(uniform_depth&&!queued.size) {
    const auto& last=uniform_depth_writes_[info.copy_dest_extent_start];
    if(last.fingerprint&&last.length==info.copy_dest_extent_length&&last.packed==packed_depth&&
        last.fingerprint==RangeFingerprint(info.copy_dest_extent_start,info.copy_dest_extent_length)) {
      skip_guest_write=true;++uniform_depth_skips_;
    }
  }
  if(!skip_guest_write)MarkGuestMemoryWrite(info.copy_dest_extent_start,info.copy_dest_extent_length);
  if(queued.size) {
    if(resident)resident->pending=true;
    pending_resolves_[pending_resolve_count_++]={info,width,height,queued,resident};
    ++deferred_resolves_;
  } else if(!skip_guest_write) {
    WriteResolve(info,width,height,pixels,uniform_depth,packed_depth,resident);
    if(uniform_depth)uniform_depth_writes_[info.copy_dest_extent_start]={info.copy_dest_extent_length,packed_depth,
        RangeFingerprint(info.copy_dest_extent_start,info.copy_dest_extent_length)};
  }
  if(overlay_height) {
     
    if(keep_target_spare_&&!layered->spare.image){layered->spare=layered->image;++target_spares_kept_;}
    else gpu_.DestroyImage(layered->image);
    layered->image=layered->previous;
    layered->previous={};
    layered->overwritten_rows=0;
    source=&layered->image;
  }
  if(info.IsClearingColor()||info.IsClearingDepth()) {
    float color[4];const uint32_t packed=info.rb_color_clear;
    for(uint32_t i=0;i<4;++i)color[i]=float((packed>>(i*8))&255)/255.0f;
    const float z=DepthStencilUnorm(info.rb_depth_clear);
    const bool full_depth_width=!left&&!top&&width==surface.surface_pitch;
    auto* depth=info.IsClearingDepth()?(copying_depth?source:
        Target(true,surface.surface_pitch,(top+height+31)&~31u,top+height,
               full_depth_width?TargetWrite::kFullWidthClear:TargetWrite::kPartial)):nullptr;
    if(!gpu_.Clear(info.IsClearingColor()?source:nullptr,depth,color,z,info.rb_depth_clear&255,
        as_vk_rect(depth_rect),error_,info.IsClearingDepth()))Fail(error_);
    last_depth_clear_={};
    if(copying_depth)last_depth_clear_={source,depth_rect,base,edram.pitch_tiles,info.rb_depth_clear};
  }
  if(copying_depth&&!reported_depth_resolve_) {
    REXLOG_INFO("NFSPS native: resolved D24S8 EDRAM base {} at {}x{} ({}x source view -> {}x, uniform={})",
                base,width,height,uint32_t(source->samples),samples,uniform_depth);
    reported_depth_resolve_=true;
  }
  if(copying_depth&&!uniform_depth&&samples==4&&!reported_msaa_depth_resolve_) {
    REXLOG_INFO("NFSPS native: resolved 4x D24S8 sample 0 at EDRAM base {} ({}x{})",base,width,height);
    reported_msaa_depth_resolve_=true;
  }
  if(!copying_depth&&source_slot>0&&!reported_secondary_resolve_) {
    REXLOG_INFO("NFSPS native: resolved color target {} at EDRAM base {} ({}x{})",source_slot,base,width,height);
    reported_secondary_resolve_=true;
  }
  if(overlay_height && !reported_color_alias_) {
    REXLOG_INFO("NFSPS native: resolved EDRAM base {} at {}x{} from {} overwritten and {} retained 2x rows",
                info.color_original_base,width,height,overlay_height,height-overlay_height);
    reported_color_alias_=true;
  }
  if(copying_depth)++resolve_kinds_[gpu_only?7:uniform_depth?4:5];
  if(resident){if(!queued.size)resident->ready=true;++resident_resolves_;}
  if(queued.size&&pipelined_readbacks_) {
     

    bool kicked=false;
    if(!gpu_.Kick(error_,0,resolve_kick_wait_,kicked))Fail(error_);
    if(kicked)++resolve_kicks_;
  }
  ++copies_;RexSwitchPerfCount(9);RexSwitchPerfAdd(10,uint64_t(width)*height);return true;
}

void FrameProcessor::WriteResolve(const draw_util::ResolveInfo& info,uint32_t width,uint32_t height,
    std::span<const uint8_t> pixels,bool uniform_depth,uint32_t packed_depth,ResolveEntry* resident) {
  const auto writeback_start=std::chrono::steady_clock::now();
  const uint32_t dx=info.copy_dest_coordinate_info.offset_x_div_8<<3,dy=info.copy_dest_coordinate_info.offset_y_div_8<<3;
  const uint32_t dest_pitch=info.copy_dest_coordinate_info.pitch_aligned_div_32<<5;
  const uint64_t range_end=uint64_t(info.copy_dest_extent_start)+info.copy_dest_extent_length;
  const bool copying_depth=info.IsCopyingDepth();
  const auto dest=info.copy_dest_info;
  const size_t stencil_plane=size_t(width)*height*4;
  const auto endian=xenos::Endian(uint32_t(dest.copy_dest_endian));
  const bool swap_red_blue=!copying_depth&&dest.copy_dest_swap;
  const uint32_t clear_word=xenos::GpuSwap(packed_depth,endian);
   
  const uint64_t base=info.copy_dest_base;
  uint8_t* const output_base=memory_->TranslatePhysical(info.copy_dest_base);
  uint8_t* const mirror_base=resident?resident->mirror.data():nullptr;
   

  const auto store=[&](uint32_t offset,const void* words) {
    std::memcpy(output_base+offset,words,16);
    if(mirror_base)std::memcpy(mirror_base+offset,words,16);
  };
   

  std::atomic<bool> outside{false};
  const auto rows=[&](auto&& group) {
    auto band=[&](size_t first_row,size_t end_row) {
    for (uint32_t y=uint32_t(first_row);y<uint32_t(end_row);++y) {
      std::array<uint32_t,8> row_offsets;
      uint64_t lowest=~uint64_t(0),highest=0;
      for (uint32_t run=0;run<row_offsets.size();++run) {
        row_offsets[run]=uint32_t(texture_util::GetTiledOffset2D(
            int32_t(dx+run*4),int32_t(dy+y),dest_pitch,2));
         
        if(width>run*4) {
          const uint64_t last_tile=(width-1-run*4)/32;
          lowest=std::min<uint64_t>(lowest,row_offsets[run]);
          highest=std::max<uint64_t>(highest,row_offsets[run]+last_tile*4096);
        }
      }
      if(width&&(base+lowest<info.copy_dest_extent_start||base+highest+16>range_end)) {
        outside=true;return;
      }
      for (uint32_t x=0;x<width;x+=4)group(row_offsets[(x&31)/4]+(x&~31u)*128,size_t(y)*width+x);
    }
    };
    if(size_t(width)*height>=64*1024)Parallel(height,16,1,band);
    else band(0,height);
  };
  if (uniform_depth) {
    const std::array words{clear_word,clear_word,clear_word,clear_word};
    rows([&](uint32_t offset,size_t){store(offset,words.data());});
  } else if (copying_depth) {
    rows([&](uint32_t offset,size_t pixel) {
      std::array<uint32_t,4> words;
      std::memcpy(words.data(),pixels.data()+pixel*4,sizeof(words));
      for (size_t i=0;i<words.size();++i)
        words[i]=xenos::GpuSwap(PackDepthStencil(words[i],pixels[stencil_plane+pixel+i]),endian);
      store(offset,words.data());
    });
  } else if (!swap_red_blue&&endian==xenos::Endian::kNone) {
    rows([&](uint32_t offset,size_t pixel){store(offset,pixels.data()+pixel*4);});
  } else {
     

    const auto color=[&](auto endian_tag,auto swap_tag) {
      constexpr auto kEndian=decltype(endian_tag)::value;
      constexpr bool kSwap=decltype(swap_tag)::value;
      rows([&](uint32_t offset,size_t pixel) {
        std::array<uint32_t,4> words;
        std::memcpy(words.data(),pixels.data()+pixel*4,sizeof(words));
        for (auto& value:words) {
          if constexpr(kSwap)value=(value&0xFF00FF00)|((value&0xFF)<<16)|((value>>16)&0xFF);
          if constexpr(kEndian==xenos::Endian::k8in16)value=((value<<8)&0xFF00FF00)|((value>>8)&0x00FF00FF);
          else if constexpr(kEndian==xenos::Endian::k8in32)value=__builtin_bswap32(value);
          else if constexpr(kEndian==xenos::Endian::k16in32)value=(value>>16)|(value<<16);
        }
        store(offset,words.data());
      });
    };
    using E=xenos::Endian;
    const auto with_swap=[&](auto endian_tag) {
      if(swap_red_blue)color(endian_tag,std::true_type{});
      else color(endian_tag,std::false_type{});
    };
    switch(endian) {
      case E::k8in16:with_swap(std::integral_constant<E,E::k8in16>{});break;
      case E::k8in32:with_swap(std::integral_constant<E,E::k8in32>{});break;
      case E::k16in32:with_swap(std::integral_constant<E,E::k16in32>{});break;
      default:with_swap(std::integral_constant<E,E::kNone>{});break;
    }
  }
  if(outside)Fail("native resolve pixel outside declared guest range");
  resolve_writeback_time_+=std::chrono::steady_clock::now()-writeback_start;
}
void FrameProcessor::IssueSwap(uint32_t ptr,uint32_t width,uint32_t height) {
  BumpTextureEpoch(EpochReason::kSwap);
  if(TracingTiles()) {
    if(frame_draws_>=600) {
      ++ib_trace_frames_;
      REXLOG_INFO("NFSPS tiling: frame {} with {} draws, {} indirect buffers",swaps_,frame_draws_,ib_trace_.size());
      uint32_t lines=0;
      for(const auto& ib:ib_trace_)if((ib.draws||ib.resolves)&&lines++<60)
        REXLOG_INFO("NFSPS tiling:   IB {:08X} {} dwords: {} draws, {} resolves, window {:08X}, scissor {:08X}-{:08X}, bin {:X}/{:X}",
            ib.ptr,ib.dwords,ib.draws,ib.resolves,ib.window,ib.scissor_tl,ib.scissor_br,ib.bin,ib.mask);
      for(const auto& [key,count]:tile_draws_)
        REXLOG_INFO("NFSPS tiling:   window {:08X} bin {:X}: {} draws",key.first,key.second,count);
    }
    ib_trace_.clear();tile_draws_.clear();frame_draws_=0;
  }
  swap_time_ms_=uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(
      std::chrono::steady_clock::now()-processor_start_).count());
  if(swaps_==0) {
    REXLOG_INFO("NFSPS native: first guest swap packet, {}x{}",width,height);
    Report("RUNNING","Processing the first guest swap packet.");
  }
  RexSwitchPerfCount(0);
  capture_.Swap(*register_file_,active_vertex_shader(),active_pixel_shader(),counter(),ptr,width,height);
  if(!width||!height||width>1920||height>1080)Fail("native presentation dimensions unsupported");
  auto* presenter=graphics_system_->presenter();if(!presenter)Fail("native presentation has no presenter");
  Flush(ResolveBoundary::kPresent);
  auto fetch=register_file_->GetTextureFetch(0);
  if(uint32_t(GetBaseFormat(fetch.format))!=6)Fail("native present requires an RGBA8 frontbuffer and table gamma");
  presenting_=true;
  FrameImage* source=Texture(0,fetch);
  presenting_=false;
  texture_range_checks_.clear();
  if(width>source->width||height>source->height)Fail("native frontbuffer region outside source image");
  float gamma[256][4];const auto* table=gamma_ramp_256_entry_table();
  for(uint32_t i=0;i<256;++i) {
    gamma[i][0]=float(table[i].color_10_red)/1023.0f;gamma[i][1]=float(table[i].color_10_green)/1023.0f;
    gamma[i][2]=float(table[i].color_10_blue)/1023.0f;gamma[i][3]=1;
  }
  FrameBufferSlice gamma_data,parameters;
  struct Parameters { float scale[2];uint8_t padding[504]{}; } params{{float(width)/float(source->width),float(height)/float(source->height)}};
  if(!gpu_.Upload(Bytes(gamma),gamma_data,error_)||!gpu_.Upload(Bytes(params),parameters,error_))Fail(error_);
  VkSamplerCreateInfo sampler{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};sampler.magFilter=sampler.minFilter=VK_FILTER_NEAREST;
  sampler.addressModeU=sampler.addressModeV=sampler.addressModeW=VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
  const auto point=gpu_.Sampler(sampler,error_);if(!point)Fail(error_);
  const bool refreshed=presenter->RefreshGuestOutput(width,height,width,height,
      [&](rex::ui::Presenter::GuestOutputRefreshContext& context) {
    auto& output=static_cast<rex::ui::vulkan::VulkanPresenter::VulkanGuestOutputRefreshContext&>(context);
    FrameImage destination;destination.image=output.image();destination.view=output.image_view();
    destination.width=width;destination.height=height;destination.format=rex::ui::vulkan::VulkanPresenter::kGuestOutputFormat;
    destination.aspect=VK_IMAGE_ASPECT_COLOR_BIT;
    destination.layout=output.image_ever_written_previously()?VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL:VK_IMAGE_LAYOUT_UNDEFINED;
    FrameDraw draw;draw.vertex=&present_vs_;draw.pixel=&present_ps_;draw.colors[0]=&destination;draw.count=3;
    draw.viewport={0,0,float(width),float(height),0,1};draw.scissor={{0,0},{width,height}};
    draw.textures[0]=source;draw.samplers[0]=point;draw.blends[0].colorWriteMask=15;
    draw.constants={0,gamma_data.address,parameters.address};
    if(!gpu_.Draw(draw,error_)||!gpu_.ReadyForSampling(destination,error_)||!gpu_.Finish(error_))return false;
    context.SetIs8bpc(true);return true;
  });
  if(!refreshed)Fail(error_.empty()?"native presenter rejected guest output":error_);
  ++swaps_;
  const auto now=std::chrono::steady_clock::now();
  if(swaps_==1||swaps_%60==0||now-last_running_report_>=std::chrono::seconds(10)) {
    Report("RUNNING","Native rendering active; validate the displayed image on console.");
    REXLOG_INFO("NFSPS native: swaps={} drawAttempts={} draws={} resolves={} gpu_ms={:.0f}",swaps_,attempts_,draws_,copies_,gpu_.gpu_busy_ms());
    last_running_report_=now;
  }
}
}
std::unique_ptr<CommandProcessor> CreateFrameProcessor(GraphicsSystem* system,rex::system::KernelState* kernel,
    rex::ui::vulkan::VulkanDevice* device) {return std::make_unique<FrameProcessor>(system,kernel,device);}
}
