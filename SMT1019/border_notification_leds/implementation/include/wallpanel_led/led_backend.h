#pragma once

#include <cstdint>
#include <string>

namespace wallpanel_led {

struct RgbState {
    bool on = false;
    uint8_t red = 0;
    uint8_t green = 0;
    uint8_t blue = 0;

    bool operator==(const RgbState& other) const {
        return on == other.on && red == other.red && green == other.green && blue == other.blue;
    }
};

class LedBackend {
  public:
    virtual ~LedBackend() = default;
    virtual bool available() const = 0;
    virtual bool setRgb(uint8_t red, uint8_t green, uint8_t blue, std::string* error) = 0;
    virtual bool off(std::string* error) = 0;
};

}  // namespace wallpanel_led
