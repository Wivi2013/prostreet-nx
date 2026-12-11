 



#pragma once

#include <rex/rex_app.h>
#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/filesystem.h>
#if REX_PLATFORM_SWITCH
#include <atomic>
#include <rex/input/input_system.h>
#include <rex/ui/keybinds.h>
#include "native/graphics.h"
#include "nfsps_quick_settings.h"
#if defined(NFSPS_MWPORT)
#include "mwport/nfsmw_ajustes_graficos.h"
#include "mwport/nfsmw_nativo_sistema.h"
#endif
#endif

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
    nfsmw::ajustes::VigilarAjustesEnVivo();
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
  void OnCreateDialogs(rex::ui::ImGuiDrawer* drawer) override {
    rex::ui::RegisterBind("bind_quick_settings", "F6", "Toggle quick settings", [this, drawer] {
      if (quick_settings_) {
        quick_settings_->RequestClose();
        return;
      }
      bool native_graphics = false;
#if defined(NFSPS_MWPORT)
      native_graphics = nfsmw::nativo::Activo();
#endif
      quick_settings_ = new nfsps::QuickSettingsDialog(drawer, config_path(), native_graphics, [this] {
        quick_settings_ = nullptr;
        quick_settings_open_.store(false, std::memory_order_relaxed);
      }, static_cast<rex::input::InputSystem*>(runtime()->input_system()));
      quick_settings_open_.store(true, std::memory_order_relaxed);
    });
  }

  void OnShutdown() override {
    rex::ui::UnregisterBind("bind_quick_settings");
    delete quick_settings_;
    quick_settings_ = nullptr;
    quick_settings_open_.store(false, std::memory_order_relaxed);
  }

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

 protected:
  bool CapturesGamepad() const override {
    return quick_settings_open_.load(std::memory_order_relaxed);
  }

 private:
  nfsps::QuickSettingsDialog* quick_settings_ = nullptr;
  std::atomic<bool> quick_settings_open_{false};
#endif

   











};
