#include "nfsps_quick_settings.h"

#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <format>
#include <iterator>
#include <span>
#include <string>
#include <string_view>
#include <utility>

#include <imgui.h>
#include <rex/cvar.h>
#include <rex/input/input_system.h>
#include <rex/logging.h>
#include <switch.h>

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
  const char* help;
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

constexpr Setting kGeneral[] = {
    {"video_fps_cap", "Gameplay frame cap",
     "Frame limit in races and menus. 30 FPS matches the Xbox 360. Auto 60 FPS runs up to 60 when the "
     "console keeps up. Uncapped removes the limit.",
     kGameplayCaps, Unit::Fps},
    {"video_fps_cap_movie", "Cutscene frame cap",
     "Frame limit while the game plays video cutscenes.", kCutsceneCaps, Unit::Fps},
    {"input_vibracion", "Rumble", "Controller rumble.", kRumble},
    {"input_rumble_intensity", "Rumble intensity",
     "How strong the rumble is, 5 to 100 %. Changing it gives a short preview on the controller.", {},
     Unit::WholePercent, 5},
    {"input_xbox_layout", "Button layout",
     "Switch labels: A is A. Xbox positions: the bottom face button acts as A, like on an Xbox pad.",
     kLayouts},
};

constexpr Setting kSteering[] = {
    {"input_left_stick_deadzone", "Inner dead zone",
     "Left stick travel ignored around the centre, so a resting stick sends nothing. Needed with an "
     "anti-dead zone (5-8 %).",
     {}, Unit::Percent, 0.01},
    {"input_left_stick_anti_deadzone", "Anti-dead zone",
     "Where the output starts once past the dead zone. Set it near the game's own dead zone (about "
     "20-24 %) so small corrections steer.",
     {}, Unit::Percent, 0.01},
    {"input_left_stick_outer_deadzone", "Outer dead zone",
     "Travel at the edge that already counts as fully pushed, for sticks that never reach the full "
     "range.",
     {}, Unit::Percent, 0.01},
    {"input_left_stick_curve", "Steering curve",
     "Response over the stick travel. 1.00 is linear, above 1 is finer near the centre, below 1 is "
     "quicker near the centre.",
     {}, Unit::Multiplier, 0.1},
};

constexpr Setting kGraphics[] = {
    {"nfsmw_antialiasing", "Antialiasing",
     "FXAA smooths jagged edges for a small GPU cost.", kAntialiasing},
    {"nfsmw_resplandor_cielo", "Sky glow",
     "Natural removes the saturated blue fringe on trees and roofs. Original matches the Xbox 360. Soft "
     "keeps almost no sky halo.",
     kSkyGlow},
    {"nfsmw_tratamiento_visual", "Color filter",
     "The game's yellow tint, desaturation and vignette. Soft applies it at half strength. No cost.",
     kColorFilter},
    {"nfsmw_posproceso", "Post-processing",
     "Image look presets. Custom unlocks the sliders below.", kPostProcessing},
    {"nfsmw_posproceso_brillo", "Brightness", "Custom: brightness added to the image."},
    {"nfsmw_posproceso_contraste", "Contrast", "Custom: contrast around middle grey."},
    {"nfsmw_posproceso_saturacion", "Saturation", "Custom: saturation. 0.00 is black and white."},
    {"nfsmw_posproceso_vibracion", "Vibrance", "Custom: boosts the least saturated colours most."},
    {"nfsmw_posproceso_temperatura", "Temperature", "Custom: warmer (+) or cooler (-)."},
    {"nfsmw_posproceso_gamma", "Gamma", "Custom: above 1 brightens the mid-tones."},
    {"nfsmw_posproceso_vineta", "Vignette", "Custom: darkens the edges of the image."},
    {"nfsmw_posproceso_lineas", "Scanlines", "Custom: old television lines, one row in three."},
};
constexpr std::size_t kGraphicsPresetRows = 4;

struct Tab {
  const char* name;
  std::span<const Setting> rows;
};

std::size_t BuildTabs(bool native_graphics, std::array<Tab, 3>& tabs) {
  std::size_t count = 0;
  tabs[count++] = {"General", kGeneral};
  if (native_graphics) {
    std::span<const Setting> graphics = kGraphics;
    if (rex::cvar::GetFlagByName("nfsmw_posproceso") != "personalizado") {
      graphics = graphics.first(kGraphicsPresetRows);
    }
    tabs[count++] = {"Graphics", graphics};
  }
  tabs[count++] = {"Steering", kSteering};
  return count;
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

 

constexpr ImVec4 kAccent{184.0f / 255.0f, 210.0f / 255.0f, 52.0f / 255.0f, 1.0f};
constexpr ImVec4 kPanel{0.035f, 0.04f, 0.05f, 0.95f};
constexpr ImU32 kAccentU32 = IM_COL32(184, 210, 52, 255);
constexpr ImU32 kSelectedFill = IM_COL32(184, 210, 52, 46);
constexpr ImU32 kOnAccent = IM_COL32(16, 20, 4, 255);
constexpr ImU32 kText = IM_COL32(238, 238, 238, 255);
constexpr ImU32 kLabel = IM_COL32(160, 166, 172, 255);
constexpr ImU32 kMuted = IM_COL32(140, 146, 152, 255);
constexpr ImU32 kLine = IM_COL32(255, 255, 255, 18);
constexpr ImU32 kDivider = IM_COL32(184, 210, 52, 110);
constexpr ImU32 kBackdrop = IM_COL32(0, 0, 0, 120);

 
constexpr float kRowFont = 20.0f;
constexpr float kHelpFont = 16.0f;
constexpr float kHintFont = 15.0f;
constexpr float kRowHeight = 38.0f;
constexpr float kTabHeight = 34.0f;

ImFont* g_font_handheld = nullptr;   
ImFont* g_font_docked = nullptr;     

ImVec2 TextSize(float size, const char* text) {
  return ImGui::GetFont()->CalcTextSizeA(size, FLT_MAX, 0.0f, text);
}

void DrawText(ImDrawList* draw, float size, ImVec2 pos, ImU32 color, const char* text) {
  draw->AddText(ImGui::GetFont(), size, pos, color, text);
}

 
void DrawButtonChip(ImDrawList* draw, ImVec2 min, float height, const char* letter, ImU32 color) {
  const ImVec2 text = TextSize(kRowFont, letter);
  const float width = std::max(height, text.x + 14.0f);
  draw->AddRect(min, ImVec2(min.x + width, min.y + height), color, 6.0f, 0, 1.5f);
  DrawText(draw, kRowFont, ImVec2(min.x + (width - text.x) * 0.5f, min.y + (height - text.y) * 0.5f),
           color, letter);
}

float ChipWidth(float height, const char* letter) {
  return std::max(height, TextSize(kRowFont, letter).x + 14.0f);
}

}   

void AddQuickSettingsFonts(ImFontAtlas* atlas) {
  static const bool pl_ready = R_SUCCEEDED(plInitialize(PlServiceType_User));
  PlFontData font{};
  if (!pl_ready || R_FAILED(plGetSharedFontByType(&font, PlSharedFontType_Standard)) ||
      !font.address || !font.size) {
    REXLOG_WARN("Quick settings: system font unavailable, using the default font");
    return;
  }
   
  static const ImWchar kRanges[] = {0x0020, 0x00FF, 0x2013, 0x2014, 0x2022, 0x2022, 0x2026, 0x2026, 0};
  const auto add = [&](float size, const char* name) {
    ImFontConfig config;
    config.FontDataOwnedByAtlas = false;   
    config.OversampleH = config.OversampleV = 1;
    config.PixelSnapH = true;
    std::snprintf(config.Name, sizeof(config.Name), "%s", name);
    return atlas->AddFontFromMemoryTTF(font.address, int(font.size), size, &config, kRanges);
  };
   
  g_font_handheld = add(kRowFont, "Switch system font 20");
  g_font_docked = add(kRowFont * 1.5f, "Switch system font 30");
  REXLOG_INFO("Quick settings: system font loaded ({} bytes)", font.size);
}

QuickSettingsDialog::QuickSettingsDialog(rex::ui::ImGuiDrawer* drawer,
                                         std::filesystem::path config_path, bool native_graphics,
                                         std::function<void()> on_close, rex::input::InputSystem* input,
                                         std::function<uint32_t()> physical_height)
    : ImGuiDialog(drawer),
      config_path_(std::move(config_path)),
      native_graphics_(native_graphics),
      on_close_(std::move(on_close)),
      input_(input),
      physical_height_(std::move(physical_height)) {}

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
  const char* save_label = by_letter ? "A" : "B";
  const char* back_label = by_letter ? "B" : "A";

   
  const bool plus_down = ImGui::IsKeyDown(ImGuiKey_GamepadStart);
  const bool l_down = ImGui::IsKeyDown(ImGuiKey_GamepadL1);
  const bool r_down = ImGui::IsKeyDown(ImGuiKey_GamepadR1);
  const bool close_with_plus = plus_armed_ && ImGui::IsKeyPressed(ImGuiKey_GamepadStart, false) && !l_down;
  if (!plus_down) {
    plus_armed_ = true;
  }
  if (closing_ || close_with_plus || ImGui::IsKeyReleased(back_key)) {
    RequestClose();
    return;
  }

  std::array<Tab, 3> tab_storage;
  const std::size_t tab_count = BuildTabs(native_graphics_, tab_storage);
  tab_ = std::min(tab_, tab_count - 1);

   
  int tab_step = 0;
  if (ImGui::IsKeyPressed(ImGuiKey_GamepadL1, false)) l_armed_ = true;
  if (ImGui::IsKeyPressed(ImGuiKey_GamepadR1, false)) r_armed_ = true;
  if (plus_down || (l_down && r_down)) {
    l_armed_ = r_armed_ = false;
  }
  if (l_armed_ && ImGui::IsKeyReleased(ImGuiKey_GamepadL1)) {
    l_armed_ = false;
    tab_step = -1;
  }
  if (r_armed_ && ImGui::IsKeyReleased(ImGuiKey_GamepadR1)) {
    r_armed_ = false;
    tab_step = 1;
  }
  const std::size_t previous_tab = tab_;
  if (tab_step != 0) {
    tab_ = NextChoice(tab_, tab_count, tab_step);
  }

  ImFont* font = g_font_handheld;
  if (g_font_docked && physical_height_ && physical_height_() >= 900) {
    font = g_font_docked;
  }

  ImGui::GetBackgroundDrawList()->AddRectFilled(ImVec2(0.0f, 0.0f), io.DisplaySize, kBackdrop);

  const float width = std::min(1100.0f, io.DisplaySize.x - 120.0f);
  ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f), ImGuiCond_Always,
                          ImVec2(0.5f, 0.5f));
  ImGui::SetNextWindowSize(ImVec2(width, 0.0f), ImGuiCond_Always);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(20.0f, 16.0f));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 12.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 2.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(10.0f, 0.0f));
  ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 6.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize, 6.0f);
  ImGui::PushStyleColor(ImGuiCol_WindowBg, kPanel);
  ImGui::PushStyleColor(ImGuiCol_Border, kAccent);
  ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0, 0, 0, 0));
  ImGui::PushFont(font, kRowFont);

  if (ImGui::Begin("##nfsps_quick_settings", nullptr,
                   ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove |
                       ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings |
                       ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoNav)) {
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const float content_width = ImGui::GetContentRegionAvail().x;

     
    {
      const ImVec2 origin = ImGui::GetCursorScreenPos();
      const float chip_l = ChipWidth(kTabHeight - 4.0f, "L");
      const float chip_r = ChipWidth(kTabHeight - 4.0f, "R");
      DrawButtonChip(draw, ImVec2(origin.x, origin.y + 2.0f), kTabHeight - 4.0f, "L", kLabel);
      DrawButtonChip(draw, ImVec2(origin.x + content_width - chip_r, origin.y + 2.0f), kTabHeight - 4.0f,
                     "R", kLabel);
      float x = origin.x + chip_l + 12.0f;
      for (std::size_t t = 0; t < tab_count; ++t) {
        const ImVec2 text = TextSize(kRowFont, tab_storage[t].name);
        const float tab_width = text.x + 20.0f;
        const ImVec2 min(x, origin.y);
        const ImVec2 max(x + tab_width, origin.y + kTabHeight);
        ImGui::SetCursorScreenPos(min);
        ImGui::PushID(int(t));
        if (ImGui::InvisibleButton("##tab", ImVec2(tab_width, kTabHeight))) {
          tab_ = t;
        }
        ImGui::PopID();
        const bool active = t == tab_;
        if (active) {
          draw->AddRectFilled(min, max, kAccentU32, 6.0f);
        }
        DrawText(draw, kRowFont, ImVec2(x + 10.0f, origin.y + (kTabHeight - text.y) * 0.5f),
                 active ? kOnAccent : kText, tab_storage[t].name);
        x += tab_width;
        if (t + 1 < tab_count) {
          draw->AddLine(ImVec2(x + 10.0f, origin.y + 8.0f), ImVec2(x + 10.0f, origin.y + kTabHeight - 8.0f),
                        kMuted, 1.5f);
          x += 20.0f;
        }
      }
      const float underline = origin.y + kTabHeight + 6.0f;
      draw->AddLine(ImVec2(origin.x - 4.0f, underline), ImVec2(origin.x + content_width + 4.0f, underline),
                    kAccentU32, 2.0f);
      ImGui::SetCursorScreenPos(ImVec2(origin.x, underline + 10.0f));
    }
    if (tab_ != previous_tab) {
      selected_ = 0;
    }
    const std::span<const Setting> settings = tab_storage[tab_].rows;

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

     

    const float chrome_below = 14.0f + 2.0f * TextSize(kHelpFont, "Ag").y + 20.0f + 44.0f;
    const float list_top_screen = ImGui::GetCursorScreenPos().y;
    const float max_list = std::max(kRowHeight, io.DisplaySize.y - 40.0f - list_top_screen - chrome_below);
     
    std::size_t tallest = 0;
    for (std::size_t t = 0; t < tab_count; ++t) {
      tallest = std::max(tallest, tab_storage[t].rows.size());
    }
    const float list_height = std::min(kRowHeight * float(tallest), max_list);
    if (ImGui::BeginChild("##quick_settings_rows", ImVec2(0.0f, list_height), ImGuiChildFlags_None,
                          ImGuiWindowFlags_NoNav)) {
      ImDrawList* rows = ImGui::GetWindowDrawList();
      const bool follow_selection = selected_ != previous_selection || direction != 0 ||
                                    tab_ != previous_tab || ImGui::IsWindowAppearing();
      const float view_top = ImGui::GetWindowPos().y;
      const float view_bottom = view_top + ImGui::GetWindowHeight();
      const float row_width = ImGui::GetContentRegionAvail().x;
      const float value_center = row_width * 0.72f;
      const float value_half = row_width * 0.20f;
      for (std::size_t i = 0; i < settings.size(); ++i) {
        const Setting& setting = settings[i];
        const bool selected = i == selected_;
        const ImVec2 min = ImGui::GetCursorScreenPos();
        const ImVec2 max(min.x + row_width, min.y + kRowHeight);
        ImGui::PushID(int(i));
        if (ImGui::InvisibleButton("##row", ImVec2(row_width, kRowHeight))) {
          if (selected) {
             
            status_ = adjust(setting, io.MousePos.x < min.x + value_center ? -1 : 1, 0);
          } else {
            selected_ = i;
          }
        }
        ImGui::PopID();
        if (follow_selection && selected && (min.y < view_top || max.y > view_bottom)) {
          ImGui::SetScrollHereY(0.5f);
        }

        const float text_y = min.y + (kRowHeight - TextSize(kRowFont, setting.label).y) * 0.5f;
        if (selected) {
          rows->AddRectFilled(min, max, kSelectedFill, 6.0f);
          rows->AddRectFilled(ImVec2(min.x, min.y + 4.0f), ImVec2(min.x + 5.0f, max.y - 4.0f), kAccentU32,
                              2.0f);
        } else if (i + 1 < settings.size() && i + 1 != selected_) {
          rows->AddLine(ImVec2(min.x + 16.0f, max.y - 0.5f), ImVec2(max.x - 16.0f, max.y - 0.5f), kLine);
        }
        DrawText(rows, kRowFont, ImVec2(min.x + 24.0f, text_y), selected ? kText : kLabel, setting.label);

        const std::string value = DisplayValue(setting);
        const ImVec2 value_size = TextSize(kRowFont, value.c_str());
        DrawText(rows, kRowFont, ImVec2(min.x + value_center - value_size.x * 0.5f, text_y),
                 selected ? kAccentU32 : kText, value.c_str());
        if (selected) {
          const float cy = min.y + kRowHeight * 0.5f;
          const float s = 6.0f;
          const float left = min.x + value_center - value_half;
          const float right = min.x + value_center + value_half;
          rows->AddTriangleFilled(ImVec2(left - s, cy), ImVec2(left + s * 0.6f, cy - s),
                                  ImVec2(left + s * 0.6f, cy + s), kAccentU32);
          rows->AddTriangleFilled(ImVec2(right + s, cy), ImVec2(right - s * 0.6f, cy - s),
                                  ImVec2(right - s * 0.6f, cy + s), kAccentU32);
        }
      }
    }
    ImGui::EndChild();

     
    {
      const ImVec2 origin = ImGui::GetCursorScreenPos();
      draw->AddLine(ImVec2(origin.x - 4.0f, origin.y + 6.0f), ImVec2(origin.x + content_width + 4.0f, origin.y + 6.0f),
                    kDivider, 1.5f);
      const float line = TextSize(kHelpFont, "Ag").y;
      draw->AddText(ImGui::GetFont(), kHelpFont, ImVec2(origin.x + 4.0f, origin.y + 14.0f), kMuted,
                    settings[selected_].help, nullptr, content_width - 8.0f);
      ImGui::Dummy(ImVec2(content_width, 14.0f + 2.0f * line + 20.0f));
    }

     
    {
      ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(kAccent.x, kAccent.y, kAccent.z, 0.14f));
      ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(kAccent.x, kAccent.y, kAccent.z, 0.30f));
      ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(kAccent.x, kAccent.y, kAccent.z, 0.50f));
      ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(12.0f, 5.0f));
      ImGui::PushFont(nullptr, kHintFont + 1.0f);
      const std::string save_text = std::format("{}  Save", save_label);
      const std::string close_text = std::format("{}  Close", back_label);
      if (ImGui::Button(save_text.c_str()) || ImGui::IsKeyPressed(save_key, false)) {
        status_ = rex::cvar::SaveConfig(config_path_) ? "Saved to nfsps.toml" : "Could not save config";
      }
      ImGui::SameLine(0.0f, 8.0f);
      if (ImGui::Button(close_text.c_str())) {
        RequestClose();
      }
      const float button_center = ImGui::GetItemRectMin().y + ImGui::GetItemRectSize().y * 0.5f;
      ImGui::PopFont();
      ImGui::PopStyleVar();
      ImGui::PopStyleColor(3);

      const ImVec2 origin = ImGui::GetWindowPos();
      const float left = ImGui::GetItemRectMax().x + 16.0f;
      const float right = origin.x + ImGui::GetWindowWidth() - ImGui::GetStyle().WindowPadding.x;
      const float text_h = TextSize(kHintFont, "Ag").y;
      if (status_) {
        DrawText(draw, kHintFont, ImVec2(left, button_center - text_h * 0.5f), kAccentU32, status_);
      }
      const char* hints = "Up/Down: choose    Left/Right: change    L/R: tabs    +: close";
      const ImVec2 hint_size = TextSize(kHintFont, hints);
      DrawText(draw, kHintFont, ImVec2(right - hint_size.x, button_center - text_h * 0.5f), kMuted, hints);
    }
  }
  ImGui::End();
  ImGui::PopFont();
  ImGui::PopStyleColor(3);
  ImGui::PopStyleVar(6);
}

}   
