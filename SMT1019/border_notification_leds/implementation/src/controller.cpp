#include "wallpanel_led/controller.h"

namespace wallpanel_led {

LedController::LedController(LedBackend& backend) : backend_(backend) {}

LedController::~LedController() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (initialized_ && backend_.available()) {
        std::string ignored;
        backend_.off(&ignored);
    }
}

ControllerResult LedController::initialize() {
    std::lock_guard<std::mutex> lock(mutex_);
    initialized_ = true;
    ready_ = false;
    state_ = {};
    if (!backend_.available()) {
        last_error_ = "LED device unavailable";
        return {ControllerError::kDeviceUnavailable, last_error_};
    }
    std::string error;
    if (!backend_.off(&error)) {
        last_error_ = error;
        return {ControllerError::kIo, error};
    }
    last_error_.clear();
    ready_ = true;
    return {};
}

bool LedController::available() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return ready_ && backend_.available();
}

ControllerResult LedController::set(uint8_t red, uint8_t green, uint8_t blue) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!ready_ || !backend_.available()) {
        last_error_ = "LED device unavailable";
        return {ControllerError::kDeviceUnavailable, last_error_};
    }
    if (red == 0 && green == 0 && blue == 0) return offLocked();
    std::string error;
    if (!backend_.setRgb(red, green, blue, &error)) {
        state_ = {};
        last_error_ = error;
        return {ControllerError::kIo, error};
    }
    state_ = {true, red, green, blue};
    last_error_.clear();
    return {};
}

ControllerResult LedController::offLocked() {
    if (!ready_ || !backend_.available()) {
        last_error_ = "LED device unavailable";
        return {ControllerError::kDeviceUnavailable, last_error_};
    }
    std::string error;
    if (!backend_.off(&error)) {
        last_error_ = error;
        return {ControllerError::kIo, error};
    }
    state_ = {};
    last_error_.clear();
    return {};
}

ControllerResult LedController::off() {
    std::lock_guard<std::mutex> lock(mutex_);
    return offLocked();
}

RgbState LedController::state() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return state_;
}

std::string LedController::lastError() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return last_error_;
}

}  // namespace wallpanel_led
