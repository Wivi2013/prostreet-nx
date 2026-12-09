/**
 * @file        rex/input/switch/switch_input_driver.h
 * @brief       Input driver for Nintendo Switch pads through libnx HID
 *
 * @license     BSD 3-Clause License
 *              See LICENSE file in the project root for full license text.
 */

#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>

#include <rex/input/input_driver.h>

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

   



  void OnWindowAvailable(rex::ui::Window* window) override {
    ventana_ui_.store(window, std::memory_order_release);
  }

 private:
   

  struct Slot;

   
  Slot* FindSlot(DeviceId id);
  void Poll(size_t index);
  X_RESULT SendVibration(Slot& slot, uint16_t left, uint16_t right);
   
  void DispatchMenuShortcuts(Slot& slot, uint64_t held);

  std::mutex mutex_;
  std::array<std::unique_ptr<Slot>, kSlotCount> slots_;
  uint32_t connection_counter_ = 0;
  bool initialized_ = false;
  std::atomic<rex::ui::Window*> ventana_ui_{nullptr};
};

}   
