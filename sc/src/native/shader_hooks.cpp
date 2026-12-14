 

#include "original_shaders.h"
#include <rex/ppc.h>
#if defined(NFSPS_MWPORT)
#include "../mwport/nfsps_mw_hooks.h"   
#endif
REX_EXTERN(__imp__sub_8287BF70);
REX_EXTERN(__imp__sub_8287C3F0);
REX_EXTERN(__imp__sub_82894C20);
REX_EXTERN(__imp__sub_828953B8);

REX_EXTERN(sub_8287BF70) {  
  nfsps::native::OriginalShader original;
  try { original = nfsps::native::PrepareOriginalShader(base, ctx.r3.u32, 1); }
  catch (...) {}  
#if defined(NFSPS_MWPORT)
  const uint32_t mw_container = ctx.r3.u32;
  const void* mw_entry = nfsps::mwport::IdentifyShaderCreation(base, mw_container, false);
  const nfsps::mwport::ShaderCode mw_code =
      mw_entry ? nfsps::mwport::ReadShaderCode(base, mw_container) : nfsps::mwport::ShaderCode{};
#endif
  __imp__sub_8287BF70(ctx, base);
#if defined(NFSPS_MWPORT)
  nfsps::mwport::RememberShaderCreation(base, ctx.r3.u32, mw_entry, mw_code, false);
#endif
  try { nfsps::native::RememberOriginalShader(base, ctx.r3.u32, std::move(original)); }
  catch (...) {}
}

REX_EXTERN(sub_8287C3F0) {  
  nfsps::native::OriginalShader original;
  try { original = nfsps::native::PrepareOriginalShader(base, ctx.r3.u32, 0); }
  catch (...) {}
#if defined(NFSPS_MWPORT)
  const uint32_t mw_container = ctx.r3.u32;
  const void* mw_entry = nfsps::mwport::IdentifyShaderCreation(base, mw_container, true);
  const nfsps::mwport::ShaderCode mw_code =
      mw_entry ? nfsps::mwport::ReadShaderCode(base, mw_container) : nfsps::mwport::ShaderCode{};
#endif
  __imp__sub_8287C3F0(ctx, base);
#if defined(NFSPS_MWPORT)
  nfsps::mwport::RememberShaderCreation(base, ctx.r3.u32, mw_entry, mw_code, true);
#endif
  try { nfsps::native::RememberOriginalShader(base, ctx.r3.u32, std::move(original)); }
  catch (...) {}
}

 


REX_EXTERN(sub_82894C20) {
  const uint32_t object=ctx.r3.u32, destination=ctx.r4.u32, variant=ctx.r7.u32;
  __imp__sub_82894C20(ctx, base);
#if defined(NFSPS_MWPORT)
  nfsps::mwport::RememberPatchedVertex(base, object, destination, variant);   
#endif
  if (nfsps::native::PatchedShaderTrackingEnabled()) {
    try { nfsps::native::RememberPatchedVertexShader(base,object,destination,variant); }
    catch (...) {}
  }
}

 

REX_EXTERN(sub_828953B8) {
  const uint32_t destination=ctx.r4.u32,descriptor=ctx.r3.u32;
  __imp__sub_828953B8(ctx, base);
#if defined(NFSPS_MWPORT)
  nfsps::mwport::RefreshPatchedVertex(base, destination, descriptor);
#endif
  if (nfsps::native::PatchedShaderTrackingEnabled()) {
    try { nfsps::native::RefreshPatchedVertexShader(base,destination,descriptor); }
    catch (...) {}
  }
}
