#include "wallpanel_led/led_device.h"

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sstream>
#include <sys/ioctl.h>
#include <unistd.h>

namespace wallpanel_led {

LedDevice::LedDevice(const char* path)
    : fd_(open(path, O_RDONLY | O_NOCTTY | O_CLOEXEC)) {}

LedDevice::~LedDevice() {
    if (fd_ >= 0) close(fd_);
}

bool LedDevice::available() const { return fd_ >= 0; }

bool LedDevice::runIoctl(unsigned long command, unsigned long value, const char* operation,
                         std::string* error) {
    if (fd_ < 0) {
        if (error) *error = "LED device is not open";
        return false;
    }
    errno = 0;
    const int result = ioctl(fd_, command, value);
    if (result >= 0) return true;
    if (error) {
        std::ostringstream message;
        message << operation << " ioctl 0x" << std::hex << command << " failed: "
                << std::strerror(errno) << " (errno " << std::dec << errno << ')';
        *error = message.str();
    }
    return false;
}

bool LedDevice::setRgb(uint8_t red, uint8_t green, uint8_t blue, std::string* error) {
    if (red == 0 && green == 0 && blue == 0) return off(error);

    const struct Channel {
        unsigned long command;
        uint8_t value;
        const char* name;
    } channels[] = {
        {kLedRedCommand, scaleLedChannel(red), "red"},
        {kLedGreenCommand, scaleLedChannel(green), "green"},
        {kLedBlueCommand, scaleLedChannel(blue), "blue"},
    };

    for (const auto& channel : channels) {
        std::string channelError;
        if (!runIoctl(channel.command, channel.value, channel.name, &channelError)) {
            std::string offError;
            const bool offSucceeded = off(&offError);
            if (error) {
                *error = channelError;
                if (!offSucceeded) *error += "; recovery off failed: " + offError;
            }
            return false;
        }
    }
    return true;
}

bool LedDevice::off(std::string* error) { return runIoctl(kLedOffCommand, 0, "off", error); }

int LedDevice::rawIoctl(unsigned long command, unsigned long value, std::string* error) {
    if (fd_ < 0) {
        if (error) *error = "LED device is not open";
        return -1;
    }
    errno = 0;
    const int result = ioctl(fd_, command, value);
    if (result < 0 && error) {
        std::ostringstream message;
        message << "ioctl 0x" << std::hex << command << " value " << std::dec << value
                << " failed: " << std::strerror(errno) << " (errno " << errno << ')';
        *error = message.str();
    }
    return result;
}

}  // namespace wallpanel_led
