#include "nfsps_quick_settings.h"

#include "nfsps_fps_counter.h"
#include "nfsps_language.h"
#include "nfsps_menu_styles.h"
#include "nfsps_menu_text.h"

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
#include <rex/runtime.h>
#include <rex/system/achievement_manager.h>
#include <rex/system/kernel_state.h>
#include <rex/ui/immediate_drawer.h>
#include <rex/ui/overlay/achievement_icon_cache.h>
#include <switch.h>

namespace nfsps {
namespace {

enum class Unit { None, Fps, Percent, WholePercent, Multiplier };

struct Setting {
  const char* key;
  const char* label;
  const char* help;
  std::span<const Choice> choices{};
  Unit unit = Unit::None;
  double step = 0;
};

constexpr const char* kLanguageKey = "nfsps_language";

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

constexpr Choice kMenuStyles[] = {{"raceday", "Race Day"}, {"dragstrip", "Drag Strip"}, {"pitgarage", "Pit Garage"},
                                  {"dyno", "Dyno"}, {"timingtower", "Timing Tower"}};
constexpr Choice kShortcuts[] = {{"L+Plus", "L + Plus"}, {"R+Plus", "R + Plus"}, {"L+R+Plus", "L + R + Plus"}};
constexpr Choice kOffOn[] = {{"false", "Off"}, {"true", "On"}};

constexpr Setting kGeneral[] = {
    {kLanguageKey, "Language", nullptr},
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

constexpr Setting kMenu[] = {
    {"nfsps_menu_style", "Menu style", "The look of this menu and of the FPS counter. Changes at once.",
     kMenuStyles},
    {"nfsps_menu_opacity", "Background opacity", "How much of the game the menu covers, 60 to 100 %.", {},
     Unit::WholePercent, 5},
    {"input_quick_settings_buttons", "Open with", "The buttons that open and close this menu.", kShortcuts},
    {"nfsps_show_fps", "FPS counter", "Shows the frame rate in the top left corner while you play.", kOffOn},
};
constexpr std::size_t kMenuRowsWithoutCounter = 3;

struct Tab {
  const char* name;
  std::span<const Setting> rows;
  bool achievements = false;
};
constexpr std::size_t kMaxTabs = 5;

std::size_t BuildTabs(bool native_graphics, std::array<Tab, kMaxTabs>& tabs) {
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
  const std::span<const Setting> menu = kMenu;
  tabs[count++] = {"Menu", native_graphics ? menu : menu.first(kMenuRowsWithoutCounter)};
  tabs[count++] = {"Achievements", {}, true};
  return count;
}

std::span<const Choice> Choices(const Setting& setting) {
  return setting.key == kLanguageKey ? LanguageChoices() : setting.choices;
}

auto FindChoice(std::span<const Choice> choices, std::string_view value) {
  return std::ranges::find(choices, value, &Choice::value);
}

std::string DisplayValue(const Setting& setting) {
  const std::string value = rex::cvar::GetFlagByName(setting.key);
  const std::span<const Choice> choices = Choices(setting);
  const auto choice = FindChoice(choices, value);
  if (choice != choices.end()) {
    return Translate(choice->label);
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
  if (const std::span<const Choice> choices = Choices(setting); !choices.empty()) {
    const auto current = FindChoice(choices, value) - choices.begin();
    const auto next = NextChoice(current, choices.size(), direction);
    return rex::cvar::SetFlagByName(setting.key, choices[next].value);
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

constexpr ImU32 kBackdrop = IM_COL32(0, 0, 0, 120);
constexpr ImU32 kSeparator = IM_COL32(255, 255, 255, 33);

constexpr float kRowText = 22.0f;
constexpr float kHelpText = 17.0f;
constexpr float kButtonText = 18.0f;
constexpr float kHintText = 15.0f;
constexpr float kChipText = 19.0f;
constexpr float kRowPitch = 48.0f;
constexpr std::size_t kVisibleRows = 8;
constexpr const char* kSavedMessage = "Saved to nfsps.toml";

struct FontPair {
  ImFont* handheld = nullptr;
  ImFont* docked = nullptr;
};
std::array<FontPair, kMenuStyleCount> g_style_fonts;
FontPair g_system_font;

constexpr MenuStyle kSystemText{.scale = 0.95f, .line = 1.2f, .baseline = 0.8f};

enum class Align { Left, Center, Right };

struct Pen {
  ImDrawList* draw;
  const MenuStyle* metrics;
  ImFont* font;

  float Size(float em) const { return em * metrics->scale * metrics->line; }
  float Width(float em, const char* text) const {
    return font->CalcTextSizeA(Size(em), FLT_MAX, 0.0f, text).x;
  }
  void Text(float x, float baseline, float em, ImU32 color, const char* text, Align align = Align::Left,
            const char* end = nullptr) const {
    const float size = Size(em);
    if (align != Align::Left) {
      const float width = font->CalcTextSizeA(size, FLT_MAX, 0.0f, text, end).x;
      x -= align == Align::Center ? width * 0.5f : width;
    }
    draw->AddText(font, size, ImVec2(std::round(x), std::round(baseline - size * metrics->baseline)), color, text,
                  end);
  }
};

ImU32 Faded(ImU32 color, float alpha) {
  const auto a = uint32_t(float((color >> IM_COL32_A_SHIFT) & 255) * alpha);
  return (color & ~IM_COL32_A_MASK) | (a << IM_COL32_A_SHIFT);
}

bool IsAscii(std::string_view text) {
  return std::ranges::all_of(text, [](char c) { return static_cast<unsigned char>(c) < 0x80; });
}

}

void AddQuickSettingsFonts(ImFontAtlas* atlas) {
  const auto add = [&](const void* data, int bytes, float size, const ImWchar* ranges, const char* name,
                       bool merge = false) {
    ImFontConfig config;
    config.MergeMode = merge;
    config.FontDataOwnedByAtlas = false;
    config.OversampleH = config.OversampleV = 1;
    config.PixelSnapH = true;
    std::snprintf(config.Name, sizeof(config.Name), "%s", name);
    return atlas->AddFontFromMemoryTTF(const_cast<void*>(data), bytes, size, &config, ranges);
  };
  const bool russian = std::ranges::contains(LanguageChoices(), std::string_view("russian"), &Choice::value);
  static ImVector<ImWchar> letters;
  if (letters.empty()) {
    ImFontGlyphRangesBuilder builder;
    static const ImWchar kAscii[] = {0x0020, 0x007E, 0};
    builder.AddRanges(kAscii);
    const auto add_text = [&](const char* text) {
      if (text) {
        builder.AddText(text);
        builder.AddText(UpperCase(text).c_str());
      }
    };
    for (const MenuText& text : MenuTexts()) {
      for (std::size_t i = 0; i < kMenuTranslations; ++i) {
        if ((i == kRussianColumn) == russian) add_text(text.translated[i]);
      }
    }
    for (const Choice& choice : LanguageChoices()) add_text(choice.label);
    builder.BuildRanges(&letters);
  }
  for (int i = 0; i < kMenuStyleCount; ++i) {
    const MenuStyle& style = GetMenuStyle(i);
    const auto data = MenuStyleFont(i);
    const RussianFont extra = russian ? MenuStyleRussianFont(i) : RussianFont{};
    const auto add_style = [&](float size) {
      ImFont* const font = add(data.data(), int(data.size()), size, letters.Data, style.label);
      if (!extra.data.empty()) {
        add(extra.data.data(), int(extra.data.size()), size * extra.size, letters.Data, style.label, true);
      }
      return font;
    };
    const float size = kRowText * style.scale * style.line;
    g_style_fonts[i].handheld = add_style(std::round(size));
    g_style_fonts[i].docked = add_style(std::round(size * 1.5f));
  }

  static const bool pl_ready = R_SUCCEEDED(plInitialize(PlServiceType_User));
  PlFontData font{};
  if (!pl_ready || R_FAILED(plGetSharedFontByType(&font, PlSharedFontType_Standard)) ||
      !font.address || !font.size) {
    REXLOG_WARN("Quick settings: system font unavailable, using the default font");
    return;
  }

  static const ImWchar kRanges[] = {0x0020, 0x017F, 0x2013, 0x2014, 0x2018, 0x201D,
                                    0x2022, 0x2022, 0x2026, 0x2026, 0x2122, 0x2122, 0};
  static const ImWchar kRussianRanges[] = {0x0020, 0x017F, 0x0400, 0x045F, 0x2013, 0x2014, 0x2018, 0x201D,
                                           0x2022, 0x2022, 0x2026, 0x2026, 0x2122, 0x2122, 0};
  const ImWchar* const ranges = russian ? kRussianRanges : kRanges;
  g_system_font.handheld = add(font.address, int(font.size), 24.0f, ranges, "Switch system font 24");
  g_system_font.docked = add(font.address, int(font.size), 36.0f, ranges, "Switch system font 36");
  REXLOG_INFO("Quick settings: {} style fonts and the system font loaded ({} bytes)", kMenuStyleCount, font.size);
}

QuickSettingsDialog::QuickSettingsDialog(rex::ui::ImGuiDrawer* drawer,
                                         std::filesystem::path config_path, bool native_graphics,
                                         std::function<void()> on_close, rex::input::InputSystem* input,
                                         std::function<uint32_t()> physical_height, rex::Runtime* runtime,
                                         rex::ui::ImmediateDrawer* immediate_drawer)
    : ImGuiDialog(drawer),
      config_path_(std::move(config_path)),
      native_graphics_(native_graphics),
      on_close_(std::move(on_close)),
      input_(input),
      physical_height_(std::move(physical_height)) {
  if (!runtime || !runtime->kernel_state()) {
    return;
  }
  const auto& manager = runtime->kernel_state()->achievements();
  for (auto& info : manager.ListAchievements()) {
    const bool is_unlocked = manager.IsUnlocked(info.id);
    unlocked_ += is_unlocked;
    score_ += is_unlocked ? info.gamerscore : 0;
    total_score_ += info.gamerscore;
    achievements_.push_back({std::move(info), is_unlocked});
  }
  std::ranges::stable_partition(achievements_, &Achievement::unlocked);
  if (immediate_drawer) {
    icons_ = std::make_unique<rex::ui::AchievementIconCache>(immediate_drawer, runtime);
  }
}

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
  const bool close_with_plus =
      plus_armed_ && ImGui::IsKeyPressed(ImGuiKey_GamepadStart, false) && !l_down && !r_down;
  if (!plus_down) {
    plus_armed_ = true;
  }
  if (closing_ || close_with_plus || ImGui::IsKeyReleased(back_key)) {
    RequestClose();
    return;
  }

  std::array<Tab, kMaxTabs> tabs;
  const std::size_t tab_count = BuildTabs(native_graphics_, tabs);
  tab_ = std::min(tab_, tab_count - 1);
  const std::size_t previous_tab = tab_;

  if (ImGui::IsKeyPressed(ImGuiKey_GamepadL1, false)) l_armed_ = true;
  if (ImGui::IsKeyPressed(ImGuiKey_GamepadR1, false)) r_armed_ = true;
  if (plus_down || (l_down && r_down)) {
    l_armed_ = r_armed_ = false;
  }
  if (l_armed_ && ImGui::IsKeyReleased(ImGuiKey_GamepadL1)) {
    l_armed_ = false;
    tab_ = NextChoice(tab_, tab_count, -1);
  }
  if (r_armed_ && ImGui::IsKeyReleased(ImGuiKey_GamepadR1)) {
    r_armed_ = false;
    tab_ = NextChoice(tab_, tab_count, 1);
  }

  const int style_index = MenuStyleSetting();
  const MenuStyle& style = GetMenuStyle(style_index);
  const bool docked = physical_height_ && physical_height_() >= 900;
  const auto pick = [&](const FontPair& pair) {
    ImFont* const font = docked ? pair.docked : pair.handheld;
    return font ? font : ImGui::GetFont();
  };
  Pen pen{nullptr, &style, pick(g_style_fonts[style_index])};
  Pen system_pen{nullptr, &kSystemText, pick(g_system_font)};

  const ImVec2 o(std::round((io.DisplaySize.x - kPanelWidth) * 0.5f),
                 std::round((io.DisplaySize.y - kPanelHeight) * 0.5f));
  ImGui::SetNextWindowPos(o, ImGuiCond_Always);
  ImGui::SetNextWindowSize(ImVec2(kPanelWidth, kPanelHeight), ImGuiCond_Always);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 0.0f));
  constexpr ImGuiWindowFlags kWindowFlags =
      ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoMove |
      ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoScrollWithMouse;
  if (ImGui::Begin("##nfsps_quick_settings", nullptr, kWindowFlags)) {
    ImDrawList* const draw = ImGui::GetWindowDrawList();
    pen.draw = draw;
    const auto touched = [](const char* id, ImVec2 min, ImVec2 size) {
      ImGui::SetCursorScreenPos(min);
      return ImGui::InvisibleButton(id, size);
    };

    const float right = o.x + kPanelWidth;
    std::array<std::string, kMaxTabs> names;
    std::array<float, kMaxTabs> tab_x{}, tab_width{};
    float x = o.x + 82.0f;
    for (std::size_t t = 0; t < tab_count; ++t) {
      names[t] = Translate(tabs[t].name);
      if (style.upper_case) names[t] = UpperCase(names[t]);
      tab_x[t] = x;
      tab_width[t] = std::round(pen.Width(kRowText, names[t].c_str())) + 30.0f;
      ImGui::PushID(int(t));
      if (touched("##tab", ImVec2(x, o.y + 24.0f), ImVec2(tab_width[t], kTabHeight))) {
        tab_ = t;
      }
      ImGui::PopID();
      x += tab_width[t] + 16.0f;
    }
    const bool page_changed = tab_ != previous_tab;
    if (page_changed) {
      selected_ = 0;
      status_ = nullptr;
    }
    const Tab& tab = tabs[tab_];
    const std::size_t row_count = tab.achievements ? achievements_.size() : tab.rows.size();

    const auto adjust = [&](const Setting& setting, int step, int controller_direction) -> const char* {
      const std::string_view key = setting.key;
      const bool preview = input_ && key == "input_rumble_intensity";
      const std::string before = preview ? rex::cvar::GetFlagByName(setting.key) : std::string{};
      if (!CycleValue(setting, step)) {
        return "Could not change setting";
      }
      if (preview && rex::cvar::GetFlagByName(setting.key) != before) {
        input_->PreviewRumble(controller_direction);
      } else if (input_ && key == "input_vibracion" && rex::cvar::GetFlagByName(setting.key) == "false") {
        input_->CancelRumblePreview();
      }
      return key == kLanguageKey ? "Save and restart the game" : nullptr;
    };

    const std::size_t previous_selection = selected_;
    selected_ = row_count ? std::min(selected_, row_count - 1) : 0;
    if (row_count) {
      if (ImGui::IsKeyPressed(ImGuiKey_GamepadDpadUp)) {
        selected_ = NextChoice(selected_, row_count, -1);
      } else if (ImGui::IsKeyPressed(ImGuiKey_GamepadDpadDown)) {
        selected_ = NextChoice(selected_, row_count, 1);
      }
    }
    const int direction = int(ImGui::IsKeyPressed(ImGuiKey_GamepadDpadRight)) -
                          int(ImGui::IsKeyPressed(ImGuiKey_GamepadDpadLeft));
    if (direction != 0 && !tab.achievements) {
      status_ = adjust(tab.rows[selected_], direction, direction);
    }
    if (ImGui::IsKeyPressed(save_key, false)) {
      status_ = SaveSettings(config_path_) ? kSavedMessage : "Could not save config";
    }

    ImDrawList* const back = ImGui::GetBackgroundDrawList();
    back->AddRectFilled(ImVec2(0.0f, 0.0f), io.DisplaySize, kBackdrop);
    DrawStylePanel(back, style, o,
                   {.opacity = MenuOpacitySetting(),
                    .selected = selected_,
                    .rows = row_count,
                    .saved = status_ == kSavedMessage});
    const auto chip = [&](float left, const char* letter) {
      const ImVec2 min(left, o.y + 27.0f);
      draw->AddRect(min, ImVec2(min.x + 30.0f, min.y + 30.0f), style.dim, 6.0f, 0, 2.0f);
      pen.Text(left + 15.0f, o.y + 49.0f, kChipText, style.dim, letter, Align::Center);
    };
    chip(o.x + 34.0f, "L");
    chip(right - 64.0f, "R");
    for (std::size_t t = 0; t < tab_count; ++t) {
      DrawStyleTab(draw, style, ImVec2(tab_x[t], o.y + 24.0f), tab_width[t], t == tab_);
      pen.Text(tab_x[t] + tab_width[t] * 0.5f, o.y + 50.0f, kRowText, t == tab_ ? style.on_accent : style.text,
               names[t].c_str(), Align::Center);
    }
    DrawStyleTabLine(draw, style, o);

    const float row_width = kPanelWidth - 60.0f - style.right_reserve;
    const float list_height = kRowPitch * float(kVisibleRows);
    ImGui::SetCursorScreenPos(ImVec2(o.x + 30.0f, o.y + 88.0f));
    if (ImGui::BeginChild("##quick_settings_rows", ImVec2(row_width, list_height), ImGuiChildFlags_None,
                          ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar |
                              ImGuiWindowFlags_NoScrollWithMouse)) {
      ImDrawList* const rows = ImGui::GetWindowDrawList();
      pen.draw = system_pen.draw = rows;
      const float max_scroll = std::max(0.0f, kRowPitch * float(row_count) - list_height);
      float scroll = std::min(scroll_, max_scroll);
      if (page_changed) {
        scroll = 0.0f;
      } else if (selected_ != previous_selection || direction != 0) {
        const float top = kRowPitch * float(selected_);
        scroll = std::clamp(scroll, std::max(0.0f, top + kRowPitch - list_height), top);
      }
      const bool dragged = io.MouseDragMaxDistanceSqr[0] > 12.0f * 12.0f;
      if (dragged && io.MouseDown[0] && ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem)) {
        scroll = std::clamp(scroll - io.MouseDelta.y, 0.0f, max_scroll);
      }
      scroll_ = scroll;
      const ImVec2 view = ImGui::GetWindowPos();
      const float value_x = view.x + row_width * 0.77f;

      for (std::size_t i = 0; i < row_count; ++i) {
        const ImVec2 min(view.x, std::round(view.y + kRowPitch * float(i) - scroll));
        if (min.y + kRowPitch < view.y || min.y > view.y + list_height) {
          continue;
        }
        const bool selected = i == selected_;
        ImGui::PushID(int(i));
        if (touched("##row", min, ImVec2(row_width, kRowHeight)) && !dragged) {
          if (!selected) {
            selected_ = i;
          } else if (!tab.achievements) {
            status_ = adjust(tab.rows[i], io.MousePos.x < value_x ? -1 : 1, 0);
          }
        }
        ImGui::PopID();

        if (selected) {
          DrawStyleSelectedRow(rows, style, min, row_width);
        } else {
          rows->AddLine(ImVec2(min.x + 16.0f, min.y + kRowHeight + 2.0f),
                        ImVec2(min.x + row_width - 16.0f, min.y + kRowHeight + 2.0f), kSeparator);
        }
        const float baseline = min.y + 29.0f;
        const float alpha = tab.achievements && !achievements_[i].unlocked && !selected ? 0.62f : 1.0f;
        const ImU32 text = Faded(selected ? style.selected_text : style.text, alpha);
        const ImU32 value_color = Faded(selected ? style.selected_value : style.accent, alpha);
        float label_x = min.x + style.indent;
        if (style.numbered) {
          pen.Text(min.x + 20.0f, baseline, kRowText - 2.0f, selected ? style.selected_value : Faded(style.second, alpha),
                   std::to_string(i + 1).c_str(), Align::Center);
        }

        if (tab.achievements) {
          const Achievement& achievement = achievements_[i];
          const ImVec2 icon_min(label_x, min.y + 5.0f), icon_max(label_x + 32.0f, min.y + 37.0f);
          rex::ui::ImmediateTexture* const icon = icons_ ? icons_->GetIcon(achievement.info) : nullptr;
          if (icon) {
            rows->AddImage(reinterpret_cast<ImTextureID>(icon), icon_min, icon_max, ImVec2(0.0f, 0.0f),
                           ImVec2(1.0f, 1.0f),
                           achievement.unlocked ? IM_COL32_WHITE : IM_COL32(110, 110, 110, 255));
          } else {
            rows->AddRectFilled(icon_min, icon_max, achievement.unlocked ? style.second : IM_COL32(89, 96, 107, 255),
                                4.0f);
          }
          const std::string& label = achievement.info.label;
          (IsAscii(label) ? pen : system_pen).Text(label_x + 46.0f, baseline, kRowText, text, label.c_str());
          pen.Text(min.x + row_width - 60.0f, baseline, kRowText, value_color,
                   std::format("{} G", achievement.info.gamerscore).c_str(), Align::Right);
          continue;
        }

        const Setting& setting = tab.rows[i];
        pen.Text(label_x, baseline, kRowText, text,
                 (style.upper_case ? UpperCase(Translate(setting.label)) : std::string(Translate(setting.label))).c_str());
        pen.Text(value_x, baseline, kRowText, value_color, DisplayValue(setting).c_str(), Align::Center);
        if (selected) {
          const float cy = min.y + kRowHeight * 0.5f;
          for (const float side : {-1.0f, 1.0f}) {
            const float tip = value_x + side * row_width * 0.17f;
            const ImVec2 a(tip + side * 8.0f, cy), b(tip - side * 5.0f, cy - side * 8.0f),
                c(tip - side * 5.0f, cy + side * 8.0f);
            rows->AddTriangleFilled(a, c, b, value_color);
          }
        }
      }
      if (row_count == 0) {
        pen.Text(view.x + style.indent, view.y + 29.0f, kRowText, style.dim, Translate("No achievements found"));
      }
      if (max_scroll > 0.0f) {
        const float bar = list_height * list_height / (list_height + max_scroll);
        const float top = o.y + 88.0f + (list_height - bar) * scroll / max_scroll;
        const float bar_x = o.x + 34.0f + row_width;
        draw->AddRectFilled(ImVec2(bar_x, top), ImVec2(bar_x + 5.0f, top + bar), style.accent, 2.0f);
      }
    }
    ImGui::EndChild();
    pen.draw = system_pen.draw = draw;

    const float help = o.y + kPanelHeight - kHelpHeight;
    draw->AddLine(ImVec2(o.x + 30.0f, help), ImVec2(o.x + 30.0f + row_width, help), style.accent, 2.0f);
    std::string help_text;
    if (!tab.achievements) {
      const Setting& setting = tab.rows[selected_];
      help_text = Translate(setting.key == kLanguageKey ? LanguageHelp() : setting.help);
    } else if (selected_ < achievements_.size()) {
      const Achievement& achievement = achievements_[selected_];
      help_text = achievement.unlocked ? achievement.info.description : achievement.info.unachieved_description;
      help_text = std::string(Translate(achievement.unlocked ? "Unlocked." : "Locked.")) + " " + help_text;
    }
    {
      const Pen& p = !tab.achievements || IsAscii(help_text) ? pen : system_pen;
      const char* line = help_text.c_str();
      const char* const end = line + help_text.size();
      for (int i = 0; i < 2 && line < end; ++i) {
        const char* stop = p.font->CalcWordWrapPosition(p.Size(kHelpText), line, end, row_width - 8.0f);
        if (stop == line) {
          ++stop;
        }
        p.Text(o.x + 34.0f, help + 25.0f + float(i) * 23.0f, kHelpText, style.dim, line, Align::Left, stop);
        line = stop;
        while (line < end && (*line == ' ' || *line == '\n')) {
          ++line;
        }
      }
    }

    float button_x = o.x + 34.0f;
    const float button_y = help + 62.0f;
    const auto button = [&](const char* id, const char* letter, const char* label) {
      const std::string text = std::format("{}  {}", letter, label);
      const float width = std::round(pen.Width(kButtonText, text.c_str())) + 28.0f;
      const ImVec2 min(button_x, button_y);
      const bool pressed = touched(id, min, ImVec2(width, 32.0f));
      if (ImGui::IsItemActive()) {
        draw->AddRectFilled(min, ImVec2(min.x + width, min.y + 32.0f), Faded(style.accent, 0.4f), 3.0f);
      }
      draw->AddRect(min, ImVec2(min.x + width, min.y + 32.0f), style.accent, 3.0f, 0, 2.0f);
      pen.Text(min.x + width * 0.5f, min.y + 22.0f, kButtonText, style.text, text.c_str(), Align::Center);
      button_x += width + 12.0f;
      return pressed;
    };
    if (button("##save", save_label, Translate("Save"))) {
      status_ = SaveSettings(config_path_) ? kSavedMessage : "Could not save config";
    }
    if (button("##close", back_label, Translate("Close"))) {
      closing_ = true;
    }
    const std::string status =
        status_ ? Translate(status_)
        : tab.achievements ? std::format("{} / {} {}   {} / {} G", unlocked_, achievements_.size(),
                                         Translate("unlocked"), score_, total_score_)
                           : std::string();
    float hint_left = button_x + 6.0f;
    if (!status.empty()) {
      pen.Text(hint_left, button_y + 22.0f, kHintText + 1.0f, style.accent, status.c_str());
      hint_left += pen.Width(kHintText + 1.0f, status.c_str()) + 16.0f;
    }

    const char* const hint = Translate(tab.achievements
                                           ? "Up/Down: choose   L/R: tabs   +: close"
                                           : "Up/Down: choose   Left/Right: change   L/R: tabs   +: close");
    const float hint_right = o.x + 30.0f + row_width;
    if (hint_right - pen.Width(kHintText, hint) >= hint_left) {
      pen.Text(hint_right, button_y + 22.0f, kHintText, style.dim, hint, Align::Right);
    }
  }
  ImGui::End();
  ImGui::PopStyleVar(3);
}

}
