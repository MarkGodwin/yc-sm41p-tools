#pragma once

#include "wallpanel_led/led_backend.h"

#include <string>

namespace wallpanel_led {

constexpr unsigned long kLedOffCommand = 0x99;
constexpr unsigned long kLedRedCommand = 0xA1;
constexpr unsigned long kLedGreenCommand = 0xA2;
constexpr unsigned long kLedBlueCommand = 0xA3;

class LedDevice final : public LedBackend {
  public:
    explicit LedDevice(const char* path = "/dev/ledjni");
    ~LedDevice() override;

    LedDevice(const LedDevice&) = delete;
    LedDevice& operator=(const LedDevice&) = delete;

    bool available() const override;
    bool setRgb(uint8_t red, uint8_t green, uint8_t blue, std::string* error) override;
    bool off(std::string* error) override;
    int rawIoctl(unsigned long command, unsigned long value, std::string* error);

  private:
    bool runIoctl(unsigned long command, unsigned long value, const char* operation,
                  std::string* error);
    int fd_ = -1;
};

}  // namespace wallpanel_led
