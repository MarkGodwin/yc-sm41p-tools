#pragma once

#include "wallpanel_led/led_backend.h"

#include <string>

namespace wallpanel_led {

constexpr unsigned long kLedOffCommand = 0x99;
constexpr unsigned long kLedRedCommand = 0xA1;
constexpr unsigned long kLedGreenCommand = 0xA2;
constexpr unsigned long kLedBlueCommand = 0xA3;
constexpr uint8_t kLedNativeMaximum = 15;

// The WF2489T driver uses four-bit channel levels, while the socket protocol
// deliberately uses conventional eight-bit RGB. Keep every non-zero protocol
// value non-zero at the device so a dim requested colour cannot become off.
constexpr uint8_t scaleLedChannel(uint8_t value) {
    return value == 0
               ? 0
               : static_cast<uint8_t>(
                     1 + ((static_cast<unsigned int>(value) - 1) *
                          (kLedNativeMaximum - 1)) /
                             254);
}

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
