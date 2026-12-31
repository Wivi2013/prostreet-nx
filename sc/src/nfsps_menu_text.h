#pragma once

#include <array>
#include <cstddef>
#include <span>
#include <string>
#include <string_view>

namespace nfsps {

inline constexpr std::size_t kMenuTranslations = 13;
inline constexpr std::size_t kRussianColumn = 12;

struct MenuText {
  const char* english;
  // French, German, Italian, Spanish, Dutch, Swedish, Danish, Hungarian, Czech, Polish, Finnish, Norwegian,
  // Russian
  std::array<const char*, kMenuTranslations> translated;
};
std::span<const MenuText> MenuTexts();
const char* Translate(const char* english);
std::string UpperCase(std::string_view text);

}
