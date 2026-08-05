#include "wallpanel_led/led_device.h"

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace {

constexpr const char* kSocketPath = "/dev/socket/wallpanel_led";

bool parseValue(const char* text, unsigned long maximum, unsigned long* result) {
    if (text[0] == '-') return false;
    char* end = nullptr;
    errno = 0;
    const unsigned long value = std::strtoul(text, &end, 0);
    if (errno != 0 || end == text || *end != '\0' || value > maximum) return false;
    *result = value;
    return true;
}

int bridgeCommand(const std::string& request) {
    const int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) {
        std::cerr << "socket: " << std::strerror(errno) << '\n';
        return 1;
    }
    struct sockaddr_un address {};
    address.sun_family = AF_UNIX;
    std::strncpy(address.sun_path, kSocketPath, sizeof(address.sun_path) - 1);
    if (connect(fd, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) != 0) {
        std::cerr << "connect " << kSocketPath << ": " << std::strerror(errno) << '\n';
        close(fd);
        return 1;
    }
    const std::string wireRequest = request + '\n';
    size_t written = 0;
    while (written < wireRequest.size()) {
        const ssize_t count = write(fd, wireRequest.data() + written, wireRequest.size() - written);
        if (count > 0) {
            written += static_cast<size_t>(count);
        } else if (count < 0 && errno == EINTR) {
            continue;
        } else {
            std::cerr << "write: " << std::strerror(errno) << '\n';
            close(fd);
            return 1;
        }
    }
    char response[256] = {};
    const ssize_t count = read(fd, response, sizeof(response) - 1);
    close(fd);
    if (count <= 0) {
        std::cerr << "read: " << (count == 0 ? "unexpected EOF" : std::strerror(errno)) << '\n';
        return 1;
    }
    std::cout.write(response, count);
    return std::string(response, static_cast<size_t>(count)).rfind("ERR ", 0) == 0 ? 2 : 0;
}

void usage() {
    std::cerr << "usage:\n"
              << "  wallpanel-ledctl bridge HELLO 1|GET|OFF\n"
              << "  wallpanel-ledctl bridge SET red green blue\n"
              << "  wallpanel-ledctl device off\n"
              << "  wallpanel-ledctl device set red green blue\n"
              << "  wallpanel-ledctl device ioctl command value\n";
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        usage();
        return 64;
    }
    if (std::string(argv[1]) == "bridge") {
        std::string request;
        for (int i = 2; i < argc; ++i) {
            if (!request.empty()) request += ' ';
            request += argv[i];
        }
        return bridgeCommand(request);
    }
    if (std::string(argv[1]) != "device") {
        usage();
        return 64;
    }

    wallpanel_led::LedDevice device;
    if (!device.available()) {
        std::cerr << "open /dev/ledjni failed: " << std::strerror(errno) << '\n';
        return 1;
    }
    std::string error;
    bool success = false;
    if (std::string(argv[2]) == "off" && argc == 3) {
        success = device.off(&error);
    } else if (std::string(argv[2]) == "set" && argc == 6) {
        unsigned long values[3] = {};
        if (!parseValue(argv[3], 255, &values[0]) || !parseValue(argv[4], 255, &values[1]) ||
            !parseValue(argv[5], 255, &values[2])) {
            std::cerr << "RGB values must be integers from 0 through 255\n";
            return 64;
        }
        success = device.setRgb(values[0], values[1], values[2], &error);
    } else if (std::string(argv[2]) == "ioctl" && argc == 5) {
        unsigned long command = 0, value = 0;
        if (!parseValue(argv[3], ~0UL, &command) || !parseValue(argv[4], ~0UL, &value)) {
            std::cerr << "command and value must be non-negative integers (decimal or 0x hex)\n";
            return 64;
        }
        const int result = device.rawIoctl(command, value, &error);
        if (result >= 0) {
            std::cout << "ioctl returned " << result << '\n';
            return 0;
        }
    } else {
        usage();
        return 64;
    }
    if (!success) {
        std::cerr << error << '\n';
        return 1;
    }
    std::cout << "OK\n";
    return 0;
}
