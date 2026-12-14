 



#pragma once

#include <rex/rex_app.h>
#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/filesystem.h>
#if REX_PLATFORM_SWITCH
#include <atomic>
#include <rex/input/input_system.h>
#include <rex/ui/keybinds.h>
#include <rex/runtime.h>
#include <rex/system/kernel_state.h>
#include <rex/system/xam/content_manager.h>
#if defined(NFSPS_EMBED_TU2)
extern "C" {
#include <switch/runtime/devices/romfs_dev.h>
}
static_assert(REX_CODE_BASE == 0x82140000ull && REX_CODE_SIZE == 0x9C63D4ull &&
                  REX_IMAGE_SIZE == 0x1190000ull,
              "Embedded TU2 requires the matching 0.0.2.11 codegen output");
#endif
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
#if REX_PLATFORM_SWITCH
     
    if (runtime() && runtime()->kernel_state()) {
      runtime()->kernel_state()->content_manager()->set_dlc_root(dlc_root_);
    }
#endif
#if REX_PLATFORM_SWITCH && defined(NFSPS_MWPORT)
    nfsmw::ajustes::VigilarAjustesEnVivo();
    nfsmw::ajustes::AplicarRelojesConsola();
#endif
  }

  void OnPreSetup(rex::RuntimeConfig& config) override {
#if REX_PLATFORM_SWITCH
#if defined(NFSPS_EMBED_TU2)
    config.required_executable_patch = "update:\\default.xexp";
    config.expected_executable_version = 0x0000020B;
#endif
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
  void OnConfigureFonts(ImFontAtlas* atlas) override {
    nfsps::AddQuickSettingsFonts(atlas);
  }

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
      }, static_cast<rex::input::InputSystem*>(runtime()->input_system()), [this]() -> uint32_t {
        return window() ? window()->GetActualPhysicalHeight() : 720u;
      });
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
    dlc_root_ = root / "DLC";
#if defined(NFSPS_EMBED_TU2)
    const Result mount_result = romfsMountSelf("tu2romfs");
    if (R_SUCCEEDED(mount_result)) {
      paths.update_data_root = "tu2romfs:/update";
    } else {
      paths.update_data_root.clear();
      REXLOG_ERROR("Could not mount embedded TU2 RomFS: {:#010x}", mount_result);
    }
#endif
  }

 protected:
  bool CapturesGamepad() const override {
    return quick_settings_open_.load(std::memory_order_relaxed);
  }

 private:
  std::filesystem::path dlc_root_;
  nfsps::QuickSettingsDialog* quick_settings_ = nullptr;
  std::atomic<bool> quick_settings_open_{false};
#endif

   











};
