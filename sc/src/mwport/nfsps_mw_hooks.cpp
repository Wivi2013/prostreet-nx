 















#include "nfsps_mw_hooks.h"

#include <rex/ppc.h>

#include "nfsmw_nativo_ganchos.h"

namespace nfsmw::nativo::ganchos_detalle {
const EntradaShader* IdentificarCreacion(const uint8_t* base, uint32_t direccion, bool vertices);
void RecordarCreacion(uint32_t objeto, const EntradaShader* entrada, bool vertices);
}   

namespace nfsps::mwport {

const void* IdentifyShaderCreation(const uint8_t* base, uint32_t container, bool vertex) {
  return nfsmw::nativo::ganchos_detalle::IdentificarCreacion(base, container, vertex);
}

void RememberShaderCreation(const uint8_t* base, uint32_t object, const void* entry, const ShaderCode& code,
                            bool vertex) {
  const auto* entrada = static_cast<const nfsmw::nativo::EntradaShader*>(entry);
  nfsmw::nativo::ganchos_detalle::RecordarCreacion(object, entrada, vertex);
  RememberShaderAddress(base, object, code, entrada, vertex);   
}

}   

REX_EXTERN(__imp__sub_828572B8);
REX_EXTERN(__imp__sub_828576A0);
REX_EXTERN(__imp__sub_828567E0);
REX_EXTERN(__imp__sub_82856CD8);

namespace {
template <typename Ctx>
[[gnu::always_inline]] inline bool Anotar(nfsmw::nativo::FuncionDibujo funcion, const Ctx& ctx,
                                          const uint8_t* base) {
  return nfsmw::nativo::AnotarDibujo(funcion, base, ctx.r3.u32, ctx.r4.u32, ctx.r5.u32, ctx.r6.u32, ctx.r7.u32);
}
}   

REX_EXTERN(sub_828572B8) {   
  const bool pendiente = Anotar(nfsmw::nativo::FuncionDibujo::kVertices, ctx, base);
  __imp__sub_828572B8(ctx, base);
  if (pendiente) {
    nfsmw::nativo::TerminarDibujo();
  }
}

REX_EXTERN(sub_828576A0) {   
  const bool pendiente = Anotar(nfsmw::nativo::FuncionDibujo::kIndexados, ctx, base);
  __imp__sub_828576A0(ctx, base);
  if (pendiente) {
    nfsmw::nativo::TerminarDibujo();
  }
}

REX_EXTERN(sub_828567E0) {   
  const bool pendiente = Anotar(nfsmw::nativo::FuncionDibujo::kVerticesUP, ctx, base);
  __imp__sub_828567E0(ctx, base);
  if (pendiente) {
    nfsmw::nativo::TerminarDibujo();
  }
}

REX_EXTERN(sub_82856CD8) {   
  const bool pendiente = Anotar(nfsmw::nativo::FuncionDibujo::kIndexadosUP, ctx, base);
  __imp__sub_82856CD8(ctx, base);
  if (pendiente) {
    nfsmw::nativo::TerminarDibujo();
  }
}
