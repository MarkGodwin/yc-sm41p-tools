#pragma once

#include "wallpanel_led/controller.h"

#include <string>

namespace wallpanel_led {

constexpr size_t kMaximumRequestBytes = 128;

enum class ProtocolError {
    kBadRequest,
    kRange,
    kUnauthorized,
    kDeviceUnavailable,
    kIo,
    kUnsupportedVersion,
};

std::string errorResponse(ProtocolError error);
std::string processRequest(const std::string& request, bool authorized, LedController& controller);

}  // namespace wallpanel_led
