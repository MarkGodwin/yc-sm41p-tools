#include "wallpanel_led/authorization.h"
#include "wallpanel_led/controller.h"
#include "wallpanel_led/led_device.h"
#include "wallpanel_led/protocol.h"

#include <cstdlib>
#include <fstream>
#include <iostream>
#include <string>
#include <utility>
#include <vector>
#include <unistd.h>

namespace {

struct Call {
    std::string operation;
    int value;
};

class FakeBackend final : public wallpanel_led::LedBackend {
  public:
    bool isAvailable = true;
    int failCall = -1;
    std::vector<Call> calls;

    bool available() const override { return isAvailable; }
    bool setRgb(uint8_t red, uint8_t green, uint8_t blue, std::string* error) override {
        const std::pair<const char*, int> channels[] = {{"red", red}, {"green", green}, {"blue", blue}};
        for (const auto& channel : channels) {
            calls.push_back({channel.first, channel.second});
            if (static_cast<int>(calls.size()) == failCall) {
                calls.push_back({"off", 0});
                if (error) *error = std::string(channel.first) + " failed";
                return false;
            }
        }
        return true;
    }
    bool off(std::string* error) override {
        calls.push_back({"off", 0});
        if (static_cast<int>(calls.size()) == failCall) {
            if (error) *error = "off failed";
            return false;
        }
        return true;
    }
};

int failures = 0;

void expect(bool condition, const char* description) {
    if (!condition) {
        std::cerr << "FAIL: " << description << '\n';
        ++failures;
    }
}

void expectEqual(const std::string& actual, const std::string& expected, const char* description) {
    if (actual != expected) {
        std::cerr << "FAIL: " << description << " expected [" << expected << "] got [" << actual << "]\n";
        ++failures;
    }
}

void protocolTests() {
    FakeBackend backend;
    wallpanel_led::LedController controller(backend);
    expect(controller.initialize().ok(), "startup off succeeds");
    expectEqual(wallpanel_led::processRequest("HELLO 1", true, controller), "OK 1 RGB\n", "handshake");
    expectEqual(wallpanel_led::processRequest("HELLO 2", true, controller), "ERR UNSUPPORTED_VERSION\n",
                "unsupported version");
    expectEqual(wallpanel_led::processRequest("GET extra", true, controller), "ERR BAD_REQUEST\n", "extra args");
    expectEqual(wallpanel_led::processRequest("SET 1 nope 3", true, controller), "ERR BAD_REQUEST\n",
                "malformed integer");
    expectEqual(wallpanel_led::processRequest("SET -1 0 0", true, controller), "ERR RANGE\n", "negative range");
    expectEqual(wallpanel_led::processRequest("SET 0 256 0", true, controller), "ERR RANGE\n", "high range");
    expectEqual(wallpanel_led::processRequest("SET 999999999999999999999 0 0", true, controller),
                "ERR RANGE\n", "overflow range");
    expectEqual(wallpanel_led::processRequest("GET", false, controller), "ERR UNAUTHORIZED\n", "authorization");
    expectEqual(wallpanel_led::processRequest(std::string(129, 'x'), true, controller), "ERR BAD_REQUEST\n",
                "request bound");
}

void deviceScaleTests() {
    expect(wallpanel_led::scaleLedChannel(0) == 0, "zero maps to native zero");
    expect(wallpanel_led::scaleLedChannel(1) == 1, "lowest non-zero value stays non-zero");
    expect(wallpanel_led::scaleLedChannel(127) == 7, "lower midpoint maps to native seven");
    expect(wallpanel_led::scaleLedChannel(128) == 8, "upper midpoint maps to native eight");
    expect(wallpanel_led::scaleLedChannel(255) == 15, "maximum maps to native maximum");
}

void orderingAndStateTests() {
    FakeBackend backend;
    {
        wallpanel_led::LedController controller(backend);
        expect(controller.initialize().ok(), "initialize");
        expectEqual(wallpanel_led::processRequest("SET 1 127 255", true, controller), "OK\n", "set response");
        expect(backend.calls.size() == 4 && backend.calls[0].operation == "off" &&
                   backend.calls[1].operation == "red" && backend.calls[2].operation == "green" &&
                   backend.calls[3].operation == "blue",
               "startup off then R/G/B ordering");
        expectEqual(wallpanel_led::processRequest("GET", true, controller), "STATE ON 1 127 255\n",
                    "state retained between requests");
        expectEqual(wallpanel_led::processRequest("SET 0 0 0", true, controller), "OK\n", "black is off");
        expectEqual(wallpanel_led::processRequest("GET", true, controller), "STATE OFF\n", "black state off");
    }
    expect(backend.calls.back().operation == "off", "shutdown off");
}

void partialFailureTest() {
    FakeBackend backend;
    wallpanel_led::LedController controller(backend);
    expect(controller.initialize().ok(), "initialize before failure");
    backend.failCall = 3;
    expectEqual(wallpanel_led::processRequest("SET 1 2 3", true, controller), "ERR IO\n", "partial failure");
    expect(backend.calls.size() == 4 && backend.calls[1].operation == "red" &&
               backend.calls[2].operation == "green" && backend.calls[3].operation == "off",
           "partial failure attempts off");
    expectEqual(wallpanel_led::processRequest("GET", true, controller), "STATE OFF\n",
                "partial failure clears requested state");
}

void unavailableTest() {
    FakeBackend backend;
    backend.isAvailable = false;
    wallpanel_led::LedController controller(backend);
    expect(controller.initialize().error == wallpanel_led::ControllerError::kDeviceUnavailable,
           "unavailable initialization");
    expectEqual(wallpanel_led::processRequest("HELLO 1", true, controller), "ERR DEVICE_UNAVAILABLE\n",
                "unavailable handshake");
}

void startupFailureTest() {
    FakeBackend backend;
    backend.failCall = 1;
    {
        wallpanel_led::LedController controller(backend);
        expect(controller.initialize().error == wallpanel_led::ControllerError::kIo, "startup off error");
        expectEqual(wallpanel_led::processRequest("HELLO 1", true, controller), "ERR DEVICE_UNAVAILABLE\n",
                    "failed startup does not handshake");
    }
    expect(backend.calls.size() == 2 && backend.calls[0].operation == "off" &&
               backend.calls[1].operation == "off", "failed startup still attempts shutdown off");
}

void authorizationTest() {
    const std::string path = "/tmp/wallpanel-ledd-packages-" + std::to_string(getpid());
    {
        std::ofstream file(path);
        file << "unrelated.app 10001 0 /data/user/0/unrelated.app default none 0 0 1\n"
             << "xyz.wallpanel.app 10234 0 /data/user/0/xyz.wallpanel.app default none 0 0 1\n"
             << "xyz.wallpanel.app.debug 10235 1 /data/user/0/xyz.wallpanel.app.debug default none 0 0 1\n";
    }
    expect(wallpanel_led::isAuthorizedUid(0, "/does/not/exist"), "root authorized");
    expect(wallpanel_led::isAuthorizedUid(10234, path), "release UID authorized");
    expect(wallpanel_led::isAuthorizedUid(10235, path), "debug UID authorized");
    expect(!wallpanel_led::isAuthorizedUid(10001, path), "other UID rejected");
    expect(!wallpanel_led::isAuthorizedUid(10234, "/does/not/exist"), "missing package list fails closed");
    unlink(path.c_str());
}

}  // namespace

int main() {
    protocolTests();
    deviceScaleTests();
    orderingAndStateTests();
    partialFailureTest();
    unavailableTest();
    startupFailureTest();
    authorizationTest();
    if (failures == 0) std::cout << "All wallpanel-ledd tests passed\n";
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
