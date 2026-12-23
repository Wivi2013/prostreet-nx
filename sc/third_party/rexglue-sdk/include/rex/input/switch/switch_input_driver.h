/**
 * @file        rex/input/switch/switch_input_driver.h
 * @brief       Input driver for Nintendo Switch pads through libnx HID
 *
 * @license     BSD 3-Clause License
 *              See LICENSE file in the project root for full license text.
 *
 * Analog trigger additions: Copyright (C) 2026 Wivi2013, GNU General Public License
 * version 3 with required author credit. See ANALOG_TRIGGERS_LICENSE.md in the SDK root.
 */

#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>

#include <rex/input/input_driver.h>

namespace rex::thread {
struct TimerQueueWaitItem;
}

namespace rex::input::nx {

class SwitchInputDriver final : public InputDriver {
 public:
  static constexpr size_t kSlotCount = 4;

  explicit SwitchInputDriver(rex::ui::Window* window, size_t window_z_order);
  ~SwitchInputDriver() override;

  X_STATUS Setup() override;

  void EnumerateDevices(std::vector<DeviceInfo>& out) override;
  X_RESULT GetDeviceState(DeviceId id, X_INPUT_STATE* out_state) override;
  X_RESULT GetDeviceCapabilities(DeviceId id, uint32_t flags,
                                 X_INPUT_CAPABILITIES* out_caps) override;
  X_RESULT SetDeviceVibration(DeviceId id, X_INPUT_VIBRATION* vibration) override;
  X_RESULT GetDeviceKeystroke(DeviceId id, uint32_t flags,
                              X_INPUT_KEYSTROKE* out_keystroke) override;

  void PreviewRumble(int direction);
  void CancelRumblePreview();

  void OnWindowAvailable(rex::ui::Window* window) override {
    ventana_ui_.store(window, std::memory_order_release);
  }

 private:

  struct Slot;

  enum class PollMode { Refresh, GuestInput, Vibration };
  Slot* FindSlot(DeviceId id, PollMode mode = PollMode::Refresh);
  void Poll(size_t index, PollMode mode = PollMode::Refresh);
  X_RESULT ApplyVibration(Slot& slot, uint16_t left, uint16_t right);
  X_RESULT SendVibration(Slot& slot, uint16_t left, uint16_t right);
  void FinishRumblePreview();
  void RestoreVibrationAfterPreview(Slot& slot);
  void DispatchMenuShortcuts(Slot& slot, uint64_t held);

  std::mutex mutex_;
  std::array<std::unique_ptr<Slot>, kSlotCount> slots_;
  Slot* preview_slot_ = nullptr;
  std::weak_ptr<rex::thread::TimerQueueWaitItem> preview_timer_;
  uint32_t connection_counter_ = 0;
  bool initialized_ = false;
  bool analog_triggers_ = false;
  std::atomic<rex::ui::Window*> ventana_ui_{nullptr};
};

}
