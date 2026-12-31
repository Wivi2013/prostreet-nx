// Fonts under the SIL Open Font License 1.1: see menu_fonts/OFL-*.txt.
#include "nfsps_menu_styles.h"

namespace nfsps {
namespace {

#if defined(__GNUC__)
#pragma GCC diagnostic ignored "-Wpedantic"
#endif
constexpr unsigned char kBarlow[] = {
#embed "menu_fonts/Barlow-Bold.ttf"
};
constexpr unsigned char kTeko[] = {
#embed "menu_fonts/Teko-SemiBold.ttf"
};
constexpr unsigned char kSaira[] = {
#embed "menu_fonts/SairaCondensed-Medium.ttf"
};
constexpr unsigned char kPlexMono[] = {
#embed "menu_fonts/IBMPlexMono-Medium.ttf"
};
constexpr unsigned char kRajdhani[] = {
#embed "menu_fonts/Rajdhani-SemiBold.ttf"
};
constexpr unsigned char kExo2[] = {
#embed "menu_fonts/Exo2-SemiBold.ttf"
};
constexpr unsigned char kOswaldSemiBold[] = {
#embed "menu_fonts/Oswald-SemiBold.ttf"
};
constexpr unsigned char kOswaldMedium[] = {
#embed "menu_fonts/Oswald-Medium.ttf"
};
constexpr unsigned char kPlay[] = {
#embed "menu_fonts/Play-Bold.ttf"
};

}

std::span<const unsigned char> MenuStyleFont(int index) {
  switch (MenuStyleId(index)) {
    case MenuStyleId::DragStrip:
      return kTeko;
    case MenuStyleId::PitGarage:
      return kSaira;
    case MenuStyleId::Dyno:
      return kPlexMono;
    case MenuStyleId::TimingTower:
      return kRajdhani;
    default:
      return kBarlow;
  }
}

RussianFont MenuStyleRussianFont(int index) {
  switch (MenuStyleId(index)) {
    case MenuStyleId::DragStrip:
      return {kOswaldSemiBold, 0.812f};
    case MenuStyleId::PitGarage:
      return {kOswaldMedium, 0.8f};
    case MenuStyleId::Dyno:
      return {};
    case MenuStyleId::TimingTower:
      return {kPlay, 0.898f};
    default:
      return {kExo2, 1.014f};
  }
}

}
