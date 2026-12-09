#pragma once
/**
 ******************************************************************************
 * Xenia : Xbox 360 Emulator Research Project                                 *
 ******************************************************************************
 * Copyright 2021 Ben Vanik. All rights reserved.                             *
 * Released under the BSD license - see LICENSE in the root for more details. *
 ******************************************************************************
 *
 * @modified    Rien Gupta, 2026 - Adapted for ReXGlue runtime
 */

#include <rex/ui/surface.h>

struct SDL_Window;

namespace rex {
namespace ui {

class CAMetalLayerSurface final : public Surface {
 public:
   


  CAMetalLayerSurface(SDL_Window* window, void* metal_view, const void* layer)
      : window_(window), metal_view_(metal_view), layer_(layer) {}
  ~CAMetalLayerSurface() override;

  TypeIndex GetType() const override { return kTypeIndex_CAMetalLayer; }
  const void* layer() const { return layer_; }

 protected:
  bool GetSizeImpl(uint32_t& width_out, uint32_t& height_out) const override;

 private:
  SDL_Window* window_;
  void* metal_view_;
  const void* layer_;
};

}   
}   
