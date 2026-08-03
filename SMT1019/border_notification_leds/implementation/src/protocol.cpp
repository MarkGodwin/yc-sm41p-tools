#include "wallpanel_led/protocol.h"

#include <cerrno>
#include <cstdlib>
#include <sstream>
#include <vector>

namespace wallpanel_led {
namespace {

std::vector<std::string> split(const std::string& request) {
    std::istringstream input(request);
    std::vector<std::string> fields;
    std::string field;
    while (input >> field) fields.push_back(field);
    return fields;
}

bool parseByte(const std::string& text, uint8_t* value, bool* rangeError) {
    char* end = nullptr;
    errno = 0;
    const long parsed = std::strtol(text.c_str(), &end, 10);
    if (errno == ERANGE) {
        *rangeError = true;
        return false;
    }
    if (errno != 0 || end == text.c_str() || *end != '\0') return false;
    if (parsed < 0 || parsed > 255) {
        *rangeError = true;
        return false;
    }
    *value = static_cast<uint8_t>(parsed);
    return true;
}

std::string controllerError(const ControllerResult& result) {
    return errorResponse(result.error == ControllerError::kDeviceUnavailable
                             ? ProtocolError::kDeviceUnavailable
                             : ProtocolError::kIo);
}

}  // namespace

std::string errorResponse(ProtocolError error) {
    const char* code = "BAD_REQUEST";
    switch (error) {
        case ProtocolError::kBadRequest: code = "BAD_REQUEST"; break;
        case ProtocolError::kRange: code = "RANGE"; break;
        case ProtocolError::kUnauthorized: code = "UNAUTHORIZED"; break;
        case ProtocolError::kDeviceUnavailable: code = "DEVICE_UNAVAILABLE"; break;
        case ProtocolError::kIo: code = "IO"; break;
        case ProtocolError::kUnsupportedVersion: code = "UNSUPPORTED_VERSION"; break;
    }
    return std::string("ERR ") + code + "\n";
}

std::string processRequest(const std::string& request, bool authorized, LedController& controller) {
    if (!authorized) return errorResponse(ProtocolError::kUnauthorized);
    if (request.empty() || request.size() > kMaximumRequestBytes ||
        request.find('\n') != std::string::npos || request.find('\r') != std::string::npos) {
        return errorResponse(ProtocolError::kBadRequest);
    }

    const auto fields = split(request);
    if (fields.empty()) return errorResponse(ProtocolError::kBadRequest);

    if (fields[0] == "HELLO") {
        if (fields.size() != 2) return errorResponse(ProtocolError::kBadRequest);
        if (fields[1] != "1") return errorResponse(ProtocolError::kUnsupportedVersion);
        if (!controller.available()) return errorResponse(ProtocolError::kDeviceUnavailable);
        return "OK 1 RGB\n";
    }
    if (fields[0] == "GET") {
        if (fields.size() != 1) return errorResponse(ProtocolError::kBadRequest);
        if (!controller.available()) return errorResponse(ProtocolError::kDeviceUnavailable);
        const RgbState state = controller.state();
        if (!state.on) return "STATE OFF\n";
        std::ostringstream response;
        response << "STATE ON " << static_cast<unsigned>(state.red) << ' '
                 << static_cast<unsigned>(state.green) << ' '
                 << static_cast<unsigned>(state.blue) << '\n';
        return response.str();
    }
    if (fields[0] == "SET") {
        if (fields.size() != 4) return errorResponse(ProtocolError::kBadRequest);
        uint8_t red = 0, green = 0, blue = 0;
        bool rangeError = false;
        if (!parseByte(fields[1], &red, &rangeError) || !parseByte(fields[2], &green, &rangeError) ||
            !parseByte(fields[3], &blue, &rangeError)) {
            return errorResponse(rangeError ? ProtocolError::kRange : ProtocolError::kBadRequest);
        }
        const ControllerResult result = controller.set(red, green, blue);
        return result.ok() ? "OK\n" : controllerError(result);
    }
    if (fields[0] == "OFF") {
        if (fields.size() != 1) return errorResponse(ProtocolError::kBadRequest);
        const ControllerResult result = controller.off();
        return result.ok() ? "OK\n" : controllerError(result);
    }
    return errorResponse(ProtocolError::kBadRequest);
}

}  // namespace wallpanel_led
