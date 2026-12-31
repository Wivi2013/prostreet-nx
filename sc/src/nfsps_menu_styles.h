#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

#include <imgui.h>

namespace nfsps {

enum class MenuStyleId : int { RaceDay, DragStrip, PitGarage, Dyno, TimingTower, Count };
inline constexpr int kMenuStyleCount = int(MenuStyleId::Count);

struct MenuStyle {
  MenuStyleId id;
  const char* key;
  const char* label;
  ImU32 accent, second, background, text, dim;
  ImU32 on_accent;
  ImU32 selected_text, selected_value;
  float scale, line, baseline;
  float indent;
  float right_reserve;
  bool upper_case;
  bool numbered;
};

const MenuStyle& GetMenuStyle(int index);
int MenuStyleIndex(std::string_view key);
std::span<const unsigned char> MenuStyleFont(int index);

// Supplies the Russian letters of a style whose font has none; `data` is empty if the font has them.
struct RussianFont {
  std::span<const unsigned char> data;
  float size;  // relative to the style's font, for capitals of the same height
};
RussianFont MenuStyleRussianFont(int index);

inline constexpr float kPanelWidth = 1100.0f;
inline constexpr float kPanelHeight = 616.0f;
inline constexpr float kRowHeight = 42.0f;
inline constexpr float kTabHeight = 36.0f;
inline constexpr float kHelpHeight = 128.0f;

struct PanelState {
  float opacity = 0.95f;
  std::size_t selected = 0;
  std::size_t rows = 0;
  bool saved = false;
};

void DrawStylePanel(ImDrawList* draw, const MenuStyle& style, ImVec2 origin, const PanelState& state);
void DrawStyleTab(ImDrawList* draw, const MenuStyle& style, ImVec2 min, float width, bool active);
void DrawStyleTabLine(ImDrawList* draw, const MenuStyle& style, ImVec2 origin);
void DrawStyleSelectedRow(ImDrawList* draw, const MenuStyle& style, ImVec2 min, float width);

}
