/**
 * @file        rex/ui/switch_imgui_input.h
 * @brief       Switch gamepad and touch screen for the SDK's ImGui menus
 *
 * @license     BSD 3-Clause License
 *              See LICENSE file in the project root for full license text.
 */

#pragma once

#include <cfloat>
#include <cstdint>

#include <imgui.h>

 





























namespace rex::ui::nx {

 

inline constexpr uint64_t kBotonA = uint64_t(1) << 0;
inline constexpr uint64_t kBotonB = uint64_t(1) << 1;
inline constexpr uint64_t kBotonX = uint64_t(1) << 2;
inline constexpr uint64_t kBotonY = uint64_t(1) << 3;
inline constexpr uint64_t kBotonStickL = uint64_t(1) << 4;
inline constexpr uint64_t kBotonStickR = uint64_t(1) << 5;
inline constexpr uint64_t kBotonL = uint64_t(1) << 6;
inline constexpr uint64_t kBotonR = uint64_t(1) << 7;
inline constexpr uint64_t kBotonZL = uint64_t(1) << 8;
inline constexpr uint64_t kBotonZR = uint64_t(1) << 9;
inline constexpr uint64_t kBotonPlus = uint64_t(1) << 10;
inline constexpr uint64_t kBotonMinus = uint64_t(1) << 11;
inline constexpr uint64_t kBotonIzquierda = uint64_t(1) << 12;
inline constexpr uint64_t kBotonArriba = uint64_t(1) << 13;
inline constexpr uint64_t kBotonDerecha = uint64_t(1) << 14;
inline constexpr uint64_t kBotonAbajo = uint64_t(1) << 15;

 
struct EntradaUi {
  bool mando_conectado = false;
  uint64_t botones = 0;
   
  int32_t stick_izq_x = 0;
  int32_t stick_izq_y = 0;
  int32_t stick_der_x = 0;
  int32_t stick_der_y = 0;
  bool tocando = false;
   
  float toque_x = 0.0f;
  float toque_y = 0.0f;
   
  bool por_posicion = false;
};

 
struct EstadoEntradaUi {
  bool tocaba = false;
   
  uint64_t de_atajo = 0;
};

 

void LeerEntradaUi(EntradaUi& salida, float toque_a_logico_x, float toque_a_logico_y);

inline void ConfigurarNavegacion(ImGuiIO& io) {
  io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad;
   
  io.ConfigNavSwapGamepadButtons = true;
}

namespace detalle {

 
inline float Sentido(int32_t valor, bool positivo) {
  constexpr float kMaximo = 32767.0f;
  constexpr float kZonaMuerta = 0.25f;
  float v = float(valor) / kMaximo;
  if (!positivo) {
    v = -v;
  }
  if (v <= kZonaMuerta) {
    return 0.0f;
  }
  v = (v - kZonaMuerta) / (1.0f - kZonaMuerta);
  return v > 1.0f ? 1.0f : v;
}

inline void Stick(ImGuiIO& io, ImGuiKey arriba, ImGuiKey abajo, ImGuiKey izquierda,
                  ImGuiKey derecha, int32_t x, int32_t y) {
  const float a = Sentido(y, true);
  const float b = Sentido(y, false);
  const float i = Sentido(x, false);
  const float d = Sentido(x, true);
  io.AddKeyAnalogEvent(arriba, a > 0.0f, a);
  io.AddKeyAnalogEvent(abajo, b > 0.0f, b);
  io.AddKeyAnalogEvent(izquierda, i > 0.0f, i);
  io.AddKeyAnalogEvent(derecha, d > 0.0f, d);
}

}   

 

inline void AplicarEntrada(ImGuiIO& io, const EntradaUi& e, EstadoEntradaUi& estado) {
  if (e.mando_conectado) {
    io.BackendFlags |= ImGuiBackendFlags_HasGamepad;
  } else {
    io.BackendFlags &= ~ImGuiBackendFlags_HasGamepad;
  }
   


  io.ConfigNavSwapGamepadButtons = !e.por_posicion;

  const uint64_t leidos = e.mando_conectado ? e.botones : 0;
   



  constexpr uint64_t kModificador = kBotonL | kBotonR;
  constexpr uint64_t kDeAtajo =
      kBotonArriba | kBotonAbajo | kBotonIzquierda | kBotonDerecha | kBotonZL;
  if ((leidos & kModificador) == kModificador) {
    estado.de_atajo |= leidos & kDeAtajo;
  }
  estado.de_atajo &= leidos;
  const uint64_t b = leidos & ~estado.de_atajo;

   


  struct Boton {
    uint64_t bit;
    ImGuiKey tecla;
  };
  static constexpr Boton kBotones[] = {
      {kBotonB, ImGuiKey_GamepadFaceDown},         {kBotonA, ImGuiKey_GamepadFaceRight},
      {kBotonX, ImGuiKey_GamepadFaceUp},           {kBotonArriba, ImGuiKey_GamepadDpadUp},
      {kBotonAbajo, ImGuiKey_GamepadDpadDown},     {kBotonIzquierda, ImGuiKey_GamepadDpadLeft},
      {kBotonDerecha, ImGuiKey_GamepadDpadRight},  {kBotonL, ImGuiKey_GamepadL1},
      {kBotonR, ImGuiKey_GamepadR1},               {kBotonStickL, ImGuiKey_GamepadL3},
      {kBotonStickR, ImGuiKey_GamepadR3},          {kBotonPlus, ImGuiKey_GamepadStart},
      {kBotonMinus, ImGuiKey_GamepadBack},
  };
  for (const Boton& boton : kBotones) {
    io.AddKeyEvent(boton.tecla, (b & boton.bit) != 0);
  }
   
  const bool zl = (b & kBotonZL) != 0;
  const bool zr = (b & kBotonZR) != 0;
  io.AddKeyAnalogEvent(ImGuiKey_GamepadL2, zl, zl ? 1.0f : 0.0f);
  io.AddKeyAnalogEvent(ImGuiKey_GamepadR2, zr, zr ? 1.0f : 0.0f);
  detalle::Stick(io, ImGuiKey_GamepadLStickUp, ImGuiKey_GamepadLStickDown,
                 ImGuiKey_GamepadLStickLeft, ImGuiKey_GamepadLStickRight,
                 e.mando_conectado ? e.stick_izq_x : 0, e.mando_conectado ? e.stick_izq_y : 0);
  detalle::Stick(io, ImGuiKey_GamepadRStickUp, ImGuiKey_GamepadRStickDown,
                 ImGuiKey_GamepadRStickLeft, ImGuiKey_GamepadRStickRight,
                 e.mando_conectado ? e.stick_der_x : 0, e.mando_conectado ? e.stick_der_y : 0);

   


  if (e.tocando) {
    io.AddMouseSourceEvent(ImGuiMouseSource_TouchScreen);
    io.AddMousePosEvent(e.toque_x, e.toque_y);
    if (!estado.tocaba) {
      io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    }
  } else if (estado.tocaba) {
    io.AddMouseSourceEvent(ImGuiMouseSource_TouchScreen);
    io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
  }
  estado.tocaba = e.tocando;
}

 


inline bool JuegoRecibeMando(const ImGuiIO& io) {
  return !io.WantCaptureMouse && !io.NavActive;
}

}   
