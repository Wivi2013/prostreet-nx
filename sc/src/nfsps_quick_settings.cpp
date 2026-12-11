#include "nfsps_quick_settings.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <iterator>
#include <span>
#include <string>
#include <string_view>
#include <utility>

#include <imgui.h>
#include <rex/cvar.h>
#include <rex/input/input_system.h>

namespace nfsps {
namespace {

struct Choice {
  std::string_view value;
  const char* label;
};

enum class Unit { None, Fps, Percent, WholePercent, Multiplier };

struct Setting {
  const char* key;
  const char* label;
  std::span<const Choice> choices{};
  Unit unit = Unit::None;
  double step = 0;
};

constexpr Choice kGameplayCaps[] = {{"30", "30 FPS"}, {"60", "Auto 60 FPS"}, {"0", "Uncapped"}};
constexpr Choice kCutsceneCaps[] = {{"0", "Uncapped"}, {"30", "30 FPS"}, {"60", "60 FPS"}};
constexpr Choice kRumble[] = {{"false", "Off"}, {"true", "On"}};
constexpr Choice kLayouts[] = {{"false", "Switch labels"}, {"true", "Xbox positions"}};
constexpr Choice kAntialiasing[] = {{"apagado", "Off"}, {"fxaa", "FXAA"}};
constexpr Choice kSkyGlow[] = {{"original", "Original"}, {"natural", "Natural"}, {"suave", "Soft"}};
constexpr Choice kColorFilter[] = {{"original", "Original"}, {"suave", "Soft"}, {"apagado", "Off"}};
constexpr Choice kPostProcessing[] = {
    {"apagado", "Off"}, {"cine", "Cinema"}, {"sepia", "Sepia"}, {"noir", "Noir"},
    {"frio", "Cool"}, {"calido", "Warm"}, {"vivo", "Vivid"}, {"matrix", "Matrix"},
    {"crt", "CRT"}, {"personalizado", "Custom"},
};

constexpr Setting kSettings[] = {
    {"video_fps_cap", "Gameplay frame cap", kGameplayCaps, Unit::Fps},
    {"video_fps_cap_movie", "Cutscene frame cap", kCutsceneCaps, Unit::Fps},
    {"input_vibracion", "Rumble", kRumble},
    {"input_rumble_intensity", "Rumble Intensity", {}, Unit::WholePercent, 5},
    {"input_xbox_layout", "Button layout", kLayouts},
    {"input_left_stick_deadzone", "Inner dead zone", {}, Unit::Percent, 0.01},
    {"input_left_stick_anti_deadzone", "Anti-dead zone", {}, Unit::Percent, 0.01},
    {"input_left_stick_outer_deadzone", "Outer dead zone", {}, Unit::Percent, 0.01},
    {"input_left_stick_curve", "Steering curve", {}, Unit::Multiplier, 0.1},
    {"nfsmw_antialiasing", "Antialiasing", kAntialiasing},
    {"nfsmw_resplandor_cielo", "Sky glow", kSkyGlow},
    {"nfsmw_tratamiento_visual", "Color filter", kColorFilter},
    {"nfsmw_posproceso", "Post-processing", kPostProcessing},
    {"nfsmw_posproceso_brillo", "Brightness"},
    {"nfsmw_posproceso_contraste", "Contrast"},
    {"nfsmw_posproceso_saturacion", "Saturation"},
    {"nfsmw_posproceso_vibracion", "Vibrance"},
    {"nfsmw_posproceso_temperatura", "Temperature"},
    {"nfsmw_posproceso_gamma", "Gamma"},
    {"nfsmw_posproceso_vineta", "Vignette"},
    {"nfsmw_posproceso_lineas", "Scanlines"},
};
constexpr std::size_t kCommonRows = 9;
constexpr std::size_t kPresetRows = 13;

std::span<const Setting> VisibleSettings(bool native_graphics) {
  if (!native_graphics) {
    return std::span{kSettings}.first<kCommonRows>();
  }
  if (rex::cvar::GetFlagByName("nfsmw_posproceso") == "personalizado") {
    return kSettings;
  }
  return std::span{kSettings}.first<kPresetRows>();
}

auto FindChoice(const Setting& setting, std::string_view value) {
  return std::ranges::find(setting.choices, value, &Choice::value);
}

std::string DisplayValue(const Setting& setting) {
  const std::string value = rex::cvar::GetFlagByName(setting.key);
  const auto choice = FindChoice(setting, value);
  if (choice != setting.choices.end()) {
    return choice->label;
  }
  if (setting.unit == Unit::Fps) {
    return value + " FPS";
  }
  if (setting.unit == Unit::WholePercent) {
    return value + "%";
  }
  double number;
  if (setting.step > 0 && rex::cvar::ParseDouble(value, number)) {
    if (setting.unit == Unit::Percent) {
      return std::format("{:.1f}%", number * 100.0);
    }
    return std::format("{:.2f}x", number);
  }
  return value;
}

std::size_t NextChoice(std::size_t current, std::size_t count, int direction) {
  if (direction > 0) {
    return current + 1 >= count ? 0 : current + 1;
  }
  return current == 0 ? count - 1 : current - 1;
}

bool CycleValue(const Setting& setting, int direction) {
  const std::string value = rex::cvar::GetFlagByName(setting.key);
  if (!setting.choices.empty()) {
    const auto current = FindChoice(setting, value) - setting.choices.begin();
    const auto next = NextChoice(current, setting.choices.size(), direction);
    return rex::cvar::SetFlagByName(setting.key, setting.choices[next].value);
  }

  const auto* info = rex::cvar::GetFlagInfo(setting.key);
  if (!info) {
    return false;
  }
  const auto& options = info->constraints;
  if (setting.step > 0) {
    double number;
    if (!options.min || !options.max || !rex::cvar::ParseDouble(value, number) ||
        !std::isfinite(number)) {
      return false;
    }
    const double next = std::clamp(number + direction * setting.step, *options.min, *options.max);
    if (setting.unit == Unit::WholePercent) {
      return rex::cvar::SetFlagByName(setting.key, std::format("{:.0f}", next));
    }
    return rex::cvar::SetFlagByName(setting.key, std::format("{:.6f}", next));
  }
  if (options.allowed_values.empty()) {
    return false;
  }
  const auto& choices = options.allowed_values;
  const auto current = std::ranges::find(choices, value) - choices.begin();
  const std::string next = choices[NextChoice(current, choices.size(), direction)];
  return rex::cvar::SetFlagByName(setting.key, next);
}

constexpr ImVec4 kPanel{0.055f, 0.071f, 0.090f, 0.97f};
constexpr ImVec4 kAccent{1.0f, 0.76f, 0.30f, 1.0f};
constexpr ImVec4 kSelected{0.36f, 0.27f, 0.13f, 1.0f};

}

QuickSettingsDialog::QuickSettingsDialog(rex::ui::ImGuiDrawer* drawer,
                                         std::filesystem::path config_path, bool native_graphics,
                                         std::function<void()> on_close, rex::input::InputSystem* input)
    : ImGuiDialog(drawer),
      config_path_(std::move(config_path)),
      native_graphics_(native_graphics),
      on_close_(std::move(on_close)),
      input_(input) {}

QuickSettingsDialog::~QuickSettingsDialog() {
  if (input_) {
    input_->CancelRumblePreview();
  }
}

void QuickSettingsDialog::RequestClose() {
  closing_ = true;
  Close();
}

void QuickSettingsDialog::OnClose() {
  on_close_();
}

void QuickSettingsDialog::OnDraw(ImGuiIO& io) {
  const bool by_letter = io.ConfigNavSwapGamepadButtons;
  const ImGuiKey save_key = by_letter ? ImGuiKey_GamepadFaceRight : ImGuiKey_GamepadFaceDown;
  const ImGuiKey back_key = by_letter ? ImGuiKey_GamepadFaceDown : ImGuiKey_GamepadFaceRight;
  if (closing_ || ImGui::IsKeyReleased(back_key)) {
    RequestClose();
    return;
  }

  constexpr float kMargin = 20.0f;
  const float width = std::clamp(io.DisplaySize.x * 0.53f, 320.0f, 500.0f);
  ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x - kMargin, io.DisplaySize.y * 0.5f),
                          ImGuiCond_Always, ImVec2(1.0f, 0.5f));
  ImGui::SetNextWindowSize(ImVec2(width, 0.0f), ImGuiCond_Always);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16.0f, 14.0f));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 6.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(10.0f, 8.0f));
  ImGui::PushStyleColor(ImGuiCol_WindowBg, kPanel);
  ImGui::PushStyleColor(ImGuiCol_Header, kSelected);
  ImGui::PushStyleColor(ImGuiCol_HeaderHovered, kSelected);

  if (ImGui::Begin("##nfsps_quick_settings", nullptr,
                   ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove |
                       ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings |
                       ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoNav)) {
    ImGui::TextColored(kAccent, "Quick settings");
    ImGui::Separator();

    const auto settings = VisibleSettings(native_graphics_);
    const auto adjust = [&](const Setting& setting, int step, int controller_direction) -> const char* {
      const bool preview = input_ && setting.unit == Unit::WholePercent;
      const std::string before = preview ? rex::cvar::GetFlagByName(setting.key) : std::string{};
      if (!CycleValue(setting, step)) {
        return "Could not change setting";
      }
      if (preview && rex::cvar::GetFlagByName(setting.key) != before) {
        input_->PreviewRumble(controller_direction);
      } else if (input_ && std::string_view(setting.key) == "input_vibracion" &&
                 rex::cvar::GetFlagByName(setting.key) == "false") {
        input_->CancelRumblePreview();
      }
      return nullptr;
    };
    const std::size_t previous_selection = selected_;
    selected_ = std::min(selected_, settings.size() - 1);
    if (ImGui::IsKeyPressed(ImGuiKey_GamepadDpadUp)) {
      selected_ = NextChoice(selected_, settings.size(), -1);
    } else if (ImGui::IsKeyPressed(ImGuiKey_GamepadDpadDown)) {
      selected_ = NextChoice(selected_, settings.size(), 1);
    }
    const int direction = int(ImGui::IsKeyPressed(ImGuiKey_GamepadDpadRight)) -
                          int(ImGui::IsKeyPressed(ImGuiKey_GamepadDpadLeft));
    if (direction != 0) {
      status_ = adjust(settings[selected_], direction, direction);
    }
    const float row_height = ImGui::GetTextLineHeightWithSpacing();
    const float chrome_height = 2.0f * ImGui::GetStyle().WindowPadding.y +
                                ImGui::GetFrameHeightWithSpacing() + 5.0f * row_height;
    const float available_height = std::max(row_height, io.DisplaySize.y - 2.0f * kMargin - chrome_height);
    const float list_height = std::min(row_height * static_cast<float>(settings.size()),
                                       available_height);
    if (ImGui::BeginChild("##quick_settings_list", ImVec2(0.0f, list_height))) {
      const bool follow_selection = selected_ != previous_selection || direction != 0 ||
                                    ImGui::IsWindowAppearing();
      const float list_top = ImGui::GetWindowPos().y;
      const float list_bottom = list_top + ImGui::GetWindowHeight();
      for (std::size_t i = 0; i < settings.size(); ++i) {
        const Setting& setting = settings[i];
        const float right = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
        if (ImGui::Selectable(setting.label, selected_ == i)) {
          selected_ = i;
          status_ = adjust(setting, 1, 0);
        }
        if (follow_selection && i == selected_ &&
            (ImGui::GetItemRectMin().y < list_top || ImGui::GetItemRectMax().y > list_bottom)) {
          ImGui::SetScrollHereY(0.5f);
        }
        const std::string value = DisplayValue(setting);
        ImGui::SameLine(right - ImGui::CalcTextSize(value.c_str()).x);
        if (i == selected_) {
          ImGui::TextColored(kAccent, "%s", value.c_str());
        } else {
          ImGui::TextUnformatted(value.c_str());
        }
      }
    }
    ImGui::EndChild();
    ImGui::Separator();
    if (ImGui::Button("Save to config") || ImGui::IsKeyPressed(save_key, false)) {
      status_ = rex::cvar::SaveConfig(config_path_) ? "Saved to nfsps.toml" : "Could not save config";
    }
    ImGui::SameLine();
    if (ImGui::Button("Close")) {
      RequestClose();
    }
    ImGui::TextDisabled("Up / Down: Select   Left / Right: Adjust");
    ImGui::TextDisabled("%s: Save   %s or L + Plus: Close",
                        by_letter ? "A" : "B", by_letter ? "B" : "A");
    if (status_) {
      ImGui::TextUnformatted(status_);
    }
  }
  ImGui::End();
  ImGui::PopStyleColor(3);
  ImGui::PopStyleVar(3);
}

}
