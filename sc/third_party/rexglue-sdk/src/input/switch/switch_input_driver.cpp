/**
 * @file        input/switch/switch_input_driver.cpp
 * @brief       Input driver for Nintendo Switch pads through libnx HID
 *
 * @license     BSD 3-Clause License
 *              See LICENSE file in the project root for full license text.
 *
 * Analog trigger additions: Copyright (C) 2026 Wivi2013, GNU General Public License
 * version 3 with required author credit. See ANALOG_TRIGGERS_LICENSE.md in the SDK root.
 */

#include <rex/input/switch/analog_trigger.h>
#include <rex/input/switch/switch_input_driver.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstring>
#include <string>
#include <tuple>
#include <utility>

#include <rex/chrono/clock.h>
#include <rex/cvar.h>
#include <rex/input/flags.h>
#include <rex/input/state_merge.h>
#include <rex/logging.h>
#include <rex/thread/timer_queue.h>
#include <rex/ui/keybinds.h>
#include <rex/ui/ui_event.h>
#include <rex/ui/virtual_key.h>

#include <switch.h>

#define MCTRIG_PUBLIC_ONLY
#include <mctrig.h>

REXCVAR_DEFINE_BOOL(input_analog_triggers, true, "Input",
                    "Read analog L2/R2 from Controller ToolBox (CTB) when it is installed. Restart to apply.");

namespace rex::input {
namespace {

std::atomic<bool> g_button_layout_by_position{false};
const rex::cvar::FlagRegistrar g_button_layout_flag({
    .name = "input_xbox_layout",
    .type = rex::cvar::FlagType::Boolean,
    .category = "Input",
    .description = "Match face button positions to an Xbox pad. Off matches Switch button labels.",
    .setter = [](std::string_view value) {
      g_button_layout_by_position.store(rex::string::from_string<bool>(value, false),
                                        std::memory_order_relaxed);
      return true;
    },
    .getter = [] { return SwitchButtonLayoutByPosition() ? "true" : "false"; },
    .command_callback = {},
    .constraints = {},
    .default_value = "false",
});

std::atomic<int32_t> g_rumble_intensity{25};
const rex::cvar::FlagRegistrar g_rumble_intensity_flag({
    .name = "input_rumble_intensity",
    .type = rex::cvar::FlagType::Int32,
    .category = "Input",
    .description = "Controller rumble intensity in percent (5 to 100 in steps of 5).",
    .setter = [](std::string_view value) {
      int32_t percent = 0;
      const auto end = value.data() + value.size();
      const auto [ptr, ec] = std::from_chars(value.data(), end, percent);
      if (ec != std::errc() || ptr != end || percent % 5 != 0) {
        return false;
      }
      g_rumble_intensity.store(percent, std::memory_order_relaxed);
      return true;
    },
    .getter = [] { return std::to_string(g_rumble_intensity.load(std::memory_order_relaxed)); },
    .command_callback = {},
    .constraints = {.min = 5, .max = 100, .allowed_values = {}, .custom_validator = {}},
    .default_value = "25",
});

std::atomic<double> g_stick_deadzone{0.0};
std::atomic<double> g_stick_anti_deadzone{0.0};
std::atomic<double> g_stick_outer_deadzone{0.0};
std::atomic<double> g_stick_curve{1.0};

rex::cvar::FlagRegistrar RegisterStickOption(const char* name, const char* description,
                                             std::atomic<double>& option, double min, double max) {
  return rex::cvar::FlagRegistrar({
      .name = name,
      .type = rex::cvar::FlagType::Double,
      .category = "Input",
      .description = description,
      .setter = [&option](std::string_view value) {
        double parsed;
        if (!rex::cvar::ParseDouble(value, parsed)) {
          return false;
        }
        option.store(parsed, std::memory_order_relaxed);
        return true;
      },
      .getter = [&option] { return std::to_string(option.load(std::memory_order_relaxed)); },
      .command_callback = {},
      .constraints = {.min = min, .max = max, .allowed_values = {}, .custom_validator = {}},
      .default_value = std::to_string(option.load(std::memory_order_relaxed)),
  });
}

const auto g_stick_deadzone_flag = RegisterStickOption("input_left_stick_deadzone",
    "Left stick: fraction of the travel ignored around the centre, so a resting stick "
    "sends 0. Needed with an anti dead zone (0.05-0.08); 0 = none",
    g_stick_deadzone, 0.0, 0.5);
const auto g_stick_anti_deadzone_flag = RegisterStickOption("input_left_stick_anti_deadzone",
    "Left stick: output where the travel starts, past the dead zone. Set it near the "
    "game's own dead zone (about 0.2-0.24) so small corrections steer; 0 = none",
    g_stick_anti_deadzone, 0.0, 0.9);
const auto g_stick_outer_deadzone_flag = RegisterStickOption("input_left_stick_outer_deadzone",
    "Left stick: fraction of the travel at the edge that already counts as fully "
    "pushed, for sticks that never report the full range; 0 = none",
    g_stick_outer_deadzone, 0.0, 0.5);
const auto g_stick_curve_flag = RegisterStickOption("input_left_stick_curve",
    "Left stick: response curve over the travel. 1 = linear, above 1 = finer near the "
    "centre, below 1 = quicker near the centre",
    g_stick_curve, 0.2, 4.0);

}

bool SwitchButtonLayoutByPosition() {
  return g_button_layout_by_position.load(std::memory_order_relaxed);
}

}

namespace rex::ui {
bool DebugOverlayAbierto();
}

namespace rex::input::nx {

namespace {

constexpr int16_t kThumbThreshold = 0x4E00;
constexpr uint8_t kTriggerThreshold = 0x1F;
constexpr uint32_t kRepeatDelayMs = 400;
constexpr uint32_t kRepeatRateMs = 100;

constexpr uint64_t kDeviceIdTag = 0x4E5800;

enum class RumbleActivity { Idle, Held, Engaged };

struct RumbleInput {
  PadState pad{};
  bool stick_active = false;

  RumbleActivity Sample() {
    padUpdate(&pad);

    constexpr uint64_t kPhysicalButtons = (uint64_t{1} << 16) - 1;
    const auto left = padGetStickPos(&pad, 0);
    const auto right = padGetStickPos(&pad, 1);
    const bool stick = std::max({std::abs(left.x), std::abs(left.y),
                                 std::abs(right.x), std::abs(right.y)}) >= kThumbDeadzone;
    const bool engaged = (padGetButtonsDown(&pad) & kPhysicalButtons) || (stick && !stick_active);
    stick_active = stick;
    if (engaged) {
      return RumbleActivity::Engaged;
    }
    return stick || (padGetButtons(&pad) & kPhysicalButtons) ? RumbleActivity::Held
                                                           : RumbleActivity::Idle;
  }
};

struct ButtonMapping {
  uint64_t npad;
  uint16_t xinput;
};

constexpr std::array<ButtonMapping, 4> kFrontalesPorLetra = {{
    {HidNpadButton_A, X_INPUT_GAMEPAD_A},
    {HidNpadButton_B, X_INPUT_GAMEPAD_B},
    {HidNpadButton_X, X_INPUT_GAMEPAD_X},
    {HidNpadButton_Y, X_INPUT_GAMEPAD_Y},
}};

constexpr std::array<ButtonMapping, 4> kFrontalesPorPosicion = {{
    {HidNpadButton_B, X_INPUT_GAMEPAD_A},
    {HidNpadButton_A, X_INPUT_GAMEPAD_B},
    {HidNpadButton_Y, X_INPUT_GAMEPAD_X},
    {HidNpadButton_X, X_INPUT_GAMEPAD_Y},
}};

constexpr std::array<ButtonMapping, 10> kButtonMappings = {{
    {HidNpadButton_Up, X_INPUT_GAMEPAD_DPAD_UP},
    {HidNpadButton_Down, X_INPUT_GAMEPAD_DPAD_DOWN},
    {HidNpadButton_Left, X_INPUT_GAMEPAD_DPAD_LEFT},
    {HidNpadButton_Right, X_INPUT_GAMEPAD_DPAD_RIGHT},
    {HidNpadButton_Plus, X_INPUT_GAMEPAD_START},
    {HidNpadButton_Minus, X_INPUT_GAMEPAD_BACK},
    {HidNpadButton_L, X_INPUT_GAMEPAD_LEFT_SHOULDER},
    {HidNpadButton_R, X_INPUT_GAMEPAD_RIGHT_SHOULDER},
    {HidNpadButton_StickL, X_INPUT_GAMEPAD_LEFT_THUMB},
    {HidNpadButton_StickR, X_INPUT_GAMEPAD_RIGHT_THUMB},
}};

constexpr std::array<rex::ui::VirtualKey, 34> kVkLookup = {
    rex::ui::VirtualKey::kXInputPadDpadUp,
    rex::ui::VirtualKey::kXInputPadDpadDown,
    rex::ui::VirtualKey::kXInputPadDpadLeft,
    rex::ui::VirtualKey::kXInputPadDpadRight,
    rex::ui::VirtualKey::kXInputPadStart,
    rex::ui::VirtualKey::kXInputPadBack,
    rex::ui::VirtualKey::kXInputPadLThumbPress,
    rex::ui::VirtualKey::kXInputPadRThumbPress,
    rex::ui::VirtualKey::kXInputPadLShoulder,
    rex::ui::VirtualKey::kXInputPadRShoulder,
    rex::ui::VirtualKey::kNone,
    rex::ui::VirtualKey::kNone,
    rex::ui::VirtualKey::kXInputPadA,
    rex::ui::VirtualKey::kXInputPadB,
    rex::ui::VirtualKey::kXInputPadX,
    rex::ui::VirtualKey::kXInputPadY,
    rex::ui::VirtualKey::kXInputPadLTrigger,
    rex::ui::VirtualKey::kXInputPadRTrigger,
    rex::ui::VirtualKey::kXInputPadLThumbUp,
    rex::ui::VirtualKey::kXInputPadLThumbDown,
    rex::ui::VirtualKey::kXInputPadLThumbRight,
    rex::ui::VirtualKey::kXInputPadLThumbLeft,
    rex::ui::VirtualKey::kXInputPadLThumbUpLeft,
    rex::ui::VirtualKey::kXInputPadLThumbUpRight,
    rex::ui::VirtualKey::kXInputPadLThumbDownRight,
    rex::ui::VirtualKey::kXInputPadLThumbDownLeft,
    rex::ui::VirtualKey::kXInputPadRThumbUp,
    rex::ui::VirtualKey::kXInputPadRThumbDown,
    rex::ui::VirtualKey::kXInputPadRThumbRight,
    rex::ui::VirtualKey::kXInputPadRThumbLeft,
    rex::ui::VirtualKey::kXInputPadRThumbUpLeft,
    rex::ui::VirtualKey::kXInputPadRThumbUpRight,
    rex::ui::VirtualKey::kXInputPadRThumbDownRight,
    rex::ui::VirtualKey::kXInputPadRThumbDownLeft,
};

enum class RepeatState {
  kIdle,
  kWaiting,
  kRepeating,
};

int16_t ClampStickAxis(s32 value) {
  return static_cast<int16_t>(std::clamp<s32>(value, INT16_MIN, INT16_MAX));
}

struct StickResponse {
  double deadzone;
  double anti_deadzone;
  double outer_deadzone;
  double curve;
};

StickResponse LeftStickResponse() {
  return {g_stick_deadzone.load(std::memory_order_relaxed),
          g_stick_anti_deadzone.load(std::memory_order_relaxed),
          g_stick_outer_deadzone.load(std::memory_order_relaxed),
          g_stick_curve.load(std::memory_order_relaxed)};
}

bool IsIdentity(const StickResponse& r) {
  return r.deadzone <= 0.0 && r.anti_deadzone <= 0.0 && r.outer_deadzone <= 0.0 && r.curve == 1.0;
}

int16_t ShapeStickAxis(int16_t value, const StickResponse& r) {
  const double magnitude = std::abs(static_cast<double>(value)) / 32767.0;
  if (magnitude <= r.deadzone) {
    return 0;
  }
  const double span = std::max(1.0 - r.deadzone - r.outer_deadzone, 0.01);
  const double travel = std::pow(std::min((magnitude - r.deadzone) / span, 1.0), r.curve);
  const double output = std::min(r.anti_deadzone + (1.0 - r.anti_deadzone) * travel, 1.0);
  const auto shaped = static_cast<int16_t>(std::lround(output * 32767.0));
  return value < 0 ? static_cast<int16_t>(-shaped) : shaped;
}

uint64_t AnalogToKeyfield(const X_INPUT_GAMEPAD& gamepad) {
  uint64_t f = 0;

  f |= static_cast<uint64_t>(gamepad.left_trigger > kTriggerThreshold) << 16;
  f |= static_cast<uint64_t>(gamepad.right_trigger > kTriggerThreshold) << 17;

  auto thumb_x = static_cast<int16_t>(gamepad.thumb_lx);
  auto thumb_y = static_cast<int16_t>(gamepad.thumb_ly);
  for (size_t i = 0; i <= 8; i = i + 8) {
    uint64_t u = thumb_y > kThumbThreshold;
    uint64_t d = thumb_y < ~kThumbThreshold;
    uint64_t r = thumb_x > kThumbThreshold;
    uint64_t l = thumb_x < ~kThumbThreshold;
    if (u && l) {
      u = l = 0;
      f |= uint64_t(1) << (22 + i);
    }
    if (u && r) {
      u = r = 0;
      f |= uint64_t(1) << (23 + i);
    }
    if (d && r) {
      d = r = 0;
      f |= uint64_t(1) << (24 + i);
    }
    if (d && l) {
      d = l = 0;
      f |= uint64_t(1) << (25 + i);
    }
    f |= u << (18 + i);
    f |= d << (19 + i);
    f |= r << (20 + i);
    f |= l << (21 + i);

    thumb_x = static_cast<int16_t>(gamepad.thumb_rx);
    thumb_y = static_cast<int16_t>(gamepad.thumb_ry);
  }
  return f;
}

}

struct SwitchInputDriver::Slot {
  HidNpadIdType npad_id = HidNpadIdType_No1;
  PadState pad{};
  bool connected = false;
  DeviceId id = DeviceId::kInvalid;

  X_INPUT_STATE state{};
  bool state_changed = false;
  bool is_active = true;

  uint64_t menu_shortcuts = 0;
  uint64_t suppressed_quick_settings_buttons = 0;

  uint64_t key_buttons = 0;
  RepeatState repeat_state = RepeatState::kIdle;
  uint8_t repeat_index = 0;
  uint32_t repeat_time = 0;

  RumbleInput external_rumble_input;
  RumbleInput handheld_rumble_input;
  bool tracking_both_rumble_inputs = false;
  HidNpadIdType rumble_target = HidNpadIdType_No1;

  HidNpadIdType vibration_npad_id = HidNpadIdType_No1;
  uint32_t vibration_style = 0;
  int vibration_count = 0;
  std::array<HidVibrationDeviceHandle, 2> vibration_handles{};

  bool vibration_sent = false;
  uint16_t vibration_left = 0;
  uint16_t vibration_right = 0;
  int32_t vibration_intensity = 0;
  HidNpadIdType preview_target = HidNpadIdType_No1;
  uint16_t preview_restore_left = 0;
  uint16_t preview_restore_right = 0;
  bool preview_restore_pending = false;
  AnalogTrigger left_trigger;
  AnalogTrigger right_trigger;
};

SwitchInputDriver::SwitchInputDriver(rex::ui::Window* window, size_t window_z_order)
    : InputDriver(window, window_z_order) {}

SwitchInputDriver::~SwitchInputDriver() {
  if (auto timer = preview_timer_.lock()) {
    timer->Disarm();
  }
  if (!initialized_) {
    return;
  }

  std::lock_guard<std::mutex> lock(mutex_);
  if (analog_triggers_) {
    mctrigExit();
    analog_triggers_ = false;
  }
  for (auto& slot : slots_) {
    if (slot && slot->vibration_count) {
      std::array<HidVibrationValue, 2> stop{};
      for (auto& value : stop) {
        value.freq_low = 160.0f;
        value.freq_high = 320.0f;
      }
      hidSendVibrationValues(slot->vibration_handles.data(), stop.data(), slot->vibration_count);
    }
  }
}

X_STATUS SwitchInputDriver::Setup() {

  Result rc = hidInitialize();
  if (R_FAILED(rc)) {
    REXLOG_ERROR("SwitchInputDriver: hidInitialize failed: 0x{:08X}", rc);
    return X_STATUS_UNSUCCESSFUL;
  }
  padConfigureInput(kSlotCount, HidNpadStyleSet_NpadStandard);

  static constexpr std::array<HidNpadIdType, kSlotCount> kNpadIds = {
      HidNpadIdType_No1, HidNpadIdType_No2, HidNpadIdType_No3, HidNpadIdType_No4};
  for (size_t i = 0; i < kSlotCount; ++i) {
    auto slot = std::make_unique<Slot>();
    slot->npad_id = kNpadIds[i];
    if (i == 0) {
      padInitialize(&slot->pad, HidNpadIdType_No1, HidNpadIdType_Handheld);
    } else {
      padInitialize(&slot->pad, kNpadIds[i]);
    }
    slots_[i] = std::move(slot);
  }
  hidPermitVibration(true);
  if (REXCVAR_GET(input_analog_triggers)) {
    analog_triggers_ = R_SUCCEEDED(mctrigInitialize());
    REXLOG_INFO("SwitchInputDriver: CTB analog triggers {}",
                analog_triggers_ ? "available" : "not available");
  }
  initialized_ = true;
  return X_STATUS_SUCCESS;
}

void SwitchInputDriver::Poll(size_t index, PollMode mode) {
  Slot& slot = *slots_[index];
  padUpdate(&slot.pad);

  const bool connected = padIsConnected(&slot.pad);
  if (connected != slot.connected) {
    slot.connected = connected;
    if (connected) {
      slot.id = DeviceId((uint64_t(++connection_counter_) << 32) | (kDeviceIdTag << 8) | index);
      slot.state = {};
      slot.state_changed = true;
      slot.key_buttons = 0;
      slot.menu_shortcuts = 0;
      slot.suppressed_quick_settings_buttons = 0;
      slot.repeat_state = RepeatState::kIdle;
      slot.vibration_count = 0;
      slot.preview_restore_pending = false;
      slot.tracking_both_rumble_inputs = false;
      slot.rumble_target = slot.npad_id;
    } else {
      slot.id = DeviceId::kInvalid;
      if (preview_slot_ == &slot) {
        preview_slot_ = nullptr;
      }
    }
  }
  if (!connected) {
    return;
  }

  if (index == 0) {
    const bool handheld = padIsHandheld(&slot.pad);
    const bool external = padIsNpadActive(&slot.pad, slot.npad_id);
    if (!handheld || !external) {
      slot.tracking_both_rumble_inputs = false;
      slot.rumble_target = handheld ? HidNpadIdType_Handheld : slot.npad_id;
    } else if (mode == PollMode::GuestInput) {
      if (!slot.tracking_both_rumble_inputs) {
        slot.external_rumble_input = {};
        slot.handheld_rumble_input = {};
        padInitialize(&slot.external_rumble_input.pad, slot.npad_id);
        padInitialize(&slot.handheld_rumble_input.pad, HidNpadIdType_Handheld);
        slot.tracking_both_rumble_inputs = true;
      }
      const auto external_activity = slot.external_rumble_input.Sample();
      const auto handheld_activity = slot.handheld_rumble_input.Sample();
      if (external_activity > handheld_activity) {
        slot.rumble_target = slot.npad_id;
      } else if (handheld_activity > external_activity) {
        slot.rumble_target = HidNpadIdType_Handheld;
      }
    }
  }

  if (slot.vibration_count) {
    if (!padIsNpadActive(&slot.pad, slot.vibration_npad_id)) {
      slot.vibration_count = 0;
      slot.preview_restore_pending = false;
    } else if (slot.preview_restore_pending) {
      RestoreVibrationAfterPreview(slot);
    } else if (slot.vibration_left || slot.vibration_right) {
      const auto target = preview_slot_ == &slot ? slot.preview_target : slot.rumble_target;
      if (slot.vibration_npad_id != target || !IsVibrationEnabled()) {
        SendVibration(slot, 0, 0);
      } else if (mode != PollMode::Vibration &&
                 slot.vibration_intensity != g_rumble_intensity.load(std::memory_order_relaxed)) {
        SendVibration(slot, slot.vibration_left, slot.vibration_right);
      }
    }
  }

  if (mode == PollMode::Vibration) {
    return;
  }

  constexpr uint64_t kQuickSettingsButtons = HidNpadButton_L | HidNpadButton_Plus;
  const uint64_t physical_buttons = padGetButtons(&slot.pad);
  DispatchMenuShortcuts(slot, physical_buttons);
  if ((physical_buttons & kQuickSettingsButtons) == kQuickSettingsButtons &&
      slot.suppressed_quick_settings_buttons != kQuickSettingsButtons) {
    slot.suppressed_quick_settings_buttons = kQuickSettingsButtons;
    if (auto* window = ventana_ui_.load(std::memory_order_acquire)) {
      window->app_context().CallInUIThreadDeferred([] { rex::ui::InvokeBind("bind_quick_settings"); });
    }
  }
  slot.suppressed_quick_settings_buttons &= physical_buttons;
  const uint64_t held = physical_buttons & ~slot.suppressed_quick_settings_buttons;
  X_INPUT_GAMEPAD gamepad{};
  uint16_t buttons = 0;
  const auto& frontales =
      SwitchButtonLayoutByPosition() ? kFrontalesPorPosicion : kFrontalesPorLetra;
  for (const ButtonMapping& mapping : frontales) {
    if (held & mapping.npad) {
      buttons |= mapping.xinput;
    }
  }
  for (const ButtonMapping& mapping : kButtonMappings) {
    if (held & mapping.npad) {
      buttons |= mapping.xinput;
    }
  }
  gamepad.buttons = buttons;
  McTrigStateEx analog{};
  const bool has_analog = analog_triggers_ && padIsNpadActive(&slot.pad, slot.npad_id) &&
                          R_SUCCEEDED(mctrigGetForNpadEx(slot.npad_id, &analog)) &&
                          analog.state.connected;
  const uint64_t now = armGetSystemTick();
  const uint64_t grace = armGetSystemTickFreq() / 20;
  gamepad.left_trigger =
      slot.left_trigger.Resolve((held & HidNpadButton_ZL) != 0, has_analog, analog.state.left,
                                analog.raw_left, now, grace);
  gamepad.right_trigger =
      slot.right_trigger.Resolve((held & HidNpadButton_ZR) != 0, has_analog, analog.state.right,
                                 analog.raw_right, now, grace);
  const HidAnalogStickState left = padGetStickPos(&slot.pad, 0);
  const HidAnalogStickState right = padGetStickPos(&slot.pad, 1);
  int16_t left_x = ClampStickAxis(left.x);
  int16_t left_y = ClampStickAxis(left.y);
  if (const StickResponse response = LeftStickResponse(); !IsIdentity(response)) {
    left_x = ShapeStickAxis(left_x, response);
    left_y = ShapeStickAxis(left_y, response);
  }
  gamepad.thumb_lx = left_x;
  gamepad.thumb_ly = left_y;
  gamepad.thumb_rx = ClampStickAxis(right.x);
  gamepad.thumb_ry = ClampStickAxis(right.y);

  constexpr uint64_t kMoverOverlay = HidNpadButton_L | HidNpadButton_R;
  if ((held & kMoverOverlay) == kMoverOverlay && rex::ui::DebugOverlayAbierto()) {
    gamepad.buttons = static_cast<uint16_t>(
        buttons & ~(X_INPUT_GAMEPAD_LEFT_SHOULDER | X_INPUT_GAMEPAD_RIGHT_SHOULDER));
    gamepad.thumb_rx = static_cast<int16_t>(0);
    gamepad.thumb_ry = static_cast<int16_t>(0);
  }

  if (std::memcmp(&gamepad, &slot.state.gamepad, sizeof(gamepad)) != 0) {
    slot.state.gamepad = gamepad;
    slot.state_changed = true;
  }
}

extern "C" void RexSwitchPerfToggleAb(void);
extern "C" void RexSwitchCaptureFrame(void) __attribute__((weak));

void SwitchInputDriver::DispatchMenuShortcuts(Slot& slot, uint64_t held) {
  struct Atajo {
    uint64_t boton;
    rex::ui::VirtualKey tecla;
  };
  constexpr uint64_t kModificador = HidNpadButton_L | HidNpadButton_R;
  static const Atajo kAtajos[] = {
      {HidNpadButton_Up, rex::ui::VirtualKey::kF3},
      {HidNpadButton_Right, rex::ui::VirtualKey::kF4},
      {HidNpadButton_Down, rex::ui::VirtualKey::kOem3},
      {HidNpadButton_Left, rex::ui::VirtualKey::kF7},
  };

  const bool modificador = (held & kModificador) == kModificador;
  for (size_t i = 0; i < std::size(kAtajos); ++i) {
    const uint64_t bit = uint64_t(1) << i;
    const bool ahora = modificador && (held & kAtajos[i].boton) != 0;
    const bool antes = (slot.menu_shortcuts & bit) != 0;
    if (ahora && !antes) {

      const rex::ui::VirtualKey vk = kAtajos[i].tecla;
      auto pulsar = [vk] {
        rex::ui::KeyEvent tecla(nullptr, vk, 1, false, false, false, false, false);
        rex::ui::ProcessKeyEvent(tecla);
      };
      rex::ui::Window* const ventana = ventana_ui_.load(std::memory_order_acquire);
      if (!ventana || !ventana->app_context().CallInUIThread(pulsar)) {
        pulsar();
      }
      REXLOG_INFO("atajo de menu: {}", rex::ui::VirtualKeyToString(vk));
    }
    slot.menu_shortcuts = ahora ? (slot.menu_shortcuts | bit) : (slot.menu_shortcuts & ~bit);
  }

  const uint64_t kBitAb = uint64_t(1) << 8;
  const bool ab_ahora = modificador && (held & HidNpadButton_ZL) != 0;
  const bool ab_antes = (slot.menu_shortcuts & kBitAb) != 0;
  if (ab_ahora && !ab_antes) {
    RexSwitchPerfToggleAb();
    REXLOG_INFO("atajo de menu: pruebas A/B de GPU");
  }
  slot.menu_shortcuts = ab_ahora ? (slot.menu_shortcuts | kBitAb)
                                 : (slot.menu_shortcuts & ~kBitAb);
  const uint64_t capture_bit = uint64_t(1) << 9;
  const bool capture_now = modificador && (held & HidNpadButton_ZR) != 0;
  if (capture_now && !(slot.menu_shortcuts & capture_bit) && RexSwitchCaptureFrame) {
    RexSwitchCaptureFrame();
  }
  slot.menu_shortcuts = capture_now ? (slot.menu_shortcuts | capture_bit)
                                   : (slot.menu_shortcuts & ~capture_bit);
}

SwitchInputDriver::Slot* SwitchInputDriver::FindSlot(DeviceId id, PollMode mode) {
  const size_t index = static_cast<uint64_t>(id) & 0xFF;
  if (id == DeviceId::kInvalid || index >= kSlotCount) {
    return nullptr;
  }
  Poll(index, mode);
  Slot* slot = slots_[index].get();
  return slot->connected && slot->id == id ? slot : nullptr;
}

void SwitchInputDriver::EnumerateDevices(std::vector<DeviceInfo>& out) {
  if (!initialized_) {
    return;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  for (size_t i = 0; i < kSlotCount; ++i) {
    Poll(i);
    const Slot& slot = *slots_[i];
    if (!slot.connected) {
      continue;
    }
    DeviceInfo info;
    info.id = slot.id;
    const uint32_t style = padGetStyleSet(&slot.pad);
    if (i == 0 && slot.pad.active_handheld) {
      info.name = "Nintendo Switch (handheld)";
    } else if (style & HidNpadStyleTag_NpadFullKey) {
      info.name = "Pro Controller";
    } else if (style & HidNpadStyleTag_NpadJoyDual) {
      info.name = "Joy-Con (L/R)";
    } else if (style & HidNpadStyleTag_NpadJoyLeft) {
      info.name = "Joy-Con (L)";
    } else if (style & HidNpadStyleTag_NpadJoyRight) {
      info.name = "Joy-Con (R)";
    } else {
      info.name = "Nintendo Switch controller";
    }
    info.guid = "switch-npad-" + std::to_string(i + 1);
    info.synthetic = false;
    out.push_back(std::move(info));
  }
}

X_RESULT SwitchInputDriver::GetDeviceState(DeviceId id, X_INPUT_STATE* out_state) {
  std::lock_guard<std::mutex> lock(mutex_);
  Slot* slot = FindSlot(id, PollMode::GuestInput);
  if (!slot) {
    return X_ERROR_DEVICE_NOT_CONNECTED;
  }

  const bool is_active = this->is_active();
  if (is_active != slot->is_active || (is_active && slot->state_changed)) {
    slot->state.packet_number = uint32_t(slot->state.packet_number) + 1;
    slot->is_active = is_active;
    slot->state_changed = false;
  }
  std::memcpy(out_state, &slot->state, sizeof(*out_state));
  if (!is_active) {
    std::memset(&out_state->gamepad, 0, sizeof(out_state->gamepad));
  }
  return X_ERROR_SUCCESS;
}

X_RESULT SwitchInputDriver::GetDeviceCapabilities(DeviceId id, uint32_t flags,
                                                  X_INPUT_CAPABILITIES* out_caps) {
  (void)flags;
  if (!out_caps) {
    return X_ERROR_BAD_ARGUMENTS;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  Slot* slot = FindSlot(id);
  if (!slot) {
    return X_ERROR_DEVICE_NOT_CONNECTED;
  }
  std::memset(out_caps, 0, sizeof(*out_caps));
  out_caps->type = 0x01;
  out_caps->sub_type = 0x01;
  const bool handheld = slot->npad_id == HidNpadIdType_No1 && slot->pad.active_handheld;
  out_caps->flags = handheld ? 0 : X_INPUT_CAPS_WIRELESS;
  out_caps->gamepad.buttons = 0xF3FF;
  out_caps->gamepad.left_trigger = 0xFF;
  out_caps->gamepad.right_trigger = 0xFF;
  out_caps->gamepad.thumb_lx = static_cast<int16_t>(0xFFFFu);
  out_caps->gamepad.thumb_ly = static_cast<int16_t>(0xFFFFu);
  out_caps->gamepad.thumb_rx = static_cast<int16_t>(0xFFFFu);
  out_caps->gamepad.thumb_ry = static_cast<int16_t>(0xFFFFu);
  out_caps->vibration.left_motor_speed = 0xFFFFu;
  out_caps->vibration.right_motor_speed = 0xFFFFu;
  return X_ERROR_SUCCESS;
}

void SwitchInputDriver::PreviewRumble(int direction) {
  CancelRumblePreview();
  std::lock_guard<std::mutex> lock(mutex_);
  if (!initialized_ || !IsVibrationEnabled()) {
    return;
  }

  Slot* selected = nullptr;
  HidNpadIdType target = HidNpadIdType_No1;
  const uint64_t button = direction < 0 ? HidNpadButton_Left : HidNpadButton_Right;
  for (size_t i = 0; i < slots_.size(); ++i) {
    Poll(i, PollMode::Vibration);
    Slot& slot = *slots_[i];
    if (!slot.connected) {
      continue;
    }
    if (!selected) {
      selected = &slot;
      target = slot.rumble_target;
    }
    if (!direction) {
      break;
    }
    const auto pressed = [&](HidNpadIdType id) {
      if (!padIsNpadActive(&slot.pad, id)) {
        return false;
      }
      PadState physical{};
      padInitialize(&physical, id);
      padUpdate(&physical);
      return (padGetButtons(&physical) & button) != 0;
    };
    const auto alternate = slot.rumble_target == HidNpadIdType_Handheld ? slot.npad_id
                                                                      : HidNpadIdType_Handheld;
    if (pressed(slot.rumble_target)) {
      selected = &slot;
      target = slot.rumble_target;
      break;
    }
    if (i == 0 && pressed(alternate)) {
      selected = &slot;
      target = alternate;
      break;
    }
  }
  if (!selected || selected->preview_restore_pending) {
    return;
  }
  Slot& slot = *selected;
  if (slot.vibration_count && slot.vibration_npad_id != target &&
      (slot.vibration_left || slot.vibration_right) &&
      SendVibration(slot, 0, 0) != X_ERROR_SUCCESS) {
    return;
  }

  using rex::thread::TimerQueueWaitItem;
  preview_timer_ = rex::thread::QueueTimerOnce(
      [this](void*) {
        std::lock_guard<std::mutex> lock(mutex_);
        FinishRumblePreview();
      },
      nullptr, TimerQueueWaitItem::clock::now() + std::chrono::milliseconds(120));
  slot.preview_target = target;
  slot.preview_restore_left = slot.vibration_count ? slot.vibration_left : 0;
  slot.preview_restore_right = slot.vibration_count ? slot.vibration_right : 0;
  preview_slot_ = &slot;
  if (ApplyVibration(slot, UINT16_MAX, UINT16_MAX) != X_ERROR_SUCCESS ||
      !slot.vibration_count || slot.vibration_npad_id != target) {
    preview_slot_ = nullptr;
  }
}

void SwitchInputDriver::CancelRumblePreview() {

  if (auto timer = preview_timer_.lock()) {
    timer->Disarm();
  }
  preview_timer_.reset();
  std::lock_guard<std::mutex> lock(mutex_);
  FinishRumblePreview();
}

void SwitchInputDriver::FinishRumblePreview() {
  if (auto* slot = std::exchange(preview_slot_, nullptr); slot && slot->vibration_count) {
    RestoreVibrationAfterPreview(*slot);
  }
}

void SwitchInputDriver::RestoreVibrationAfterPreview(Slot& slot) {
  const bool restore = slot.vibration_npad_id == slot.rumble_target && IsVibrationEnabled();
  slot.preview_restore_pending = SendVibration(slot, restore ? slot.preview_restore_left : 0,
                                               restore ? slot.preview_restore_right : 0) !=
                                 X_ERROR_SUCCESS;
}

X_RESULT SwitchInputDriver::SetDeviceVibration(DeviceId id, X_INPUT_VIBRATION* vibration) {
  std::lock_guard<std::mutex> lock(mutex_);
  Slot* slot = FindSlot(id, PollMode::Vibration);
  if (!slot) {
    return X_ERROR_DEVICE_NOT_CONNECTED;
  }

  const uint16_t left = uint16_t(vibration->left_motor_speed);
  const uint16_t right = uint16_t(vibration->right_motor_speed);
  if (preview_slot_ == slot) {
    slot->preview_restore_left = left;
    slot->preview_restore_right = right;
    return X_ERROR_SUCCESS;
  }
  if (slot->preview_restore_pending) {
    slot->preview_restore_left = left;
    slot->preview_restore_right = right;
  }
  const auto result = ApplyVibration(*slot, left, right);
  if (result == X_ERROR_SUCCESS) {
    slot->preview_restore_pending = false;
  }
  return result;
}

X_RESULT SwitchInputDriver::ApplyVibration(Slot& slot, uint16_t left, uint16_t right) {
  if (!IsVibrationEnabled() || (!left && !right)) {
    if (slot.vibration_count &&
        (!slot.vibration_sent || slot.vibration_left || slot.vibration_right)) {
      return SendVibration(slot, 0, 0);
    }
    return X_ERROR_SUCCESS;
  }

  const HidNpadIdType npad_id = preview_slot_ == &slot ? slot.preview_target : slot.rumble_target;
  uint32_t style = 0;
  int count = 0;
  if (npad_id == HidNpadIdType_Handheld) {
    style = HidNpadStyleTag_NpadHandheld;
    count = 2;
  } else {
    const uint32_t attached = hidGetNpadStyleSet(npad_id);
    if (attached & HidNpadStyleTag_NpadFullKey) {
      style = HidNpadStyleTag_NpadFullKey;
      count = 2;
    } else if (attached & HidNpadStyleTag_NpadJoyDual) {
      style = HidNpadStyleTag_NpadJoyDual;
      count = 2;
    } else if (attached & HidNpadStyleTag_NpadJoyLeft) {
      style = HidNpadStyleTag_NpadJoyLeft;
      count = 1;
    } else if (attached & HidNpadStyleTag_NpadJoyRight) {
      style = HidNpadStyleTag_NpadJoyRight;
      count = 1;
    } else {
      return X_ERROR_SUCCESS;
    }
  }

  if (!slot.vibration_count || slot.vibration_npad_id != npad_id ||
      slot.vibration_style != style) {

    if (slot.vibration_count && slot.vibration_npad_id != npad_id &&
        (slot.vibration_left || slot.vibration_right)) {
      return X_ERROR_FUNCTION_FAILED;
    }
    Result rc = hidInitializeVibrationDevices(slot.vibration_handles.data(), count, npad_id,
                                              static_cast<HidNpadStyleTag>(style));
    if (R_FAILED(rc)) {
      slot.vibration_count = 0;
      return X_ERROR_FUNCTION_FAILED;
    }
    slot.vibration_npad_id = npad_id;
    slot.vibration_style = style;
    slot.vibration_count = count;
    slot.vibration_left = 0;
    slot.vibration_right = 0;
    slot.vibration_sent = false;
  }

  return SendVibration(slot, left, right);
}

X_RESULT SwitchInputDriver::SendVibration(Slot& slot, uint16_t left, uint16_t right) {
  const int32_t intensity = left || right ? g_rumble_intensity.load(std::memory_order_relaxed) : 0;
  if (slot.vibration_sent && slot.vibration_left == left && slot.vibration_right == right &&
      slot.vibration_intensity == intensity) {
    return X_ERROR_SUCCESS;
  }

  const float scale = static_cast<float>(intensity) / 100.0f;
  HidVibrationValue value{};
  value.amp_low = (float(left) / 65535.0f) * scale;
  value.freq_low = 160.0f;
  value.amp_high = (float(right) / 65535.0f) * scale;
  value.freq_high = 320.0f;
  std::array<HidVibrationValue, 2> values = {value, value};
  if (R_FAILED(hidSendVibrationValues(slot.vibration_handles.data(), values.data(),
                                      slot.vibration_count))) {
    slot.vibration_sent = false;
    return X_ERROR_FUNCTION_FAILED;
  }
  slot.vibration_sent = true;
  slot.vibration_left = left;
  slot.vibration_right = right;
  slot.vibration_intensity = intensity;
  return X_ERROR_SUCCESS;
}

X_RESULT SwitchInputDriver::GetDeviceKeystroke(DeviceId id, uint32_t flags,
                                               X_INPUT_KEYSTROKE* out_keystroke) {
  (void)flags;
  if (!out_keystroke) {
    return X_ERROR_BAD_ARGUMENTS;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  Slot* slot = FindSlot(id, PollMode::GuestInput);
  if (!slot) {
    return X_ERROR_DEVICE_NOT_CONNECTED;
  }

  const bool is_active = this->is_active();
  const uint64_t curr_butts =
      is_active ? (static_cast<uint64_t>(static_cast<uint16_t>(slot->state.gamepad.buttons)) |
                   AnalogToKeyfield(slot->state.gamepad))
                : uint64_t(0);

  const auto guest_now = static_cast<uint32_t>(rex::chrono::Clock::QueryGuestUptimeMillis());
  if (slot->repeat_state == RepeatState::kWaiting &&
      (slot->repeat_time + kRepeatDelayMs < guest_now)) {
    slot->repeat_state = RepeatState::kRepeating;
  }
  if (slot->repeat_state == RepeatState::kRepeating &&
      (slot->repeat_time + kRepeatRateMs < guest_now)) {
    slot->repeat_time = guest_now;
    rex::ui::VirtualKey vk = kVkLookup.at(slot->repeat_index);
    out_keystroke->virtual_key = uint16_t(vk);
    out_keystroke->unicode = 0;
    out_keystroke->user_index = 0;
    out_keystroke->hid_code = 0;
    out_keystroke->flags = X_INPUT_KEYSTROKE_KEYDOWN | X_INPUT_KEYSTROKE_REPEAT;
    return X_ERROR_SUCCESS;
  }

  const uint64_t butts_changed = curr_butts ^ slot->key_buttons;
  if (!butts_changed) {
    return X_ERROR_EMPTY;
  }

  for (auto [clear_pass, pass] = std::tuple{true, 0}; pass < 2; clear_pass = false, pass++) {
    for (uint8_t i = 0; i < uint8_t(std::size(kVkLookup)); i++) {
      const uint64_t fbutton = uint64_t(1) << i;
      if (!(butts_changed & fbutton)) {
        continue;
      }
      rex::ui::VirtualKey vk = kVkLookup.at(i);
      if (vk == rex::ui::VirtualKey::kNone) {
        continue;
      }

      out_keystroke->virtual_key = uint16_t(vk);
      out_keystroke->unicode = 0;
      out_keystroke->user_index = 0;
      out_keystroke->hid_code = 0;

      const bool is_pressed = curr_butts & fbutton;
      if (clear_pass && !is_pressed) {
        out_keystroke->flags = X_INPUT_KEYSTROKE_KEYUP;
        slot->key_buttons &= ~fbutton;
        slot->repeat_state = RepeatState::kIdle;
        return X_ERROR_SUCCESS;
      }
      if (!clear_pass && is_pressed) {
        out_keystroke->flags = X_INPUT_KEYSTROKE_KEYDOWN;
        slot->key_buttons |= fbutton;
        slot->repeat_state = RepeatState::kWaiting;
        slot->repeat_index = i;
        slot->repeat_time = guest_now;
        return X_ERROR_SUCCESS;
      }
    }
  }
  return X_ERROR_EMPTY;
}

}
