#pragma once

#include "wallpanel_led/led_backend.h"

#include <mutex>
#include <string>

namespace wallpanel_led {

enum class ControllerError { kNone, kDeviceUnavailable, kIo };

struct ControllerResult {
    ControllerError error = ControllerError::kNone;
    std::string detail;
    bool ok() const { return error == ControllerError::kNone; }
};

class LedController {
  public:
    explicit LedController(LedBackend& backend);
    ~LedController();

    LedController(const LedController&) = delete;
    LedController& operator=(const LedController&) = delete;

    ControllerResult initialize();
    bool available() const;
    ControllerResult set(uint8_t red, uint8_t green, uint8_t blue);
    ControllerResult off();
    RgbState state() const;
    std::string lastError() const;

  private:
    ControllerResult offLocked();
    LedBackend& backend_;
    mutable std::mutex mutex_;
    RgbState state_;
    bool initialized_ = false;
    bool ready_ = false;
    std::string last_error_;
};

}  // namespace wallpanel_led
