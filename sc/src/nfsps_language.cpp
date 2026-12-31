#include "nfsps_language.h"

#include <algorithm>
#include <atomic>
#include <string>

#include <rex/cvar.h>
#include <rex/logging.h>

#if defined(NFSPS_TU2)
#include <rex/ppc/context.h>
#include <rex/ppc/func.h>
extern "C" {
#include <switch/services/set.h>
}
#endif

namespace nfsps {
namespace {

constexpr int kNone = -1;

struct Language {
  std::string_view key;
  int game;
  int xbox;
};
constexpr Language kLanguages[] = {
    {"english", 0, 1}, {"french", 1, 4},     {"german", 2, 3}, {"italian", 3, 6},  {"spanish", 4, 5},
    {"dutch", 5, 1},   {"swedish", 6, 1},    {"danish", 7, 1}, {"hungarian", 8, 1}, {"czech", 9, 1},
    {"polish", 17, 11}, {"finnish", 18, 1},  {"norwegian", 19, 1}, {"russian", 15, 12},
};
constexpr int kLatinAmericanSpanish = 10;

constexpr Choice kUsa[] = {{"auto", "Automatic"}, {"english", "English"}, {"spanish", "Español"}};
constexpr Choice kSpanishItalian[] = {{"auto", "Automatic"}, {"spanish", "Español"}, {"italian", "Italiano"}};
constexpr Choice kFrenchGerman[] = {{"auto", "Automatic"}, {"french", "Français"}, {"german", "Deutsch"}};
constexpr Choice kEurope[] = {
    {"auto", "Automatic"}, {"english", "English"},  {"czech", "Čeština"},   {"danish", "Dansk"},
    {"dutch", "Nederlands"}, {"finnish", "Suomi"},  {"hungarian", "Magyar"}, {"norwegian", "Norsk"},
    {"polish", "Polski"},  {"swedish", "Svenska"},
};
constexpr Choice kRussian[] = {{"auto", "Automatic"}, {"russian", "Русский"}};

struct Disc {
  uint32_t version;
  std::span<const Choice> choices;
  bool follows_console;
  std::string_view fallback;
  const char* help;
};
constexpr Disc kDiscs[] = {
    {0x20B, kUsa, false, "english",
     "The languages on your disc. Automatic is English. Save, then restart the game to apply it."},
    {0x20D, kFrenchGerman, true, "german",
     "The languages on your disc. Automatic follows the console, or uses German. Save, then restart the game to "
     "apply it."},
    {0x20E, kSpanishItalian, true, "italian",
     "The languages on your disc. Automatic follows the console, or uses Italian. Save, then restart the game to "
     "apply it."},
    {0x20F, kEurope, true, "english",
     "The languages on your disc. Automatic follows the console, or uses English. Save, then restart the game to "
     "apply it."},
    {0x210, kRussian, true, "russian", "Your disc has Russian only."},
};
const Disc* g_disc = &kDiscs[0];
int g_detected_xbox = kNone;
std::atomic<int> g_startup_language{kNone};
std::atomic<int> g_game_language{0};
std::string g_setting_at_start = "auto";
int g_automatic_language = 0;

const Language* FindLanguage(std::string_view key) {
  const auto found = std::ranges::find(kLanguages, key, &Language::key);
  return found != std::end(kLanguages) ? found : nullptr;
}

std::string& LanguageSetting() {
  static std::string value = "auto";
  return value;
}

const rex::cvar::FlagRegistrar g_language_flag({
    .name = "nfsps_language",
    .type = rex::cvar::FlagType::String,
    .category = "Game",
    .description = "Game language: auto, or one that your disc has (english, french, german, italian, spanish, dutch, "
                   "swedish, danish, norwegian, finnish, polish, czech, hungarian, russian). Applied at start.",
    .setter = [](std::string_view value) {
      if (value != "auto" && !FindLanguage(value)) {
        return false;
      }
      LanguageSetting() = value;
      return true;
    },
    .getter = [] { return LanguageSetting(); },
    .command_callback = {},
    .constraints = {},
    .default_value = "auto",
});

bool OnDisc(std::string_view key) {
  return std::ranges::find(g_disc->choices, key, &Choice::value) != g_disc->choices.end();
}

int GameNumber(std::string_view key) {
  return g_disc == &kDiscs[0] && key == "spanish" ? kLatinAmericanSpanish : FindLanguage(key)->game;
}

std::string_view ConsoleLanguage() {
#if defined(NFSPS_TU2)
  u64 code = 0;
  SetLanguage language = SetLanguage_ENUS;
  if (R_FAILED(setInitialize())) return {};
  const Result result = setGetSystemLanguage(&code);
  const bool known = R_SUCCEEDED(result) && R_SUCCEEDED(setMakeLanguage(code, &language));
  setExit();
  if (!known) return {};
  switch (language) {
    case SetLanguage_DE: return "german";
    case SetLanguage_FR:
    case SetLanguage_FRCA: return "french";
    case SetLanguage_ES:
    case SetLanguage_ES419: return "spanish";
    case SetLanguage_IT: return "italian";
    case SetLanguage_NL: return "dutch";
    default: return {};
  }
#else
  return {};
#endif
}

}

std::span<const Choice> LanguageChoices() {
  return g_disc->choices;
}

const char* LanguageHelp() {
  return g_disc->help;
}

int MenuLanguage() {
  const std::string& setting = LanguageSetting();
  if (setting == g_setting_at_start) return g_game_language;
  return setting == "auto" ? g_automatic_language : GameNumber(setting);
}

void SelectGameLanguage(uint32_t executable_version) {
  const auto disc = std::ranges::find(kDiscs, executable_version, &Disc::version);
  if (disc == std::end(kDiscs)) {
    REXLOG_WARN("No language list for executable version {:#x}", executable_version);
    return;
  }
  g_disc = disc;

  const std::string_view console = disc->follows_console ? ConsoleLanguage() : std::string_view();
  const std::string_view automatic = OnDisc(console) ? console : disc->fallback;
  g_automatic_language = GameNumber(automatic);

  std::string key = rex::cvar::GetFlagByName("nfsps_language");
  g_setting_at_start = key;
  if (key != "auto" && !OnDisc(key)) {
    REXLOG_WARN("nfsps_language = {} is not on this disc: using auto", key);
    key = "auto";
  }
  if (key == "auto") {

    if (!disc->follows_console || rex::cvar::GetFlagSource("user_language") != rex::cvar::Source::kDefault) return;
    key = automatic;
  }
  g_startup_language = GameNumber(key);
  g_detected_xbox = FindLanguage(key)->xbox;
  rex::cvar::SetFlagByName("user_language", std::to_string(g_detected_xbox));
  REXLOG_INFO("Game language: {}", key);
}

bool SaveSettings(const std::filesystem::path& path) {
  const std::string detected = std::to_string(g_detected_xbox);
  const bool hide = g_detected_xbox != kNone && rex::cvar::GetFlagByName("user_language") == detected;
  if (hide) rex::cvar::ResetToDefault("user_language");
  const bool saved = rex::cvar::SaveConfig(path);
  if (hide) rex::cvar::SetFlagByName("user_language", detected);
  return saved;
}

}

#if defined(NFSPS_TU2)
REX_EXTERN(__imp__sub_82445058);
REX_EXTERN(sub_82445058) {
  if (const int language = nfsps::g_startup_language.exchange(nfsps::kNone); language != nfsps::kNone) {
    ctx.r3.s64 = language;
  }
  nfsps::g_game_language = ctx.r3.s32;
  __imp__sub_82445058(ctx, base);
}
#endif
