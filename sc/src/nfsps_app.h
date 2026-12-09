 



#pragma once

#include <rex/rex_app.h>
#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/filesystem.h>
#if REX_PLATFORM_SWITCH
#include "native/graphics.h"
#endif

namespace nfsmw::ajustes {
 
void AplicarRelojesConsola();
}   

namespace nfsps {
 
void RegisterMergedEntries();
}   

class NfspsApp : public rex::ReXApp {
 public:
  using rex::ReXApp::ReXApp;

  static std::unique_ptr<rex::ui::WindowedApp> Create(
      rex::ui::WindowedAppContext& ctx) {
    return std::unique_ptr<NfspsApp>(new NfspsApp(ctx, "nfsps",
        PPCImageConfig));
  }

  void OnPostSetup() override {
    nfsps::RegisterMergedEntries();
#if REX_PLATFORM_SWITCH && defined(NFSPS_MWPORT)
    nfsmw::ajustes::AplicarRelojesConsola();
#endif
  }

  void OnPreSetup(rex::RuntimeConfig& config) override {
#if REX_PLATFORM_SWITCH
    if (!config.graphics && (config.gpu_plugin.empty() || config.gpu_plugin == "xenos"))
      config.graphics = nfsps::native::CreateGraphics();
#endif
#if REX_PLATFORM_WIN32
     

    if (rex::cvar::GetFlagSource("input_backend") == rex::cvar::Source::kDefault) {
      rex::cvar::SetFlagByName("input_backend", "xinput");
    }
    if (rex::cvar::GetFlagSource("input_vibracion") == rex::cvar::Source::kDefault) {
      rex::cvar::SetFlagByName("input_vibracion", "true");
    }
    REXLOG_INFO("ProStreet controller backend: {} (rumble: {})",
                rex::cvar::GetFlagByName("input_backend"),
                rex::cvar::GetFlagByName("input_vibracion"));
#endif
     

    if (!config.graphics && config.gpu_plugin.empty()) {
      config.gpu_plugin = "xenos";
    }
  }

#if REX_PLATFORM_SWITCH
  void OnConfigurePaths(rex::PathConfig& paths) override {
    auto root = rex::filesystem::GetExecutableFolder();
    if (root.empty()) root = "/switch/nfsps";
    if (paths.game_data_root.empty()) paths.game_data_root = root / "game_root";
    if (rex::cvar::GetFlagSource("user_data_root") == rex::cvar::Source::kDefault)
      paths.user_data_root = root / "userdata";
    if (rex::cvar::GetFlagSource("cache_root") == rex::cvar::Source::kDefault)
      paths.cache_root = root / "cache";
    if (paths.metadata_root.empty()) paths.metadata_root = root / "metadata";
  }
#endif

   











};
