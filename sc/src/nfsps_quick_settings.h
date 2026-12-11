#pragma once

#include <cstddef>
#include <filesystem>
#include <functional>

#include <rex/ui/imgui_dialog.h>

namespace rex::input {
class InputSystem;
}

namespace nfsps {

class QuickSettingsDialog final : public rex::ui::ImGuiDialog {
 public:
  QuickSettingsDialog(rex::ui::ImGuiDrawer* drawer, std::filesystem::path config_path,
                      bool native_graphics, std::function<void()> on_close,
                      rex::input::InputSystem* input = nullptr);
  ~QuickSettingsDialog() override;

  void RequestClose();

 private:
  void OnDraw(ImGuiIO& io) override;
  void OnClose() override;

  std::filesystem::path config_path_;
  bool native_graphics_;
  std::function<void()> on_close_;
  rex::input::InputSystem* input_;
  std::size_t selected_ = 0;
  const char* status_ = nullptr;
  bool closing_ = false;
};

}
