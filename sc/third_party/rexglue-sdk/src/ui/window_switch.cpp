/**
 * @file        ui/window_switch.cpp
 * @brief       Window for Nintendo Switch: the fullscreen default NWindow
 *
 * @license     BSD 3-Clause License
 *              See LICENSE file in the project root for full license text.
 */

#include <rex/ui/window_switch.h>

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/ui/surface_switch.h>
#include <rex/ui/switch_imgui_input.h>
#include <rex/ui/windowed_app_context_switch.h>

#include <switch.h>

#include "rex/ui/switch_saltynx.h"

REXCVAR_DECLARE(bool, input_xbox_layout);   

namespace rex::ui {

bool ViNWindowSurface::GetSizeImpl(uint32_t& width_out, uint32_t& height_out) const {
  width_out = owner_.GetActualPhysicalWidth();
  height_out = owner_.GetActualPhysicalHeight();
  return width_out && height_out;
}

std::unique_ptr<Window> Window::Create(WindowedAppContext& app_context,
                                       const std::string_view title, uint32_t desired_logical_width,
                                       uint32_t desired_logical_height) {
  return std::make_unique<WindowSwitch>(app_context, title, desired_logical_width,
                                        desired_logical_height);
}

WindowSwitch::WindowSwitch(WindowedAppContext& app_context, const std::string_view title,
                           uint32_t desired_logical_width, uint32_t desired_logical_height)
    : Window(app_context, title, desired_logical_width, desired_logical_height) {}

WindowSwitch::~WindowSwitch() {
  EnterDestructor();
  if (nwindow_) {
    switch_app_context().UnregisterWindow(this);
    nwindow_ = nullptr;
  }
}

SwitchWindowedAppContext& WindowSwitch::switch_app_context() const {
  return static_cast<SwitchWindowedAppContext&>(app_context());
}

void WindowSwitch::QueryDisplayResolution(uint32_t& width_out, uint32_t& height_out) {
   
  const bool docked = appletGetOperationMode() == AppletOperationMode_Console;
  s32 width = 0;
  s32 height = 0;
  if (!docked && !rex::ui::switch_saltynx::ModoBase(false) &&
      R_SUCCEEDED(appletGetDefaultDisplayResolution(&width, &height)) && width > 0 && height > 0 &&
      width < 1920) {
    width_out = uint32_t(width);
    height_out = uint32_t(height);
    return;
  }
  width_out = 1280;
  height_out = 720;
}

bool WindowSwitch::OpenImpl() {
   

  nwindow_ = nwindowGetDefault();
  if (!nwindow_ || !nwindowIsValid(nwindow_)) {
    REXLOG_ERROR("WindowSwitch: no default NWindow");
    nwindow_ = nullptr;
    return false;
  }
  switch_app_context().RegisterWindow(this);

  uint32_t width, height;
  QueryDisplayResolution(width, height);
  REXLOG_INFO("WindowSwitch: {} mode, presentation resolution {}x{}",
              rex::ui::switch_saltynx::ModoBase(appletGetOperationMode() == AppletOperationMode_Console) ? "docked" : "handheld",
              width, height);

   

  WindowDestructionReceiver destruction_receiver(this);
  OnActualSizeUpdate(width, height, destruction_receiver);
  if (destruction_receiver.IsWindowDestroyed()) {
    return true;
  }
  has_focus_ = appletGetFocusState() == AppletFocusState_InFocus;
  if (has_focus_) {
    OnFocusUpdate(true, destruction_receiver);
  }
  return true;
}

void WindowSwitch::RequestCloseImpl() {
  PerformClose();
}

void WindowSwitch::PerformClose() {
  WindowDestructionReceiver destruction_receiver(this);
  OnBeforeClose(destruction_receiver);
  if (destruction_receiver.IsWindowDestroyed()) {
    return;
  }
  if (nwindow_) {
    switch_app_context().UnregisterWindow(this);
    nwindow_ = nullptr;
  }
  OnAfterClose();
}

std::unique_ptr<Surface> WindowSwitch::CreateSurfaceImpl(Surface::TypeFlags allowed_types) {
  if (!nwindow_ || !(allowed_types & Surface::kTypeFlag_ViNWindow)) {
    return nullptr;
  }
  return std::make_unique<ViNWindowSurface>(nwindow_, *this);
}

void WindowSwitch::RequestPaintImpl() {
   
  if (paint_pending_.exchange(true, std::memory_order_acq_rel)) {
    return;
  }
  switch_app_context().WakeUILoop();
}

void WindowSwitch::HandlePendingPaint() {
  if (!paint_pending_.exchange(false, std::memory_order_acq_rel)) {
    return;
  }
   

  if (has_focus_) {
    OnPaint();
  }
}

void WindowSwitch::HandleDisplayModeChange() {
  uint32_t width, height;
  QueryDisplayResolution(width, height);
  if (width == GetActualPhysicalWidth() && height == GetActualPhysicalHeight()) {
    return;
  }
  REXLOG_INFO("WindowSwitch: presentation resolution {}x{} -> {}x{}", GetActualPhysicalWidth(),
              GetActualPhysicalHeight(), width, height);
  WindowDestructionReceiver destruction_receiver(this);
  OnActualSizeUpdate(width, height, destruction_receiver);
}

void WindowSwitch::HandleFocusChange(bool has_focus) {
  if (has_focus == has_focus_) {
    return;
  }
  has_focus_ = has_focus;
  WindowDestructionReceiver destruction_receiver(this);
  OnFocusUpdate(has_focus, destruction_receiver);
  if (has_focus && !destruction_receiver.IsWindowDestroyed()) {
     
    OnPaint(true);
  }
}

void WindowSwitch::HandleCloseRequest() {
  WindowDestructionReceiver destruction_receiver(this);
  if (SendCloseRequestToListeners(destruction_receiver) &&
      !destruction_receiver.IsWindowDestroyed()) {
    PerformClose();
  }
}

namespace nx {

 
static_assert(kBotonA == HidNpadButton_A && kBotonB == HidNpadButton_B &&
                  kBotonX == HidNpadButton_X && kBotonY == HidNpadButton_Y &&
                  kBotonStickL == HidNpadButton_StickL && kBotonStickR == HidNpadButton_StickR &&
                  kBotonL == HidNpadButton_L && kBotonR == HidNpadButton_R &&
                  kBotonZL == HidNpadButton_ZL && kBotonZR == HidNpadButton_ZR &&
                  kBotonPlus == HidNpadButton_Plus && kBotonMinus == HidNpadButton_Minus &&
                  kBotonIzquierda == HidNpadButton_Left && kBotonArriba == HidNpadButton_Up &&
                  kBotonDerecha == HidNpadButton_Right && kBotonAbajo == HidNpadButton_Down,
              "switch_imgui_input.h: los bits no coinciden con HidNpadButton de libnx");

void LeerEntradaUi(EntradaUi& salida, float toque_a_logico_x, float toque_a_logico_y) {
   



  static bool preparado = false;
  static PadState mando{};
  if (!preparado) {
     

    hidInitialize();
    hidInitializeTouchScreen();
    padInitializeAny(&mando);
    preparado = true;
  }

  salida = EntradaUi{};
  salida.por_posicion = REXCVAR_GET(input_xbox_layout);
  padUpdate(&mando);
  salida.mando_conectado = padIsConnected(&mando);
  if (salida.mando_conectado) {
    salida.botones = padGetButtons(&mando);
    const HidAnalogStickState izquierdo = padGetStickPos(&mando, 0);
    const HidAnalogStickState derecho = padGetStickPos(&mando, 1);
    salida.stick_izq_x = izquierdo.x;
    salida.stick_izq_y = izquierdo.y;
    salida.stick_der_x = derecho.x;
    salida.stick_der_y = derecho.y;
  }

  HidTouchScreenState toque{};
  if (hidGetTouchScreenStates(&toque, 1) != 0 && toque.count > 0) {
    salida.tocando = true;
    salida.toque_x = float(toque.touches[0].x) * toque_a_logico_x;
    salida.toque_y = float(toque.touches[0].y) * toque_a_logico_y;
  }
}

}   

}   
